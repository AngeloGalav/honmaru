// The stage's and the props' models in the display list (J8.6), ported from docs/specs/draw_pass.md §5.

#include "fight/draw_nodes.h"

#include "fight/dispatch.h"
#include "fight/draw_pen.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <utility>
#include <vector>

#include "base/ee_float.h"
#include "base/rounding.h"
#include "fight/draw_fighters.h"
#include "fight/real.h"
#include "fight/stage_fade.h"
#include "fight/stage_walk.h"
#include "platform/platform.h"
#include "platform/side.h"
#include "sdk/rand.h"
#include "sdk/trig.h"
#include "sdk/vu0.h"

namespace t4r::fight {

namespace {

using namespace vec;
using ee::F;

constexpr u32 kOne = 0x3F800000;
constexpr u32 kView = 0x2C66A0;
constexpr u32 kClipScale = 0x2DB540, kClipOffset = 0x2DB530, kGuard = 0x2DB610, kPlanes = 0x2DB5D0;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}) const { return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0); }
};

bool running(const Out& out) { return out(0x197A48) != 0 && rd32(out.ram, rd32(out.ram, 0x2DFBBC) + 0x20) != 0; }

// A vector against the six sides of the w cube, as VCLIP tells them.
u32 outcode(const V4& v, u32 w) {
    w = ee::abs(w);
    u32 code = 0;
    for (u32 k = 0; k < 3; k++)
        code |= u32(lt(w, v.v[k])) << (2 * k) | u32(lt(v.v[k], ee::neg(w))) << (2 * k + 1);
    return code;
}

// A strip as VU1 gets it, unpacked by the EE to be clipped: 6 qwords of header, 4 a vertex.
struct Strip {
    V4 q[0x100];
};
struct Corner { // of a triangle on its way through the clipper
    V4 a, colour, place, normal, clip;
};

class Clipper {
  public:
    Clipper(std::span<u8> ram, const Mat& world, const Mat& view, const Mat& screen, bool flip) : ram_(ram), screen_(screen), flip_(flip) {
        const Mat m = mat_mul(world, view);
        guard_ = mat_mul(m, load_m(ram, kGuard));
        planes_ = mat_mul(m, load_m(ram, kPlanes));
        scale_ = load(ram, kClipScale);
        offset_ = load(ram, kClipOffset);
    }
    // fn @ 0x18D1D8: one DMA tag, its VIF codes done on the EE.
    void tag(u32 at) {
        const u32 word = rd32(ram_, at), id = word >> 28 & 7;
        code(at + 8, 2);
        code(id == 0 || id == 2 || id == 3 || id == 4 ? rd32(ram_, at + 4) : at + 16, 4 * (word & 0xFFFF));
    }

  private:
    void code(u32 at, u32 words) {
        const u32 end = at + 4 * words;
        while (at < end) {
            const u32 c = rd32(ram_, at), cmd = c >> 24 & 0x7F, imm = c & 0xFFFF, num = c >> 16 & 0xFF;
            at += 4;
            if (cmd == 0x01) {
                cl_ = imm & 0xFF, wl_ = imm >> 8;
            } else if (cmd == 0x05) {
                mode_ = imm;
            } else if (cmd == 0x14 || cmd == 0x15 || cmd == 0x17) {
                strip(c);
            } else if (cmd == 0x20) {
                mask_ = rd32(ram_, at), at += 4;
            } else if (cmd == 0x30 || cmd == 0x31) {
                (cmd == 0x30 ? row_ : col_) = V4{{rd32(ram_, at), rd32(ram_, at + 4), rd32(ram_, at + 8), rd32(ram_, at + 12)}};
                at += 16;
            } else if (cmd == 0x4A) {
                at += 8 * (num ? num : 0x100);
            } else if (cmd == 0x50 || cmd == 0x51) {
                at += 16 * (imm ? imm : 0x10000);
            } else if (cmd >= 0x60) {
                at = unpack(c, at);
            }
        }
    }

    u32 unpack(u32 c, u32 at) {
        const u32 cmd = c >> 24, type = cmd & 3, n = cmd >> 2 & 3, num = c >> 16 & 0xFF ? c >> 16 & 0xFF : 0x100;
        const bool masked = cmd & 0x10, whole = c & 0x4000;
        const u32 fresh = std::min(cl_, wl_), block = wl_, skip = cl_ > wl_ ? cl_ - wl_ : 0;
        u32 p = at, dst = c & 0x3FF, k = 0;
        for (u32 i = 0; i < num; i++) {
            V4 v{};
            if (k < fresh) {
                if (type == 3) {
                    if (n == 3) {
                        const u32 x = rd16(ram_, p);
                        p += 2;
                        v = {{(x & 0x1F) << 3, (x & 0x3E0) >> 2, (x & 0x7C00) >> 7, (x & 0x8000) >> 8}};
                    }
                } else {
                    for (u32 j = 0; j <= n; j++) {
                        if (type == 0)
                            v.v[j] = rd32(ram_, p), p += 4;
                        else if (type == 1)
                            v.v[j] = whole ? rd16(ram_, p) : u32(s32(s16(rd16(ram_, p)))), p += 2;
                        else
                            v.v[j] = whole ? ram_[p] : u32(s32(s8(ram_[p]))), p += 1;
                    }
                    if (n == 0)
                        v.v[1] = v.v[2] = v.v[3] = v.v[0];
                }
            }
            for (u32 j = 0; j < 4; j++) {
                const u32 cycle = std::min(k, 3u), m = masked ? mask_ >> (2 * (4 * cycle + j)) & 3 : 0;
                if (m == 0) {
                    if (mode_ == 1)
                        v.v[j] += row_.v[j];
                    else if (mode_ == 2)
                        v.v[j] = row_.v[j] += v.v[j];
                } else if (m == 1) {
                    v.v[j] = row_.v[j];
                } else if (m == 2) {
                    v.v[j] = col_.v[cycle];
                }
            }
            if (dst < 0x100)
                buf_.q[dst] = v;
            k++, dst++;
            if (k >= block)
                k = 0, dst += skip;
        }
        return at + (((p - at) + 3) & ~3u);
    }

    // The VU0 program at 0: inside the view (bits 6..11) and the GS's picture (bits 0..5).
    u32 test(const V4& place) const {
        const V4 a = vec_mat1(guard_, place), b = vec_mat1(screen_, place);
        const u32 q = ee::div(kOne, b.v[3]);
        V4 s;
        for (u32 k = 0; k < 4; k++)
            s.v[k] = ee::sub(ee::mul(ee::mul(b.v[k], q), scale_.v[k]), offset_.v[k]);
        const u32 code = outcode(a, a.v[3]) << 6 | outcode(s, kOne);
        return code & (code & 0x20 ? 0xFE0 : 0xFDF);
    }
    static V4 vec_mat1(const Mat& m, const V4& p) { // w taken as 1
        V4 v = p;
        v.v[3] = kOne;
        return vec_mat(m, v);
    }

    Corner corner(const V4* v) const {
        Corner c;
        c.a = v[1];
        for (u32 k = 0; k < 4; k++)
            c.colour.v[k] = ee::from_int(s32(v[0].v[k]));
        c.place = v[3];
        c.place.v[3] = kOne;
        c.normal = v[2];
        c.clip = vec_mat1(planes_, v[3]);
        return c;
    }

