#include "gs/mesh.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

#include "gs/gs.h"
#include "gs/vif.h"

namespace t4r::gs {

namespace {
constexpr u32 kPlain = 0x295, kScroll = 0x456, kLit = 0x65, kMirror = 0x3ED, kThrown = 0x37D, kThrownFront = 0x780, kSkin = 0x58D, kSegment = 0x654, kPair = 0x318, kShade = 0x3B9, kWait = 0;
constexpr u32 kPlaces = 0x5E, kBonesAt = 0x0E;

// The strip's triangles, their fronts all to one side; with the part before when nothing changes between them.
void add(Mesh& mesh, MeshPart& p, u32 base, u32 n, u32 turn, u32 step) {
    const auto bones_of = [&](u32 pair) {
        MeshPair c;
        std::memcpy(static_cast<void*>(&c), &mesh.corners[2 * pair], sizeof c);
        return c.bone[0] | u32(c.bone[1]) << 8;
    };
    p.first = u32(mesh.order.size());
    if (step == 1 && !mesh.pairs && n >= 3 && n <= 85) { // the same as below: a corner is compared with the one before and the one before that, once each
        u16 some[3 * 83], *to = some;
        const MeshCorner* const of = &mesh.corners[base];
        const auto same = [&](u32 i, u32 j) {
            u32 x[3], y[3];
            std::memcpy(x, &of[i], 12), std::memcpy(y, &of[j], 12);
            return ((x[0] ^ y[0]) | (x[1] ^ y[1]) | (x[2] ^ y[2])) == 0;
        };
        bool before = same(0, 1);
        for (u32 k = 2; k < n; k++) {
            const bool now = same(k - 1, k);
            if (!before && !now && !same(k - 2, k)) {
                const u32 a = base + k - 2, odd = ((turn & 0x20) ^ (k & 1 ? 0 : 0x20)) != 0;
                to[0] = u16(a), to[1] = u16(a + 2 - odd), to[2] = u16(a + 1 + odd), to += 3;
            }
            before = now;
        }
        mesh.order.insert(mesh.order.end(), some, to);
    } else for (u32 k = 2; k < n; k++) {
        const u32 a = base + k - 2, b = a + 1, c = a + 2;
        const auto same = [&](u32 i, u32 j) { return std::memcmp(&mesh.corners[i * step], &mesh.corners[j * step], mesh.pairs ? 32 : 12) == 0 && (!mesh.pairs || bones_of(i) == bones_of(j)); };
        if (same(a, b) || same(b, c) || same(a, c))
            continue; // the strip turns here
        const bool odd = (turn & 0x20) ^ (k & 1 ? 0 : 0x20); // the side test's bit, which changes before every place
        for (const u32 i : {a, odd ? b : c, odd ? c : b}) // from the strip's first, where the game's cut starts as well
            mesh.order.push_back(u16(i));
    }
    p.count = u32(mesh.order.size()) - p.first;
    if (!p.count)
        return;
    if (!mesh.parts.empty())
        if (MeshPart& was = mesh.parts.back(); std::memcmp(was.head, p.head, sizeof p.head) == 0 && was.prim == p.prim && was.both_sides == p.both_sides &&
                                               was.backdrop == p.backdrop && was.scrolls == p.scrolls && was.shine == p.shine && was.shine_doubled == p.shine_doubled &&
                                               was.shine_by == p.shine_by && was.mirror == p.mirror && was.shade == p.shade) {
            was.count += p.count, was.low = std::min(was.low, p.low), was.high = std::max(was.high, p.high);
            return;
        }
    mesh.parts.push_back(p);
}

// The block's VIF codes, run into a memory of its own; a program's input is what a mesh is made of.
class Baker final : public Vif1 {
  public:
    explicit Baker(Gs& nowhere) : Vif1(nowhere) {}
    Mesh mesh;
    bool good = true;
    bool whole() const { return ended_ && !mesh.bones && !only_; } // all of two bones, and nothing left to send

  protected:
    void xgkick(u32) override {}
    void micro(u32, const u8*, u32) override { good = false; }
    void run(u32 pc) override {
        mesh.calls++, mesh.last_pc = pc;
        if (pc == kSkin)
            return places();
        if (pc == kSegment)
            return segment();
        if (pc == kWait)
            return;
        if (pc == kPair || pc == kShade)
            return pairs(pc == kPair ? 1 : 2);
        only_ = true;
        if (pc != kPlain && pc != kScroll) {
            good = false;
            return;
        }
        for (u32 in = top; good;) {
            const u32 flags = word(in + 5, 0), n = flags & 0x7FFF;
            if (n == 0)
                break;
            if (in - top + 6 + 4 * n > 1024 || !header(in) || !strip_tag(in + 5)) {
                good = false;
                return;
            }
            strip(in, n, pc == kScroll);
            in += 6 + 4 * n;
            if (flags & 0x8000)
                break;
        }
    }

  private:
    u32 word(u32 q, u32 k) const {
        u32 v;
        std::memcpy(&v, mem + (q & 1023) * 16 + 4 * k, 4);
        return v;
    }
    float real(u32 q, u32 k) const {
        float v;
        std::memcpy(&v, mem + (q & 1023) * 16 + 4 * k, 4);
        return v;
    }
    float real(u32 q, u32 k, bool& whole) const { return whole &= std::fabs(real(q, k)) <= 1, real(q, k); }
    // One tag of four registers; and the strip's: PRIM, and three registers a place.
    bool header(u32 q) const { return (word(q, 0) & 0x7FFF) == 1 && word(q, 1) >> 28 == 4 && (word(q, 1) >> 26 & 3) == 0; }
    bool strip_tag(u32 q) const {
        const u32 tag = word(q, 1);
        return tag >> 28 == 3 && (tag >> 26 & 3) == 0 && (tag >> 14 & 1) && (word(q, 2) & 0xFFF) == 0x412 && (tag >> 15 & 7) == 4;
    }

