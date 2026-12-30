// The effects drawn over the scene (J8.6), ported from docs/specs/draw_pass.md §7.

#include "fight/draw_effects.h"

#include <cstddef>
#include <initializer_list>
#include <new>

#include "base/ee_float.h"
#include "fight/draw_fighters.h"
#include "fight/draw_nodes.h"
#include "fight/draw_pen.h"
#include "fight/layout2d.h"
#include "fight/real.h"
#include "fight/select_draw.h"

namespace t4r::fight {

namespace {

using namespace vec;
using ee::F;

constexpr u32 kOne = 0x3F800000;
constexpr u32 kCurve4 = 0x357360, kCurve5 = 0x357368; // {weights, points}: how many a frame a trail gains
constexpr u32 kThin = 0x1CE04B0, kDots = 0x1CE05B0;
constexpr u32 kSwords = 0x2D58D0, kSwordDots = 0x1CE15B0;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

s32 rs32(ByteSpan ram, u32 a) { return s32(rd32(ram, a)); }
u32 integer(F x) { return u32(ee::to_int(x)); }
s32 quotient(s32 a, s32 b) { // DIV's, also by nothing
    if (b == 0)
        return a >= 0 ? -1 : 1;
    return a == s32(0x80000000) && b == -1 ? a : a / b;
}

// fn @ 0x23B9B0(bank, frame, 1).
u64 effect_texture(std::span<u8> ram, u32 bank, u32 frame) {
    const u32 at = 0x1CDAFA0 + 16 * bank;
    return rd32(ram, at + 12) == 1 ? draw_texture(ram, rd32(ram, at + 4) + 0x40 * frame) : 0;
}

// fn @ 0x2455A0(curve, to, points): the new points along the last four.
template <u32 N> std::array<V4, N> curve(ByteSpan ram, u32 which, const Mat& points) {
    std::array<V4, N> r{};
    for (u32 k = rd32(ram, which + 4); k-- > 0;)
        if (k < N)
            r[k] = vec_mat(points, load(ram, rd32(ram, which) + 16 * k));
    return r;
}

void quad(std::span<u8> ram, const V4& a, const V4& b, const V4& c, const V4& d, const V4& ab, const V4& cd, u32 st, std::array<u32, 4> which) {
    const V4 p[4] = {a, b, c, d}, colour[4] = {ab, ab, cd, cd};
    V4 t[4];
    for (u32 k = 0; k < 4; k++)
        t[k] = load(ram, st + 16 * which[k]);
    draw_quad(ram, p, colour, t);
}

V4 dot_at(ByteSpan ram, u32 k) { return load(ram, kDots + 16 * k); }

// fn @ 0x2461F8: a square around a point.
void square(std::span<u8> ram, const V4& p, const V4& colour, u32 r, u32 nearer) {
    const u32 z = p.v[2] + nearer;
    quad(ram, {{p.v[0] - r, p.v[1] - r, z, 0}}, {{p.v[0] - r, p.v[1] + r, z, 0}}, {{p.v[0] + r, p.v[1] - r, z, 0}}, {{p.v[0] + r, p.v[1] + r, z, 0}}, colour, colour, 0x329530,
         {0, 1, 2, 3});
}

// fn @ 0x246030: the points at least 10 apart, and the last.
u32 thinned(std::span<u8> ram, u32 from, u32 n) {
    u32 count = 1;
    for (u32 at = 0; at < n - 1;) {
        u32 next = at + 1;
        for (u32 j = next; j < n; j++) {
            const V4 a = load(ram, from + 16 * j), b = load(ram, from + 16 * at);
            const u32 x = ee::sub(a.v[0], b.v[0]), y = ee::sub(a.v[1], b.v[1]), z = ee::sub(a.v[2], b.v[2]);
            if (lt(0x41200000, ee::sqrt(ee::madd(ee::madd(ee::mul(x, x), y, y), z, z)))) {
                store(ram, kThin + 16 * (count++ - 1), a);
                next = j + 1;
                break;
            }
        }
        at = next;
    }
    store(ram, kThin + 16 * (count - 1), load(ram, from + 16 * (n - 1)));
    return count;
}

// The triangles of one trail, for the painter in one go: strips of four corners as draw_quad has them, a triangle with a corner off the GS's plane left out.
struct Ribbon {
    struct Place {
        u32 x, y, z;
        bool off() const { return z >= 0xFFFF1 || x >= 0x10000 || y >= 0x10000; }
    };
    static constexpr u32 kMost = 15 * 2 * 6 + 6; // two squares a point, and one
    alignas(gs::FlatCorner) std::byte room[kMost * sizeof(gs::FlatCorner)]; // only what is put there is looked at
    u32 n = 0;
    std::span<const gs::FlatCorner> corners() const { return {std::launder(reinterpret_cast<const gs::FlatCorner*>(room)), n}; }