    // fn @ 0x259248: where the edge meets the side.
    Corner cut(const Corner& a, const Corner& b, u32 sign, u32 axis) const {
        const auto dist = [&](const Corner& c) { return ee::abs(ee::sub(c.clip.v[axis], ee::mul(c.clip.v[3], sign))); };
        const u32 da = dist(a), db = dist(b), t = ee::abs(ee::div(da, ee::add(db, da))), s = ee::sub(offset_.v[3], t); // a last place over 1
        const auto mix = [&](const V4& x, const V4& y) {
            V4 r;
            for (u32 k = 0; k < 4; k++)
                r.v[k] = ee::madd(ee::mul(x.v[k], s), y.v[k], t);
            return r;
        };
        Corner c{mix(a.a, b.a), mix(a.colour, b.colour), mix(a.place, b.place), mix(a.normal, b.normal), mix(a.clip, b.clip)};
        V4& n = c.normal;
        const u32 len = ee::madd(ee::madd(ee::mul(n.v[0], n.v[0]), n.v[1], n.v[1]), n.v[2], n.v[2]), f = ee::rsqrt(kOne, len);
        for (u32 k = 0; k < 3; k++)
            n.v[k] = ee::mul(n.v[k], f);
        return c;
    }

    // fn @ 0x259360: what is left of the triangle within the five sides.
    void clip(std::vector<Corner>& poly) const {
        static constexpr u32 kSides[5][2] = {{0x820, 0x12}, {0x208, 0x11}, {0x104, 1}, {0x82, 0x10}, {0x41, 0}};
        std::vector<Corner> next;
        for (const auto& [mask, side] : kSides) {
            const u32 sign = side & 0x10 ? 0xBF800000 : kOne;
            next.clear();
            for (size_t k = 0; k < poly.size(); k++) {
                const Corner &a = poly[k], &b = poly[k + 1 == poly.size() ? 0 : k + 1];
                const bool a_out = outcode(a.clip, a.clip.v[3]) << 6 & mask, b_out = outcode(b.clip, b.clip.v[3]) & mask;
                if (!a_out)
                    next.push_back(a);
                if (a_out != b_out)
                    next.push_back(a_out ? cut(b, a, sign, side & 15) : cut(a, b, sign, side & 15));
            }
            poly.swap(next);
        }
    }

    // The VU0 program at 0x13: the side the triangle shows, as the strip's 0x20 bit.
    u32 facing(const V4& p2, const V4& p3, const V4& p4) const {
        const auto on_screen = [&](const V4& p) {
            V4 v = vec_mat1(screen_, p);
            const u32 q = ee::div(kOne, v.v[3]);
            for (u32& x : v.v)
                x = ee::mul(x, q);
            return v;
        };
        const V4 a = on_screen(p2), b = on_screen(p3), c = on_screen(p4), u = sub4(c, a), w = sub4(c, b);
        return ee::msub(ee::mul(w.v[0], u.v[1]), u.v[0], w.v[1]) >> 31 ? 0x20 : 0;
    }

    // fn @ 0x18D528: the strip's triangles, one packet each.
    void strip(u32 mscal) {
        const V4* head = buf_.q;
        const V4* v = buf_.q + 6;
        const u32 n = head[5].v[0] & 0x7FFF;
        if (n < 3 || 6 + 4 * n >= 0x100)
            return;
        u32 flags = head[1].v[3] ^ (flip_ ? 0x20 : 0);
        u32 c0 = test(v[3]), c1 = test(v[7]);
        std::vector<Corner> poly;
        for (u32 k = 2; k < n; k++) {
            const u32 c2 = test(v[4 * k + 3]), all = c0 & c1 & c2 & 0xBFF, any = (c0 | c1 | c2) & 0x3F;
            c0 = c1, c1 = c2;
            flags ^= 0x20;
            if (all)
                continue;
            const V4* t = v + 4 * (k - 2);
            Packet p;
            if (!any) {
                p.w(0x10000013, 0, 0x01000404, 0x6C128000);
                p.v(head[0]).v({{head[1].v[0], head[1].v[1], head[1].v[2], (head[1].v[3] & ~0x20u) | (flags ^ 0x20)}});
                p.v(head[2]).v(head[3]).v(head[4]).v({{(head[5].v[0] & 0xFFFF8000) | 0x8003, head[5].v[1], head[5].v[2], head[5].v[3]}});
                for (u32 j = 0; j < 12; j++)
                    p.v(t[j]);
                p.w(mscal, 0, 0, 0).send(ram_);
                continue;
            }
            poly = {corner(t), corner(t + 4), corner(t + 8)};
            clip(poly);
            if (poly.size() < 3)
                continue;
            if (!(flags & 1) && facing(poly[0].place, poly[1].place, poly.back().place) == flags)
                continue;
            poly[0].place.v[3] |= 1, poly[1].place.v[3] |= 1;
            const u32 m = u32(poly.size()), qwords = 9 + 4 * m - 1;
            p.w(0x10000000 | (qwords - 1), 0, 0x01000404, 0x6C008000 | (qwords - 2) << 16);
            p.v(head[0]).v({{head[1].v[0], head[1].v[1], head[1].v[2], 1}}).v(head[2]).v(head[3]).v(head[4]);
            p.v({{(head[5].v[0] & 0xFFFF8000) | 0x8000 | m, (head[5].v[1] & 0xFFFC7FFF) | 0x28000, head[5].v[2], head[5].v[3]}});
            for (const Corner& c : poly) {
                V4 colour;
                for (u32 j = 0; j < 4; j++)
                    colour.v[j] = u32(ee::fast::to_int(c.colour.v[j]));
                p.v(colour).v(c.a).v(c.normal).v(c.place);
            }
            p.w(mscal, 0, 0, 0).send(ram_);
        }
    }

    std::span<u8> ram_;
    Mat screen_, guard_, planes_;
    V4 scale_, offset_, row_{}, col_{};
    bool flip_;
    u32 cl_ = 4, wl_ = 4, mode_ = 0, mask_ = 0;
    Strip buf_{};
};

} // namespace

namespace {
T4R_THREAD_LOCAL gs::ModelSink* s_models = nullptr;
}
void draw_models_to(gs::ModelSink* sink) { s_models = sink, pen_reset(); }
gs::ModelSink* draw_models() { return s_models; }

namespace {
T4R_THREAD_LOCAL bool s_unseen = false;
}
void draw_unseen(bool is) { s_unseen = is; }
bool draw_unseen() { return s_unseen; }

void list_textures(ByteSpan ram, u32 tag) { list_textures_to(*s_models, ram, tag); }
void list_textures_to(gs::ModelSink& to, ByteSpan ram, u32 tag) {
    const u32 word = rd32(ram, tag), id = word >> 28 & 7;
    u32 at = id == 0 || id == 3 || id == 4 ? rd32(ram, tag + 4) : tag + 16;
    for (const u32 end = at + 16 * (word & 0xFFFF); at < end; at += 16)
        if (const u32 w = rd32(ram, at); (w >> 28 & 7) == 3 && (w & 0xFFFF) > 6)
            to.textures(ram, rd32(ram, at + 4), 16 * (w & 0xFFFF));
}

void draw_model_mark(std::span<u8> ram, u32 number) { Packet().w(0x10000000, 0, gs::kModelMark | number, 0).send(ram); }

gs::ModelAt model_at(const Mat& world, const Mat& screen, const Mat& lamps, const Mat& lights, const Mat& view) {
    gs::ModelAt at;
    const auto rows = [&](float (*to)[4], const Mat& from, u32 n) {
        for (u32 r = 0; r < n; r++)
            for (u32 k = 0; k < 4; k++)
                to[r][k] = F::raw(from[r].v[k]).host();
    };
    rows(at.clip, screen, 4), rows(at.world, world, 4), rows(at.view, view, 4), rows(at.lamps, lamps, 3), rows(at.lights, lights, 4);
    at.fog = at.lights[1][3], at.fog_by_w = at.lights[0][3], at.alpha = at.lights[3][3];
    return at;
}