    // A fighter's batch: its places, on up to four bones each.
    struct Held {
        MeshCorner at;
        MeshHold hold;
    };
    std::vector<Held> held_;
    bool only_ = false; // a strip of the stage's
    u32 header_ = 0;
    void places() {
        for (u32 q = kPlaces; good; q += 4) {
            Held h{};
            h.at.x = real(q, 0), h.at.y = real(q, 1), h.at.z = real(q, 2);
            for (u32 k = 0; k < 3; k++)
                h.hold.normal[k] = real(q + 1, k);
            for (u32 k = 0; k < 4; k++) {
                const u32 slot = u16(word(q + 3, k));
                if (!slot)
                    break;
                const u32 bone = (slot - kBonesAt) / 4;
                if (slot < kBonesAt || bone >= MeshSkin::kBones || (slot - kBonesAt) % 4)
                    good = false;
                h.hold.bone[k] = u8(bone), h.hold.weight[k] = real(q + 2, k);
                mesh.bones = std::max(mesh.bones, bone + 1);
            }
            h.at.bias = real(q + 1, 3);
            good &= held_.size() < 256;
            held_.push_back(h);
            if (word(q + 2, 0) & 1)
                break;
        }
    }
    void segment() {
        for (u32 in = top; good;) {
            if (!(word(in, 1) & 0x4000))
                header_ = in, in += 5;
            const u32 flags = word(in, 0), n = flags & 0x7FFF;
            if (held_.empty() || !header(header_) || !strip_tag(in) || n > 341 || mesh.corners.size() + 2 * n > 65534) {
                good = false;
                return;
            }
            MeshPart p;
            for (u32 k = 0; k < 5; k++)
                for (u32 j = 0; j < 3; j++)
                    p.head[k][j] = word(header_ + k, j);
            p.prim = word(in, 1) >> 15 & 0x7FF;
            const u32 shine = u16(word(header_ + 1, 3)), turn = u16(word(in, 3));
            if (shine == 4 || shine == 5)
                p.shine = u8(shine - 3), p.shine_by = real(header_, 3), p.shine_doubled = u8(word(header_, 3) & 0xFF);
            else
                p.mirror = u16(word(header_ + 2, 2)) != 0;
            p.both_sides = turn & ~0x20u;
            const u32 base = u32(mesh.corners.size() / 2);
            for (u32 k = 0; k < n; k++) {
                const u32 q = in + 1 + k, place = u16(word(q, 2)), colour = u16(word(q, 3));
                if (place < kPlaces || (place - kPlaces) / 4 >= held_.size()) {
                    good = false;
                    return;
                }
                Held h = held_[(place - kPlaces) / 4];
                h.at.s = real(q, 0), h.at.t = real(q, 1);
                h.at.rgba = (word(colour, 0) & 255) | (word(colour, 1) & 255) << 8 | (word(colour, 2) & 255) << 16 | (word(colour, 3) & 255) << 24;
                p.low = std::min(p.low, u8(h.at.rgba >> 24)), p.high = std::max(p.high, u8(h.at.rgba >> 24));
                mesh.corners.push_back(h.at), mesh.corners.emplace_back();
                std::memcpy(&mesh.corners.back(), &h.hold, sizeof h.hold);
            }
            add(mesh, p, base, n, turn, 2);
            in += 1 + n;
            if (flags & 0x8000)
                break;
        }
    }

    // Things of two bones, and their silhouettes. Each call sends the packet of the one before: a block ends with an empty one.
    bool ended_ = false;
    void pairs(u8 kind) {
        good &= (mesh.pairs == kind || (mesh.parts.empty() && mesh.corners.empty())) && !ended_;
        mesh.pairs = kind;
        for (u32 in = top; good;) {
            const u32 flags = word(in + 5, 0), n = flags & 0x7FFF, turn = u16(word(in + 2, 3)), base = u32(mesh.corners.size() / 2);
            if (n == 0) {
                ended_ = in == top;
                break;
            }
            if (in - top + 6 + 5 * n > 1024 || (word(in + 1, 0) & 0x7FFF) != 1 || word(in + 1, 1) != 0x30000000 || word(in + 1, 2) != 0x68E || !strip_tag(in + 5) || turn & ~0x20u ||
                mesh.corners.size() + 2 * n > 65534) {
                good = false;
                return;
            }
            MeshPart p;
            for (u32 k = 0; k < 4; k++)
                for (u32 j = 0; j < 3; j++)
                    p.head[k][j] = word(in + 1 + k, j);
            p.prim = word(in + 5, 1) >> 15 & 0x7FF, p.low = p.high = 128, p.both_sides = kind == 2;
            for (u32 k = 0; k < n; k++) {
                const u32 v = in + 6 + 5 * k, one = u16(word(v, 2)), two = u16(word(v, 3));
                MeshPair c{};
                for (u32 j = 0; j < 4; j++)
                    c.a[j] = real(v + 3, j), c.b[j] = real(v + 4, j);
                for (u32 j = 0; j < 3; j++)
                    c.na[j] = s16(std::lround(real(v + 1, j, good) * 32767)), c.nb[j] = s16(std::lround(real(v + 2, j, good) * 32767));
                c.s = real(v, 0), c.t = real(v, 1);
                const auto bone = [&](u32 slot) { return good &= slot % MeshJoints::kRows == 1 && slot / MeshJoints::kRows < MeshJoints::kBones, u8(slot / MeshJoints::kRows); };
                c.bone[0] = bone(one);
                if (two)
                    c.bone[1] = bone(two);
                else // the program would read what is before the first bone
                    good &= c.b[0] == 0 && c.b[1] == 0 && c.b[2] == 0 && c.b[3] == 0 && !c.nb[0] && !c.nb[1] && !c.nb[2];
                good &= std::fabs(c.a[3] + c.b[3] - 1) < 0.001f;
                mesh.corners.resize(mesh.corners.size() + 2);
                std::memcpy(static_cast<void*>(&mesh.corners[mesh.corners.size() - 2]), &c, sizeof c);
            }
            if (kind == 1) { // the test the people are drawn with (0x311A20), which their headers leave out
                p.head[0][1] = p.head[0][1] + 0x10000000, p.head[0][2] = 0xE68E;
                p.head[4][0] = 0x5180B, p.head[4][2] = 0x47;
            }
            add(mesh, p, base, n, turn, 2);
            in += 6 + 5 * n;
            if (flags & 0x8000)
                break;
        }
    }