    static u32 rgba(const V4& c) { return (c.v[0] & 0xFF) | (c.v[1] & 0xFF) << 8 | (c.v[2] & 0xFF) << 16 | (c.v[3] & 0xFF) << 24; }
    static void st(ByteSpan ram, u32 at, float* to) {
        for (u32 k = 0; k < 3; k++)
            to[k] = ee::to_host(rd32(ram, at + 4 * k));
    }
    void quad(const Place* p, u32 ab, u32 cd, const float (*const* t)[3]) {
        if (p[1].off() || p[2].off())
            return;
        const auto put = [&](u32 k) { new (room + n++ * sizeof(gs::FlatCorner)) gs::FlatCorner{s32(p[k].x), s32(p[k].y), p[k].z >> 4 & 0xFFFFFF, k < 2 ? ab : cd, (*t[k])[0], (*t[k])[1], (*t[k])[2]}; };
        if (!p[0].off())
            put(0), put(1), put(2);
        if (!p[3].off())
            put(1), put(2), put(3);
    }
};

// What draw_trail draws, in ordinary floats: only the picture takes it. False: it has to go the other way.
bool trail_quick(std::span<u8> ram, u32 camera, u32 look, u32 from_at, bool shown, u64 tex0) {
    // As `thinned` has it: a point more than 10 from the one looked from is kept, and the one after it is looked from next.
    const u8* const path = ram.subspan(from_at, 256).data();
    float at[16][4];
    for (u32 k = 0; k < 16; k++)
        Real4::ram(path + 16 * k).to(at[k]);
    u32 n = 0;
    const auto keep = [&](u32 j) { std::memcpy(ram.data() + kThin + 16 * n++, path + 16 * j, 16); };
    for (u32 a = 0; a < 15;) {
        u32 next = a + 1;
        for (u32 j = next; j < 16; j++) {
            const float x = at[j][0] - at[a][0], y = at[j][1] - at[a][1], z = at[j][2] - at[a][2];
            if (x * x + y * y + z * z > 100.0f) {
                keep(j), next = j + 1;
                break;
            }
        }
        a = next;
    }
    keep(15);
    const Rows4 seen = Rows4::ram(ram, camera);
    struct Dot {
        s32 x, y, z, w;
    } dot[17];
    for (u32 k = 0; k < n; k++) {
        float p[4];
        moved(seen.r, Real4::ram(ram.data() + kThin + 16 * k)).to(p);
        const Real by = Real{1} / Real{p[3]};
        dot[k] = {fixed(Real{p[0]} * by, 16), fixed(Real{p[1]} * by, 16), fixed(Real{p[2]} * by, 16), fixed(Real{p[3]}, 16)};
    }
    std::memcpy(ram.data() + kDots, dot, 16 * n);
    if (!shown)
        return true;
    std::memcpy(&dot[n], ram.data() + kDots + 16 * n, 16); // the last looks at one more, whatever is there

    draw_register(ram, 0x43, 0x48);
    draw_register(ram, 7, tex0);
    Ribbon to_draw;
    float around_st[4][3], along_st[6][3];
    for (u32 k = 0; k < 4; k++)
        Ribbon::st(ram, 0x329530 + 16 * k, around_st[k]);
    for (u32 k = 0; k < 6; k++)
        Ribbon::st(ram, 0x329570 + 16 * k, along_st[k]);
    const float(*const square_st[4])[3] = {&around_st[0], &around_st[1], &around_st[2], &around_st[3]};
    const float(*const first_st[4])[3] = {&along_st[0], &along_st[1], &along_st[4], &along_st[5]};
    const float(*const last_st[4])[3] = {&along_st[4], &along_st[5], &along_st[2], &along_st[3]};
    const float(*const mid_st[4])[3] = {&along_st[4], &along_st[5], &along_st[4], &along_st[5]};

    const s32 size = s32(rd32(ram, look + 0x20) << 15), begin = rs32(ram, look + 0x2C);
    const u32 nearer = rd32(ram, look + 0x24);
    const u32 step = u32(fixed(Real{float(rs32(ram, look + 0x30) - begin)} / Real{float(n) - 1.0f}, 1));
    const float dim = ee::to_host(rd32(ram, 0x355A6C)), fade = ee::to_host(rd32(ram, 0x355A68));
    const auto square = [&](const Dot& at, u32 colour, u32 r) {
        const u32 x = u32(at.x), y = u32(at.y), z = u32(at.z) + nearer;
        const Ribbon::Place p[4] = {{x - r, y - r, z}, {x - r, y + r, z}, {x + r, y - r, z}, {x + r, y + r, z}};
        to_draw.quad(p, colour, colour, square_st);
    };
    const auto wide = [&](u32 j) { return Real{float(quotient(size, dot[j].w))}; };
    struct Way { // from one to the next, and one by its length
        Real x, y, by;
        s32 square; // of its length, as the console's integers have it
    };
    const auto way = [&](u32 a) {
        const u32 x = u32(dot[a + 1].x) - u32(dot[a].x), y = u32(dot[a + 1].y) - u32(dot[a].y);
        const Real fx{float(s32(x))}, fy{float(s32(y))};
        return Way{fx, fy, Real{1} / sqrt(fx * fx + fy * fy), s32(x * x + y * y)};
    };
    V4 colour = load(ram, look + 0x10);
    Real r = wide(0);
    if (n < 5)
        square(dot[n - 1], Ribbon::rgba(colour), u32(fixed(r, 1)));
    const u32 plain = Ribbon::rgba({{colour.v[0], colour.v[1], colour.v[2], 0}});
    const auto shade = [&](u32 a) { return plain | (a & 0xFF) << 24; };
    const auto times = [&](u32 a, float by) { return u32(fixed(Real{float(s32(a))} * Real{by}, 1)); };
    u32 from, to = u32(begin);
    Way here = way(0);
    u32 ox = u32(fixed(here.y * (r * here.by), 1)), oy = u32(fixed(-here.x * (r * here.by), 1));
    bool first = true;
    for (u32 j = 1; j < n; j++) {
        const Dot &a = dot[j - 1], &b = dot[j];
        const bool end = j == n - 1;
        const Way next = way(j);
        r = wide(j);
        from = to;
        const Real x = here.y * here.by + next.y * next.by, y = -(here.x * here.by) - next.x * next.by, by = Real{1} / sqrt(x * x + y * y), around = r * r;
        const u32 px = u32(fixed(r * (x * by), 1)), py = u32(fixed(r * (y * by), 1)), za = u32(a.z) + nearer, zb = u32(b.z) + nearer;
        const u32 ax = u32(a.x), ay = u32(a.y), bx = u32(b.x), y1 = u32(b.y);
        const Ribbon::Place p[4] = {{ax + ox, ay + oy, za}, {ax - ox, ay - oy, za}, {bx + px, y1 + py, zb}, {bx - px, y1 - py, zb}};
        ox = px, oy = py;
        to += step;
        if (!(around < Real{float(here.square)})) { // the points are too close for a ribbon
            const u32 c = shade(times(from, dim)), half = u32(fixed(r, 1));
            first = true;
            square(a, c, half), square(b, c, half);
        } else if (first) {
            to_draw.quad(p, shade(from), shade(to), first_st);
            first = false;
        } else if (end || Real{float(next.square)} < around) {
            from = times(from, fade), to = times(to, fade);
            to_draw.quad(p, shade(from), shade(to), last_st);
        } else {
            to_draw.quad(p, shade(from), shade(to), mid_st);
        }
        here = next;
    }
    if (!pen_triangles(ram, 0x25C, to_draw.corners()))
        return false;
    draw_flush(ram);
    return true;
}

} // namespace

void trails_state(std::span<u8> ram, StepCall call, u32 trails, u32 fighter) {
    const u32 was = rd32(ram, trails), shown = rd32(ram, trails + 0x18);
    const bool hitting = rd16(ram, fighter + 0x2C8) != 0;
    if (ram[fighter + 0x19B] == 0) {
        wr32(ram, trails + 0x18, 0);
    } else {
        const u32 who = u16(rd16(ram, fighter + 0x48) - 0x10); // the character
        if (who == 0x38 || who == 0x39) {
            wr32(ram, trails + 0x18, 1);
            wr32(ram, trails, hitting ? 4 : 2);
        } else {
            wr32(ram, trails + 0x18, who == 0 || who == 1 || who == 12 || who == 13 || who == 29 || hitting);
        }
    }
    if (rd32(ram, rd32(ram, fighter + 0xC0) + 0x28) & 0x20)
        wr32(ram, trails + 0x1C, 1);
    if ((rd32(ram, trails + 0x18) != 0 && shown == 0) || Out{ram, call}(0x216FE0) != 0 || rd32(ram, trails) != was)
        wr32(ram, trails + 0x1C, 1);
}

void draw_trails(std::span<u8> ram, StepCall call, u32 fighter) {
    const u32 trails = 0x2D5530 + 0x54 * u32(s32(s16(rd16(ram, fighter + 0x3C))));
    trails_state(ram, call, trails, fighter);
    const s32 n = rs32(ram, trails);
    for (s32 k = 0; k < n; k++)
        draw_trail(ram, call, trails, u32(k));
    wr32(ram, trails + 0x20, 0);
    wr32(ram, trails + 0x1C, 0);
}

void draw_trail(std::span<u8> ram, StepCall call, u32 trails, u32 k) {
    if (rd32(ram, trails + 0x14) == 0 || rd32(ram, trails + 0x18) == 0)
        return;
    const Out out{ram, call};
    const u32 look = 0x2D4F30 + 0x40 * rd32(ram, trails + 0x24 + 4 * k), bone = rd32(ram, trails + 0x3C + 4 * k);
    const u32 path = rd32(ram, trails + 8) + 0x100 * k, last = rd32(ram, trails + 12) + 0x40 * k;
    if (out(0x197A48) != 0 || rd32(ram, trails + 0x20) != 0) {
        const bool anew = rd32(ram, trails + 0x1C) != 0;
        const V4 at = vec_mat(load_m(ram, bone + 0x40), load(ram, look));
        Mat m = load_m(ram, last);
        m = {m[1], m[2], m[3], at};
        if (anew)
            m = {at, at, at, at};
        store_m(ram, last, m);
        for (u32 j = 0; j < 12; j++)
            store(ram, path + 16 * j, load(ram, path + 16 * (j + 4)));
        const auto fresh = curve<4>(ram, kCurve4, m);
        for (u32 j = 0; j < 4; j++)
            store(ram, path + 16 * (12 + j), fresh[j]);
        if (anew)
            for (u32 j = 0; j < 12; j++)
                store(ram, path + 16 * j, fresh[0]);
    }
    const u64 tex0 = effect_texture(ram, rd32(ram, look + 0x28), 0);
    const u32 points = s32(k) < rs32(ram, trails + 4) ? path : 0, camera = out(0x216670, {0});
    if (!exact_picture && (draw_models() || draw_unseen()) && trail_quick(ram, camera, look, points, !draw_unseen(), tex0))
        return;
    const u32 n = thinned(ram, points, 16);
    mat_project_to(ram, kDots, camera, kThin, s32(n), false);
    if (draw_unseen()) // the rest is only drawn
        return;
    draw_register(ram, 0x43, 0x48);
    draw_register(ram, 7, tex0);

    const s32 size = s32(rd32(ram, look + 0x20) << 15), begin = rs32(ram, look + 0x2C);
    const u32 nearer = rd32(ram, look + 0x24);
    const u32 step = integer(ee::int_to_f(rs32(ram, look + 0x30) - begin) / (ee::int_to_f(s32(n)) - F::raw(kOne)));
    const auto between = [&](u32 a, u32 b, u32 c) { return ee::int_to_f(s32(dot_at(ram, b).v[c] - dot_at(ram, a).v[c])); };
    const auto wide = [&](u32 j) { return ee::int_to_f(quotient(size, s32(dot_at(ram, j).v[3]))); };
    V4 from = load(ram, look + 0x10), to;
    F r = wide(0);
    if (n < 5)
        square(ram, dot_at(ram, n - 1), from, integer(r), nearer);
    from.v[3] = u32(begin), to = from;
    const F dx = between(0, 1, 0), dy = between(0, 1, 1);
    const F f = F::raw(ee::rsqrt(r.bits, ee::madd(ee::mul(dx.bits, dx.bits), dy.bits, dy.bits)));
    u32 ox = integer(dy * f), oy = integer(F::raw(ee::neg(dx.bits)) * f);
    bool first = true;
    for (u32 j = 1; j < n; j++) {
        const V4 a = dot_at(ram, j - 1), b = dot_at(ram, j), c = dot_at(ram, j + 1);
        r = wide(j);
        from.v[3] = to.v[3];
        const bool end = j == n - 1;
        const auto length = [](u32 x, u32 y) { return ee::int_to_f(s32(x * x + y * y)); };
        const F here = length(b.v[0] - a.v[0], b.v[1] - a.v[1]), ahead = end ? F::raw(0) : length(c.v[0] - b.v[0], c.v[1] - b.v[1]);
        // fn @ 0x246198: across the bend
        u32 side[2];
        {
            const u32 x0 = between(j - 1, j, 0).bits, y0 = between(j - 1, j, 1).bits, x1 = between(j, j + 1, 0).bits, y1 = between(j, j + 1, 1).bits;
            const u32 q0 = ee::rsqrt(kOne, ee::madd(ee::mul(x0, x0), y0, y0)), q1 = ee::rsqrt(kOne, ee::madd(ee::mul(x1, x1), y1, y1));
            const u32 x = ee::add(ee::mul(y0, q0), ee::mul(y1, q1)), y = ee::add(ee::neg(ee::mul(x0, q0)), ee::neg(ee::mul(x1, q1)));
            const u32 q = ee::rsqrt(kOne, ee::madd(ee::mul(x, x), y, y));
            side[0] = ee::mul(x, q), side[1] = ee::mul(y, q);
        }
        const F around = r * r;
        const u32 px = integer(r * F::raw(side[0])), py = integer(r * F::raw(side[1]));
        const u32 za = a.v[2] + nearer, zb = b.v[2] + nearer;
        const V4 p[4] = {{{a.v[0] + ox, a.v[1] + oy, za, 0}}, {{a.v[0] - ox, a.v[1] - oy, za, 0}}, {{b.v[0] + px, b.v[1] + py, zb, 0}}, {{b.v[0] - px, b.v[1] - py, zb, 0}}};
        ox = px, oy = py;
        to.v[3] += step;
        if (!(around < here)) { // the points are too close for a ribbon
            V4 colour = from;
            colour.v[3] = integer(ee::int_to_f(s32(from.v[3])) * F::raw(rd32(ram, 0x355A6C)));
            first = true;
            square(ram, a, colour, integer(r), nearer);
            square(ram, b, colour, integer(r), nearer);
        } else if (first) {
            quad(ram, p[0], p[1], p[2], p[3], from, to, 0x329570, {0, 1, 4, 5});
            first = false;
        } else if (end || ahead < around) {
            const F fade = F::raw(rd32(ram, 0x355A68));
            from.v[3] = integer(ee::int_to_f(s32(from.v[3])) * fade);
            to.v[3] = integer(ee::int_to_f(s32(to.v[3])) * fade);
            quad(ram, p[0], p[1], p[2], p[3], from, to, 0x329570, {4, 5, 2, 3});
        } else {
            quad(ram, p[0], p[1], p[2], p[3], from, to, 0x329570, {4, 5, 4, 5});
        }
    }
    draw_flush(ram);
}

// The sword's trail: 75 rows of three points between its three bones, then the blade's shine.

namespace {

void sword_newest(std::span<u8> ram, u32 sword, bool anew) {
    for (u32 j = 0; j < 3; j++) {
        const u32 last = sword + 0xE40 + 0x40 * j;
        const V4 at = load(ram, rd32(ram, sword + 0xF08 - 4 * j) + 0x70);
        Mat m = load_m(ram, last);
        m = anew ? Mat{at, at, at, at} : Mat{m[1], m[2], m[3], at};
        store_m(ram, last, m);
        const auto fresh = curve<5>(ram, kCurve5, m);
        if (!anew)
            for (u32 k = 0; k < 70; k++)
                store(ram, sword + 0x30 + 0x30 * k + 16 * j, load(ram, sword + 0x30 + 0x30 * (k + 5) + 16 * j));
        for (u32 k = 0; k < 5; k++)
            store(ram, sword + 0xD50 + 0x30 * k + 16 * j, fresh[k]);
        if (anew)
            for (u32 k = 0; k < 70; k++)
                store(ram, sword + 0x30 + 0x30 * k + 16 * j, fresh[0]);
    }
}

// fn @ 0x247A50: one side of the blade, while it faces the camera enough.
void sword_shine(std::span<u8> ram, const Out& out, u32 sword, F facing, u32 side, const V4& colour) {
    const u32 look = kSwords + 0xE0 + 800 * rd32(ram, sword + 0x14) + 0x120 * side;
    if (F::raw(ee::abs(facing.bits)) < F::raw(rd32(ram, look)))
        return;
    draw_register(ram, 9, 0x1000008000A);
    draw_register(ram, 7, rd64(ram, sword + 0xF10));
    const u32 bones[4] = {rd32(ram, sword + 0xF08), rd32(ram, sword + 0xF04), rd32(ram, sword + 0xF04), rd32(ram, sword + 0xF00)};
    const Mat camera = load_m(ram, out(0x216670, {0}));
    V4 p[8];
    for (u32 k = 0; k < 8; k++) {
        V4 v = vec_mat(mat_mul(load_m(ram, bones[k / 2] + 0x40), camera), load(ram, look + 0x20 + 16 * k));
        const u32 q = ee::div(kOne, v.v[3]);
        v.v[2] = ee::add(v.v[2], rd32(ram, 0x355A70));
        for (u32 j = 0; j < 3; j++)
            p[k].v[j] = u32(ee::fast::to_int(ee::mul(ee::mul(v.v[j], q), 0x41800000)));
        p[k].v[3] = 0;
    }
    for (u32 k = 0; k < 6; k += 2)
        quad(ram, p[k], p[k + 1], p[k + 2], p[k + 3], colour, colour, look + 0xA0, {k, k + 1, k + 2, k + 3});
}

} // namespace

void draw_sword_trail(std::span<u8> ram, StepCall call, u32 fighter) {
    const Out out{ram, call};
    const u32 sword = 0x1CE3220 + 0xF20 * u32(s32(s16(rd16(ram, fighter + 0x3C))));
    if (rd32(ram, sword) == 0)
        return;
    const auto moves = [&] { return (out(0x197A48) != 0 && rd32(ram, rd32(ram, 0x2DFBBC) + 0x20) != 0) || rd32(ram, sword + 0x10) != 0; };
    if (rd32(ram, sword + 12) != 0 || out(0x216FE0) != 0) {
        if (moves())
            sword_newest(ram, sword, true);
        wr32(ram, sword + 12, 0);
    }
    wr64(ram, sword + 0xF10, effect_texture(ram, 0x1B, 0));
    const u32 kind = rd32(ram, sword + 0x14), looks = kSwords + 800 * kind, look = looks + 0x70 * rd32(ram, sword + 0x18);
    if (rd32(ram, sword + 8) != 0) {
        draw_register(ram, 0x43, 0x44);
        if (moves())
            sword_newest(ram, sword, false);
        const u32 camera = out(0x216670, {0}); // fn @ 0x247160
        const Rows4 seen = Rows4::ram(ram, camera);
        for (u32 k = 0; !exact_picture && k < 225; k++) { // the same as below in ordinary floats: only the strips take these places
            float p[4];
            moved(seen.r, Real4::ram(ram.subspan(sword + 0x30 + 0x10 * k, 16).data())).to(p);
            const Real by = Real{1} / Real{p[3]};
            const u32 to = kSwordDots + 0x60 * (k / 3) + 16 * (k % 3), st = to + 0x30;
            s32 at[3];
            for (u32 j = 0; j < 3; j++)
                wr32(ram, to + 4 * j, u32(at[j] = fixed(Real{p[j]} * by, 16)));
            wr32(ram, to + 12, 0);
            wr32(ram, st, Real{float(at[0]) * 0x1p-14f - 1.6875f}.bits()), wr32(ram, st + 4, Real{float(at[1]) * 0x1p-14f - 1.78125f}.bits()), wr32(ram, st + 8, kOne);
        }
        for (u32 k = 0; exact_picture && k < 75; k++) {
            const u32 to = kSwordDots + 0x60 * k;
            mat_project_to(ram, to, camera, sword + 0x30 + 0x30 * k, 3, false);
            for (u32 j = 0; j < 3; j++) { // the picture behind, seen through it
                const u32 p = to + 16 * j, st = to + 0x30 + 16 * j;
                wr32(ram, p + 12, 0);
                wr32(ram, st + 8, kOne);
                wr32(ram, st, (ee::int_to_f(rs32(ram, p)) * F::raw(0x38800000) - F::raw(0x3FD80000)).bits);
                wr32(ram, st + 4, (ee::int_to_f(rs32(ram, p + 4)) * F::raw(0x38800000) - F::raw(0x3FE40000)).bits);
            }
        }
        draw_register(ram, 9, 0x6FC009FC00A); // fn @ 0x2472A0
        draw_register(ram, 7, u64(out(0x214308, {0}) | 0x28128000) | 0x280000000);
        u32 shows = 75;
        for (u32 k = 73; k-- > 0;) {
            for (u32 j = 1; j <= 3; j++)
                wr32(ram, look + 0x10 * j + 12, shows);
            shows--;
            for (u32 j = 4; j <= 6; j++)
                wr32(ram, look + 0x10 * j + 12, shows);
            const u32 at = kSwordDots + 0x60 * k;
            const auto strip = [&](u32 j, u32 c0, u32 c1, u32 c2, u32 c3) {
                const V4 p[4] = {load(ram, at + 0xC0 + 16 * j), load(ram, at + 0xD0 + 16 * j), load(ram, at + 0x60 + 16 * j), load(ram, at + 0x70 + 16 * j)};
                const V4 c[4] = {load(ram, look + c0), load(ram, look + c1), load(ram, look + c2), load(ram, look + c3)};
                const V4 t[4] = {load(ram, at + 0x90 + 16 * j), load(ram, at + 0xA0 + 16 * j), load(ram, at + 0x30 + 16 * j), load(ram, at + 0x40 + 16 * j)};
                draw_quad(ram, p, c, t);
            };
            strip(0, 0x30, 0x20, 0x60, 0x50);
            strip(1, 0x20, 0x10, 0x50, 0x40);
        }
    }
    if (rd32(ram, sword + 4) != 0) {
        draw_register(ram, 0x43, 0x44);
        draw_register(ram, 9, 0x1000008000A); // fn @ 0x247848
        draw_register(ram, 7, rd64(ram, sword + 0xF10));
        Mat m = mat_mul(load_m(ram, rd32(ram, sword + 0xF04) + 0x40), load_m(ram, out(0x216640, {0})));
        m[3] = {{0, 0, 0, kOne}};
        V4 colour = load(ram, look);
        if (rd32(ram, sword + 0x20) != 0) {
            const F t = ee::int_to_f(rs32(ram, sword + 0x20)) / F::raw(0x41F00000), rest = F::raw(kOne) - t;
            const u32 other = looks + 0x70 * rd32(ram, sword + 0x1C);
            for (u32 k = 0; k < 4; k++)
                colour.v[k] = integer(ee::int_to_f(rs32(ram, other + 4 * k)) * t + ee::int_to_f(s32(colour.v[k])) * rest);
        }
        for (u32 side = 0; side < 2; side++)
            sword_shine(ram, out, sword, F::raw(ee::neg(vec_mat(m, load(ram, looks + 0xF0 + 0x120 * side)).v[2])), side, colour);
    }
    draw_flush(ram);
    wr32(ram, sword + 0x10, 0);
}

// Rings, grid and glow.

void draw_rings(std::span<u8> ram, StepCall call, u32 sp) {
    u32 e = rd32(ram, 0x357384);
    wr32(ram, 0x357384, 0);
    for (; e; e = rd32(ram, e + 12))
        draw_ring(ram, call, e + 0x20, sp);
}

void draw_ring(std::span<u8> ram, StepCall call, u32 ring, u32 sp) {
    const Out out{ram, call};
    const F share = F::raw(rd32(ram, ring + 0x70) ? rd32(ram, 0x3557F8) : kOne);
    const u32 view = out(0x216640, {0}), lens = out(0x216658, {0});
    out(0x235610, {view, lens});
    const u32 m = sp + 0x10, scale = sp + 0x50;
    const auto still = [&] {
        store_m(ram, m, identity());
        store(ram, m + 0x30, load(ram, ring));
    };
    const s32 n = rs32(ram, ring + 0x30);
    u32 list = rd32(ram, ring + 0x34);
    if (n < 0) {
        still();
        out(0x2367E8, {list, m});
        return;
    }
    for (s32 left = n; left > 0; left--, list += 4) {
        if (left == 1) {
            still();
            out(0x2367E8, {rd32(ram, ring + 0x34), m});
            out(0x2367C8, {rd32(ram, list), m}, {rd32(ram, ring + 0x44)});
        } else if (left == 2 || left == 3) {
            const u32 size = rd32(ram, ring + (left == 2 ? 0x6C : 0x58));
            store(ram, scale, {{size, size, size, 0}});
            out(0x1D6668, {m, ring + (left == 2 ? 0x10 : 0x20), ring});
            out(0x1D6A08, {m, m, scale});
            out(0x2367C8, {rd32(ram, list), m}, {(F::raw(rd32(ram, ring + (left == 2 ? 0x68 : 0x54))) * share).bits});
        }
    }
}

void draw_grid(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kPicture = 0x3579A0, kShown = 0x3579A8, kWanted = 0x3579AC;
    if (rd32(ram, kShown) != rd32(ram, kWanted))
        wr32(ram, kShown, rd32(ram, kWanted));
    wr32(ram, kWanted, 0);
    if (rd32(ram, kShown) == 0)
        return;
    out(0x24DE38);
    const u32 picture = rd32(ram, kPicture);
    draw_picture(ram, picture, out(0x2142D0, {14}));
    draw_register(ram, 0x3F, 0);
    draw_register(ram, 9, 0x1000010000A);
    draw_register(ram, 7, rd64(ram, picture + 0x18));
    draw_register(ram, 0x48, 0x5180B);
    draw_register(ram, 0x43, 0x44);
    const V4 between = add3(load(ram, rd32(ram, 0x2A9420) + 0xE40), load(ram, rd32(ram, 0x2A9424) + 0xE40));
    const auto whole = [&](u32 k) { return (ee::int_to_f(ee::to_int(F::raw(ee::mul(between.v[k], 0x3F000000))) / 1000) * F::raw(0x447A0000)).bits; };
    Mat m = identity();
    m[3] = {{whole(0), 0, whole(2), kOne}};
    m = mat_mul(m, load_m(ram, out(0x216670, {0})));
    const F reach = F::raw(rd32(ram, 0x355454));
    for (s32 x = -15; x < 15; x++)
        for (s32 z = -15; z < 15; z++) { // fn @ 0x20D878
            static constexpr u32 kAt[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
            V4 p[4], c[4], t[4];
            for (u32 k = 0; k < 4; k++) {
                const F px = ee::int_to_f(1000 * (x + s32(kAt[k][0]))), pz = ee::int_to_f(1000 * (z + s32(kAt[k][1])));
                const V4 v = vec_mat(m, {{px.bits, 0, pz.bits, kOne}});
                const u32 q = ee::div(kOne, v.v[3]);
                for (u32 j = 0; j < 3; j++)
                    p[k].v[j] = u32(ee::fast::to_int(ee::mul(ee::mul(v.v[j], q), 0x41800000)));
                p[k].v[3] = 0;
                t[k] = scale4(load(ram, 0x312610 + 16 * k), q);
                V4 colour = load(ram, 0x3125D0 + 16 * k);
                const F far = F::raw(ee::sqrt(ee::madd(ee::mul(px.bits, px.bits), pz.bits, pz.bits)));
                colour.v[3] = (F::raw(colour.v[3]) * (F::raw(kOne) - far / reach)).bits;
                for (u32 j = 0; j < 4; j++)
                    c[k].v[j] = u32(ee::fast::to_int(ee::max(ee::min(colour.v[j], 0x437F0000), 0)));
            }
            const V4 pp[4] = {p[0], p[1], p[3], p[2]}, cc[4] = {c[0], c[1], c[3], c[2]}, tt[4] = {t[0], t[1], t[3], t[2]};
            draw_quad(ram, pp, cc, tt);
        }
    draw_flush(ram);
}

// Whether the stage's screen, which draw_ground_light fills with the picture kept at the last frame's end, is in the view or not far beside it: the
// view is taken so many times as wide and high, for the camera moves until the next frame. Only while a round is fought (state 5): elsewhere it jumps.
static bool screen_near(ByteSpan ram, const Out& out) {
    constexpr float kWider = 2.5f;
    const vec::Mat m = vec::load_m(ram, out(0x216670, {0}));
    u32 beside = 15;
    for (u32 k = 0; k < 4; k++) {
        const vec::V4 p = vec::vec_mat(m, vec::load(ram, 0x1B349D0 + 16 * k));
        const float w = ee::to_host(p.v[3]), x = ee::to_host(p.v[0]) - 2048 * w, y = ee::to_host(p.v[1]) - 2048 * w, right = 320 * kWider * w, low = 224 * kWider * w;
        beside &= u32(x < -right) | u32(x > right) << 1 | u32(y < -low) << 2 | u32(y > low) << 3;
    }
    return beside == 0;
}

void draw_glow(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x215E50, {8}) == 0 || out(0x215590) == 0)
        return;
    constexpr u32 kSide = 0x200, kPacket = 0x2D7E50; // fn @ 0x250E50(buffer, 0x200, 0x200)
    const u64 low = 0x800 - kSide / 2, high = 0x800 + kSide / 2;
    wr64(ram, kPacket + 0x20, u64(out(0x214308, {6})) | u64(kSide >> 6) << 16);
    wr64(ram, kPacket + 0x10, u64(out(0x214308, {2})) | 0x13A000000);
    wr64(ram, kPacket + 0x50, u64(kSide) << 16 | u64(kSide) << 48);
    wr64(ram, kPacket + 0x30, low << 4 | low << 36);
    wr64(ram, kPacket + 0x90, u64(out(0x2142D0, {0})) | 0x668028000);
    wr64(ram, kPacket + 0xC0, low << 4 | low << 36);
    wr64(ram, kPacket + 0xF0, high << 4 | high << 36);
    draw_model_state(ram, 0);
    if (gs::ModelSink* const to = draw_models()) {
        if (!to->keeps_unseen() && out(0x1BB590) == 5 && !screen_near(ram, out))
            return;
        draw_model_mark(ram, to->add_keep(out(0x214308, {6})));
        return;
    }
    Packet().ref(kPacket, 16, 0x10000000, 0x50000010).send(ram);
}

} // namespace t4r::fight