NodeMatrices node_matrices(std::span<u8> ram, StepCall call, u32 node, u32 fighter, u32 sp) {
    NodeMatrices m;
    m.world = load_m(ram, node);
    if (rd32(ram, rd32(ram, node + 0x84) + 0x50) & 0x2000) { // turned to the camera
        const V4 d = sub4(load(ram, kView + 0x80), m.world[3]);
        const u32 f = ee::rsqrt(kOne, ee::madd(ee::madd(ee::mul(d.v[0], d.v[0]), d.v[1], d.v[1]), d.v[2], d.v[2]));
        const u32 x = ee::mul(d.v[0], f), z = ee::mul(d.v[2], f);
        m.world[0] = {{z, 0, ee::mul(ee::neg(d.v[0]), f), 0}};
        m.world[1] = {{0, kOne, 0, 0}};
        m.world[2] = {{x, 0, z, 0}};
    }
    m.screen = mat_mul(m.world, load_m(ram, kView + 0x40));
    m.view = mat_mul(m.world, load_m(ram, kView));
    for (u32 k = 0; k < 3; k++)
        m.view[3].v[k] = rd32(ram, kView + 0x80 + 4 * k);
    if (ram[node + 0xA5] == 1) { // the fighter's shadow falls on it
        constexpr u32 kShadow = 0x1D43680;
        const u32 size = rd32(ram, 0x357438), lamp = sp;
        store(ram, lamp, shadow_lamp(ram));
        const u32 a[] = {kShadow, lamp};
        call(ram, 0x251BC0, a, 2, nullptr, 0);
        const V4 by{{ee::div(kOne, size), ee::div(0x3F000000, size), kOne, kOne}};
        for (u32 r = 0; r < 3; r++)
            store(ram, kShadow + 16 * r, mul4(load(ram, kShadow + 16 * r), by));
        store(ram, kShadow + 0x30, {{0x3F000000, 0x3F000000, 0, kOne}});
        Mat w = load_m(ram, node);
        for (u32 k = 0; k < 3; k++)
            w[3].v[k] = ee::sub(w[3].v[k], rd32(ram, fighter + 0xE40 + 4 * k));
        m.view = mat_mul(w, load_m(ram, kShadow));
    }
    m.lights = load_m(ram, 0x2C6770);
    return m;
}

V4 shadow_lamp(ByteSpan ram) {
    V4 v = load(ram, 0x1B218F0);
    v.v[3] = kOne;
    return lt(v.v[1], 0) ? scale3(v, 0xBF800000) : v;
}

static u32 plain_node(ByteSpan ram, u32 node, PlainView& v, gs::ModelSink& to);

// A node without packets, in ordinary floats from its place to the sink: nothing of this goes back into the game's memory. False: it is
// one that must go the other way.
bool draw_node_plain(std::span<u8> ram, u32 node, PlainView& v) {
    if (!s_models || exact_picture)
        return false;
    if (s_unseen)
        return true;
    const u32 number = plain_node(ram, node, v, *s_models);
    if (number != ~0u)
        draw_model_mark(ram, number);
    return number != ~0u;
}

// Its number in the sink, or ~0. Nothing of this thread's own is used, and nothing written but the sink.
static u32 plain_node(ByteSpan ram, u32 node, PlainView& v, gs::ModelSink& to) {
    if (ram[node + 0xA5] == 1 || !to.has(ram, rd32(ram, node + 0x98), node_fades(ram, node)))
        return ~0u;
    const auto f = [&](u32 at) { return ee::to_host(rd32(ram, at)); };
    if (!v.made) {
        v.made = true;
        v.screen = Rows4::ram(ram, kView + 0x40), v.view = Rows4::ram(ram, kView);
        const Rows4 lights = Rows4::ram(ram, 0x2C6770);
        for (u32 k = 0; k < 4; k++)
            lights.r[k].to(v.lights[k]);
        // The lamps as a node sees them: by its turn's transpose, which a transposed product spares.
        for (u32 k = 0; k < 3; k++) {
            float lamp[4];
            for (u32 j = 0; j < 4; j++)
                lamp[j] = f(0x2C67B0 + 16 * j + 4 * k);
            v.lamps[k] = Real4::at(lamp);
            v.eye[k] = f(kView + 0x80 + 4 * k);
        }
        // The picture's half and the cut's over the same distance.
        v.across = 320 * f(kGuard) / f(kPlanes), v.down = 224 * f(kGuard + 0x14) / f(kPlanes + 0x14), v.near = -f(kPlanes + 0x38) / (f(kPlanes + 0x28) + 1);
    }
    const u32 material = rd32(ram, rd32(ram, node + 0x84) + 0x50);
    gs::ModelAt at;
    Rows4 world = Rows4::ram(ram, node);
    if (material & 0x2000) { // turned to the camera
        float d[4];
        (Real4::ram(ram.data() + kView + 0x80) + world.r[3] * -1).to(d);
        const float far = d[0] * d[0] + d[1] * d[1] + d[2] * d[2], by = far > 0 ? 1 / std::sqrt(far) : 0, x = d[0] * by, z = d[2] * by;
        const float turn[3][4] = {{z, 0, -x, 0}, {0, 1, 0, 0}, {x, 0, z, 0}};
        for (u32 k = 0; k < 3; k++)
            world.r[k] = Real4::at(turn[k]);
    }
    for (u32 k = 0; k < 4; k++) {
        moved(v.screen.r, world.r[k]).to(at.clip[k]);
    }
    at.fog = v.lights[1][3], at.fog_by_w = v.lights[0][3], at.alpha = f(node + 0x74); // how much of it shows
    if (to.lit()) {
        for (u32 k = 0; k < 4; k++)
            world.r[k].to(at.world[k]), moved(v.view.r, world.r[k]).to(at.view[k]);
        for (u32 k = 0; k < 3; k++)
            at.view[3][k] = v.eye[k], turned(v.lamps, world.r[k]).to(at.lamps[k]);
        std::memcpy(at.lights, v.lights, sizeof at.lights);
        at.lights[3][3] = at.alpha;
    }
    at.across = v.across, at.down = v.down, at.near = v.near;
    at.scroll[0] = f(node + 0x78), at.scroll[1] = f(node + 0x7C), at.turned = material & 0x1000;
    at.cut = ram[node + 0xA4] == 2;
    return to.add(at);
}