    void strip(u32 in, u32 n, bool scrolls) {
        MeshPart p;
        for (u32 k = 0; k < 5; k++)
            for (u32 j = 0; j < 3; j++)
                p.head[k][j] = word(in + k, j);
        p.prim = word(in + 5, 1) >> 15 & 0x7FF;
        const u32 turn = u16(word(in + 1, 3));
        p.backdrop = u16(word(in, 3)) != 0, p.both_sides = turn & ~0x20u, p.scrolls = scrolls;
        const bool painted = u16(word(in + 3, 3)) != 0;
        if (mesh.corners.size() + n > 65535) {
            good = false;
            return;
        }
        const u32 base = u32(mesh.corners.size());
        for (u32 k = 0; k < n; k++) {
            const u32 v = in + 6 + 4 * k;
            MeshCorner c{real(v + 3, 0), real(v + 3, 1), real(v + 3, 2), 0x80808080, real(v + 1, 0), real(v + 1, 1), real(v + 1, 2), 0};
            if (painted)
                c.rgba = (word(v, 0) & 255) | (word(v, 1) & 255) << 8 | (word(v, 2) & 255) << 16 | (word(v, 3) & 255) << 24;
            p.low = std::min(p.low, u8(c.rgba >> 24)), p.high = std::max(p.high, u8(c.rgba >> 24));
            mesh.corners.push_back(c);
        }
        add(mesh, p, base, n, turn, 1);
    }
};
// The light and the mirror of the corners of a polygon.
struct Bent {
    float place[3], normal[3], rgba[4], s, t;
};
void shade(const MeshShade& s, const ModelAt& at, Bent* corners, u32 n) {
    struct V {
        float x, y, z;
        V operator+(V o) const { return {x + o.x, y + o.y, z + o.z}; }
        V operator-(V o) const { return {x - o.x, y - o.y, z - o.z}; }
        V operator*(V o) const { return {x * o.x, y * o.y, z * o.z}; }
        V operator*(float k) const { return {x * k, y * k, z * k}; }
        float dot(V o) const { return x * o.x + y * o.y + z * o.z; }
    };
    const auto row = [](const float* r) { return V{r[0], r[1], r[2]}; };
    const auto turn = [&](const float (*m)[4], V v) { return row(m[0]) * v.x + row(m[1]) * v.y + row(m[2]) * v.z; };
    const auto unit = [](V v) {
        const float n = v.dot(v);
        return n > 0 ? v * (1 / std::sqrt(n)) : v;
    };
    constexpr float kTurn = 0.318309886f; // one over pi
    const V eye = row(at.view[3]), ambient = row(at.lights[3]), sight = {at.view[0][2], at.view[1][2], at.view[2][2]};
    float before = 0.5f; // the last s, for the sphere's seam
    for (u32 k = 0; k < n; k++) {
        Bent& c = corners[k];
        if (s.thrown) {
            const V r = turn(at.view, row(c.place)) + row(at.view[3]);
            c.s = r.x, c.t = r.y, c.rgba[0] = c.rgba[1] = c.rgba[2] = 128, c.rgba[3] = s.thrown == 1 ? 128 : 0;
            continue;
        }
        const V normal = row(c.normal);
        const auto mirrored = [&](float up) { // the way to the eye off the corner; `up` stretches its height
            V v = eye - (turn(at.world, row(c.place)) + row(at.world[3]));
            v.y *= up, v = unit(v);
            const V m = turn(at.world, normal);
            return m * (2 * v.dot(m)) - v;
        };
        if (s.mirror || s.look == 1) {
            const V r = mirrored(3);
            c.s = (1 + r.x) / 2, c.t = (1 + r.z) / 2;
        } else if (s.look == 2 || s.look == 3 || s.look == 9) {
            const V r = turn(at.view, normal);
            c.s = (1 + r.x + (s.look == 9 ? at.scroll[0] : 0)) / 2, c.t = (1 + r.y + (s.look == 9 ? at.scroll[1] : 0)) / 2;
        } else if (s.look == 4) {
            const V r = turn(at.view, normal);
            c.s += r.x / 4, c.t += r.y / 4;
        } else if (s.look >= 5 && s.look <= 7) { // round a sphere
            const V r = mirrored(1);
            const float x = std::fabs(r.x), z = std::fabs(r.z);
            float u = x < z ? 0.5f - std::atan(x / z) * kTurn : (x > 0 ? std::atan(z / x) : 1.5707963f) * kTurn;
            if (std::signbit(r.x))
                u = 1 - u;
            if (std::signbit(r.z))
                u = 0 - u;
            float a = u / 2 + 0.5f;
            if (s.look == 7) { // at most half a turn from the last one
                for (int i = 0; i < 2 && before - a >= 0.5f; i++)
                    a += 1;
                for (int i = 0; i < 2 && a - before >= 0.5f; i++)
                    a -= 1;
                before = a;
            } else if (s.look == 5 || std::signbit(u)) {
                a += 1;
            }
            c.s = a, c.t = -(r.y / 2 + 0.5f);
        } else if (s.look == 8) {
            c.s += at.scroll[0], c.t += at.scroll[1];
        }
        if (s.mirror || s.light < 1 || s.light > 5)
            continue;
        const V own = row(c.rgba);
        V light{};
        if (s.lit) {
            const V d = turn(at.lamps, normal);
            light = turn(at.lights, {std::max(d.x, 0.0f), std::max(d.y, 0.0f), std::max(d.z, 0.0f)});
        }
        V rgb{};
        if (s.light == 1)
            rgb = own + ambient;
        else if (s.light == 3)
            rgb = ambient + light * 128 + own;
        else if (s.light != 5)
            rgb = ambient + light * own;
        if (s.light >= 4) { // with the first light's shine
            float x = turn(at.lamps, sight - normal * (2 * sight.dot(normal))).x;
            if (!std::signbit(x)) {
                for (u32 e = s.doublings; e > 0; e--)
                    x *= x;
                rgb = rgb + row(at.lights[0]) * own * (s.shine * x);
            }
        }
        c.rgba[0] = std::min(rgb.x, 255.0f), c.rgba[1] = std::min(rgb.y, 255.0f), c.rgba[2] = std::min(rgb.z, 255.0f);
    }
}

std::atomic<u64> g_ids{0};
constexpr bool kFrontIsNegative = true; // of add()'s triangles, y down
} // namespace

// `room`: so many corners, and so many of `order`, it will likely have; what it had is put there.
static std::shared_ptr<Mesh> read_model(ByteSpan ram, u32 at, std::vector<MovingModel::Piece>* where, u32* room = nullptr) {
    const auto word = [&](u32 a) { return a <= ram.size() - 4 ? rd32(ram, a) : 0; };
    const auto real = [&](u32 a) { return a <= ram.size() - 4 ? rdf(ram, a) : 0.0f; };
    const u32 pieces = word(at + 0x08), tags = word(at + 0x14);
    if (pieces == 0 || pieces > 20000 || word(at + 0x10) != pieces + 1 || tags >= ram.size() || ram.size() - tags < 16 * size_t(pieces + 1))
        return nullptr;
    auto mesh = std::make_shared<Mesh>();
    if (room)
        mesh->corners.reserve(room[0]), mesh->normals.reserve(room[0]), mesh->order.reserve(room[1]);
    for (u32 piece = 1; piece <= pieces; piece++) { // a strip each: a header of six, then the colours, then the rest of each corner
        const u32 from = word(tags + 16 * piece + 4), end = from + 16 * (word(tags + 16 * piece) & 0xFFFF);
        if (end > ram.size() || end < from)
            return nullptr;
        u32 head = 0, colours = 0, corners = 0, n = 0, program = 0;
        for (u32 p = from; p < end;) {
            const u32 code = word(p), kind = code >> 24, many = code >> 16 & 0xFF, to = code & 0x3FF;
            p += 4;
            if ((kind & 0x6F) == 0x6C && to == 0 && many == 6)
                head = p, p += 96;
            else if ((kind & 0x6F) == 0x6E && to == 6)
                colours = p, n = many, p += 4 * many;
            else if ((kind & 0x6F) == 0x68 && to == 7)
                corners = p, p += 12 * many, corners = many == 3 * n % 256 ? corners : 0; // 256 are written as none
            else if (kind == 0x14)
                program = code & 0xFFFF;
            else if (kind != 0 && kind != 1 && kind != 0x10 && kind != 0x11)
                return nullptr;
        }
        if (corners > ram.size() || ram.size() - corners < 36 * n || colours > ram.size() || ram.size() - colours < 4 * n)
            return nullptr;
        if (!head || !colours || !corners || n < 3 || 3 * n > 255 || (program != kPlain && program != kScroll && program != kLit && program != kMirror && program != kThrown && program != kThrownFront) || (word(head + 80) & 0x7FFF) != n || mesh->corners.size() + n > 65535)
            return nullptr;
        MeshPart part;
        for (u32 k = 0; k < 5; k++)
            for (u32 j = 0; j < 3; j++)
                part.head[k][j] = word(head + 16 * k + 4 * j);
        if ((part.head[0][0] & 0x7FFF) != 1 || part.head[0][1] >> 28 != 4 || word(head + 84) >> 28 != 3)
            return nullptr;
        mesh->heads.push_back(head - at);
        part.prim = word(head + 84) >> 15 & 0x7FF;
        const u32 turn = u16(word(head + 28)), base = u32(mesh->corners.size());
        const bool painted = u16(word(head + 60)) != 0;
        part.backdrop = u16(word(head + 12)) != 0, part.both_sides = program == kMirror || program == kThrown || turn & ~0x20u, part.scrolls = program == kScroll;
        MeshCorner here[85];
        std::array<float, 3> normals[85];
        u8 low = part.low, high = part.high;
        for (u32 k = 0; k < n; k++) { // the texture's place, the normal, the corner's
            float c[9];
            std::memcpy(c, &ram[corners + 36 * k], sizeof c);
            const u32 rgba = painted ? rd32(ram, colours + 4 * k) : 0x80808080;
            here[k] = {c[6], c[7], c[8], rgba, c[0], c[1], c[2], 0};
            normals[k] = {c[3], c[4], c[5]};
            const u8 alpha = u8(rgba >> 24);
            low = std::min(low, alpha), high = std::max(high, alpha);
        }
        part.low = low, part.high = high;
        mesh->corners.insert(mesh->corners.end(), here, here + n);
        mesh->normals.insert(mesh->normals.end(), normals, normals + n);
        if (program != kPlain && program != kScroll) {
            part.backdrop &= program == kLit;
            const MeshShade how{s16(word(head + 40)), s16(word(head + 92)), u16(word(head + 44)) != 0, program == kMirror, real(head + 76), word(head + 76) & 0xFF, u8(program == kThrown ? 1 : program == kThrownFront ? 2 : 0)};
            auto& all = mesh->shades;
            const auto was = std::find(all.begin(), all.end(), how);
            part.shade = s32(was - all.begin());
            if (was == all.end())
                all.push_back(how);
        }
        add(*mesh, part, base, n, turn, 1);
        if (where)
            where->push_back({head, part.count ? s32(mesh->parts.size()) - 1 : -1});
    }
    if (mesh->parts.empty())
        return nullptr;
    if (mesh->shades.empty())
        mesh->normals.clear();
    mesh->id = ++g_ids, mesh->calls = pieces;
    if (room)
        room[0] = u32(mesh->corners.size()), room[1] = u32(mesh->order.size());
    if (!where)
        make_boxes(*mesh);
    return mesh;
}

u64 next_mesh_id() { return ++g_ids; }

void make_boxes(Mesh& mesh) {
    mesh.boxes.clear();
    if (mesh.bones || mesh.pairs || mesh.moving || mesh.parts.empty())
        return;
    const auto round = [](const float (&low)[3], const float (&high)[3]) {
        MeshBox b;
        for (u32 a = 0; a < 3; a++)
            b.mid[a] = (low[a] + high[a]) / 2, b.half[a] = (high[a] - low[a]) / 2;
        return b;
    };
    float least[3] = {1e30f, 1e30f, 1e30f}, most[3] = {-1e30f, -1e30f, -1e30f};
    for (const MeshPart& p : mesh.parts) {
        float low[3] = {1e30f, 1e30f, 1e30f}, high[3] = {-1e30f, -1e30f, -1e30f};
        for (u32 k = p.first; k < p.first + p.count; k++) {
            const MeshCorner& c = mesh.corners[mesh.order[k]];
            const float at[3] = {c.x, c.y, c.z};
            for (u32 a = 0; a < 3; a++)
                low[a] = std::min(low[a], at[a]), high[a] = std::max(high[a], at[a]);
        }
        for (u32 a = 0; a < 3; a++)
            least[a] = std::min(least[a], low[a]), most[a] = std::max(most[a], high[a]);
        mesh.boxes.push_back(round(low, high));
    }
    mesh.round = round(least, most);
}

std::shared_ptr<const Mesh> stage_model(ByteSpan ram, u32 at) { return read_model(ram, at, nullptr); }

void MovingModel::read(ByteSpan ram, u32 at) {
    pieces.clear(), second = nullptr;
    if ((mesh = read_model(ram, at, &pieces, room)))
        mesh->moving = true;
}
void MovingModel::read_twice(ByteSpan ram, u32 at) {
    read(ram, at);
    if (mesh)
        second = std::make_shared<Mesh>(*mesh);
}
std::shared_ptr<const Mesh> MovingModel::drawn(ByteSpan ram, u32 at, bool last) {
    if (!mesh)
        return nullptr;
    std::shared_ptr<Mesh> it = last ? std::move(mesh) : second ? std::move(second) : std::make_shared<Mesh>(*mesh);
    if (!last)
        it->id = ++g_ids;
    s32 before = -1;
    for (const Piece& p : pieces) {
        if (p.part < 0)
            continue;
        MeshPart& part = it->parts[size_t(p.part)];
        bool same = true;
        for (u32 k = 0; k < 5; k++)
            for (u32 j = 0; j < 3; j++) {
                const u32 v = rd32(ram, p.head + 16 * k + 4 * j);
                if (p.part != before)
                    part.head[k][j] = v;
                same &= part.head[k][j] == v;
            }
        // Pieces that were alike are not any more, or two parts are now: another set of parts.
        if (!same || (p.part != before && p.part > 0 && std::memcmp(it->parts[size_t(p.part) - 1].head, part.head, sizeof part.head) == 0)) {
            const auto anew = read_model(ram, at, nullptr);
            if (anew)
                anew->moving = true;
            return anew;
        }
        before = p.part;
    }
    return it;
}

u32 stage_model_sum(ByteSpan ram, u32 at) {
    if (at < 0x1000 || at > ram.size() - 0x40)
        return 0;
    const u32 end = rd32(ram, at + 0x14);
    if (end <= at + 0x20 || end > ram.size() - 4)
        return 0;
    u32 sum = end ^ rd32(ram, at + 0x08);
    for (u32 k = 0; k < 6; k++)
        sum = (sum ^ rd32(ram, (at + 0x20 + u32(u64(end - at - 0x20) * k / 5)) & ~3u)) * 0x9E3779B1u, sum ^= sum >> 15;
    return sum | 1;
}

u32 heads_sum(ByteSpan from, const Mesh& mesh, bool all) {
    u32 sum = 0x811C9DC5u;
    const auto add = [&](u32 at) {
        if (at + 4 <= from.size())
            sum = (sum ^ rd32(from, at)) * 0x9E3779B1u, sum ^= sum >> 15;
    };
    if (mesh.heads.empty()) { // all there is, now and then
        for (u32 at = 0; all && at + 4 <= from.size(); at += 4)
            add(at);
    } else if (!all) {
        add(mesh.heads[0] + 0x30), add(mesh.heads[0] + 0x34);
    } else {
        for (const u32 head : mesh.heads)
            for (u32 k = 0; k < 5; k++)
                add(head + 16 * k), add(head + 16 * k + 4);
    }
    return sum;
}

// Where a block has the headers of a mesh made of it: wherever the registers of one of its parts are (how it blends, its edges, its texture), however often.
static void find_heads(Mesh& mesh, ByteSpan block) {
    struct Head {
        const MeshPart* of; // the first with these registers
        bool found = false;
    };
    const auto each = [](auto same) { // the fourth word of a row is not a register's
        for (u32 k = 1; k < 4; k++)
            for (u32 j = 0; j < 3; j++)
                if (!same(k, j))
                    return false;
        return true;
    };
    std::vector<Head> all;
    for (const MeshPart& p : mesh.parts)
        if (std::none_of(all.begin(), all.end(), [&](const Head& h) { return each([&](u32 k, u32 j) { return h.of->head[k][j] == p.head[k][j]; }); }))
            all.push_back({&p});
    for (u32 at = 0; at + 80 <= block.size(); at += 4)
        for (Head& h : all)
            if (rd32(block, at + 0x30) == h.of->head[3][0] && each([&](u32 k, u32 j) { return rd32(block, at + 16 * k + 4 * j) == h.of->head[k][j]; })) {
                h.found = true, mesh.heads.push_back(at);
                break;
            }
    if (!std::all_of(all.begin(), all.end(), [](const Head& h) { return h.found; }))
        mesh.heads.clear();
}

// A fighter's part: every corner hangs on up to four bones (docs/specs/character_render.md §3, §4); or one of a thing of two bones. What leaves the GS's plane is left out, as in the game.
static void place_posed(const Mesh& mesh, const MeshPart& part, const MeshPlace& at, const std::function<void(const Placed (&)[3])>& to) {
    struct Corner {
        Placed p;
        bool made = false, off = false;
    };
    u32 low = ~0u, high = 0;
    for (u32 k = part.first; k < part.first + part.count; k++)
        low = std::min(low, u32(mesh.order[k])), high = std::max(high, u32(mesh.order[k]));
    std::vector<Corner> made(part.count ? high - low + 1 : 0);
    const auto corner = [&](u32 i) -> const Corner& {
        Corner& r = made[i - low];
        if (r.made)
            return r;
        r.made = true;
        const auto edge = [&] { r.off = r.p.x < 0 || r.p.x > 4096 || r.p.y < 0 || r.p.y > 4096 || r.p.z < 0 || r.p.z > 65536; };
        if (mesh.pairs) {
            const MeshJoints& joints = *at.joints;
            MeshPair c;
            std::memcpy(static_cast<void*>(&c), &mesh.corners[2 * i], sizeof c);
            const float(*const one)[4] = &joints.row[c.bone[0] * MeshJoints::kRows], (*const two)[4] = &joints.row[c.bone[1] * MeshJoints::kRows];
            float s[4], lamp[3];
            for (u32 k = 0; k < 4; k++)
                s[k] = one[0][k] * c.a[0] + one[1][k] * c.a[1] + one[2][k] * c.a[2] + one[3][k] * c.a[3] + two[0][k] * c.b[0] + two[1][k] * c.b[1] + two[2][k] * c.b[2] + two[3][k] * c.b[3];
            if (!(s[3] > 0)) {
                r.off = true;
                return r;
            }
            if (mesh.pairs == 2) { // flat, and whole
                r.p = {s[0], s[1], std::clamp(s[2], 0.0f, 65535.0f), {128, 128, 128, 128}, 0, 0, 0, 1};
                return r;
            }
            const float q = 1 / s[3];
            r.p = {s[0] * q, s[1] * q, s[2] * q, {128, 128, 128, 128}, std::clamp(at.fog + at.fog_by_w * s[3], 0.0f, 255.0f), c.s * q, c.t * q, q};
            if (mesh.pairs == 1) {
                for (u32 k = 0; k < 3; k++) {
                    lamp[k] = 0;
                    for (u32 j = 0; j < 3; j++)
                        lamp[k] += (one[4 + j][k] * float(c.na[j]) + two[4 + j][k] * float(c.nb[j])) * (1 / 32767.0f);
                    lamp[k] = std::max(lamp[k], 0.0f);
                }
                for (u32 k = 0; k < 3; k++)
                    r.p.rgba[k] = std::clamp(joints.ambient[k] + (joints.colour[0][k] * lamp[0] + joints.colour[1][k] * lamp[1] + joints.colour[2][k] * lamp[2]) * 128, 0.0f, 255.0f);
                r.p.rgba[3] = std::clamp(joints.ambient[3] * 128, 0.0f, 255.0f);
            }
            edge();
            return r;
        }
        const MeshSkin& skin = *at.skin;
        const MeshCorner& c = mesh.corners[2 * i];
        MeshHold h;
        std::memcpy(&h, &mesh.corners[2 * i + 1], sizeof h);
        float p[3]{}, n[3]{};
        for (u32 b = 0; b < 4 && (b == 0 || h.weight[b] != 0); b++) {
            const float(*const m)[4] = skin.bone[h.bone[b]];
            for (u32 k = 0; k < 3; k++) {
                p[k] += (m[0][k] * c.x + m[1][k] * c.y + m[2][k] * c.z + m[3][k]) * h.weight[b];
                n[k] += (m[0][k] * h.normal[0] + m[1][k] * h.normal[1] + m[2][k] * h.normal[2]) * h.weight[b];
            }
        }
        float s[4];
        for (u32 k = 0; k < 4; k++)
            s[k] = at.clip[0][k] * p[0] + at.clip[1][k] * p[1] + at.clip[2][k] * p[2] + at.clip[3][k];
        if (!(s[3] > 0) || !(s[3] - c.bias > 0)) {
            r.off = true;
            return r;
        }
        const float q = 1 / s[3], near = 1 / (s[3] - c.bias), size = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        for (float& v : n)
            v = size > 0 ? v / size : v;
        float lamp[3], colour[4]{};
        for (u32 k = 0; k < 3; k++)
            lamp[k] = skin.lights[0][k] * n[0] + skin.lights[1][k] * n[1] + skin.lights[2][k] * n[2];
        for (u32 k = 0; k < 4; k++)
            colour[k] = float(c.rgba >> (8 * k) & 0xFF);
        float rgb[3];
        for (u32 k = 0; k < 3; k++)
            rgb[k] = part.shine == 2 ? 0 : skin.ambient[k] + (skin.colour[0][k] * std::max(lamp[0], 0.0f) + skin.colour[1][k] * std::max(lamp[1], 0.0f) + skin.colour[2][k] * std::max(lamp[2], 0.0f)) * colour[k];
        float u = c.s, v = c.t;
        if (part.shine && !std::signbit(lamp[0])) {
            float x = skin.towards[0] * (-2 * n[2] * n[0]) + skin.towards[1] * (-2 * n[2] * n[1]) + skin.towards[2] * (1 - 2 * n[2] * n[2]);
            if (!std::signbit(x)) {
                for (u32 e = part.shine_doubled; e > 0; e--)
                    x *= x;
                for (u32 k = 0; k < 3; k++)
                    rgb[k] = std::min(rgb[k], 255.0f) + skin.colour[0][k] * part.shine_by * colour[k] * x;
            }
        } else if (part.mirror) {
            u = (1 + n[0] + skin.offset[0]) / 2, v = (1 + n[1] + skin.offset[1]) / 2;
        }
        r.p = {s[0] * q, s[1] * q, s[2] * near, {std::clamp(rgb[0], 0.0f, 255.0f), std::clamp(rgb[1], 0.0f, 255.0f), std::clamp(rgb[2], 0.0f, 255.0f), colour[3]},
               std::clamp(at.fog + at.fog_by_w * s[3], 0.0f, 255.0f), u * near, v * near, near};
        edge();
        return r;
    };
    for (u32 k = part.first; k + 2 < part.first + part.count; k += 3) {
        const Corner &a = corner(mesh.order[k]), &b = corner(mesh.order[k + 1]), &c = corner(mesh.order[k + 2]);
        if (a.off || b.off || c.off)
            continue;
        const float area = (b.p.x - a.p.x) * (c.p.y - a.p.y) - (c.p.x - a.p.x) * (b.p.y - a.p.y);
        if (!part.both_sides && (area == 0 || (area < 0) != kFrontIsNegative))
            continue;
        to({a.p, b.p, c.p});
    }
}

bool cut_before_shade(const Mesh& mesh, const MeshPart& part, const MeshPlace& at, const ModelAt& lit) {
    if (part.shade < 0 || !lit.cut || mesh.shades[size_t(part.shade)].thrown)
        return false;
    u32 low = ~0u, high = 0;
    for (u32 k = part.first; k < part.first + part.count; k++)
        low = std::min(low, u32(mesh.order[k])), high = std::max(high, u32(mesh.order[k]));
    const float near = part.backdrop ? 1 : lit.near;
    bool out = false, before = false; // one to cut away, one in front of the eye
    for (u32 k = low; k <= high && part.count; k++) {
        const MeshCorner& c = mesh.corners[k];
        const auto to = [&](u32 j) { return at.clip[0][j] * c.x + at.clip[1][j] * c.y + at.clip[2][j] * c.z + at.clip[3][j]; };
        const float x = to(0), y = to(1), w = to(3), edge = 4096 * w;
        before |= w >= near;
        out |= w < near || x < 0 || x > edge || y < 0 || y > edge;
    }
    return out && before;
}

void place_part(const Mesh& mesh, const MeshPart& part, const MeshPlace& at, const ModelAt& lit, const std::function<void(const Placed (&)[3])>& to) {
    if ((mesh.bones && at.skin) || (mesh.pairs && at.joints))
        return place_posed(mesh, part, at, to);
    struct Corner {
        float v[17]; // the place times w, the colour, the texture's place, the depth's shift; to be shaded: the model's place and normal too
    };
    const u32 numbers = part.shade >= 0 ? 17 : 11;
    const bool thrown = part.shade >= 0 && mesh.shades[size_t(part.shade)].thrown; // a shadow leaves the depth's shift out, or it sinks into the floor
    const auto corner = [&](u32 i) {
        const MeshCorner& c = mesh.corners[i];
        Corner r;
        for (u32 k = 0; k < 4; k++)
            r.v[k] = at.clip[0][k] * c.x + at.clip[1][k] * c.y + at.clip[2][k] * c.z + at.clip[3][k];
        for (u32 k = 0; k < 4; k++)
            r.v[4 + k] = float(c.rgba >> (8 * k) & 0xFF);
        r.v[7] *= at.alpha;
        r.v[8] = c.s + (part.scrolls ? at.scroll[0] : 0), r.v[9] = c.t + (part.scrolls ? at.scroll[1] : 0), r.v[10] = thrown ? 0 : c.bias;
        if (part.shade >= 0)
            r.v[11] = c.x, r.v[12] = c.y, r.v[13] = c.z, std::memcpy(&r.v[14], mesh.normals[i].data(), 12);
        return r;
    };
    constexpr float kMiddle = 2048, kDeep = 16777215;
    const float near = part.backdrop ? 1 : lit.near; // the backdrop's depth is the farthest there is, whatever comes out
    const auto inside = [&](const Corner& c, int side) { // how far within
        switch (side) {
        case 0: return c.v[3] - near;
        case 1: return c.v[1] - (kMiddle - lit.down) * c.v[3];
        case 2: return (kMiddle + lit.down) * c.v[3] - c.v[1];
        case 3: return c.v[0] - (kMiddle - lit.across) * c.v[3];
        default: return (kMiddle + lit.across) * c.v[3] - c.v[0];
        }
    };
    const auto bent_of = [](const float* v) { return Bent{{v[11], v[12], v[13]}, {v[14], v[15], v[16]}, {v[4], v[5], v[6], v[7]}, v[8], v[9]}; };
    const auto painted = [](const Bent& b, float* v) { std::copy(b.rgba, b.rgba + 4, v + 4), v[8] = b.s, v[9] = b.t; };
    const auto placed = [&](const float* v) {
        const float q = 1 / v[3];
        return Placed{v[0] * q, v[1] * q, part.backdrop ? 0 : std::clamp(v[2] * q + v[10], 0.0f, kDeep), {std::max(v[4], 0.0f), std::max(v[5], 0.0f), std::max(v[6], 0.0f), v[7]},
                      thrown ? 0 : std::clamp(at.fog + at.fog_by_w * v[3], 0.0f, 255.0f), v[8] * q, v[9] * q, q};
    };
    const auto away = [&](float area, bool other) { return !part.both_sides && (area == 0 || (at.turned != other ? area > 0 : area < 0) != kFrontIsNegative); };
    // A strip's triangles share their corners: the last ones, as they were placed, and once one shows, as they were shaded.
    struct Known {
        u32 of = ~0u;
        bool shaded = false;
        Corner c;
        Placed p;
    } known[8];
    const bool chained = part.shade >= 0 && mesh.shades[size_t(part.shade)].look == 7; // one corner's goes by the one before it
    for (u32 k = part.first; k + 2 < part.first + part.count; k += 3) {
        Corner poly[12], next[12];
        u32 n = 3;
        const u16* const o = &mesh.order[k];
        const bool other = o[1] > o[2]; // every second one of a strip is turned round: cut as it was
        const u32 of[3] = {o[0], o[other ? 2 : 1], o[other ? 1 : 2]};
        for (u32 j = 0; j < 3; j++) {
            Known& it = known[of[j] % 8];
            if (it.of != of[j])
                it.c = corner(of[j]), it.of = of[j], it.shaded = false;
            poly[j] = it.c;
        }
        bool cut = false;
        for (u32 j = 0; j < 3; j++) {
            const float *const v = poly[j].v, edge = 2 * kMiddle * v[3];
            cut |= v[3] < near || v[0] < 0 || v[0] > edge || v[1] < 0 || v[1] > edge;
        }
        if (!lit.cut) {
            constexpr float kEdge = 0x1p12f / 0x1.002004p0f; // the programs' own, a little less than the plane
            cut = false;
            for (u32 j = 0; j < 3; j++) {
                const float *const v = poly[j].v, edge = kEdge * v[3];
                cut |= !(v[3] > 0) || v[0] < 0 || v[0] > edge || v[1] < 0 || v[1] > edge || v[2] > 65536 * v[3] || (v[2] < 0 && !part.backdrop);
            }
        }
        if (cut && !lit.cut)
            continue;
        if (!cut && !chained) { // the one triangle: which side it shows is known before its shades are
            float x[3], y[3];
            for (u32 j = 0; j < 3; j++) {
                const float q = 1 / poly[j].v[3];
                x[j] = poly[j].v[0] * q, y[j] = poly[j].v[1] * q;
            }
            if (away((x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]), other))
                continue;
            Placed p[3];
            for (u32 j = 0; j < 3; j++) {
                Known& it = known[of[j] % 8];
                if (it.of == of[j] && it.shaded) {
                    p[j] = it.p;
                    continue;
                }
                float* const v = poly[j].v;
                if (part.shade >= 0) {
                    Bent bent = bent_of(v);
                    shade(mesh.shades[size_t(part.shade)], lit, &bent, 1);
                    painted(bent, v);
                }
                p[j] = placed(v);
                if (it.of == of[j])
                    it.p = p[j], it.shaded = true;
            }
            to(p);
            continue;
        }
        for (int side = 0; cut && side < 5 && n >= 3; side++) {
            u32 m = 0;
            for (u32 j = 0; j < n; j++) {
                const Corner &a = poly[j], &b = poly[j + 1 == n ? 0 : j + 1];
                const float da = inside(a, side), db = inside(b, side);
                if (da >= 0)
                    next[m++] = a;
                if ((da >= 0) != (db >= 0)) {
                    const float t = da / (da - db);
                    float* const v = next[m].v;
                    for (u32 i = 0; i < numbers; i++)
                        v[i] = a.v[i] + (b.v[i] - a.v[i]) * t;
                    if (part.shade >= 0) {
                        const float len = std::sqrt(v[14] * v[14] + v[15] * v[15] + v[16] * v[16]);
                        for (u32 i = 14; i < 17 && len > 0; i++)
                            v[i] /= len;
                    }
                    m++;
                }
            }
            n = m;
            std::copy(next, next + n, poly);
        }
        if (n < 3)
            continue;
        if (part.shade >= 0) {
            Bent bent[12];
            for (u32 j = 0; j < n; j++)
                bent[j] = bent_of(poly[j].v);
            shade(mesh.shades[size_t(part.shade)], lit, bent, n);
            for (u32 j = 0; j < n; j++)
                painted(bent[j], poly[j].v);
        }
        Placed p[12];
        for (u32 j = 0; j < n; j++)
            p[j] = placed(poly[j].v);
        float area = 0;
        for (u32 j = 1; j + 1 < n; j++)
            area += (p[j].x - p[0].x) * (p[j + 1].y - p[0].y) - (p[j + 1].x - p[0].x) * (p[j].y - p[0].y);
        if (away(area, other))
            continue;
        for (u32 j = 1; j + 1 < n; j++)
            to({p[0], p[j], p[j + 1]});
    }
}

std::shared_ptr<const Mesh> bake(ByteSpan block, u32 base, u32 offset) {
    static Gs nowhere;
    Baker b(nowhere);
    const u32 buffer[2] = {0x03000000 | base, 0x02000000 | offset};
    b.feed(reinterpret_cast<const u8*>(buffer), sizeof buffer);
    b.feed(block.data(), block.size());
    if (!b.good || b.mesh.parts.empty() || (b.mesh.pairs && !b.whole()))
        return nullptr;
    b.mesh.id = ++g_ids, b.mesh.base = base, b.mesh.offset = offset;
    make_boxes(b.mesh), find_heads(b.mesh, block);
    return std::make_shared<Mesh>(std::move(b.mesh));
}

} // namespace t4r::gs
