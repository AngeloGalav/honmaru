#include "fight/body.h"

#include "base/ee_float.h"
#include "fight/stage.h"
#include "sdk/atan2.h"
#include "sdk/trig.h"

#include <array>

namespace t4r::fight {

namespace {

constexpr u32 kState = 0x1CE6630;   // per side 0x310, per bone 0x70
constexpr u32 kRecord = 0x1CE6DA0;  // per side 0x54, per bone 0xC: {flags, floor, ceiling}
constexpr u32 kNearFloor = 0x1CE6D60, kNearCeiling = 0x1CE6D80; // per side 16 bytes, a bit per bone
constexpr u32 kHoldDist2 = 0x357408, kHoldTol = 0x357404;        // f32, set by 0x187808
constexpr u32 kSpringIn = 0xBE99999A;  // -0.3
constexpr u32 kSpringOut = 0x3ECCCCCD; // 0.4 (both pushes)
constexpr u32 kMargin = 0x41E00000;    // 28.0
constexpr u32 kOne = 0x3F800000;

struct V4 {
    u32 v[4];
};

V4 load(ByteSpan ram, u32 a) { return {{rd32(ram, a), rd32(ram, a + 4), rd32(ram, a + 8), rd32(ram, a + 12)}}; }
void store(std::span<u8> ram, u32 a, const V4& x) {
    for (u32 i = 0; i < 4; i++)
        wr32(ram, a + 4 * i, x.v[i]);
}
V4 add4(const V4& a, const V4& b) { // 0x1D4CF8
    V4 r;
    for (u32 i = 0; i < 4; i++)
        r.v[i] = ee::add(a.v[i], b.v[i]);
    return r;
}
V4 add3(const V4& a, const V4& b) { // 0x1D4D18: w from a
    V4 r = a;
    for (u32 i = 0; i < 3; i++)
        r.v[i] = ee::add(a.v[i], b.v[i]);
    return r;
}
V4 sub4(const V4& a, const V4& b) { // 0x1D4D38
    V4 r;
    for (u32 i = 0; i < 4; i++)
        r.v[i] = ee::sub(a.v[i], b.v[i]);
    return r;
}
V4 scale4(const V4& a, u32 f) { // 0x1D4DB8
    V4 r;
    for (u32 i = 0; i < 4; i++)
        r.v[i] = ee::mul(a.v[i], f);
    return r;
}
u32 dot3(const V4& a, const V4& b) { // 0x1D4F78
    return ee::madd(ee::madd(ee::mul(a.v[0], b.v[0]), a.v[1], b.v[1]), a.v[2], b.v[2]);
}
bool lt(u32 a, u32 b) { return ee::compare(a, b) < 0; }
bool le(u32 a, u32 b) { return ee::compare(a, b) <= 0; }

using Mat = std::array<V4, 4>;
constexpr u32 kEps = 0x3727C5AC; // 1e-5 (f32@0x355B34 and @0x355B38)
constexpr u32 kMinusOne = 0xBF800000;

Mat load_m(ByteSpan ram, u32 a) { return {load(ram, a), load(ram, a + 0x10), load(ram, a + 0x20), load(ram, a + 0x30)}; }
void store_rows(std::span<u8> ram, u32 a, const Mat& m, u32 rows) {
    for (u32 i = 0; i < rows; i++)
        store(ram, a + 0x10 * i, m[i]);
}
Mat identity() { // 0x1D59D8
    Mat m{};
    m[0].v[0] = m[1].v[1] = m[2].v[2] = m[3].v[3] = kOne;
    return m;
}
// 0x1D57C0(dst, b, a): row i of dst = a[i] (as a row vector) times b, the four rows read first.
Mat mat_mul(const Mat& a, const Mat& b) {
    Mat r;
    for (u32 i = 0; i < 4; i++)
        for (u32 l = 0; l < 4; l++)
            r[i].v[l] = ee::madd(ee::madd(ee::madd(ee::mul(b[0].v[l], a[i].v[0]), b[1].v[l], a[i].v[1]), b[2].v[l],
                                          a[i].v[2]),
                                 b[3].v[l], a[i].v[3]);
    return r;
}
// The x, y, z of a x b as the original's six products and three differences.
V4 cross(const V4& a, const V4& b, u32 w) {
    return {{ee::sub(ee::mul(a.v[1], b.v[2]), ee::mul(a.v[2], b.v[1])),
             ee::sub(ee::mul(a.v[2], b.v[0]), ee::mul(a.v[0], b.v[2])),
             ee::sub(ee::mul(a.v[0], b.v[1]), ee::mul(a.v[1], b.v[0])), w}};
}

void set_bit(std::span<u8> ram, u32 mask_base, u32 side, u32 bone) {
    const u32 a = mask_base + 16 * side;
    wr32(ram, a, rd32(ram, a) | (1u << (bone & 31)));
}

} // namespace

u32 body_bone_step(std::span<u8> ram, u32 P, u32 A, u32 B, u32 side, u32 bone, u32 flag, u32 r) {
    const u32 S = kState + side * 0x310 + bone * 0x70;
    const u32 R = kRecord + side * 0x54 + bone * 0xC;
    // Scratch vectors (the original's stack): Q the moved point, Q0 before the push, A', B'.
    V4 Q = add3(load(ram, P), load(ram, S + 0x50));
    const V4 Q0 = Q;
    Q = add4(Q, load(ram, S));
    V4 Ap = add4(load(ram, A), load(ram, S));
    V4 Bp{};
    if (B)
        Bp = add4(load(ram, B), load(ram, S));
    if (flag == 0) {
        store(ram, S + 0x10, scale4(load(ram, S), kSpringIn));
        store(ram, S, add4(load(ram, S), load(ram, S + 0x10)));
    }
    bool held = false;

    // The queries take the local vectors by value (they are 16-byte aligned on the original's stack).
    const auto at = [](const V4& v) { return StagePoint{v.v[0], v.v[2], v.v[0], v.v[2]}; };
    u32 h0 = stage_object_height_at(ram, R, at(Ap), 1);
    u32 f20 = ee::add(h0, r);
    wr32(ram, R + 4, h0);
    {
        const V4 D = sub4(Q, load(ram, S + 0x40));
        const u32 d2 = ee::add(ee::mul(D.v[0], D.v[0]), ee::mul(D.v[2], D.v[2]));
        bool store_floor = true;
        if (lt(d2, rd32(ram, kHoldDist2))) {
            held = true;
            const u32 old = rd32(ram, S + 0x44);
            if (lt(rd32(ram, kHoldTol), ee::abs(ee::sub(f20, old)))) {
                f20 = old;
                store_floor = false;
            }
        }
        if (store_floor) {
            wr32(ram, S + 0x40, Q.v[0]);
            wr32(ram, S + 0x48, Q.v[2]);
            wr32(ram, S + 0x44, f20);
        }
    }
    {
        const u32 ay = Ap.v[1];
        if (lt(ay, ee::add(f20, kMargin)))
            set_bit(ram, kNearFloor, side, bone);
        if (lt(ay, f20)) {
            const u32 d = ee::sub(f20, ay);
            Q.v[1] = ee::add(Q.v[1], d);
            if (B)
                Bp.v[1] = ee::add(Bp.v[1], d);
            Ap.v[1] = ee::add(ay, d);
            wr32(ram, S + 0x14, 0);
            store(ram, S, scale4(sub4(Q, Q0), kSpringOut));
        }
    }
    u32 flags;
    if (B) {
        u32 fb = ee::add(stage_floor_height_at(ram, at(Bp)), r);
        if (held && lt(rd32(ram, kHoldTol), ee::abs(ee::sub(fb, rd32(ram, S + 0x44)))))
            fb = rd32(ram, S + 0x4C);
        else
            wr32(ram, S + 0x4C, fb);
        const u32 by = Bp.v[1];
        if (lt(by, ee::add(fb, kMargin)))
            set_bit(ram, kNearFloor, side, bone);
        if (lt(by, fb)) {
            const u32 d = ee::sub(fb, by);
            wr32(ram, S + 0x14, 0);
            Ap.v[1] = ee::add(Ap.v[1], d);
            Q.v[1] = ee::add(Q.v[1], d);
            store(ram, S, scale4(sub4(Q, Q0), kSpringOut));
        }
    }
    flags = rd32(ram, R);
    if (flags & 0x400) {
        const u32 py = rd32(ram, P + 4);
        bool query = true;
        if (held) {
            if (lt(rd32(ram, kHoldTol), ee::abs(ee::sub(py, rd32(ram, S + 0x60)))))
                wr32(ram, S + 0x60, py);
            else
                query = false;
        } else {
            wr32(ram, S + 0x60, py);
        }
        if (query) {
            const u32 c = stage_layer_max_height_at(ram, at(Ap), 1);
            wr32(ram, R + 8, c);
            if (lt(Ap.v[1], ee::add(c, r)))
                set_bit(ram, kNearCeiling, side, bone);
        } else {
            const u32 a = kNearCeiling + 16 * side;
            wr32(ram, a, rd32(ram, a) | (rd32(ram, a + 4) & (1u << (bone & 31))));
        }
    }
    const V4 moved = sub4(load(ram, P), Q);
    if (lt(dot3(moved, moved), kOne))
        return 0;
    store(ram, P, Q);
    return 1;
}

void body_two_bone_ik(std::span<u8> ram, u32 X, u32 M, u32 N, u32 T, u32 flag, u32 a, u32 b) {
    // 0x186CB8: the target in X's frame (rows 0..2 as axes, row 3 as origin).
    const Mat x = load_m(ram, X);
    const V4 t = sub4(load(ram, T), x[3]);
    V4 L;
    for (u32 i = 0; i < 3; i++)
        L.v[i] = ee::add(ee::add(ee::mul(t.v[0], x[i].v[0]), ee::mul(t.v[1], x[i].v[1])), ee::mul(t.v[2], x[i].v[2]));
    L.v[3] = kOne;

    const Mat m = load_m(ram, M);
    const u32 ang = sdk::atan2f(ee::neg(rd32(ram, N + 4)), rd32(ram, N + 0));
    const u32 ab2 = ee::sub(ee::mul(a, a), ee::mul(b, b));
    const u32 k0 = ee::add(ee::mul(b, sdk::cosf(ang)), a);
    const u32 k1 = ee::mul(b, sdk::sinf(ang));
    const V4 W = scale4(m[1], k1); // its w lane survives into the cross product's slot
    const V4 V = sub4(scale4(m[0], k0), W);

    // The frame R of the upper bone before the bend: R0 along V, R1 = M2 x R0, R2 = M2.
    Mat R = identity();
    const u32 v2 = dot3(V, V);
    if (lt(v2, kEps)) {
        R[0] = flag ? m[1] : scale4(m[1], kMinusOne);
        R[1] = flag ? scale4(m[0], kMinusOne) : m[0];
    } else {
        const u32 inv = ee::div(kOne, ee::sqrt(v2));
        R[0] = V;
        for (u32 i = 0; i < 3; i++)
            R[0].v[i] = ee::mul(V.v[i], inv);
        R[1] = cross(m[2], R[0], 0);
    }
    R[2] = m[2];

    const V4 D = sub4(L, m[3]);
    const u32 d2 = dot3(D, D);
    u32 dist = 0;
    u32 stale = 0; // the original's stack word read by the lower-bone clamp (see the spec)
    if (lt(d2, kEps)) {
        store_rows(ram, M, R, 3);
        store_rows(ram, N, R, 3);
    } else {
        dist = ee::sqrt(d2);
        const V4 Dn = scale4(D, ee::div(kOne, dist));
        const V4 C = cross(R[0], Dn, W.v[3]);
        stale = C.v[1];
        const u32 c2 = dot3(C, C);
        if (lt(c2, kEps)) {
            store_rows(ram, M, R, 3);
        } else {
            const u32 s = ee::sqrt(c2);
            const u32 c = dot3(R[0], Dn);
            stale = c;
            const V4 Cn = scale4(C, ee::div(kOne, s));
            const V4 E = scale4(Cn, ee::sub(kOne, c));
            const u32 cx = Cn.v[0], cy = Cn.v[1], cz = Cn.v[2], ex = E.v[0], ey = E.v[1], ez = E.v[2];
            Mat rot{};
            rot[0] = {{ee::add(ee::mul(cx, ex), c), ee::add(ee::mul(cx, ey), ee::mul(cz, s)),
                       ee::sub(ee::mul(cz, ex), ee::mul(cy, s)), Cn.v[3]}}; // 0x1D4D98 keeps w
            rot[1] = {{ee::sub(ee::mul(cx, ey), ee::mul(cz, s)), ee::add(ee::mul(cy, ey), c),
                       ee::add(ee::mul(cy, ez), ee::mul(cx, s)), 0}};
            rot[2] = {{ee::add(ee::mul(cz, ex), ee::mul(cy, s)), ee::sub(ee::mul(cy, ez), ee::mul(cx, s)),
                       ee::add(ee::mul(cz, ez), c), 0}};
            rot[3] = m[3];
            store_rows(ram, M, mat_mul(R, rot), 4);
        }
        store_rows(ram, N, identity(), 3);
    }

    if (le(ee::add(a, b), dist))
        return;
    if (le(dist, ee::abs(ee::sub(a, b)))) {
        store(ram, N, scale4(load(ram, N), kMinusOne));
        store(ram, N + 0x10, scale4(load(ram, N + 0x10), kMinusOne));
        return;
    }
    const u32 two = ee::add(dist, dist);
    u32 ca = ee::div(ee::add(d2, ab2), ee::mul(two, a)), sa;
    if (lt(kOne, ca))
        ca = kOne, sa = 0;
    else if (lt(ca, kMinusOne))
        ca = kMinusOne, sa = 0;
    else
        sa = ee::sqrt(ee::sub(kOne, ee::mul(ca, ca)));
    if (flag)
        sa = ee::neg(sa);
    Mat z = identity();
    z[0].v[0] = ca, z[0].v[1] = sa;
    z[1].v[0] = ee::neg(sa), z[1].v[1] = ca;
    store_rows(ram, M, mat_mul(z, load_m(ram, M)), 4);

    u32 cb = ee::div(ee::sub(d2, ab2), ee::mul(two, b)), sb;
    if (lt(kOne, cb))
        cb = kOne, sb = 0;
    else if (lt(stale, kMinusOne)) // the original tests the stale word here, not cb
        cb = kMinusOne, sb = 0;
    else
        sb = ee::sqrt(ee::sub(kOne, ee::mul(cb, cb)));
    if (flag)
        sb = ee::neg(sb);
    const u32 s2 = ee::add(ee::mul(sa, cb), ee::mul(ca, sb));
    const u32 c2 = ee::sub(ee::mul(ca, cb), ee::mul(sa, sb));
    Mat z2 = identity();
    z2[0].v[0] = c2, z2[0].v[1] = ee::neg(s2);
    z2[1].v[0] = s2, z2[1].v[1] = c2;
    store_rows(ram, N, mat_mul(z2, load_m(ram, N)), 4);
}

namespace {

// 0x1B8C18(f): the layer-5 surface over the anchor; when it is below the anchor's y, 0x1AC4F0(f)
// and f+0x654 = surface - y (otherwise f+0x654 is left as it is).
void layer5_clamp(std::span<u8> ram, u32 f) {
    const u32 c = stage_layer_min_height(ram, f + 0xE00, 5);
    if (!lt(c, rd32(ram, f + 0xE04)))
        return;
    // 0x1AC4F0: a fighter with +0x4C == 0 and +0x19D == 1 on stage-mode 7 sets the 120-frame word.
    if (rd32(ram, f + 0x4C) == 0 && ram[f + 0x19D] == 1 && rd32(ram, 0x2A8BF8) == 7)
        wr32(ram, 0x2AF5A8, 0x78);
    wr32(ram, f + 0x654, ee::sub(c, rd32(ram, f + 0xE04)));
}

} // namespace

void body_layer_clamp(std::span<u8> ram, u32 p0, u32 p1) {
    const bool linked = (rd16(ram, p0 + 0x14C) != 0 || rd16(ram, p1 + 0x14C) != 0) && ram[p0 + 0x188] != 0 &&
                        ram[p1 + 0x188] != 0;
    layer5_clamp(ram, p0);
    layer5_clamp(ram, p1);
    if (linked) {
        // Both move by the smaller correction (P1's on a tie).
        const u32 a = rd32(ram, p0 + 0x654), b = rd32(ram, p1 + 0x654);
        const u32 m = lt(a, b) ? a : b;
        wr32(ram, p0 + 0xE04, ee::add(rd32(ram, p0 + 0xE04), m));
        wr32(ram, p1 + 0xE04, ee::add(rd32(ram, p1 + 0xE04), m));
    } else {
        wr32(ram, p0 + 0xE04, ee::add(rd32(ram, p0 + 0xE04), rd32(ram, p0 + 0x654)));
        wr32(ram, p1 + 0xE04, ee::add(rd32(ram, p1 + 0xE04), rd32(ram, p1 + 0x654)));
    }
}

} // namespace t4r::fight