void draw_node(std::span<u8> ram, StepCall call, u32 node, NodeMatrices& m) {
    const Out out{ram, call};
    Mat back = rigid_inverse(m.world);
    back[3] = {};
    m.lamps = transpose(mat_mul(load_m(ram, 0x2C67B0), back));
    if (s_models && s_models->has(ram, rd32(ram, node + 0x98), node_fades(ram, node))) {
        const auto f = [&](u32 at) { return F::raw(rd32(ram, at)).host(); };
        Mat light = m.lights;
        light[3].v[3] = rd32(ram, node + 0x74);
        gs::ModelAt at = model_at(m.world, m.screen, m.lamps, light, m.view);
        // The picture's half and the cut's over the same distance.
        at.across = 320 * f(kGuard) / f(kPlanes), at.down = 224 * f(kGuard + 0x14) / f(kPlanes + 0x14), at.near = -f(kPlanes + 0x38) / (f(kPlanes + 0x28) + 1);
        at.scroll[0] = f(node + 0x78), at.scroll[1] = f(node + 0x7C), at.turned = rd32(ram, rd32(ram, node + 0x84) + 0x50) & 0x1000;
        at.cut = ram[node + 0xA4] == 2;
        draw_model_mark(ram, s_models->add(at));
        return;
    }
    const u32 material = rd32(ram, rd32(ram, node + 0x84) + 0x50);
    Mat lights = m.lights;
    lights[3].v[3] = rd32(ram, node + 0x74); // how much of it shows
    Packet p;
    p.w(0x10000017, 0, 0x11000000, 0x1400002B).w(0, 0, 0x01000404, 0x6C15000B).m(m.world);
    p.w(rd32(ram, node + 0x78), rd32(ram, node + 0x7C), 0, material & 0x1000 ? 1 : 0); // the texture's shift
    p.m(m.screen).v(m.lamps[0]).v(m.lamps[1]).v(m.lamps[2]).w(0, 0, 0, 0).m(lights).m(m.view).w(0x14000053, 0, 0, 0).send(ram);

    const u32 mesh = rd32(ram, node + 0x98), n = rd32(ram, mesh + 0x10), tags = rd32(ram, mesh + 0x14);
    if (ram[node + 0xA4] != 2) {
        draw_send_ram(ram, tags, s32(n) > 0 ? n : 0);
        return;
    }
    const Mat view = load_m(ram, out(0x216640, {1}));
    Clipper clipper(ram, m.world, load_m(ram, out(0x216640, {0})), m.screen, material & 0x1000);
    for (u32 k = 0, piece = rd32(ram, mesh + 0x18); s32(k) < s32(n); k++, piece += 32) {
        u32 how = 1;
        if (rd32(ram, piece) == 3) {
            V4 c = load(ram, piece + 0x10);
            c.v[3] = kOne;
            how = view_sphere(ram, vec_mat(view, c).v, rd32(ram, piece + 0x1C), kView + 0x190, kView + 0x1C0);
        }
        if (how == 1)
            draw_send_ram(ram, tags + 16 * k, 1);
        else if (how == 2)
            clipper.tag(tags + 16 * k);
    }
}

// The next node on its way from the memory while this one is worked on: each is six lines nobody has touched since the last frame.
static void ahead(std::span<u8> ram, u32 node) {
#if defined(__GNUC__)
    if (node && node <= ram.size() - 0xC0)
        for (u32 k = 0; k < 0xC0; k += 0x20)
            __builtin_prefetch(ram.data() + node + k);
#endif
}

void draw_nodes(std::span<u8> ram, StepCall call, u32 root, u32 pass, u32 fighter, u32 sp, bool still) {
    const Out out{ram, call};
    wr32(ram, root + 0x88, 0);
    wr32(ram, root + 0xC4, root);
    const auto look = [&](u32 node) {
        out(0x181108, {node, pass});
        if (ram[node + 0xA4] == 0)
            return;
        wr32(ram, rd32(ram, root + 0xC4) + 0x88, node);
        wr32(ram, root + 0xC4, node);
        wr32(ram, node + 0x88, 0);
    };
    if (StageWalk* const walk = still && pass == 0 && s_models && !exact_picture ? StageWalk::of(ram, root) : nullptr) {
        PlainView view;
        walk->run(ram, [&](u32 node) { // each drawn at once, while it is at hand
            look(node);
            if (ram[node + 0xA4] == 0 || draw_node_plain(ram, node, view))
                return;
            NodeMatrices m = node_matrices(ram, call, node, fighter, sp);
            draw_node(ram, call, node, m);
        });
        return;
    } else {
        for (u32 node = rd32(ram, root + 0x8C); node; node = rd32(ram, node + 0x8C))
            ahead(ram, rd32(ram, node + 0x8C)), look(node);
    }
    PlainView view;
    for (u32 node = rd32(ram, root + 0x88); node; node = rd32(ram, node + 0x88)) {
        if (draw_node_plain(ram, node, view))
            continue;
        NodeMatrices m = node_matrices(ram, call, node, fighter, sp);
        draw_node(ram, call, node, m);
    }
}

u64 draw_texture(std::span<u8> ram, u32 texture) {
    Packet p;
    u32 image = rd32(ram, texture + 0x3C), vif = 0x10000000;
    for (;;) {
        const u32 word = rd32(ram, image + 0x50), n = word & 0x7FFF;
        if (s_models)
            s_models->owner(gs::ModelSink::kFlat), s_models->textures(ram, image, 16 * (n + 6)), s_models->owner(0);
        p.ref(image, n + 6, vif, (n + 6) | 0x51000000);
        if (word & 0x8000)
            break;
        image += 16 * n + 0x60, vif = 0;
    }
    p.w(0x10000002, 0, 0, 0x50000002).w(0x8001, 0x10000000, 0xE, 0).w(0, 0, 0x3F, 0).send(ram);
    return rd64(ram, texture + 0x30);
}

u64 draw_texture_whole(std::span<u8> ram, u32 texture) {
    Packet().ram(ram, texture, 2).send(ram);
    if (s_models) {
        s_models->owner(gs::ModelSink::kFlat);
        for (u32 k = 0; k < 2; k++)
            if (const u32 w = rd32(ram, texture + 16 * k); (w >> 28 & 7) == 3 && (w & 0xFFFF) > 6)
                s_models->textures(ram, rd32(ram, texture + 16 * k + 4), 16 * (w & 0xFFFF));
        s_models->owner(0);
    }
    return rd64(ram, texture + 0x30);
}

void draw_moving_textures(std::span<u8> ram, StepCall call, u32 k, bool all) {
    if (!running({ram, call}))
        return;
    const s32 n = s32(rd32(ram, 0x1CD7CF0 + 4 * k));
    u32 p = rd32(ram, 0x1CD7D00 + 4 * k);
    if (p == 0)
        return;
    for (s32 i = 0; i < n; i++, p += 0x20) {
        const u32 tick = u16(rd16(ram, p + 8) + 1);
        bool turned = false;
        wr16(ram, p + 8, u16(tick));
        if (tick >= rd16(ram, p + 0xA)) {
            const u32 frame = u16(rd16(ram, p + 4) + 1);
            wr16(ram, p + 8, 0);
            wr16(ram, p + 4, u16(frame >= rd16(ram, p + 6) ? 0 : frame));
            turned = true;
        }
        if (!all && !turned)
            continue;
        const u32 texture = rd32(ram, rd32(ram, p) + 4) + 0x40 * rd16(ram, p + 4);
        wr64(ram, rd32(ram, texture + 0x3C) + 0x10, rd64(ram, p + 0x10));
        wr64(ram, rd32(ram, texture + 0x3C) + 0x20, rd64(ram, p + 0x18));
        if (!s_models)
            draw_texture(ram, texture);
        else
            for (u32 image = rd32(ram, texture + 0x3C);; ) {
                const u32 word = rd32(ram, image + 0x50), bytes = 16 * (word & 0x7FFF) + 0x60;
                s_models->textures(ram, image, bytes);
                if (word & 0x8000)
                    break;
                image += bytes;
            }
    }
}

