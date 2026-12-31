#include "gs/geometry.h"

#include <algorithm>
#include <cfenv>
#include <cmath>
#include <cstring>
#include <utility>

#if defined(__SSE2__)
#include <xmmintrin.h>
#endif

#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

#include "base/probe.h"
#include "gs/gs.h"
#include "gs/runs.h"

namespace t4r::gs {

namespace {
// The unit rounds towards zero and has no denormals.
class Rounding {
  public:
#if defined(__SSE2__)
    Rounding() : was_(_mm_getcsr()) { _mm_setcsr(was_ | 0xE040); }
    ~Rounding() { _mm_setcsr(was_); }
#else
    Rounding() : was_(unsigned(std::fegetround())) { std::fesetround(FE_TOWARDZERO); }
    ~Rounding() { std::fesetround(int(was_)); }
#endif
  private:
    unsigned was_;
};

constexpr s32 kAdc = 0x8000;
constexpr u32 kStrip = 1024 / 3; // places in a strip, at most
constexpr F4 kGuard{0x1.002004p-11f, 0x1.002004p-11f, 1.0f / 32768, 3};
constexpr float kInvPi = 0x1.45f306p-2f, kLight = 128;

inline F4 all(float x) { return F4{x, x, x, x}; }
template <int K> inline F4 lane(F4 v) { return __builtin_shufflevector(v, v, K, K, K, K); }
inline F4 with_w(F4 v, float x) { v[3] = x; return v; }
inline F4 low(F4 a, F4 b) { return a < b ? a : b; }
inline F4 high(F4 a, F4 b) { return a > b ? a : b; }
// The guard band's judgement of one place, spread over three words: more than one, less than minus one, two bits an axis.
inline I4 outside(F4 p) {
    const F4 v = p * kGuard - 1.0f;
    return ((v > 1.0f) & I4{1, 4, 16, 0}) | ((v < -1.0f) & I4{2, 8, 32, 0});
}
inline u32 joined(const I4& v) {
    const s32* const k = reinterpret_cast<const s32*>(&v);
    return u32(k[0] | k[1] | k[2]);
}
inline u32 word(const float& v) {
    u32 x;
    std::memcpy(&x, &v, 4);
    return x;
}
inline F4 real(I4 v) { return __builtin_convertvector(v, F4); }
#if defined(__ARM_NEON)
inline I4 whole(F4 v) { return I4(vcvtq_s32_f32(float32x4_t(v))); } // it saturates by itself
#else
inline I4 whole(F4 v) { return v >= 2147483648.0f ? I4{0x7FFFFFFF, 0x7FFFFFFF, 0x7FFFFFFF, 0x7FFFFFFF} : __builtin_convertvector(v, I4); }
#endif
inline I4 sixteenths(F4 v) { return whole(v * 16.0f); }
inline F4 turn(const F4* m, F4 v) { return m[0] * lane<0>(v) + m[1] * lane<1>(v) + m[2] * lane<2>(v); }
inline F4 place(const F4* m, F4 v) { return turn(m, v) + m[3]; }
inline F4 place4(const F4* m, F4 v) { return turn(m, v) + m[3] * lane<3>(v); }
inline float inverse_length(F4 v) {
    const double x = v[0], y = v[1], z = v[2], n = x * x + y * y + z * z;
    return n > 0 ? float(1 / std::sqrt(n)) : 0x1.fffffep127f;
}
inline float dot(F4 a, F4 b) { const F4 p = a * b; return p[0] + p[1] + p[2]; }
inline float ratio(float a, float b) { return b == 0 ? std::copysign(0x1.fffffep127f, std::signbit(a) != std::signbit(b) ? -1.0f : 1.0f) : a / b; }
// One over w, in all four.
#if defined(__ARM_NEON)
inline F4 under_one(F4 c) {
    const float32x2_t w = vdup_lane_f32(vget_high_f32(float32x4_t(c)), 1);
    float32x2_t r = vrecpe_f32(w);
    r = vmul_f32(r, vrecps_f32(w, r)), r = vmul_f32(r, vrecps_f32(w, r));
    return F4(vcombine_f32(r, r));
}
#else
inline F4 under_one(F4 c) { return all(ratio(1, c[3])); }
#endif
inline F4 rotated(F4 v) { return __builtin_shufflevector(v, v, 1, 2, 3, 0); }
} // namespace

void Geometry::copy(u32 to, u32 from, u32 n) {
    for (u32 k = 0; k < n; k++)
        set(to + k, i(from + k));
}

inline void Geometry::judge(F4 v) {
    u32 c = 0;
    for (u32 k = 0; k < 3; k++)
        c |= u32(v[k] > 1) << (2 * k) | u32(v[k] < -1) << (2 * k + 1);
    history_ = (history_ << 6 | c) & 0x3FFFF;
}

inline bool Geometry::turned(F4 p) {
    const F4 a = last_[0] - p, b = last_[1] - p;
    last_[1] = last_[0], last_[0] = p;
    return std::signbit(a[0] * b[1] - b[0] * a[1]);
}

void Geometry::run(u32 pc) {
    const Rounding mode;
    next_pc_ = pc;
    switch (pc) {
    case 0: break;
    case 0x2B: { // the jump tables: only their words in memory matter here
        static constexpr s32 y[] = {0x202, 0x1F5, 0x1F5}, z[] = {0x260, 0x253, 0x246, 0x24C, 0x208, 0x226},
                             last[] = {0xED, 0xF0, 0x119, 0x119, 0x123, 0x140, 0x140, 0x140, 0x138, 0x12D};
        for (u32 k = 0; k < 3; k++) set(k, 1, y[k]);
        for (u32 k = 0; k < 6; k++) set(k, 2, z[k]);
        for (u32 k = 0; k < 10; k++) set(k, 3, last[k]);
        break;
    }
    case 0x53: load_instance(); break;
    case 0x65: stage(Stage::lit); break;
    case 0x295: stage(Stage::plain); break;
    case 0x456: stage(Stage::scroll); break;
    case 0x3ED: reflection(); break;
    case 0x37D: projected(false); break;
    case 0x780: projected(true); break;
    case 0x588: skin(0x2B2); break;
    case 0x58D: skin(0x5E); break;
    case 0x654: segment(); break;
    case 0x312:
        for (u32 k = 0; k < 4; k++)
            colours_[k] = f(0x7E + k);
        kick_ = 0x320, next_pc_ = 0x318;
        break;
    case 0x318: two_bones(); break;
    case 0x3B9: silhouette(); break;
    case 0x4D5: {
        for (u32 k = 0; k < 4; k++)
            dust_.tag[1 + k] = f(k);
        dust_.rgb = f(4), dust_.fade = f(5), dust_.tag[0] = f(6), dust_.origin = f(7), dust_.box = f(8);
        dust_.mask = w(9, 1), dust_.time = w(39, 0), dust_.slope = f(37), dust_.st = F4{0, 0, 1, 1};
        kick_ = u32(dust_.time) & 0xFFFF;
        next_pc_ = 0x560;
        particles();
        break;
    }
    case 0x560: particles(); break;
    default: break; // no other entry in the game's lists
    }
}

Geometry::Geometry(Gs& gs) : Vif1(gs), runs_(std::make_unique<Runs>()) {}
Geometry::~Geometry() = default;

void Geometry::frame_done() {
    runs_->frame();
    if (++frames_ % 256 == 0)
        known_.erase_if([&](const Known& e) { return frames_ - e.seen > kKeptFrames; });
}

// The models' static blocks, for a painter that places meshes itself (gs/mesh.h).
bool Geometry::block(u32 at, ByteSpan data) {
    if (!gs_.takes(nullptr))
        return false;
    T4R_PROBE(kMesh);
    Known* found;
    {
        T4R_PROBE(kFind);
        const u32 words = u32(data.size() / 4);
        const auto word_at = [&](u32 k) {
            u32 v;
            std::memcpy(&v, data.data() + 4 * size_t(k), 4);
            return v;
        };
        u32 sum = words;
        for (u32 k = 0; k < 6; k++) // far apart, each likely a wait for the memory
            sum = (sum ^ word_at((words - 1) * k / 5)) * 0x9E3779B1u, sum ^= sum >> 15;
        Known& e = known_[at];
        found = &e;
        if (e.size != data.size() || e.sum != sum || (e.mesh && e.heads != heads_sum(data, *e.mesh, true))) {
            T4R_PROBE(kBake);
            e = {u32(data.size()), sum, bake(data, buffer_base(), buffer_offset())};
            e.heads = e.mesh ? heads_sum(data, *e.mesh, true) : 0;
        }
        e.seen = frames_;
    }
    const Known& e = *found;
    if (!e.mesh || e.mesh->pairs || !gs_.takes(e.mesh))
        return false;
    MeshPlace p;
    p.id = instance_;
    std::memcpy(p.clip, clip_from_model_, sizeof p.clip);
    p.scroll[0] = f(0x0F)[0], p.scroll[1] = f(0x0F)[1], p.turned = u16(w(0x0F, 3)) != 0;
    p.fog = colours_[1][3], p.fog_by_w = colours_[0][3], p.alpha = colours_[3][3];
    MeshSkin skin;
    if (e.mesh->bones) { // a fighter's: its constants and bones have been sent before
        const auto rows = [&](float (*to)[4], u32 q, u32 n) {
            for (u32 k = 0; k < n; k++)
                std::memcpy(to[k], mem + 16 * (q + k), 16);
        };
        rows(p.clip, 2, 4), rows(skin.lights, 6, 3), rows(skin.colour, 10, 3), rows(&skin.ambient, 13, 1), rows(&skin.towards, 1, 1), rows(&skin.offset, 0, 1);
        rows(skin.bone[0], 0x0E, 4 * e.mesh->bones);
        light0_ = f(10);
        p.fog = skin.colour[1][3], p.fog_by_w = skin.colour[0][3], p.alpha = 1, p.turned = false, p.skin = &skin;
    }
    for (const MeshPart& part : e.mesh->parts)
        gs_.mesh(*e.mesh, part, p);
    turns(e.mesh->calls);
    return true;
}

void Geometry::marked(u32 number) {
    if (number >= models.size())
        return;
    if (const Model& m = models[number]; m.what == Model::kOneOf) {
        if (m.prim < groups[m.strength].size())
            draw(groups[m.strength][m.prim]);
    } else if (m.what != Model::kGroup)
        draw(m);
    else if (m.strength == ModelSink::kBroken) // none of them lies still: no rows
        for (const Model& one : groups[m.strength])
            draw(one);
    else
        for (size_t k = 0; k < groups[m.strength].size();) {
            const size_t n = row(groups[m.strength], k);
            if (n == 0)
                draw(groups[m.strength][k]);
            k += std::max<size_t>(n, 1);
        }
}

size_t Geometry::row(std::span<const Model> list, size_t k) {
    if (!gs_.joins() || !gs_.leaves_out())
        return 0;
    const auto sight = [&](const float (&clip)[4][4]) {
        MeshPlace in;
        std::memcpy(in.clip, clip, sizeof in.clip), Gs::to_window(in, gs_.window());
        return gs_.sight(in);
    };
    const Runs::Found f = runs_->at(list, k, sight);
    if (!f.models || !gs_.takes(f.mesh))
        return 0;
    const Model& m = list[k];
    MeshPlace p;
    p.id = ++instance_;
    std::memcpy(p.clip, f.clip, sizeof p.clip);
    p.scroll[0] = m.at.scroll[0], p.scroll[1] = m.at.scroll[1], p.fog = m.at.fog, p.fog_by_w = m.at.fog_by_w, p.alpha = m.at.alpha, p.turned = m.at.turned, p.lit = &m.at;
    const MeshPlace own = p; // in the GS's coordinates
    Gs::to_window(p, gs_.window());
    ModelAt lit; // the row as one model
    if (f.back) {
        const ModelAt& of = list[k + f.shaded].at;
        lit = of;
        const auto rows = [&](const float (&from)[4][4], float (&to)[4][4], u32 n) {
            for (u32 r = 0; r < n; r++)
                for (u32 c = 0; c < 4; c++)
                    to[r][c] = f.back[r][0] * from[0][c] + f.back[r][1] * from[1][c] + f.back[r][2] * from[2][c] + (r == 3 ? from[3][c] : 0);
        };
        rows(of.world, lit.world, 4), rows(of.view, lit.view, 3);
        for (u32 r = 0; r < 3; r++)
            for (u32 c = 0; c < 4; c++)
                lit.lamps[r][c] = f.back[r][0] * of.lamps[0][c] + f.back[r][1] * of.lamps[1][c] + f.back[r][2] * of.lamps[2][c];
        std::memcpy(lit.clip, f.clip, sizeof lit.clip);
        for (size_t j = k; j < k + f.models; j++)
            lit.cut |= list[j].at.cut;
        p.lit = &lit;
    }
    T4R_PROBE(kWhole);
    for (const u16 n : f.parts)
        if (const MeshPart& part = f.mesh->parts[n]; part.shade < 0 || (gs_.shades(f.mesh->shades[size_t(part.shade)]) && !cut_before_shade(*f.mesh, part, own, lit)))
            gs_.whole(f.looks[n], *f.mesh, part, p);
        else
            gs_.mesh(f.looks[n], *f.mesh, part, own, lit, false);
    for (size_t j = k; j < k + f.models; j++) { // the double buffer as their packets leave it
        const u32 buffer[2] = {0x03000000 | list[j].mesh->base, 0x02000000 | list[j].mesh->offset};
        feed(reinterpret_cast<const u8*>(buffer), sizeof buffer), turns(list[j].mesh->calls);
    }
    return f.models;
}

// A model some or all of which is beside the picture; `in` is its place in the window.
void Geometry::beside(const Model& m, const MeshPlace& p, const MeshPlace& in, const PartSight& sight, bool all) {
    const Mesh& mesh = *m.mesh;
    for (size_t k = 0; k < mesh.parts.size(); k++) {
        const MeshPart& part = mesh.parts[k];
        const auto& look = (*m.looks)[k];
        if (look && (all || sight.of(mesh.boxes[k]) == PartSight::kNone))
            gs_.left_out(look, mesh, part, in);
        else if (!look)
            gs_.mesh(mesh, part, p, m.at);
        else if (part.shade < 0 || (gs_.shades(mesh.shades[size_t(part.shade)]) && !cut_before_shade(mesh, part, p, m.at)))
            gs_.whole(look, mesh, part, in);
        else
            gs_.mesh(look, mesh, part, p, m.at, false);
    }
    turns(mesh.calls);
}

void Geometry::draw(const Model& m) {
    if (m.what == Model::kFlat) {
        T4R_PROBE(kFlats);
        return gs_.flat(m.look, m.prim, m.linear, m.corners);
    }
    if (m.what == Model::kNothing)
        return;
    if (m.what == Model::kKeep)
        return gs_.keep(m.strength);
    if (m.what != Model::kDraw)
        return m.what == Model::kShadowStarts ? gs_.shadow_starts() : gs_.shadow_ends(m.strength);
    const u32 buffer[2] = {0x03000000 | m.mesh->base, 0x02000000 | m.mesh->offset}; // the double buffer as a model's packets leave it
    feed(reinterpret_cast<const u8*>(buffer), sizeof buffer);
    MeshPlace p;
    p.id = ++instance_;
    std::memcpy(p.clip, m.at.clip, sizeof p.clip);
    p.scroll[0] = m.at.scroll[0], p.scroll[1] = m.at.scroll[1], p.fog = m.at.fog, p.fog_by_w = m.at.fog_by_w, p.alpha = m.at.alpha, p.turned = m.at.turned, p.skin = m.skin.get(), p.joints = m.joints.get();
    if (p.joints) { // its bones go to the GS's coordinates by themselves
        for (u32 k = 0; k < 4; k++)
            for (u32 j = 0; j < 4; j++)
                p.clip[k][j] = k == j;
        p.turned = false, p.alpha = 1;
    }
    p.lit = &m.at;
    const bool flat = m.mesh->pairs == 2; // a silhouette
    const bool taken = (!m.mesh->moving || gs_.moving()) && (!flat || gs_.silhouettes()) && gs_.takes(m.mesh);
    MeshPlace in; // the same in the window's pixels, for the parts that go whole
    bool made = false;
    u64 window = 0;
    // What lies wholly beside the picture is not given to the painter: it would draw nothing.
    if (taken && !flat && m.looks && !m.mesh->boxes.empty() && gs_.leaves_out()) {
        in = p, Gs::to_window(in, window = gs_.window()), made = true;
        const PartSight each = gs_.sight(in);
        if (const PartSight::Sight all = each.of(m.mesh->round); all != PartSight::kAll)
            return beside(m, p, in, each, all == PartSight::kNone);
    }
    for (const MeshPart& part : m.mesh->parts)
    {
        const bool whole = taken && (part.shade < 0 || (gs_.shades(m.mesh->shades[size_t(part.shade)]) && !cut_before_shade(*m.mesh, part, p, m.at)));
        T4R_PROBE_AS(whole ? Probe::kWhole : Probe::kPlaced);
        if (whole && flat)
            gs_.silhouette(*m.mesh, part, p);
        else if (const auto look = m.looks ? (*m.looks)[size_t(&part - m.mesh->parts.data())] : nullptr) {
            if (whole) {
                if (const u64 now = gs_.window(); !std::exchange(made, true) || window != now)
                    in = p, Gs::to_window(in, window = now);
                gs_.whole(look, *m.mesh, part, in);
            } else
                gs_.mesh(look, *m.mesh, part, p, m.at, false);
        } else if (whole)
            gs_.mesh(*m.mesh, part, p);
        else
            gs_.mesh(*m.mesh, part, p, m.at);
    }
    turns(m.mesh->calls);
}

void Geometry::load_instance() {
    instance_++;
    for (u32 k = 0; k < 4; k++)
        clip_from_model_[k] = f(0x10 + k), colours_[k] = f(0x18 + k), view_[k] = f(0x1C + k);
    for (u32 k = 0; k < 3; k++)
        lights_[k] = f(0x14 + k);
}

// ---- the stage ---------------------------------------------------------------------------------------------------------

void Geometry::stage(Stage kind) {
    u32 in = top, out = top + 0x100;
    kick_ = out;
    const F4 scroll = kind == Stage::scroll ? F4{f(0x0F)[0], f(0x0F)[1], 0, 0} : F4{};
    const F4 world[4] = {f(0x0B), f(0x0C), f(0x0D), f(0x0E)};
    for (;;) {
        copy(out, in, 6);
        history_ = 0;
        const s32 flags = w(in + 5, 0);
        const u32 n = u32(flags) & 0x7FFF, header = in, strip = out + 6;
        const bool backdrop = u16(w(in, 3)) != 0, painted = u16(w(in + 3, 3)) != 0;
        if (n == 0 || n > kStrip) // more than the memory holds
            break;
        u32 parity = u16(w(in + 1, 3));
        if (u16(w(0x0F, 3)))
            parity ^= 0x20;
        in += 6, out += 6;
        // In passes, so that nothing waits for a number to go from the vector unit to the other: the places, what goes with them,
        // and then the judgements, all in whole numbers.
        alignas(16) F4 clip[kStrip];
        alignas(16) I4 code[kStrip];
        alignas(16) float area[kStrip];
        s32 was[kStrip];
        const F4 m0 = clip_from_model_[0], m1 = clip_from_model_[1], m2 = clip_from_model_[2], m3 = clip_from_model_[3];
        for (u32 k = 0; k < n; k++) {
            const F4 pos = f(in + 4 * k + 3);
            clip[k] = m0 * lane<0>(pos) + m1 * lane<1>(pos) + m2 * lane<2>(pos) + m3;
        }
        const F4 tint = painted ? F4{1, 1, 1, colours_[3][3]} : F4{0, 0, 0, 0}, flat = painted ? F4{} : with_w(all(kLight), colours_[3][3] * kLight);
        const I4 one_colour = whole(flat);
        const float fog0 = colours_[1][3], fog1 = colours_[0][3];
        F4 l0 = last_[0], l1 = last_[1];
        for (u32 k = 0; k < n; k++) {
            const u32 from = in + 4 * k, to = out + 3 * k;
            const F4 c = clip[k];
            const bool behind = word(reinterpret_cast<const float*>(&clip[k])[3]) >> 31; // only a mark, the rest stays as it was
            const F4 q = under_one(c), p = c * q, e0 = l0 - p, e1 = l1 - p;
            l1 = l0, l0 = p;
            area[k] = e0[0] * e1[1] - e1[0] * e0[1];
            if (behind) {
                code[k] = I4{0x10, 0, 0, 0};
                continue;
            }
            const F4 uv = f(from + 1);
            const F4 fog = low(all(fog0 + fog1 * c[3]), all(255));
            set(to + 1, painted ? whole(real(i(from)) * tint) : one_colour);
            I4 st = I4((F4{uv[0], uv[1], 1, 0} + scroll) * q);
            st[3] = w(to, 3);
            set(to, st);
            code[k] = outside(p);
            if (backdrop)
                was[k] = w(to + 2, 2);
            set(to + 2, sixteenths(__builtin_shufflevector(p + F4{0, 0, uv[2], 0}, high(fog, F4{}), 0, 1, 2, 7)));
            if (kind == Stage::lit)
                set(from + 3, place(world, f(from + 3)));
        }
        last_[0] = l0, last_[1] = l1;
        const u32 judged = backdrop ? 0x1F7DF : 0x3FFFF;
        for (u32 k = 0; k < n; k++) {
            const u32 to = out + 3 * k;
            parity ^= 0x20;
            history_ = (history_ << 6 | joined(code[k])) & 0x3FFFF;
            if (word(reinterpret_cast<const float*>(&clip[k])[3]) >> 31) {
                set(to + 2, 3, kAdc), set(to + 6, 3, 0);
                continue;
            }
            const bool away = (word(area[k]) >> 31 << 5) == parity, drawn = !away && !(history_ & judged);
            if (backdrop) // farthest; a strip's hidden places keep the depth that was there
                set(to + 2, 2, away ? was[k] : 0);
            if (!drawn)
                set(to + 2, 3, backdrop && !away ? kAdc | 0x20 : s32(u16(w(to + 2, 3)) | kAdc));
            set(to + 6, 3, drawn ? kAdc : 0);
            if (drawn)
                set(to + 3, 3, kAdc), set(to, 3, kAdc);
        }
        in += 4 * n, out += 3 * n;
        if (kind == Stage::lit)
            light_strip(header, strip, n);
        if (flags & 0x8000)
            break;
    }
    xgkick(kick_);
}

void Geometry::light_strip(u32 header, u32 out, u32 n) {
    u32 in = header + 6;
    const s32 texgen = s16(w(header + 2, 2)), mode = s16(w(header + 5, 3));
    const bool lit = u16(w(header + 2, 3)) != 0;
    const F4 world[3] = {f(0x0B), f(0x0C), f(0x0D)}, eye = view_[3], ambient = colours_[3], scroll = f(0x0F), shine = f(header + 4);
    float before = 0.5f; // the last s, for the sphere's seam
    F4 light{};          // what is there before the first lit place is of no use to the modes the game has
    for (u32 k = 0; k < n; k++, in += 4, out += 3) {
        if (!u16(w(out + 6, 3)))
            continue;
        const float q = f(out)[2], half = 0.5f * q;
        const F4 normal = f(in + 2), at = f(in + 3), uv = f(in + 1);
        float s = 0, t = 0;
        bool own = true;
        switch (texgen) {
        case 1: { // the surroundings mirrored
            F4 v = eye - at;
            v[1] *= 3;
            v = v * all(inverse_length(v));
            const F4 m = turn(world, normal), r = (1.0f - v) + (m + m) * all(dot(v, m));
            s = r[0] * half, t = half * r[2];
            break;
        }
        case 2: case 3: {
            const F4 r = 1.0f + view_[0] * lane<0>(normal) + view_[1] * lane<1>(normal) + view_[2] * lane<2>(normal);
            s = r[0] * half, t = r[1] * half;
            break;
        }
        case 4: {
            const F4 r = turn(view_, normal);
            s = (uv[0] + r[0] * 0.25f) * q, t = (uv[1] + r[1] * 0.25f) * q;
            break;
        }
        case 5: case 6: case 7: { // round a sphere
            F4 v = eye - at;
            v = v * all(inverse_length(v));
            const F4 m = turn(world, normal), r = (0.0f - v) + (m + m) * all(dot(v, m));
            const float x = std::fabs(r[0]), z = std::fabs(r[2]);
            float u;
            if (x - z < 0)
                u = 0.0f - (float(z ? std::atan(double(x) / double(z)) : 1.5707963) * kInvPi - 0.5f);
            else
                u = float(x ? std::atan(double(z) / double(x)) : 1.5707963) * kInvPi;
            if (std::signbit(r[0]))
                u = 1 - u;
            if (std::signbit(r[2]))
                u = 0 - u;
            float a = u * 0.5f + 0.5f, b = 0 - (r[1] * 0.5f + 0.5f);
            if (texgen == 7) { // at most half a turn from the last one
                if (before - a - 0.5f >= 0) {
                    a += 1;
                    if (before - a - 0.5f >= 0)
                        a += 1;
                } else if (a - before - 0.5f >= 0) {
                    a -= 1;
                    if (a - before - 0.5f >= 0)
                        a -= 1;
                }
                before = a;
            } else if (texgen == 5 || std::signbit(u * 0.5f)) {
                a += 1;
            }
            s = a * q, t = b * q;
            break;
        }
        case 8: s = (uv[0] + scroll[0]) * q, t = (uv[1] + scroll[1]) * q; break;
        case 9: {
            const F4 r = 1.0f + view_[0] * lane<0>(normal) + view_[1] * lane<1>(normal) + view_[2] * lane<2>(normal) + scroll;
            s = r[0] * half, t = r[1] * half;
            break;
        }
        default: own = false; break;
        }
        F4 rgba = real(i(out + 1));
        if (own) {
            F4 st = f(out);
            st[0] = s, st[1] = t;
            set(out, st);
        }
        if (lit)
            light = turn(colours_, high(turn(lights_, normal), F4{}));
        const float alpha = rgba[3];
        switch (mode) {
        case 1: rgba = rgba + ambient; break;
        case 2: rgba = ambient + light * rgba; break;
        case 3: rgba = ambient + light * kLight + rgba; break;
        case 4: case 5: { // with the first light's shine
            const float d = (view_[0][2] * normal[0] + view_[1][2] * normal[1]) + view_[2][2] * normal[2];
            const F4 r = F4{view_[0][2], view_[1][2], view_[2][2], 0} - normal * all(d) - normal * all(d);
            float x = turn(lights_, r)[0];
            const bool none = std::signbit(x);
            const F4 add = colours_[0] * lane<3>(shine) * rgba;
            for (s32 e = w(header + 4, 3) & 0xFF; e > 0 && !none; e--)
                x *= x;
            if (mode == 5)
                rgba = none ? F4{} : add * all(x);
            else
                rgba = none ? ambient + light * rgba : ambient + light * rgba + add * all(x);
            if (mode == 5 && none) {
                set(out + 1, I4{});
                continue;
            }
            break;
        }
        default: continue;
        }
        set(out + 1, whole(low(with_w(rgba, alpha), all(255))));
    }
}

void Geometry::reflection() {
    u32 in = top, out = top + 0x100;
    kick_ = out;
    const F4 world[4] = {f(0x0B), f(0x0C), f(0x0D), f(0x0E)}, eye = view_[3];
    for (;;) {
        copy(out, in, 6);
        history_ = 0;
        const s32 flags = w(in + 5, 0);
        const u32 n = u32(flags) & 0x7FFF;
        const bool painted = u16(w(in + 3, 3)) != 0;
        if (n == 0)
            break;
        in += 6, out += 6;
        for (u32 k = 0; k < n; k++, in += 4, out += 3) {
            const F4 pos = f(in + 3), c = place(clip_from_model_, pos), normal = turn(world, f(in + 2));
            const float q = ratio(1, c[3]), half = 0.5f * q;
            F4 v = eye - place(world, pos);
            v[1] *= 3;
            v = v * all(inverse_length(v));
            const F4 p = c * all(q), r = (1.0f - v) + (normal + normal) * all(dot(v, normal));
            const float fog = std::max(std::min(colours_[1][3] + colours_[0][3] * c[3], 255.0f), 0.0f);
            judge(p * kGuard - 1.0f);
            const F4 rgba = painted ? real(i(in)) : with_w(all(kLight), colours_[3][3] * kLight);
            set(out, F4{r[0] * half, half * r[2], q, 0});
            set(out + 1, whole(with_w(rgba, rgba[3] * colours_[3][3])));
            I4 xyz = sixteenths(F4{p[0], p[1], p[2] + f(in + 1)[2], fog});
            xyz[3] = s32(u16(xyz[3]) | (history_ ? kAdc : 0));
            set(out + 2, xyz);
        }
        if (flags & 0x8000)
            break;
    }
    xgkick(kick_);
}

// A picture thrown on the ground: the shadows' texture (without the back faces' test), and the same with it.
void Geometry::projected(bool cull) {
    u32 in = top, out = top + (cull ? 0x100 : 0x106);
    kick_ = out;
    history_ = 0;
    for (;;) {
        copy(out, in, 6);
        const s32 flags = w(in + 5, 0);
        const u32 n = u32(flags) & 0x7FFF;
        u32 parity = u16(w(in + 1, 3));
        if (u16(w(0x0F, 3)))
            parity ^= 0x20;
        if (n == 0)
            break;
        in += 6, out += 6;
        for (u32 k = 0; k < n; k++, in += 4, out += 3) {
            const F4 pos = f(in + 3), c = place(clip_from_model_, pos);
            const float q = ratio(1, c[3]);
            const F4 p = c * all(q);
            F4 uv = place(view_, pos);
            uv[2] = 1, uv[3] = 0;
            judge(p * kGuard - 1.0f);
            parity ^= 0x20;
            const bool away = cull && u32(turned(p) ? 0x20 : 0) == parity, hidden = away || history_;
            set(out, uv * all(q));
            set(out + 1, I4{128, 128, 128, cull ? 0 : 128});
            I4 xyz = sixteenths(p);
            xyz[3] = !hidden ? 0 : cull || k + 2 < n ? kAdc : 0xFFFF;
            set(out + 2, xyz);
        }
        if (flags & 0x8000)
            break;
    }
    xgkick(kick_);
}

// ---- the fighters ------------------------------------------------------------------------------------------------------

void Geometry::skin(u32 at) {
    const F4 eye[4] = {f(2), f(3), f(4), f(5)}, lights[3] = {f(6), f(7), f(8)}, colour[3] = {f(10), f(11), f(12)};
    light0_ = colour[0];
    for (u32 guard = 0; guard < 256; guard++, at += 4) {
        const F4 pos = f(at), normal = f(at + 1), weight = f(at + 2);
        const bool last = w(at + 2, 0) & 1;
        F4 p{}, m{};
        for (u32 k = 0; k < 4; k++) {
            const u32 bone = u16(w(at + 3, k));
            if (k && !bone)
                break;
            const F4 rows[4] = {f(bone), f(bone + 1), f(bone + 2), f(bone + 3)}, x = pos * all(weight[k]), y = normal * all(weight[k]);
            if (k == 0) {
                m = turn(rows, y);
                p = turn(rows, x) + rows[3] * all(weight[k]);
            } else { // added one by one: the order counts in the last place
                m = m + rows[0] * lane<0>(y) + rows[1] * lane<1>(y) + rows[2] * lane<2>(y);
                p = p + rows[0] * lane<0>(x) + rows[1] * lane<1>(x) + rows[2] * lane<2>(x) + rows[3] * all(weight[k]);
            }
        }
        const F4 c = place(eye, p);
        const float q = ratio(1, c[3]), near = ratio(1, c[3] - normal[3]);
        const float fog = std::max(std::min(colour[1][3] + colour[0][3] * c[3], 255.0f), 0.0f);
        const F4 s = c * all(q), u = m * all(inverse_length(m));
        const F4 d = turn(lights, u), bright = high(d, F4{});
        const F4 r = 0.0f - (u * lane<2>(u) + u * lane<2>(u) - F4{0, 0, 1, 0});
        I4 mirror = I4(r);
        mirror[3] = std::signbit(d[0]) ? 0x80 : 0;
        set(at, mirror);
        set(at + 1, F4{s[0], s[1], c[2] * near, fog});
        set(at + 2, with_w(u, near));
        set(at + 3, with_w(turn(colour, bright), 1));
        if (last)
            break;
    }
}

void Geometry::segment() {
    u32 in = top, out = top + 0x2D;
    const u32 packet = out;
    const F4 towards = f(1), ambient = with_w(f(13), 0);
    for (;;) {
        if (!(w(in, 1) & 0x4000)) {
            segment_header_ = in;
            copy(out, in, 5);
            history_ = 0;
            in += 5, out += 5;
        }
        const u32 header = segment_header_;
        const s32 flags = w(in, 0);
        const u32 n = u32(flags) & 0x7FFF;
        u32 parity = u16(w(in, 3));
        set(out, i(in));
        in++, out++;
        const u32 records = in, strip = out;
        if (n > kStrip)
            break;
        alignas(16) I4 code[kStrip];
        alignas(16) float area[kStrip];
        F4 l0 = last_char_[0], l1 = last_char_[1];
        for (u32 k = 0; k < n; k++) { // in passes, as the stage's
            const u32 to = out + 3 * k, rec = u16(w(in + k, 2)), light = u16(w(in + k, 3));
            const F4 st = f(in + k), s = f(rec + 1), q = lane<3>(f(rec + 2));
            const F4 e0 = l0 - s, e1 = l1 - s;
            l1 = l0, l0 = s;
            area[k] = e0[0] * e1[1] - e1[0] * e0[1];
            code[k] = outside(s);
            I4 tex = I4(F4{st[0], st[1], 1, 0} * q);
            tex[3] = w(to, 3);
            set(to, tex);
            set(to + 1, whole(low(ambient + f(rec + 3) * real(i(light)), all(255))));
            set(to + 2, sixteenths(s));
        }
        last_char_[0] = l0, last_char_[1] = l1;
        for (u32 k = 0; k < n; k++) {
            const u32 to = out + 3 * k;
            parity ^= 0x20;
            history_ = (history_ << 6 | joined(code[k])) & 0x3FFFF;
            const bool drawn = (word(area[k]) >> 31 << 5) != parity && !history_;
            if (!drawn)
                set(to + 2, 3, s32(u16(w(to + 2, 3)) | kAdc));
            set(to + 6, 3, drawn ? kAdc : 0);
            if (drawn)
                set(to + 3, 3, kAdc), set(to, 3, kAdc);
        }
        in += n, out += 3 * n;
        const s32 shine = u16(w(header + 1, 3)), mirror = u16(w(header + 2, 2));
        if (shine | mirror)
            for (u32 k = 0; k < n; k++) {
                const u32 o = strip + 3 * k, rec = u16(w(records + k, 2));
                if (!u16(w(o + 6, 3)))
                    continue;
                if (shine == 4 || shine == 5) {
                    I4 rgba = i(o + 1);
                    if (shine == 5)
                        rgba[0] = rgba[1] = rgba[2] = 0, set(o + 1, rgba);
                    if (u16(w(rec, 3)))
                        continue;
                    float x = dot(towards, f(rec));
                    if (std::signbit(x))
                        continue;
                    const F4 add = light0_ * lane<3>(f(header)) * real(i(u16(w(records + k, 3))));
                    for (s32 e = w(header, 3) & 0xFF; e > 0; e--)
                        x *= x;
                    const F4 sum = shine == 4 ? real(rgba) + add * all(x) : add * all(x);
                    I4 res = whole(low(sum, all(255)));
                    res[3] = rgba[3];
                    set(o + 1, res);
                } else if (mirror) {
                    const F4 u = f(rec + 2), r = 1.0f + u + f(0);
                    const float half = u[3] * 0.5f;
                    F4 st = f(o);
                    st[0] = r[0] * half, st[1] = r[1] * half;
                    set(o, st);
                }
            }
        if (flags & 0x8000)
            break;
    }
    xgkick(packet);
}

// ---- things of two bones, and the fighters' silhouettes: each call sends the packet of the one before ------------------------

void Geometry::two_bones() {
    xgkick(kick_);
    u32 in = top, out = top + 0xE4;
    kick_ = out, history_ = 0;
    for (;;) {
        copy(out, in + 1, 5);
        const s32 flags = w(in + 5, 0);
        const u32 n = u32(flags) & 0x7FFF;
        s32 parity = u16(w(in + 2, 3));
        in += 6, out += 5;
        for (u32 k = 0; k < n; k++, in += 5, out += 3) {
            const u32 a = u16(w(in, 2)), b = u16(w(in, 3));
            const F4 one[4] = {f(a - 1), f(a), f(a + 1), f(a + 2)}, two[4] = {f(b - 1), f(b), f(b + 1), f(b + 2)};
            const F4 la[3] = {f(a + 3), f(a + 4), f(a + 5)}, lb[3] = {f(b + 3), f(b + 4), f(b + 5)};
            const F4 na = f(in + 1), nb = f(in + 2), pa = f(in + 3), pb = f(in + 4), uv = f(in);
            const F4 d = high(turn(la, na) + lb[0] * lane<0>(nb) + lb[1] * lane<1>(nb) + lb[2] * lane<2>(nb), F4{});
            const F4 c = place4(one, pa) + two[0] * lane<0>(pb) + two[1] * lane<1>(pb) + two[2] * lane<2>(pb) + two[3] * lane<3>(pb);
            const float q = ratio(1, c[3]), fog = std::max(std::min(colours_[1][3] + colours_[0][3] * c[3], 255.0f), 0.0f);
            const F4 p = c * all(q), rgb = colours_[3] + turn(colours_, d) * kLight;
            set(out, F4{uv[0], uv[1], 1, 0} * all(q));
            set(out + 1, whole(low(with_w(rgb, colours_[3][3] * kLight), all(255))));
            judge(p * kGuard - 1.0f);
            const F4 g = last_[0] - p, h = last_[1] - p; // the other way round than the stage's
            last_[1] = last_[0], last_[0] = p;
            const s32 side = std::signbit(h[0] * g[1] - g[0] * h[1]) ? 0x20 : 0;
            parity = 0x20 - parity;
            I4 xyz = sixteenths(with_w(p, fog));
            if (history_ || ((parity - side) & 0x20))
                xyz[3] = s32(u16(xyz[3]) | kAdc);
            set(out + 2, xyz);
        }
        if (flags & 0x8000 || n == 0)
            break;
    }
}

void Geometry::silhouette() {
    xgkick(kick_);
    u32 in = top, out = top + 0xE4;
    kick_ = out;
    for (;;) {
        copy(out, in + 1, 5);
        const s32 flags = w(in + 5, 0);
        const u32 n = u32(flags) & 0x7FFF;
        in += 6, out += 5;
        for (u32 k = 0; k < n; k++, in += 5, out += 3) {
            const u32 a = u16(w(in, 2)), b = u16(w(in, 3));
            const F4 one[4] = {f(a - 1), f(a), f(a + 1), f(a + 2)}, two[4] = {f(b - 1), f(b), f(b + 1), f(b + 2)}, pa = f(in + 3), pb = f(in + 4);
            set(out, F4{0, 0, 0, 1});
            set(out + 1, I4{128, 128, 128, 128});
            set(out + 2, sixteenths(place4(one, pa) + two[0] * lane<0>(pb) + two[1] * lane<1>(pb) + two[2] * lane<2>(pb) + two[3] * lane<3>(pb)));
        }
        if (flags & 0x8000 || n == 0)
            break;
    }
}

// ---- dust, leaves, snow: eight squares of four sprites a call ------------------------------------------------------------

void Geometry::particles() {
    auto& d = dust_;
    const u32 packet = top + 0x40;
    u32 in = top, out = packet;
    F4 guard = kGuard;
    guard[2] = f(36)[2];
    const F4 eye[4] = {f(32), f(33), f(34), f(35)};
    set(out++, d.tag[0]);
    for (u32 k = 1; k < 5; k++)
        set(out++, d.tag[k]);
    set(out++, d.origin);
    const F4 sway = f(11), centre = f(16);
    const s32 step = u16(w(39, 1));
    for (u32 item = 0; item < 8; item++, in += 4) {
        const s32 now = s16(w(in, 2) + d.time);
        s32 phase = s16(s16(now & w(10, 1)) - w(10, 2));
        if (phase < 0)
            phase = -phase;
        phase = s16(phase - w(10, 3));
        const float swing = float(std::sin(double(float(phase) * f(10)[0])));
        F4 pos = real(i(in + 1)), vel = real(i(in + 2)) * 0.0625f, size = real(i(in + 3));
        s32 age = s16(now & d.mask), until = s16(w(in, 3));
        const float x = d.fade[0] - pos[0], z = d.fade[2] - pos[2];
        F4 moved{};
        for (u32 leg = 0; leg < 3; leg++) { // three legs, each with its own drag and pull
            const s32 left = s16(age - until);
            if (left <= 0)
                break;
            const F4 was = vel;
            pos = pos + moved;
            vel = f(21 + 2 * leg) + vel * f(20 + 2 * leg);
            moved = was * all(float(until));
            age = left, until = leg < 2 ? s16(w(in, leg)) : 0;
        }
        // The box round the camera the dust repeats in.
        const float ix = x * d.box[1], iz = z * d.box[3];
        F4 sum = pos + moved;
        if (std::signbit(iz))
            sum[2] = sum[2] - d.box[2];
        sum[0] = sum[0] + float(s32(ix)) * d.box[0], sum[2] = sum[2] + float(s32(iz)) * d.box[2];
        sum = sum + vel * all(float(age));
        size[0] *= size[3], size[1] *= size[3];
        const F4 drift = sway * all(swing);
        F4 corner = drift + (sum + centre), base = drift + sum;
        const float shade = sum[3];
        d.st = rotated(d.st);
        for (u32 k = 0; k < 4; k++) {
            d.st = rotated(d.st);
            const F4 c = place(eye, corner);
            const float q = ratio(1, c[3]);
            const F4 a = (c - size) * all(q), b = (c + size) * all(q);
            const float alpha = shade - d.fade[3] * c[3] - d.fade[1] * q;
            judge((0.0f - d.slope) + guard * a);
            judge((0.0f - d.slope) + guard * b);
            s32 mark = u16((std::signbit(alpha) ? 0xFFF0 : 0) | (step + (std::signbit(a[2] - f(38)[2]) ? 0x20 : 0)));
            if (history_ & 0xFFF)
                mark = 0xFFFF;
            I4 rgba = I4(d.rgb);
            rgba[3] = whole(all(alpha))[3];
            set(out, F4{d.st[2], d.st[3], 1, 0});
            set(out + 1, rgba);
            I4 xyz = sixteenths(a);
            xyz[3] = 0;
            set(out + 2, xyz);
            set(out + 3, F4{d.st[0], d.st[1], 1, 0});
            xyz = sixteenths(b);
            xyz[3] = mark;
            set(out + 4, xyz);
            out += 5;
            corner = f(17 + k) + base;
        }
    }
    xgkick(packet);
}

} // namespace t4r::gs
