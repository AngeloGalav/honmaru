#include "fight/stage_fade.h"

#include <array>

#include "base/ee_float.h"
#include "base/ee_vec.h"

namespace t4r::fight {

namespace {
using Q = std::array<u32, 4>;

constexpr u32 kView = 0x2C66A0;      // view volume block: V at +0x00, P at +0x40 (camera.md §2)
constexpr u32 kProj = 0x2C66E0;
constexpr u32 kNear = kView + 0x1D0;
constexpr u32 kFar = kView + 0x1D4;
constexpr u32 kNoEase = 0x2C6880;    // u32: non-zero = no easing
constexpr u32 kScroll = 0x2C6884;    // f32: UV scroll scale
constexpr u32 kTable = 0x2C6890;     // fighter entries, 0x30 bytes each
constexpr u32 kTableEnd = 0x2C68F0;  // u32: end of the entries
constexpr u32 kCamPos = 0x1CC9780;   // camera slot 1 +0xD0
constexpr u32 kCamTarget = 0x1CC9790; // camera slot 1 +0xE0
constexpr u32 kSkipFades = 0x357988; // u32: non-zero = only the distance fade
constexpr u32 kFadeFloor = 0x355440, kEaseStep = 0x355444, kEaseLow = 0x355448;
constexpr u32 kOne = 0x3F800000, kZero = 0;

bool lt(u32 a, u32 b) { return ee::compare(a, b) < 0; }
bool le(u32 a, u32 b) { return ee::compare(a, b) <= 0; }
bool eq(u32 a, u32 b) { return ee::compare(a, b) == 0; }

Q load(ByteSpan ram, u32 a) { return read_le<Q>(ram, a); }
void store(std::span<u8> ram, u32 a, const Q& q) {
    write_le<Q>(ram, a, q);
}

// M · v for a matrix given as four rows: lane j = ((M0[j]·v.x + M1[j]·v.y) + M2[j]·v.z) + M3[j]·v.w.
Q xform(const std::array<Q, 4>& m, const Q& v) {
    Q r;
#if T4R_EE_VEC
    ee::v4::rows(m[0].data(), v.data(), r.data(), 1);
    return r;
#endif
    for (u32 j = 0; j < 4; j++) {
        u32 acc = ee::mul(m[0][j], v[0]);
        acc = ee::madd(acc, m[1][j], v[1]);
        acc = ee::madd(acc, m[2][j], v[2]);
        r[j] = ee::madd(acc, m[3][j], v[3]);
    }
    return r;
}
std::array<Q, 4> rows(ByteSpan ram, u32 a) { return {load(ram, a), load(ram, a + 16), load(ram, a + 32), load(ram, a + 48)}; }
// The object's rows each multiplied by M (the four products of the original's VU0 block).
std::array<Q, 4> times(const std::array<Q, 4>& m, const std::array<Q, 4>& obj) {
#if T4R_EE_VEC
    std::array<Q, 4> r;
    ee::v4::rows(m[0].data(), obj[0].data(), r[0].data(), 4);
    return r;
#endif
    return {xform(m, obj[0]), xform(m, obj[1]), xform(m, obj[2]), xform(m, obj[3])};
}

// ((a·x + b·y) + c·z) for the plane at p.
u32 plane(ByteSpan ram, u32 p, u32 x, u32 y, u32 z) {
    u32 acc = ee::mul(rd32(ram, p), x);
    acc = ee::madd(acc, rd32(ram, p + 4), y);
    return ee::madd(acc, rd32(ram, p + 8), z);
}

// stage_fade.md §2 step 4, with the plane pair at p1 / p2.
u32 sphere(ByteSpan ram, const Q& c, u32 r, u32 p1, u32 p2) {
    if (!le(rd32(ram, kNear), ee::add(c[2], r)))
        return 0;
    u32 x = c[0], y = c[1];
    if (lt(kZero, x))
        x = ee::neg(x);
    if (lt(kZero, y))
        y = ee::neg(y);
    const u32 a = plane(ram, p1, x, y, c[2]);
    const u32 b = plane(ram, p2, x, y, c[2]);
    if (le(r, a) && le(r, b))
        return 1;
    const u32 nr = ee::neg(r);
    if (lt(a, nr) || lt(b, nr))
        return 0;
    return 2;
}

// The original's 0x1D4988(a, b): the cosine between a and b in the XZ plane.
u32 cos_xz(const Q& a, const Q& b) {
    const u32 la = ee::madd(ee::mul(a[0], a[0]), a[2], a[2]);
    const u32 lb = ee::madd(ee::mul(b[0], b[0]), b[2], b[2]);
    const u32 n = ee::sqrt(ee::mul(la, lb));
    return ee::div(ee::madd(ee::mul(a[0], b[0]), a[2], b[2]), n);
}

// u / span when u <= span, else 1.0, after the sign flip the ranges share (§2 (a), (b), (f)).
u32 ramp(u32 u, u32 span) { return le(u, span) ? ee::div(u, span) : kOne; }

void scroll(std::span<u8> ram, u32 obj, u32 inst) {
    const u32 k = rd32(ram, kScroll);
    const u32 s = ee::add(rd32(ram, obj + 0x78), ee::mul(rd32(ram, inst + 0x94), k));
    wr32(ram, obj + 0x78, s);
    const u32 t = ee::add(rd32(ram, obj + 0x7C), ee::mul(rd32(ram, inst + 0x98), k));
    wr32(ram, obj + 0x7C, t);
    if (lt(s, kZero))
        wr32(ram, obj + 0x78, ee::add(s, kOne));
    u32 v = rd32(ram, obj + 0x7C);
    if (lt(v, kZero)) {
        v = ee::add(v, kOne);
        wr32(ram, obj + 0x7C, v);
    }
    const u32 u = rd32(ram, obj + 0x78);
    if (lt(kOne, u))
        wr32(ram, obj + 0x78, ee::sub(u, kOne));
    if (lt(kOne, v))
        wr32(ram, obj + 0x7C, ee::sub(v, kOne));
}

// §3: the occlusion fade.
u32 occlusion(std::span<u8> ram, u32 obj, u32 inst, const std::array<Q, 4>& obj_rows) {
    const u32 w = rd32(ram, inst + 0x74), tmin = rd32(ram, inst + 0x78);
    const Q pos = obj_rows[3], dir = obj_rows[2];
    const Q cam = load(ram, kCamPos);
    const u32 cs = ee::madd(ee::mul(ee::sub(cam[0], pos[0]), dir[0]), ee::sub(cam[2], pos[2]), dir[2]);
    const bool side = lt(cs, kZero);
    const std::array<Q, 4> pm = times(rows(ram, kProj), obj_rows);
    auto project = [&](u32 x) {
        Q p = xform(pm, Q{x, kZero, kZero, kOne});
        const u32 q = ee::div(kOne, p[3]);
        for (u32 i = 0; i < 3; i++)
            p[i] = ee::mul(p[i], q);
        return p;
    };
    const Q a = project(ee::neg(w)), b = project(w);
    u32 t = kOne;
    const u32 end = rd32(ram, kTableEnd);
    for (u32 e = kTable; e != end; e += 0x30) {
        const Q ep = load(ram, e);
        const u32 s = ee::madd(ee::mul(ee::sub(ep[0], pos[0]), dir[0]), ee::sub(ep[2], pos[2]), dir[2]);
        if (lt(s, kZero) == side)
            continue;
        const u32 ex = ee::from_int(s32(rd32(ram, e + 0x20)));
        u32 lo, hi;
        if (le(a[3], kZero)) {
            if (lt(b[0], ex))
                lo = b[0], hi = 0x45800000; // 4096.0
            else
                lo = kZero, hi = b[0];
        } else if (le(b[3], kZero)) {
            if (lt(a[0], ex))
                lo = a[0], hi = 0x45800000;
            else
                lo = kZero, hi = a[0];
        } else if (lt(a[0], b[0])) {
            lo = a[0], hi = b[0];
        } else {
            lo = b[0], hi = a[0];
        }
        const u32 band = ee::mul(ee::div(rd32(ram, kNear), rd32(ram, e + 0x18)), 0x43FA0000); // 500.0
        const u32 dl = ee::sub(ex, lo), dh = ee::sub(hi, ex);
        if (!lt(lo, ex) || !lt(ex, hi))
            continue;
        u32 t1 = kOne, t2 = kOne;
        if (lt(kZero, dl))
            t1 = ee::div(ee::sub(band, dl), band);
        if (lt(kZero, dh))
            t2 = ee::div(ee::sub(band, dh), band);
        if (lt(t1, t))
            t = t1;
        if (lt(t2, t))
            t = t2;
    }
    (void)obj;
    return lt(t, tmin) ? tmin : t;
}
} // namespace

void stage_object_update(std::span<u8> ram, u32 obj, s32 pass, const StageFadeHooks& hooks) {
    const u32 inst = rd32(ram, obj + 0x84);
    const u32 flags = rd32(ram, inst + 0x50);
    if (s32(s8(rd8(ram, obj + 0xA5))) != pass || rd8(ram, obj + 0xA6) == 0 || rd32(ram, obj + 0x98) == 0) {
        wr8(ram, obj + 0xA4, 0);
        return;
    }
    if (flags & 0x400)
        scroll(ram, obj, inst);
    const std::array<Q, 4> view = rows(ram, kView);
    const std::array<Q, 2> own{load(ram, obj + 0x50), load(ram, obj + 0x30)};
#if T4R_EE_VEC
    std::array<Q, 2> seen;
    ee::v4::rows(view[0].data(), own[0].data(), seen[0].data(), 2);
#else
    const std::array<Q, 2> seen{xform(view, own[0]), xform(view, own[1])};
#endif
    const Q c = seen[0];
    store(ram, obj + 0x60, c);
    store(ram, obj + 0x40, seen[1]);
    const u32 r = rd32(ram, obj + 0x70);
    u32 result = sphere(ram, c, r, kView + 0x150, kView + 0x180);
    if (result == 2)
        result = (flags & 2) ? sphere(ram, c, r, kView + 0x190, kView + 0x1C0) : 1;
    if (pass == 1) {
        if (hooks.pass1_test(ram, obj + 0x50, r) != 0)
            result = 0;
        wr8(ram, obj + 0xA4, u8(result));
        return;
    }
    if (result == 0) {
        wr8(ram, obj + 0xA4, 0);
        return;
    }
    const std::array<Q, 4> obj_rows = rows(ram, obj);
    const Q cam = load(ram, kCamPos);
    bool no_ease = rd32(ram, kNoEase) != 0;
    u32 t = kOne;
    if (flags & 0x100) { // (a) facing
        const Q tg = load(ram, kCamTarget);
        const Q d{ee::sub(cam[0], tg[0]), ee::sub(cam[1], tg[1]), ee::sub(cam[2], tg[2]), ee::sub(cam[3], tg[3])};
        u32 u = cos_xz(d, load(ram, obj + 0x20));
        u32 hi = rd32(ram, inst + 0x54), lo = rd32(ram, inst + 0x58);
        if (le(hi, lo)) {
            u = ee::neg(u);
            hi = ee::neg(hi);
            lo = ee::neg(lo);
        }
        t = ramp(ee::sub(u, lo), ee::sub(hi, lo));
    }
    bool to_distance = false;
    if (eq(t, kOne)) {
        if (rd32(ram, kSkipFades) != 0) {
            to_distance = true;
        } else {
            if (flags & 0x40) { // (b) depth of the object's ends
                const std::array<Q, 4> vm = times(view, obj_rows);
                const u32 h = rd32(ram, inst + 0x84);
                const u32 z1 = xform(vm, Q{ee::neg(h), kZero, kZero, kOne})[2];
                const u32 z2 = xform(vm, Q{h, kZero, kZero, kOne})[2];
                const u32 m = lt(z1, z2) ? z1 : z2;
                const u32 base = rd32(ram, inst + 0x80);
                u32 d = ee::sub(rd32(ram, inst + 0x7C), base), u;
                if (lt(d, kZero)) {
                    u = ee::neg(ee::sub(m, base));
                    d = ee::neg(d);
                } else {
                    u = ee::sub(m, base);
                }
                t = ramp(u, d);
            }
            if (flags & 0x20) // (c) occlusion
                t = occlusion(ram, obj, inst, obj_rows);
            if (eq(t, kOne)) {
                bool near_fighter = false;
                if (flags & 0x10) { // (d)
                    const Q pv = xform(view, obj_rows[3]);
                    const Q pp = xform(rows(ram, kProj), obj_rows[3]);
                    if (lt(pv[2], kZero)) {
                        near_fighter = true;
                    } else {
                        const u32 end = rd32(ram, kTableEnd);
                        // The same for each fighter: the original works both out again every time.
                        const u32 x = kTable != end ? ee::div(pp[0], pp[3]) : 0;
                        const u32 lim = kTable != end ? ee::mul(rd32(ram, inst + 0x70), ee::div(rd32(ram, kNear), pv[2])) : 0;
                        for (u32 e = kTable; e != end && !near_fighter; e += 0x30) {
                            u32 dx = ee::sub(x, ee::from_int(s32(rd32(ram, e + 0x20))));
                            if (lt(dx, kZero))
                                dx = ee::neg(dx);
                            near_fighter = lt(dx, lim);
                        }
                    }
                }
                if (near_fighter || (flags & 8)) { // (e) depth fade
                    const u32 z = ee::sub(rd32(ram, obj + 0x48), rd32(ram, inst + 0x68));
                    const u32 far = rd32(ram, kFar);
                    if (lt(z, far)) {
                        const u32 z0 = rd32(ram, inst + 0x64);
                        const u32 u = ee::sub(z, z0);
                        if (lt(u, kZero)) {
                            t = kZero;
                        } else {
                            t = ee::mul(ee::mul(u, ee::div(kOne, ee::sub(far, z0))), rd32(ram, inst + 0x6C));
                            if (lt(t, kZero))
                                t = kZero;
                        }
                    } else {
                        t = kOne;
                    }
                }
                to_distance = eq(t, kOne);
            }
        }
    }
    if (to_distance && (flags & 0x200)) { // (f) distance
        no_ease = true;
        const Q p = obj_rows[3];
        const u32 dx = ee::sub(cam[0], p[0]), dy = ee::sub(cam[1], p[1]), dz = ee::sub(cam[2], p[2]);
        const u32 dist = ee::sqrt(ee::madd(ee::madd(ee::mul(dx, dx), dy, dy), dz, dz));
        const u32 lo = rd32(ram, inst + 0x60);
        u32 d = ee::sub(rd32(ram, inst + 0x5C), lo), u;
        if (lt(d, kZero)) {
            u = ee::neg(ee::sub(dist, lo));
            d = ee::neg(d);
        } else {
            u = ee::sub(dist, lo);
        }
        t = ramp(u, d);
    }
    // (g) clamp
    if (lt(t, rd32(ram, kFadeFloor)))
        t = kZero;
    if (lt(kOne, t))
        t = kOne;
    // §4 easing
    if (no_ease) {
        wr32(ram, obj + 0x74, t);
    } else {
        const u32 old = rd32(ram, obj + 0x74), step = rd32(ram, kEaseStep);
        const u32 diff = ee::sub(old, t);
        if (lt(step, diff))
            wr32(ram, obj + 0x74, ee::sub(old, step));
        else if (lt(diff, rd32(ram, kEaseLow)))
            wr32(ram, obj + 0x74, ee::add(old, step));
        else
            wr32(ram, obj + 0x74, t);
    }
    if (eq(rd32(ram, obj + 0x74), kZero))
        result = 0;
    wr8(ram, obj + 0xA4, u8(result));
}

u32 view_sphere(ByteSpan ram, const u32* c, u32 r, u32 p1, u32 p2) { return sphere(ram, {c[0], c[1], c[2], c[3]}, r, p1, p2); }

} // namespace t4r::fight