namespace {

struct Flock {
    std::span<u8> ram;
    u32 at;
    Mat view;
    F tall;
    bool moves = false; // not while the game stands still
    Flock(const Out& out, u32 flock) : ram(out.ram), at(flock), view(load_m(out.ram, out(0x216640, {1}))) {}
    F f(u32 a) const { return F::raw(rd32(ram, a)); }
    // Whether the node's sphere is between the picture's top and bottom.
    bool seen(u32 node) const {
        const F r = f(node + 0x70), zero = F::raw(0);
        const V4 c = vec_mat(view, load(ram, node + 0x50));
        F y = F::raw(c.v[1]) * tall, z = F::raw(c.v[2]);
        const F m = F::raw(view[1].v[1]), n = F::raw(view[1].v[2]) * tall;
        if (y < zero) {
            if (n < m)
                z = z + m * r, y = -y + n * r;
            else
                z = z - m * r, y = -y - n * r;
        } else if (n < -m) {
            z = z - m * r, y = y + n * r;
        } else {
            z = z + m * r, y = y - n * r;
        }
        return !(z < zero) && !(z < y);
    }
    void link(u32 node) const {
        ram[node + 0xA6] = 1;
        wr32(ram, rd32(ram, at + 0x120) + 0x8C, node);
        wr32(ram, at + 0x120, node);
        wr32(ram, node + 0x8C, 0);
    }
    void centre(u32 node) const { // the middle of its sphere in the world
        V4 c = load(ram, rd32(ram, node + 0x84));
        c.v[3] = kOne;
        V4 w = vec_mat(load_m(ram, node), c);
        w.v[3] = kOne;
        store(ram, node + 0x50, w);
    }
};

F turn(std::span<u8> ram, F angle, u32 pi, u32 two_pi, F step) { // a phase on by up to a fraction of a turn
    const F half = F::raw(rd32(ram, pi));
    angle = angle + ((F::raw(sdk::rand_float_0_to_1(ram)) * half) / F::raw(0x43B40000)) * step;
    return half < angle ? angle - F::raw(rd32(ram, two_pi)) : angle;
}

} // namespace

namespace {
// What a flock of either shape needs for a frame, taken in its turn (it asks for random numbers); then its own nodes, which nobody else looks at.
struct Ring : Flock {
    using Flock::Flock;
    F hi, lo, span, speed;
    void begin(const Out& out);
    void run();
};
// Of a field, from one frame to the next: how far its objects reach from their places, and which have a place of their own that is older than that.
struct FieldKnown {
    u32 at = 0, first = 0, n = 0, made = 0, next = 0;
    bool may = false; // none of them has to be gone through while it is out of view
    float reach = 0;
    std::vector<u8> older;
    static float reaches(ByteSpan ram, u32 node);
    void look(ByteSpan ram, u32 flock);
};
struct Field : Flock {
    using Flock::Flock;
    F x0, x1, z0, z1, wide, deep;
    s32 shape = 0;
    V4 move;
    void begin(const Out& out);
    void run(FieldKnown* known = nullptr); // with it, those that are surely out of view are only moved
};

void Ring::begin(const Out& out) {
    Flock& k = *this;
    const u32 flock = at;
    const F phase = k.f(flock + 0x38);
    hi = k.f(flock + 0x3C), lo = k.f(flock + 0x40), span = hi - lo;
    speed = k.f(flock + 0x30) + k.f(flock + 0x34) * F::raw(sdk::cos_poly(phase.bits));
    moves = running(out);
    if (moves)
        wr32(ram, flock + 0x38, turn(ram, phase, 0x3558FC, 0x355908, k.f(flock + 0x44)).bits);
    k.tall = F::raw(out(0x216688, {1})) * k.f(0x35590C) / F::raw(0x43600000);
    wr32(ram, flock + 0xEC, 0);
    wr32(ram, flock + 0x120, flock + 0x60);
}

void Ring::run() {
    const Flock& k = *this;
    const u32 flock = at;
    const F pi = k.f(0x3558FC), from = k.f(0x355900), to = k.f(0x355904);
    const s32 n = s32(rd32(ram, flock + 0x130));
    u32 node = rd32(ram, flock + 0x10), place = rd32(ram, flock + 0x14);
    for (s32 i = 0; i < n; i++, node += 0xC0, place += 0x10) {
        F a = k.f(place + 0xC);
        if (moves) {
            a = a + speed;
            if (hi < a)
                a = a - span;
            else if (a < lo)
                a = a + span;
            wr32(ram, place + 0xC, a.bits);
        }
        if (pi < a)
            a = a - (pi + pi);
        else if (a < -pi)
            a = a + (pi + pi);
        if (a < from && to < a) // behind the camera's side
            continue;
        if (moves) {
            Mat m = identity();
            m[3].v[0] = rd32(ram, place), m[3].v[1] = rd32(ram, place + 4);
            store_m(ram, node, m);
            sdk::rot_y_compose(ram, node, node, a.bits);
            const V4 middle = load(ram, flock + 0x20);
            for (u32 c = 0; c < 3; c++)
                wr32(ram, node + 0x30 + 4 * c, ee::add(rd32(ram, node + 0x30 + 4 * c), middle.v[c]));
            k.centre(node);
        }
        if (k.seen(node))
            k.link(node);
    }
}

void Field::begin(const Out& out) {
    Flock& k = *this;
    const u32 flock = at;
    x1 = k.f(flock + 0x40), x0 = k.f(flock + 0x44), z1 = k.f(flock + 0x48), z0 = k.f(flock + 0x4C);
    wide = x1 - x0, deep = z1 - z0;
    const F a = k.f(flock + 0x38), b = k.f(flock + 0x3C);
    shape = s32(rd32(ram, flock + 0x134)) / 100000000;
    move = {{(k.f(flock + 0x20) + k.f(flock + 0x30) * F::raw(sdk::cos_poly(a.bits))).bits, rd32(ram, flock + 0x24),
                   (k.f(flock + 0x28) + k.f(flock + 0x34) * F::raw(sdk::cos_poly(b.bits))).bits, rd32(ram, flock + 0x2C)}};
    moves = running(out);
    if (moves) {
        wr32(ram, flock + 0x38, turn(ram, a, 0x3558C8, 0x3558CC, k.f(flock + 0x2C)).bits);
        wr32(ram, flock + 0x3C, turn(ram, b, 0x3558C8, 0x3558D0, k.f(flock + 0x2C)).bits);
    }
    k.tall = F::raw(out(0x216688, {1})) * k.f(0x3558D4) / F::raw(0x43600000);
    if (rd32(ram, flock + 0x50) != 0) { // the field goes with the camera
        const V4 eye = load(ram, out(0x2166A8, {1}));
        V4 d = sub4(load(ram, 0x1CC9640 + 0x150), eye);
        const u32 len = ee::rsqrt(kOne, ee::madd(ee::madd(ee::mul(d.v[0], d.v[0]), d.v[1], d.v[1]), d.v[2], d.v[2]));
        d.v[3] = 0;
        d = add4(scale4(scale3(d, len), rd32(ram, flock + 0x54)), eye);
        const F dx = F::raw(d.v[0]), dz = F::raw(d.v[2]);
        x0 = x0 + dx, z0 = z0 + dz, x1 = x1 + dx, z1 = z1 + dz;
    }
    wr32(ram, flock + 0xEC, 0);
    wr32(ram, flock + 0x120, flock + 0x60);
}

float FieldKnown::reaches(ByteSpan ram, u32 node) {
    const Rows4 m = Rows4::ram(ram, node);
    float c[4];
    turned(m.r, Real4::ram(ram.subspan(rd32(ram, node + 0x84), 16).data())).to(c);
    return std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]) + std::fabs(ee::to_host(rd32(ram, node + 0x70)));
}
void FieldKnown::look(ByteSpan ram, u32 flock) {
    const u32 first_now = rd32(ram, flock + 0x10), n_now = rd32(ram, flock + 0x130);
    if (at == flock && first == first_now && n == n_now && made == stage_objects_made()) { // one of them a frame again, in case they are others
        if (!n || !may)
            return;
        next = next + 1 < n ? next + 1 : 0;
        if (reaches(ram, first + 0xC0 * next) <= reach)
            return;
    }
    if (at != flock || first != first_now || n != n_now)
        older.assign(n_now, 0); // else those that are older stay so
    at = flock, first = first_now, n = n_now, made = stage_objects_made(), next = 0, may = true, reach = 0;
    for (u32 k = 0; k < n; k++) {
        const u32 node = first + 0xC0 * k;
        may = may && !(rd32(ram, rd32(ram, node + 0x84) + 0x50) & 0x400); // it scrolls while out of view (stage_fade.cpp)
        reach = std::max(reach, reaches(ram, node));
    }
    reach *= 1.0001f;
}

void Field::run(FieldKnown* known) {
    const Flock& k = *this;
    const u32 flock = at;
    const s32 n = s32(rd32(ram, flock + 0x130));
    u32 node = rd32(ram, flock + 0x10), place = rd32(ram, flock + 0x14);
    const auto wrap = [&](u32 at, F lo, F hi, F size, u32 least) {
        F v = F::raw(rd32(ram, at));
        if (size < k.f(least))
            v = hi;
        else if (hi < v)
            do
                v = v - size;
            while (hi < v);
        else if (v < lo)
            do
                v = v + size;
            while (v < lo);
        wr32(ram, at, v.bits);
    };
    // Between which two points of the edge the value is, from the last one down; how many are tried before the first.
    const auto edge = [&](u32 last, u32 coordinate, F v, u32 tries) {
        if (k.f(last + coordinate) < v)
            return last;
        for (; tries > 0; tries--)
            if (last -= 0x10; k.f(last + coordinate) < v)
                return last;
        return last - 0x10;
    };
    const auto on = [&](u32 place) {
        store(ram, place, add3(load(ram, place), move));
        wrap(place, x0, x1, wide, 0x3558D8);
        wrap(place + 8, z0, z1, deep, 0x3558DC);
    };
    OutOfView eye;
    u32 out = 0;
    if (known)
        known->look(ram, flock), eye.look(ram);
    const bool quick = known && known->may;
    for (s32 i = 0; i < n; i++, node += 0xC0, place += 0x10, out >>= 1) {
        if (quick) {
            if (i % 4 == 0) {
                float four[16] = {};
                for (s32 j = 0; j < 4; j++) {
                    four[12 + j] = known->reach;
                    if (i + j >= n)
                        continue;
                    const u32 its = place + 0x10 * u32(j);
                    if (moves)
                        on(its);
                    for (u32 c = 0; c < 3; c++)
                        four[4 * c + u32(j)] = ee::to_host(rd32(ram, its + 4 * c));
                }
                out = eye.hidden(four);
            }
            if (out & 1) {
                known->older[size_t(i)] |= moves;
                continue;
            }
        } else if (moves) {
            on(place);
        }
        const F x = k.f(place), z = k.f(place + 8);
        if (shape == 1 && !(z < k.f(0x3558E0))) {
            const u32 e = edge(0x31FBD0, 0, x, 1);
            const F past = x - k.f(e), left = k.f(e + 0x10) - x;
            if (ee::madd(k.f(e + 8) * left, k.f(e + 0x18), past) < z * (left + past))
                continue;
        } else if (shape == 2 && !(k.f(0x3558E4) < x)) {
            const u32 e = edge(0x31FC20, 8, z, 2);
            const F past = z - k.f(e + 8), left = k.f(e + 0x18) - z;
            if (x * (left + past) < ee::madd(k.f(e) * left, k.f(e + 0x10), past))
                continue;
        }
        if (moves || (quick && known->older[size_t(i)])) {
            store(ram, node + 0x30, load(ram, place));
            k.centre(node);
            if (quick)
                known->older[size_t(i)] = 0;
        }
        if (k.seen(node))
            k.link(node);
    }
}
} // namespace

void flock_ring(std::span<u8> ram, StepCall call, u32 flock) {
    const Out out{ram, call};
    Ring it(out, flock);
    it.begin(out), it.run();
}

void flock_field(std::span<u8> ram, StepCall call, u32 flock) {
    const Out out{ram, call};
    Field it(out, flock);
    it.begin(out), it.run();
}

namespace {
bool is_ring(ByteSpan ram, u32 flock) { return s32(rd32(ram, flock + 0x134)) < 100000000; }
template <class Each> void each_flock(ByteSpan ram, Each each) {
    u32 flock = rd32(ram, 0x357990);
    for (s32 n = s32(rd32(ram, 0x357994)); n > 0; n--, flock += 0x140)
        if (s32(rd32(ram, flock + 0x134)) > 9999)
            each(flock);
}
} // namespace

void draw_flocks(std::span<u8> ram, StepCall call, u32 sp) {
    each_flock(ram, [&](u32 flock) {
        is_ring(ram, flock) ? flock_ring(ram, call, flock) : flock_field(ram, call, flock);
        draw_nodes(ram, call, flock + 0x60, 0, 0, sp);
    });
}

namespace {
// The stage's own objects, three lists, prepared beside the rest of the drawing (docs/specs/native_scene.md). What is read for them (the objects, the camera,
// the lamps, the table of the fighters' places) stays as it is from here to the frame's end, and what is written (their own words and links) nobody else reads.
struct Beside {
    // What an object had before, when that may have to come back: all that stage_object_update and the chain write.
    struct Kept {
        Kept() {} // written out: it is filled at once, and there are hundreds a picture
        u32 node, next;
        u8 seen, middle[16], place[16], rest[12]; // what the update writes: its two places in the view, how much of it shows, its texture's
        void take(ByteSpan ram, u32 of) {
            const u8* const p = ram.data() + of;
            node = of, seen = p[0xA4], next = rd32(ram, of + 0x88);
            std::memcpy(middle, p + 0x40, 16), std::memcpy(place, p + 0x60, 16), std::memcpy(rest, p + 0x74, 12);
        }
        void back(std::span<u8> ram) const {
            u8* const p = ram.data() + node;
            p[0xA4] = seen, wr32(ram, node + 0x88, next);
            std::memcpy(p + 0x40, middle, 16), std::memcpy(p + 0x60, place, 16), std::memcpy(p + 0x74, rest, 12);
        }
    };
    // Some of one list, for whoever takes it: a sink of its own, and its own piece of the chain of those that are seen.
    struct Piece {
        u32 list = 0, from = 0, to = 0, first = 0, last = 0;
        std::vector<u32> missed;
        std::vector<Kept> kept;
    };
    // The list of what is seen through (sort_seen_through): only made ahead, since it is wanted soon.
    static constexpr u32 kLateRoot = 0x1B34900;
    struct Late {
        bool ready = false, shown = false; // `take` found it good; the game's thread has it
        std::vector<u32> seen, number;     // the objects in view, and what each is in the sink's group, or ~0
        std::vector<Kept> kept;
    } late;
    static constexpr u32 kLeast = 48; // objects in a piece: most are out of view and cost next to nothing
    gs::ModelSink* const* to = nullptr;
    bool unseen = false; // s_unseen, for the other thread
    bool going = false, never = false; // never: a model that needs packets was among them, in this program's run
    static constexpr u32 kStagePieces = gs::ModelSink::kPieces - 1;
    u32 roots[3] = {};
    StageWalk* walks[3] = {};
    Piece pieces[kStagePieces];
    u32 n = 0; // of them, this frame
    std::span<u8> ram;

    // Ahead of the frame.
    static constexpr struct { u32 at, size; } kFrom[] = {{kView, 0x270}, {kPlanes, 0x60}, {0x1CC9780, 0x20}, {0x357988, 4}}; // what it is made from, but for the objects
    gs::ModelSink* const* to_ahead = nullptr;
    gs::ModelSink* const* out = nullptr; // `to` or `to_ahead`, where the pieces go
    bool keeps = false;                  // the pieces keep what the objects had
    bool taken = false;                  // from ahead, in this frame: the pieces may still be at work
    bool ahead = false, off = false;     // begun and not taken; of no use in this stage, whose objects are written in between
    u32 made = 0, tails[3] = {};
    u8 from[0x270 + 0x60 + 0x20 + 4];

    bool can() const { return to && s_models && !exact_picture && !never && !going; }
    bool start(std::span<u8> ram) { return out = to, unseen = s_unseen, going = begin(ram); }
    bool begin(std::span<u8> ram);
    void begin_ahead(std::span<u8> ram);
    bool take(std::span<u8> ram);
    void undo();
    template <class Each> void each_from(Each each) {
        u8* p = from;
        for (const auto& [at, size] : kFrom)
            each(p, at, size), p += size;
    }
    void work(u32 k);
    void work_late();
    void link(); // when all are done
};
T4R_THREAD_LOCAL Beside s_beside;

// The flocks the same way, as one group.
struct FlocksBeside {
    gs::ModelSink* to = nullptr;
    bool unseen = false, going = false;
    std::span<u8> ram;
    std::vector<Ring> rings;
    std::vector<Field> fields;
    std::vector<FieldKnown> known; // of each
    std::vector<u32> missed;

    void start(std::span<u8> all, const Out& out) { // in their turn
        ram = all, rings.clear(), fields.clear(), missed.clear();
        each_flock(ram, [&](u32 flock) { is_ring(ram, flock) ? rings.emplace_back(out, flock).begin(out) : fields.emplace_back(out, flock).begin(out); });
        known.resize(std::max(known.size(), fields.size()));
        unseen = s_unseen, going = true;
        t4r::side().start(Side::kFlocks, 1, [this](u32) { work(); });
    }
    void work() {
        const ee::Chopping chopping;
        to->group(gs::ModelSink::kFlocks);
        auto ring = rings.begin();
        auto field = fields.begin();
        auto of = known.begin();
        each_flock(ram, [&](u32 flock) {
            is_ring(ram, flock) ? (ring++)->run() : (field++)->run(&*of++);
            draw(flock + 0x60);
        });
    }
    void draw(u32 root) { // draw_nodes' two rounds in one
        PlainView view;
        u32 last = root;
        wr32(ram, root + 0x88, 0);
        for (u32 node = rd32(ram, root + 0x8C); node; node = rd32(ram, node + 0x8C)) {
            stage_object_update(ram, node, 0, {});
            if (ram[node + 0xA4] == 0)
                continue;
            wr32(ram, last + 0x88, node), wr32(ram, node + 0x88, 0);
            last = node;
            if (!unseen && plain_node(ram, node, view, *to) == ~0u)
                missed.push_back(node);
        }
        wr32(ram, root + 0xC4, last);
    }
};
T4R_THREAD_LOCAL FlocksBeside s_flocks;

// And the pieces of what broke, some eighty for a phone booth. The step made their list; until the next one nobody touches them.
struct BrokenBeside {
    gs::ModelSink* to = nullptr;
    bool unseen = false, going = false;
    std::span<u8> ram;
    u32 root = 0, first = 0; // the list's own word for the first is cleared meanwhile
    std::vector<u32> missed;

    void work() {
        const ee::Chopping chopping;
        to->group(gs::ModelSink::kBroken);
        PlainView view;
        u32 last = root;
        wr32(ram, root + 0x88, 0);
        for (u32 node = first; node; node = rd32(ram, node + 0x8C)) {
            ahead(ram, rd32(ram, node + 0x8C));
            stage_object_update(ram, node, 0, {});
            if (ram[node + 0xA4] == 0)
                continue;
            wr32(ram, last + 0x88, node), wr32(ram, node + 0x88, 0);
            last = node;
            if (!unseen && plain_node(ram, node, view, *to) == ~0u)
                missed.push_back(node);
        }
        wr32(ram, root + 0xC4, last);
    }
};
T4R_THREAD_LOCAL BrokenBeside s_broken;

bool Beside::begin(std::span<u8> all) {
    ram = all, keeps = ahead, taken = false;
    for (u32 k = 0; k < 3; k++) {
        const u32 part = rd32(ram, 0x1B348D0 + 4 * k);
        roots[k] = part ? part + 0x90 : 0;
        if (part) {
            const u32 tail = rd32(ram, roots[k] + 0xC0) + 0x8C;
            tails[k] = rd32(ram, tail), wr32(ram, tail, 0);
            if (!(walks[k] = StageWalk::of(ram, roots[k])))
                return false;
        }
    }
    u32 all_of_them = 0;
    for (u32 k = 0; k < 3; k++)
        if (roots[k])
            walks[k]->begin(ram), all_of_them += walks[k]->size();
    // At most one piece of each list is smaller than `size`, so there are never too many.
    const u32 size = std::max(kLeast, (all_of_them / (kStagePieces - 3) + 4) & ~3u);
    n = 0;
    for (u32 k = 0; k < 3; k++)
        for (u32 from = 0; roots[k] && from < walks[k]->size(); from += size) {
            Piece& p = pieces[n++];
            p.list = k, p.from = from, p.to = std::min(from + size, walks[k]->size());
        }
    t4r::side().start(Side::kStage, n, [this](u32 k) { work(k); });
    return true;
}

void Beside::work(u32 number) {
    const ee::Chopping chopping; // as in draw_frame
    Piece& p = pieces[number];
    gs::ModelSink& sink = *out[number];
    PlainView view;
    sink.group(gs::ModelSink::kStage + number);
    p.first = p.last = 0, p.missed.clear(), p.kept.clear();
    const auto keep = [&](u32 node) {
        if (!keeps)
            return;
        p.kept.emplace_back().take(ram, node);
    };
    walks[p.list]->run(ram, p.from, p.to, [&](u32 node) {
        keep(node);
        stage_object_update(ram, node, 0, {}); // pass 0 asks for nothing
        if (ram[node + 0xA4] == 0)
            return;
        if (p.last)
            wr32(ram, p.last + 0x88, node);
        else
            p.first = node;
        wr32(ram, node + 0x88, 0);
        p.last = node;
        if (!unseen && plain_node(ram, node, view, sink) == ~0u)
            p.missed.push_back(node);
    }, keep);
}

void Beside::work_late() {
    const ee::Chopping chopping;
    gs::ModelSink& sink = *out[kStagePieces];
    PlainView view;
    sink.group(gs::ModelSink::kLate);
    late.seen.clear(), late.number.clear(), late.kept.clear();
    for (u32 node = rd32(ram, kLateRoot + 0x8C); node; node = rd32(ram, node + 0x8C)) {
        late.kept.emplace_back().take(ram, node);
        wr32(ram, node + 0x90, 0x1820E8); // always the same
        stage_object_update(ram, node, 0, {});
        if (ram[node + 0xA4] != 0)
            late.seen.push_back(node), late.number.push_back(plain_node(ram, node, view, sink));
    }
}

void Beside::begin_ahead(std::span<u8> all) {
    if (!to_ahead || off || never || going || exact_picture || !t4r::side().any() || !dispatch_unwatched() || rd32(all, 0x356C0C) != 0)
        return;
    ram = all;
    for (u32 k = 0; k < 3; k++)
        if (const u32 part = rd32(ram, 0x1B348D0 + 4 * k); part && !StageWalk::of(ram, part + 0x90))
            return;
    each_from([&](u8* p, u32 at, u32 size) { std::memcpy(p, ram.data() + at, size); });
    out = to_ahead, unseen = false, ahead = true;
    begin(ram);
    late.ready = late.shown = false;
    t4r::side().start(Side::kLate, 1, [this](u32) { work_late(); });
    made = stage_objects_made();
}

bool Beside::take(std::span<u8> all) {
    if (!ahead)
        return false;
    // The pieces are not waited for: they change nothing that is looked at here, and the frame needs them only at its end (draw_beside_over).
    bool same = all.data() == ram.data() && made == stage_objects_made() && !never;
    each_from([&](u8* p, u32 at, u32 size) { same = same && std::memcmp(p, ram.data() + at, size) == 0; });
    for (u32 k = 0; k < 3; k++) {
        const u32 part = rd32(ram, 0x1B348D0 + 4 * k);
        same = same && roots[k] == (part ? part + 0x90 : 0) && (!part || walks[k]->still(ram, roots[k]));
    }
    if (!same)
        return undo(), false;
    ahead = false, going = taken = late.ready = true;
    return true;
}

void Beside::undo() {
    t4r::side().over(Side::kStage), t4r::side().over(Side::kLate);
    for (const Kept& was : late.kept)
        was.back(ram);
    for (u32 k = 0; k < n; k++)
        for (const Kept& was : pieces[k].kept) // no object twice
            was.back(ram);
    for (u32 k = 0; k < 3; k++)
        if (roots[k])
            wr32(ram, rd32(ram, roots[k] + 0xC0) + 0x8C, tails[k]);
    ahead = false;
    stage_objects_again();
}

void Beside::link() {
    for (u32 k = 0; k < 3; k++) {
        if (!roots[k])
            continue;
        u32 last = roots[k];
        wr32(ram, last + 0x88, 0);
        for (u32 j = 0; j < n; j++)
            if (const Piece& p = pieces[j]; p.list == k && p.last)
                wr32(ram, last + 0x88, p.first), last = p.last;
        wr32(ram, roots[k] + 0xC4, last);
    }
}
} // namespace

const std::vector<u32>* stage_late(std::span<u8>, u32 root) {
    Beside::Late& late = s_beside.late;
    if (!std::exchange(late.ready, false))
        return nullptr;
    t4r::side().over(Side::kLate);
    if (root != Beside::kLateRoot)
        return nullptr;
    if (!s_unseen)
        s_beside.out[Beside::kStagePieces]->look_again();
    late.shown = true;
    return &late.seen;
}
bool stage_late_draw(std::span<u8> ram, u32 node) {
    const Beside::Late& late = s_beside.late;
    if (!late.shown || s_unseen || !s_models)
        return false;
    const auto at = std::find(late.seen.begin(), late.seen.end(), node);
    if (at == late.seen.end() || late.number[size_t(at - late.seen.begin())] == ~0u)
        return false;
    const u32 number = s_models->add_one_of(gs::ModelSink::kLate, late.number[size_t(at - late.seen.begin())]);
    return number != ~0u && (draw_model_mark(ram, number), true);
}

void draw_beside(gs::ModelSink* const* stage, gs::ModelSink* flocks, gs::ModelSink* broken) { s_beside.to = stage, s_flocks.to = flocks, s_broken.to = broken; }

void broken_start(std::span<u8> ram, u32 root) {
    BrokenBeside& it = s_broken;
    const u32 first = rd32(ram, root + 0x8C);
    if (!it.to || !s_beside.going || !s_models || exact_picture || first == 0 || !dispatch_unwatched())
        return;
    it.ram = ram, it.root = root, it.first = first, it.unseen = s_unseen, it.going = true, it.missed.clear();
    t4r::side().start(Side::kBroken, 1, [&it](u32) { it.work(); });
}
bool broken_draw(std::span<u8> ram) {
    if (s_broken.going)
        draw_model_mark(ram, s_models->add_group(gs::ModelSink::kBroken));
    return s_broken.going;
}

void stage_ahead_to(gs::ModelSink* const* stage) { s_beside.to_ahead = stage; }
void stage_ahead(std::span<u8> ram) { stage_ahead_drop(), s_beside.begin_ahead(ram); }
void stage_ahead_may() { s_beside.off = false; }
void stage_ahead_drop(bool useless) {
    s_beside.off |= useless;
    if (s_beside.going && s_beside.taken) // an object is about to change in the middle of the drawing: the pieces are of what it was
        t4r::side().over(Side::kStage);
    if (s_beside.ahead)
        s_beside.undo();
}

void draw_beside_over(std::span<u8> ram, StepCall call) {
    const auto rest = [&](const std::vector<u32>& missed) {
        for (const u32 node : missed) { // out of their order, in one frame: from the next on this thread does it all
            s_beside.never = true;
            NodeMatrices m = node_matrices(ram, call, node, 0, 0);
            draw_node(ram, call, node, m);
        }
    };
    if (std::exchange(s_beside.late.ready, false)) // nobody wanted it
        t4r::side().over(Side::kLate);
    s_beside.late.shown = false;
    if (std::exchange(s_flocks.going, false))
        t4r::side().over(Side::kFlocks), rest(s_flocks.missed);
    if (std::exchange(s_broken.going, false))
        t4r::side().over(Side::kBroken), rest(s_broken.missed);
    if (std::exchange(s_beside.going, false)) {
        t4r::side().over(Side::kStage), s_beside.link();
        for (u32 k = 0; s_beside.taken && k < s_beside.n; k++)
            if (s_unseen)
                s_beside.pieces[k].missed.clear();
            else
                s_beside.out[k]->look_again();
        for (u32 k = 0; k < s_beside.n; k++)
            rest(s_beside.pieces[k].missed);
    }
}

void draw_stage(std::span<u8> ram, StepCall call, u32 pass, u32 fighter, u32 sp) {
    const bool fresh = rd32(ram, 0x356C0C) != 0; // the textures have to go again
    bool beside = false;
    const bool early = pass == 0 && !fresh && s_beside.can(); // the moving textures of all parts come first: no part draws with another one's
    if (early) {
        for (u32 k = 0; k < 3; k++)
            if (rd32(ram, 0x1B348D0 + 4 * k))
                draw_moving_textures(ram, call, k, false);
        beside = s_beside.take(ram) || s_beside.start(ram);
    } else if (pass == 0) {
        stage_ahead_drop();
    }
    if (fresh && pass != 1 && s_models)
        s_models->textures_anew();
    for (u32 k = 0; k < 3; k++) {
        if (const u32 part = rd32(ram, 0x1B348D0 + 4 * k)) {
            if (pass != 1) {
                if (fresh && s_models)
                    list_textures(ram, part + 0x240);
                else if (fresh)
                    draw_send_tag(ram, part + 0x240);
                if (!early)
                    draw_moving_textures(ram, call, k, fresh);
            }
            const u32 root = part + 0xD0 * pass + 0x90;
            if (!beside)
                wr32(ram, rd32(ram, root + 0xC0) + 0x8C, 0);
            if (pass != 1)
                draw_model_state(ram, 0);
            if (beside) {
                for (u32 p = 0; p < s_beside.n; p++)
                    if (s_beside.pieces[p].list == k)
                        draw_model_mark(ram, s_models->add_group(gs::ModelSink::kStage + p));
            } else {
                draw_nodes(ram, call, root, pass, fighter, sp, true);
            }
        }
        if (k == 1 && pass != 1) {
            if (beside && s_flocks.to && s32(rd32(ram, 0x357994)) > 0)
                s_flocks.start(ram, {ram, call}), draw_model_mark(ram, s_models->add_group(gs::ModelSink::kFlocks));
            else
                draw_flocks(ram, call, sp);
        }
    }
    wr32(ram, 0x356C0C, 0);
}

} // namespace t4r::fight
