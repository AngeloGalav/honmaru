#include "fight/body.h"

#include "base/certain.h"
#include "base/ee_float.h"
#include "fight/demo.h"
#include "fight/frame.h"
#include "fight/stage.h"
#include "fight/vec4.h"
#include "sdk/atan2.h"
#include "sdk/cvt.h"
#include "sdk/trig.h"
#include "sdk/vu0.h"

namespace t4r::fight {

using namespace vec;

namespace {

constexpr u32 kState = 0x1CE6630;   // per side 0x310, per bone 0x70
constexpr u32 kRecord = 0x1CE6DA0;  // per side 0x54, per bone 0xC: {flags, floor, ceiling}
constexpr u32 kNearFloor = 0x1CE6D60, kNearCeiling = 0x1CE6D80; // per side 16 bytes, a bit per bone
constexpr u32 kHoldDist2 = 0x357408, kHoldTol = 0x357404;        // f32, set by 0x187808
constexpr u32 kSpringIn = 0xBE99999A;  // -0.3
constexpr u32 kSpringOut = 0x3ECCCCCD; // 0.4 (both pushes)
constexpr u32 kMargin = 0x41E00000;    // 28.0
constexpr u32 kOne = 0x3F800000;

constexpr u32 kEps = 0x3727C5AC; // 1e-5 (f32@0x355B34 and @0x355B38)
constexpr u32 kMinusOne = 0xBF800000;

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

u64 body_step_history_shift(std::span<u8> ram, u32 F) {
    const s32 side = s16(rd16(ram, F + 0x3C));
    const u32 S = u32(0x1CE6630 + 0x310 * side);
    const u32 m = rd32(ram, rd32(ram, F + 0xF08) + 0x18C);
    for (u32 k = 0; k < 7; k++) {  // the lq/sq shuffle: step + 0x20 -> step + 0x30
        const u32 p = S + 0x20 + 0x70 * k;
        for (u32 i = 0; i < 4; i++)
            wr32(ram, p + 0x10 + 4 * i, rd32(ram, p + 4 * i));
    }
    // the fresh blocks: m -> step + 0x20, in the original's odd source order
    static const u32 kSrc[7] = {0x970, 0xBB0, 0x4F0, 0x730, 0x220, 0x2B0, 0x70};
    for (u32 k = 0; k < 7; k++) {
        const u32 p = S + 0x20 + 0x70 * k;
        for (u32 i = 0; i < 4; i++)
            wr32(ram, p + 4 * i, rd32(ram, m + kSrc[k] + 4 * i));
    }
    const u32 A = u32(0x1CE6C50 + 0x14 * side);  // the lwc1/swc1 pair
    wr32(ram, A + 0x10, rd32(ram, A));
    return rd64(ram, m + 0x70);  // the last lq: v0.lo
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

// The inlined 0x1AC4F0, passed to body_layer5_clamp by body_layer_clamp: a fighter with +0x4C == 0
// and +0x19D == 1 on stage-mode 7 sets the 120-frame word.
u32 call_1ac4f0_inline(std::span<u8> ram, u32, const u32* a, u32) {
    if (rd32(ram, a[0] + 0x4C) == 0 && ram[a[0] + 0x19D] == 1 && rd32(ram, 0x2A8BF8) == 7)
        wr32(ram, 0x2AF5A8, 0x78);
    return 0;
}

} // namespace

void body_layer5_clamp(std::span<u8> ram, u32 f,
                       u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const u32 c = stage_layer_min_height(ram, f + 0xE00, 5);  // the jal 0x18A750(f+0xE00, 5)
    if (!lt(c, rd32(ram, f + 0xE04)))
        return;  // c.lt.s f20, f0 + bc1f
    const u32 a0[1] = {f};
    call(ram, 0x1AC4F0, a0, 1);
    wr32(ram, f + 0x654, ee::sub(c, rd32(ram, f + 0xE04)));  // the height is reloaded after the call
}

void body_layer_clamp(std::span<u8> ram, u32 p0, u32 p1) {
    const bool linked = (rd16(ram, p0 + 0x14C) != 0 || rd16(ram, p1 + 0x14C) != 0) && ram[p0 + 0x188] != 0 &&
                        ram[p1 + 0x188] != 0;
    body_layer5_clamp(ram, p0, call_1ac4f0_inline);
    body_layer5_clamp(ram, p1, call_1ac4f0_inline);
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

namespace {

constexpr u32 kPi = 0x40490FDB, kNegPi = 0xC0490FDB, kTwoPi = 0x40C90FDB, kHalfPi = 0x3FC90FDB;
constexpr u32 kAngleUnits = 0x477FFF00; // 65535.0
constexpr u32 kWallRadii = 0x2AFD58;     // f32[6]
constexpr u32 kHundred = 0x42C80000, kHalf = 0x3F000000;

// 0x1B73F8(out, n, k, p): p projected along n onto the plane through k.
V4 project(const V4& n, const V4& k, const V4& p) {
    const u32 nn = ee::add(ee::add(ee::mul(n.v[0], n.v[0]), ee::mul(n.v[1], n.v[1])), ee::mul(n.v[2], n.v[2]));
    const u32 nk = ee::sub(ee::sub(ee::neg(ee::mul(n.v[0], k.v[0])), ee::mul(n.v[1], k.v[1])), ee::mul(n.v[2], k.v[2]));
    const u32 np = ee::sub(ee::sub(ee::neg(ee::mul(n.v[0], p.v[0])), ee::mul(n.v[1], p.v[1])), ee::mul(n.v[2], p.v[2]));
    const u32 t = ee::sub(np, nk);
    V4 r;
    for (u32 i = 0; i < 3; i++)
        r.v[i] = ee::add(ee::div(ee::mul(t, n.v[i]), nn), p.v[i]);
    r.v[3] = kOne;
    return r;
}
// The end of 0x1B7678: n and D are of length 1, nk is -n.k.
V4 meet(const V4& n, const V4& k, u32 nk, const V4& q, const V4& D) {
    const u32 nq = dot3(n, q);
    const u32 nd = dot3(n, D);
    if (ee::compare(nd, 0) == 0)
        return project(n, k, q);
    const u32 t = ee::div(ee::neg(ee::add(nq, nk)), nd);
    V4 r;
    for (u32 i = 0; i < 3; i++)
        r.v[i] = ee::add(ee::mul(t, D.v[i]), q.v[i]);
    r.v[3] = kOne;
    return r;
}
// 0x1B7678(out, n, k, q, p): where the line from q along (q - p) meets the plane (n, k); n is
// normalised in place first. A line parallel to the plane falls back to the projection of q.
V4 intersect(V4& n, const V4& k, const V4& q, const V4& p) {
    V4 D = sub4(q, p);
    n = normalize3(n);
    D = normalize3(D);
    return meet(n, k, ee::neg(dot3(n, k)), q, D);
}
// 0x1D6918(dst, a): (c,0,-s,0), (0,1,0,0), (s,0,c,0), (0,0,0,1) with (s,c) = vu0_sincos(a).
Mat rot_y2(u32 a) {
    const auto [s, c] = sdk::vu0_sincos(a);
    Mat m{};
    m[0] = {{ee::add(0, c), 0, ee::sub(0, s), 0}};
    m[1] = {{0, ee::add(0, kOne), 0, 0}};
    m[2] = {{ee::add(0, s), 0, ee::add(0, c), 0}};
    m[3] = {{0, 0, 0, kOne}};
    return m;
}
// 0x1B74F8(E, n, x): x inside the quad E (all four edges turning the same way) in the wall's frame: the frame and its corners, then the point.
struct QuadFrame {
    Mat m;
    V4 T[4];
};
void quad_frame(QuadFrame& to, const V4 (&E)[4], const V4& n) {
    u32 a = ee::sub(sdk::atan2f(n.v[2], n.v[0]), kHalfPi);
    if (lt(kPi, a))
        a = ee::sub(a, kTwoPi);
    else if (lt(a, kNegPi))
        a = ee::add(a, kTwoPi);
    to.m = rot_y2(a);
    for (u32 k = 0; k < 4; k++)
        to.T[k] = vec_mat(to.m, E[k]);
}
bool inside(const QuadFrame& f, const V4& x) {
    const V4 X = vec_mat(f.m, x);
    for (u32 i = 0; i < 4; i++) {
        const V4& A = f.T[i];
        const V4& B = f.T[(i + 1) % 4];
        const u32 c = ee::sub(ee::mul(ee::sub(A.v[0], B.v[0]), ee::sub(X.v[1], B.v[1])),
                              ee::mul(ee::sub(A.v[1], B.v[1]), ee::sub(X.v[0], B.v[0])));
        if (lt(c, 0))
            return false;
    }
    return true;
}
bool inside_quad(const V4 (&E)[4], const V4& n, const V4& x) {
    QuadFrame f;
    quad_frame(f, E, n);
    return inside(f, x);
}
// An angle (radians) wrapped into [0, 2pi) and turned into 65535ths, truncated.
s32 angle_units(u32 a) {
    if (lt(kPi, a))
        a = ee::sub(a, kTwoPi);
    else if (lt(a, kNegPi))
        a = ee::add(a, kTwoPi);
    if (lt(a, 0))
        a = ee::add(a, kTwoPi);
    return ee::to_int(ee::div(ee::mul(a, kAngleUnits), kTwoPi));
}

} // namespace

namespace {

// 0x1B7BB0 on a point held by value (out in, the pushed point out).
u32 segment_push(std::span<u8> ram, u32 f, u32 rec, V4& out, u32 i) {
    V4 P = out, Q = load(ram, f + 0x5B0 + 16 * i);
    P.v[1] = kHundred;
    Q.v[1] = kHundred;
    const V4 nr = load(ram, rec + 0x40);
    V4 N = normalize3({{ee::neg(nr.v[0]), 0, ee::neg(nr.v[2]), kOne}});
    const u32 r = rd32(ram, kWallRadii + 4 * i);
    V4 off = scale3(N, ee::neg(r));
    off.v[3] = 0;
    V4 K[4];
    K[0] = add4(load(ram, rec), off);
    V4 d = sub4(K[0], P);
    d.v[1] = 0;
    const u32 d1 = dot3(N, d);
    d = sub4(K[0], Q);
    d.v[1] = 0;
    const u32 d2 = dot3(N, d);
    if (!le(ee::mul(d1, d2), 0) || !le(d1, 0))
        return 0;
    for (u32 k = 1; k < 4; k++)
        K[k] = add4(load(ram, rec + 0x10 * k), off);
    V4 M = sub4(Q, P);
    M.v[3] = kOne;
    M = normalize3(M);
    V4 X = ee::compare(dot3(N, M), 0) == 0 ? project(N, K[0], P) : intersect(N, K[0], Q, P);

    // The wall's corners pushed out by the radius, away from its x-z centre.
    u32 minx = rd32(ram, 0x3560D8), maxx = rd32(ram, 0x3560DC), minz = minx, maxz = maxx;
    for (u32 k = 0; k < 4; k++) {
        const u32 x = rd32(ram, rec + 0x10 * k), z = rd32(ram, rec + 0x10 * k + 8);
        if (lt(maxx, x))
            maxx = x;
        if (lt(x, minx))
            minx = x;
        if (lt(maxz, z))
            maxz = z;
        if (lt(z, minz))
            minz = z;
    }
    const u32 cx = ee::mul(ee::add(maxx, minx), kHalf), cz = ee::mul(ee::add(maxz, minz), kHalf);
    V4 E[4];
    for (u32 k = 0; k < 4; k++) {
        const V4 g = normalize3({{ee::sub(rd32(ram, rec + 0x10 * k), cx), 0, ee::sub(rd32(ram, rec + 0x10 * k + 8), cz), kOne}});
        E[k] = add4(K[k], scale3(g, r));
    }
    if (!inside_quad(E, N, X))
        return 0;

    X = project(N, K[0], P);
    for (u32 k = 0; k < 3; k++)
        N.v[k] = ee::neg(N.v[k]);
    X = add4(X, N);

    // Angles in 65535ths: the fighter's yaw, the wall normal's, the facing reference.
    const s32 yaw = angle_units(rd32(ram, f + 0x20));
    const s32 wall = angle_units(sdk::atan2f(N.v[2], N.v[0]));
    s64 side = (s64(-s32(s16(yaw))) - s16(wall) - 0x2000) % 0xFFFF;
    if (side < 0)
        side += 0xFFFF;
    const s16 s4 = s16(angle_units(sdk::atan2f(ee::neg(N.v[2]), N.v[0])) + 0x4000);
    s32 ref;
    if (rd16(ram, f + 0x152) == 0 || rd16(ram, f + 0x14C) != 0 || ram[f + 0x170] == 10)
        ref = s32(rd16(ram, f + 0x2B4)) - 0x8000;
    else
        ref = angle_units(rd32(ram, f + 0x20)) - 0x8000;
    s16 dv = s16(ref - s4);
    if (dv < 0)
        dv = s16(~dv);
    u32 facing = u16(dv);

    V4 A = add4(load(ram, f + 0xE00), sub4(X, P));
    A.v[3] = kOne;
    N.v[0] = ee::neg(N.v[0]);
    N.v[2] = ee::neg(N.v[2]);
    if (!inside_quad(E, N, A))
        facing = 0xFFFF;

    if (facing < 0x2390) {
        // A wall hit: remember the wall's angle and which sides of the fighter touched it.
        const u16 t1 = rd16(ram, f + 0x292);
        bool fresh = true;
        for (s32 a = 0; a < s16(t1); a++)
            if (s16(rd16(ram, f + 0x294 + 2 * a)) == s4)
                fresh = false;
        if (fresh) {
            wr16(ram, f + 0x292, u16(t1 + 1));
            wr16(ram, f + 0x294 + 2 * s32(s16(t1)), u16(s4));
            if (s16(rd16(ram, f + 0x292)) >= 2)
                wr16(ram, f + 0x292, 1);
        }
        u8 sides = 0;
        if (u64(side - 0x4390) > 0xB8DF)
            sides |= 1;
        if (u64(side - 0x3C71) < 0x471F)
            sides |= 2;
        if (u64(side - 0x7C71) < 0x471F)
            sides |= 4;
        if (u64(side - 0x390) > 0xB8E0)
            sides |= 8;
        ram[f + 0x280 + i] |= sides;
        u32 w = ee::add(ee::sub(kOne, ee::div(ee::from_int(s32(facing)), 0x460E4000)), 0x3E99999A);
        if (lt(kOne, w))
            w = kOne;
        const u32 old = rd32(ram, f + 0x208);
        const u32 m = lt(w, old) ? old : w;
        wr32(ram, f + 0x208, m);
        if (ee::compare(m, w) == 0)
            wr16(ram, f + 0x290, u16(s4));
    }
    out = X;
    return 1;
}

} // namespace

u32 wall_segment_push(std::span<u8> ram, u32 f, u32 rec, u32 out, u32 i) {
    V4 pt = load(ram, out);
    const u32 r = segment_push(ram, f, rec, pt, i);
    if (r)
        store(ram, out, pt);
    return r;
}

u32 quad_inside(ByteSpan ram, u32 E, u32 n, u32 x) {
    V4 corners[4];
    for (u32 k = 0; k < 4; k++)
        corners[k] = load(ram, (E + 0x10u * k) & ~15u);  // the lqc2 mask
    // n's two lanes are plain lwc1 reads at +0 and +8; the other two words are never touched.
    const V4 N = {{rd32(ram, n), rd32(ram, n + 4), rd32(ram, n + 8), rd32(ram, n + 12)}};
    return inside_quad(corners, N, load(ram, x & ~15u)) ? 1u : 0u;
}

// fn @ 0x1B7678(out, n, k, q, p in t0): the dispatched form of the intersect helper above. The
// original's frame: D = q − p through 0x1D4D38 (lqc2/sqc2 mask & ~15), n normalised in place by
// 0x1D4E90 (also masked), and q copied to the frame by lq/sq before its dot product; the dot
// products themselves read n and k directly with lwc1. When n·D = 0 (c.eq.s against 0) the
// fallback projection reads q directly, not the masked copy.
void body_plane_intersect(std::span<u8> ram, u32 out, u32 n, u32 k, u32 q, u32 p) {
    V4 D = sub4(load(ByteSpan(ram), q & ~15u), load(ByteSpan(ram), p & ~15u));
    normalize3_to(ram, n, n);
    D = normalize3(D);
    const V4 nv = load(ByteSpan(ram), n), kv = load(ByteSpan(ram), k);
    const u32 nd = dot3(nv, D);
    if (ee::compare(nd, 0) == 0) {  // the c.eq.s / bc1f at 0x1B770C
        store(ram, out, project(nv, kv, load(ByteSpan(ram), q)));
        return;
    }
    const V4 qv = load(ByteSpan(ram), q & ~15u);  // the lq/sq frame copy
    const u32 t = ee::div(ee::neg(ee::add(dot3(nv, qv), ee::neg(dot3(nv, kv)))), nd);
    store(ram, out, V4{{ee::add(ee::mul(t, D.v[0]), qv.v[0]), ee::add(ee::mul(t, D.v[1]), qv.v[1]),
                        ee::add(ee::mul(t, D.v[2]), qv.v[2]), kOne}});
}

namespace {

u32 point_push(std::span<u8> ram, u32 f, const V4& P, V4& out, u32 i, u32 r, const WallHooks& h) {
    out = P;
    const V4 prev = load(ram, f + 0x5B0 + 16 * i);
    const V4 v = sub4(prev, P);
    const u32 dist = ee::sqrt(ee::add(ee::mul(v.v[0], v.v[0]), ee::mul(v.v[2], v.v[2])));
    u32 rad = ee::add(dist, ee::mul(r, kHalf));
    if (lt(rad, r))
        rad = r;
    // The broad phase (0x1952B0) gathers the wall objects whose circles meet this one into the list
    // at 0x2C5600 (pointers 8 bytes apart, the end at u32@0x2C5DF8).
    const u32 q[4] = {0, ee::mul(ee::add(prev.v[0], P.v[0]), kHalf), ee::mul(ee::add(prev.v[2], P.v[2]), kHalf), rad};
    h.call(ram, 0x1952B0, q, 4);

    u32 any = 0;
    for (u32 pass = 0; pass < 100; pass++) {
        bool moved = false;
        for (u32 e = 0x2C5600; e != rd32(ram, 0x2C5DF8); e += 8) {
            const u32 obj = rd32(ram, e), type = rd32(ram, obj + 0x40), hook = rd32(ram, obj + 0x58);
            bool hit = false;
            if (type == 3 || type == 9) {
                const u32 list = rd32(ram, obj + 0x44);
                const s32 n = s32(rd32(ram, type == 3 ? list + 0x10 : list));
                u32 rec = type == 3 ? list + 0x20 : list + 0x10;
                for (s32 k = 0; k < n; k++, rec += 0x50) {
                    const bool b = segment_push(ram, f, rec, out, i) != 0;
                    moved |= b;
                    hit |= b;
                }
            }
            if (hit && hook != 0 && rd32(ram, hook + 0x6C) != 0) {
                wall_hit_reaction(ram, f, hook, h); // the wall-hit reaction (0x1B7838)
                // 0x1B7B58: a hit with strength sets +0x194 (and +0x277 the first time).
                s32 st = ee::to_int(ee::mul(ee::from_int(s16(rd16(ram, f + 0x152))), 0x3FC00000));
                const s32 floor = rd16(ram, f + 0x166);
                if (st < floor)
                    st = floor;
                if (st != 0) {
                    if (ram[f + 0x194] == 0)
                        ram[f + 0x277] = 1;
                    ram[f + 0x194] = 1;
                }
            }
        }
        if (!moved)
            break;
        any = 1;
    }
    // The wall angle: the only one, or halfway along the shorter arc between the first two.
    if (s16(rd16(ram, f + 0x292)) < 2) {
        wr16(ram, f + 0x290, rd16(ram, f + 0x294));
    } else {
        const u16 a = rd16(ram, f + 0x294), b = rd16(ram, f + 0x296);
        const u16 ab = u16(a - b), ba = u16(b - a);
        wr16(ram, f + 0x290, ab < ba ? u16(a - (ab >> 1)) : u16(b - (ba >> 1)));
    }
    return any;
}

} // namespace

u32 wall_point_push(std::span<u8> ram, u32 f, u32 p, u32 out, u32 i, u32 r, const WallHooks& h) {
    V4 o;
    const u32 v = point_push(ram, f, load(ram, p), o, i, r, h);
    store(ram, out, o);
    return v;
}

// The original's 0x1B77B8(f, s16 v, hook): the record table at f+0x110, four 0xC-byte entries
// {u16 wall angle, s16 value, s32 hook, s32 record}. Pass 1 returns when a non-empty entry already
// names this hook; pass 2 then writes the record into every empty entry (not just the first).
static void wall_record_insert(std::span<u8> ram, u32 f, u32 hook, u32 v16) {
    const u32 rec = rd32(ram, f + 0xC0);
    for (u32 i = 0; i < 4; i++) {
        const u32 e = f + 0x110 + 0xC * i;
        if (rd32(ram, e + 8) != 0 && rd32(ram, e + 4) == hook)
            return;
    }
    for (u32 i = 0; i < 4; i++) {
        const u32 e = f + 0x110 + 0xC * i;
        if (rd32(ram, e + 8) != 0)
            continue;
        wr16(ram, e + 0, rd16(ram, f + 0x290));
        wr16(ram, e + 2, u16(v16));
        wr32(ram, e + 4, hook);
        wr32(ram, e + 8, rec);
    }
}

u32 wall_hit_reaction(std::span<u8> ram, u32 f, u32 hook, const WallHooks& h) {
    // The hit strength: trunc(s16 f+0x152 * 1.5), always raised to u16 f+0x166 (the movn is the
    // delay slot of the beqz below). lbu f+0x192 only gates the reaction-struct reset: the beqz
    // at 0x1B7890 jumps over the whole store block when it is 0.
    const s32 raw = ee::to_int(ee::mul(ee::from_int(s16(rd16(ram, f + 0x152))), 0x3FC00000u));
    const u32 floor166 = rd16(ram, f + 0x166);
    const bool raised = raw < s32(floor166);
    const s32 s = raised ? s32(floor166) : raw;
    // Reset the wall's reaction struct: the 16 bytes {0, f32 f+0x20, 0, 1.0} and the +0x10 marker.
    const u32 copy = rd32(ram, f + 0x20);
    auto store_block = [&](u32 w1) {
        const u32 p = rd32(ram, hook + 0x6C);
        wr32(ram, p + 0x00, 0);
        wr32(ram, p + 0x04, w1);
        wr32(ram, p + 0x08, 0);
        wr32(ram, p + 0x0C, kOne);
    };
    u32 v0 = raised ? 1u : 0u; // the slt result survives to the s == 0 return when the gate is 0
    if (rd8(ram, f + 0x192) != 0) {
        wr32(ram, rd32(ram, hook + 0x6C) + 0x10, 0x186A0u);
        store_block(copy);
        v0 = 0; // the lq at 0x1B78D8 reloads $v0 with the block's low word: 0
    }
    if (s == 0)
        return v0;
    // The wall already in the fighter's list f+0xEC (count f+0xE8) is not a new hit; the original
    // scans all n words and returns with v0 the last address it read.
    const u32 n = rd32(ram, f + 0xE8);
    const u32 wid = rd32(ram, hook + 0x60);
    bool listed = false;
    for (u32 k = 0; k < n; k++)
        listed = listed || rd32(ram, f + 0xEC + 4 * k) == wid;
    if (listed)
        return f + 0xEC + 4 * (n - 1);
    const u32 s1 =
        sdk::fptoui_sat(ee::mul(ee::mul(ee::from_int(s), 0x40800000u), rd32(ram, f + 0x208)));
    // The block the tail stores at p+0 is {0, w1, 0, 1.0}; f20 enters the progress clamp below.
    u32 w1 = copy;
    u32 f20 = kOne;
    if (floor166 != 0) {
        // The angle path: rem = s16 f+0x2B4 % 65535 (the rem is the identity: |a0| < 65535),
        // angle = rem * 2 * pi / 65535 (pi, 65535.0, 2pi, -pi at 0x354FBC..0x354FCC), wrapped by
        // -2pi over pi and +2pi under -pi (never fires: |angle| < pi). Ported for fidelity.
        const u32 rem = ee::from_int(s16(rd16(ram, f + 0x2B4)));
        u32 ang = ee::div(ee::mul(ee::add(rem, rem), 0x40490FDBu), 0x477FFF00u);
        if (ee::compare(0x40490FDBu, ang) < 0)
            ang = ee::sub(ang, 0x40C90FDBu);
        if (ee::compare(ang, 0xC0490FDBu) < 0)
            ang = ee::add(ang, 0x40C90FDBu);
        w1 = ang;
        f20 = ee::div(ee::from_int(s16(rd16(ram, f + 0x94)) - 10), 0x41F00000u); // (frame - 10) / 30
    } else {
        // The record path: the move's frame window lbu rec+0x30..0x31 picks insert, sound or skip.
        const u32 rec = rd32(ram, f + 0xC0);
        const s32 frame = s16(rd16(ram, f + 0x94));
        if (s32(rd8(ram, rec + 0x31)) >= frame) {
            if (frame < s32(rd8(ram, rec + 0x30))) {
                wall_record_insert(ram, f, hook, u16(s1));
            } else {
                // The sound subpath: the sound gate's delay-slot lwc1 f20, 0x0($sp) reads the
                // block's zero word, so the progress starts at +0.0.
                f20 = 0;
                if (rd32(ram, 0x3560D4) != 0) {
                    const u32 a[3] = {f, 1, 0x700D};
                    h.call(ram, 0x226BE8, a, 3);
                    wr32(ram, 0x3560D4, 0);
                }
            }
        }
    }
    // The progress: f20 = 1.0 - clamp(f20, 0.0, 1.0). The bc1tl at 0x1B7A84 branches when f20 < 0
    // and its delay-slot mov.s zeroes it; the 1.0 < f20 test caps it at 1.0; the bltz delay-slot
    // sub.s runs on every path. Then f12 = cvt.s.w(s1) when s1 >= 0 (signed) and
    // 2.0 * cvt.s.w((s1 >> 1) | (s1 & 1)) otherwise; s1' = fptoui_sat(f12 * f20).
    u32 prog;
    if (ee::compare(f20, 0u) < 0)
        prog = kOne;
    else if (ee::compare(kOne, f20) < 0)
        prog = 0u;
    else
        prog = ee::sub(kOne, f20);
    u32 f12;
    if (s32(s1) >= 0) {
        f12 = ee::from_int(s32(s1));
    } else {
        const u32 x = ee::from_int(s32((s1 >> 1) | (s1 & 1u)));
        f12 = ee::add(x, x);
    }
    const u32 s1p = sdk::fptoui_sat(ee::mul(f12, prog));
    wr32(ram, f + 0xEC + 4 * n, wid);
    wr32(ram, f + 0xE8, n + 1);
    wr32(ram, rd32(ram, hook + 0x6C) + 0x10, s1p);
    store_block(w1);
    const u32 a[2] = {hook, s1p};
    h.call(ram, 0x19AFA8, a, 2);
    if (rd32(ram, f + 0xE8) < 4)
        return 1;
    wr32(ram, f + 0xE8, 3);
    return 3;
}

void fighter_clear_wall_hits(std::span<u8> ram, u32 f) {
    wr16(ram, f + 0x292, 0);
    wr32(ram, f + 0x208, 0);
    for (u32 k = 0; k < 6; k++)
        ram[f + 0x280 + k] = 0;
    ram[f + 0x277] = 0;
}

void fighter_fill_29c_neg1(std::span<u8> ram, u32 f) {
    for (u32 i = 0; i < 8; i++)
        wr16(ram, f + 0x29C + 2 * i, 0xFFFF);
}

void body_wall_push(std::span<u8> ram, u32 f, const WallHooks& h) {
    fighter_clear_wall_hits(ram, f);  // 0x1B9478: this frame's wall-hit fields start clear
    const u32 skel = rd32(ram, rd32(ram, f + 0xF08) + 0x18C);
    V4 pt[6], start[6];
    for (u32 k = 0; k < 6; k++)
        pt[k] = start[k] = load(ram, skel + rd32(ram, 0x2AFD40 + 4 * k) * 0x90 + 0x70);
    // 0x1AD788 on stage mode 7: no wall push at all.
    if (rd32(ram, 0x2A8BF8) == 7 &&
        ((rd32(ram, 0x2AE618) != 0 && rd32(ram, 0x2AE61C) == 0) || rd32(ram, 0x2AF140) != 0))
        return;
    bool any = false;
    for (u32 pass = 0; pass < 100; pass++) {
        bool moved = false;
        for (u32 k = 0; k < 6; k++) {
            V4 out;
            if (point_push(ram, f, pt[k], out, k, rd32(ram, kWallRadii + 4 * k), h))
                moved = any = true;
            V4 d = sub4(out, pt[k]);
            d.v[1] = 0;
            d.v[3] = 0;
            for (V4& q : pt) // every point follows the one pushed
                q = add4(q, d);
        }
        if (!moved)
            break;
    }
    V4 push{};
    if (any) {
        if (rd16(ram, f + 0x14C) != 0 && rd16(ram, f + 0x9C) != 1)
            wr16(ram, f + 0x168, 1);
        push = sub4(pt[0], start[0]);
    }
    for (u32 k = 0; k < 6; k++)
        store(ram, f + 0x5B0 + 16 * k, pt[k]);
    push.v[1] = 0;
    push.v[3] = 0;
    store(ram, f + 0x650, push);
}

namespace {

// Two fighters move together: one is held (+0x14C) and both are bound (+0x188), or either has +0x193.
bool pair_linked(ByteSpan ram, u32 a, u32 b) {
    return ((rd16(ram, a + 0x14C) != 0 || rd16(ram, b + 0x14C) != 0) && ram[a + 0x188] != 0 && ram[b + 0x188] != 0) ||
           ram[a + 0x193] != 0 || ram[b + 0x193] != 0;
}

// The anchor (+0xE00, all four lanes) and the position's x and z (+0x0/+0x8) moved by push.
void move_by(std::span<u8> ram, u32 f, const V4& push, bool keep_y) {
    V4 pos = {{rd32(ram, f + 0), rd32(ram, f + 4), rd32(ram, f + 8), 0}};
    const u32 y = rd32(ram, f + 0xE04);
    store(ram, f + 0xE00, add4(load(ram, f + 0xE00), push));
    if (keep_y)
        wr32(ram, f + 0xE04, y);
    pos = add4(pos, push);
    wr32(ram, f + 0, pos.v[0]);
    wr32(ram, f + 8, pos.v[2]);
}

// A fighter's own wall push (+0x650, w = 0), its anchor height kept.
void own_push(std::span<u8> ram, u32 f) {
    V4 push = load(ram, f + 0x650);
    push.v[3] = 0;
    move_by(ram, f, push, true);
}

} // namespace

void body_apply_wall_push(std::span<u8> ram, u32 p0, u32 p1) {
    bool linked = pair_linked(ram, p0, p1);
    u32 list[3] = {p0, p1, 0};
    u32 count = 2;
    if (demo_active(ram) && (ram[p0 + 0x19D] == 0 || ram[p1 + 0x19D] == 0)) {
        // In a demo a fighter of side 0 may be paired with its own opponent (+0x68).
        const u32 a = ram[p0 + 0x19D] == 0 ? p0 : p1, other = a == p0 ? p1 : p0;
        const u32 partner = rd32(ram, a + 0x68);
        linked = pair_linked(ram, a, partner);
        if (linked) {
            list[0] = a;
            list[1] = partner;
            list[2] = other;
        }
        count = partner != other ? 1 : 2;
    }
    if (!linked) {
        own_push(ram, list[0]);
        own_push(ram, list[1]);
        return;
    }
    // Linked: the longer of the two x-z pushes (the second on a tie) moves the pair.
    V4 push[2];
    u32 len[2];
    for (u32 k = 0; k < 2; k++) {
        push[k] = load(ram, list[k] + 0x650);
        push[k].v[3] = 0;
        push[k].v[1] = 0;
        len[k] = ee::sqrt(ee::add(ee::mul(push[k].v[0], push[k].v[0]), ee::mul(push[k].v[2], push[k].v[2])));
    }
    const V4 chosen = lt(len[1], len[0]) ? push[0] : push[1];
    for (u32 k = 0; k < count; k++)
        move_by(ram, list[k], chosen, false);
    if (demo_active(ram))
        own_push(ram, list[2]);
}

// ---- The broad phase 0x1952B0 (docs/specs/juggle_walls.md §5.6) ----

namespace {

constexpr u32 kScenes = 0x2C6E88;   // 12 bytes per scene: {objects, ?, root}
constexpr u32 kHitList = 0x2C5600;  // 8 bytes per entry: {object, word}
constexpr u32 kHitEnd = 0x2C5DF8, kHitCentre = 0x2C5E00, kHitCount = 0x2C5E14;
constexpr u32 kHitMax = 0xFF;

struct Query {
    V4 t;    // the query's centre (q+0x30)
    u32 rho; // its radius (q+0x40)
};

bool hit_listed(ByteSpan ram, u32 obj) { // 0x2065B0
    for (u32 e = kHitList; e != rd32(ram, kHitEnd); e += 8)
        if (rd32(ram, e) == obj)
            return true;
    return false;
}

// 0x206618 (word = nullptr) and 0x206688 (the word stored at entry+4).
void hit_add(std::span<u8> ram, u32 obj, const u32* word) {
    if (hit_listed(ram, obj) || s32(rd32(ram, kHitCount)) >= s32(kHitMax))
        return;
    const u32 e = rd32(ram, kHitEnd);
    wr32(ram, e, obj);
    wr32(ram, obj + 0x54, e);
    if (word)
        wr32(ram, e + 4, *word);
    const u32 n = rd32(ram, kHitCount) + 1;
    wr32(ram, kHitCount, n);
    wr32(ram, kHitEnd, kHitList + n * 8);
}


// 0x193F50: a square cell (centre cx, cz, side `side`) against the circle (px, pz, rho) in x-z.
bool cell_meets(u32 cx, u32 cz, u32 side, u32 px, u32 pz, u32 rho) {
    u32 dx = ee::sub(px, cx), dz = ee::sub(pz, cz);
    const u32 h = ee::mul(side, kHalf), reach = ee::add(h, rho);
    if (lt(dx, 0))
        dx = ee::neg(dx);
    if (lt(dz, 0))
        dz = ee::neg(dz);
    if (le(dx, h))
        return le(dz, reach);
    if (le(dz, h))
        return le(dx, reach);
    const u32 diag = ee::sqrt(ee::add(ee::mul(h, h), ee::mul(h, h)));
    return le(ee::sqrt(ee::add(ee::mul(dx, dx), ee::mul(dz, dz))), ee::add(rho, diag));
}

// The cell column or row of v: below the grid 0, beyond it n-1, else (v - origin) / side truncated.
s32 cell_index(u32 d, u32 fn, u32 side, s32 n) {
    if (lt(d, 0))
        return 0;
    if (le(ee::mul(fn, side), d))
        return n - 1;
    return ee::to_int(ee::div(d, side));
}

void grid_query(std::span<u8> ram, u32 grid, const Mat& owner, const Query& q);

// 0x195130 and the per-type handlers of the table at 0x2C5058 (types 2, 3, 9: add when bit 0 of
// +0x5C is set; 6: the same with the context's word; 4: a group, its members visited; 5: a nested
// grid under the object's transform). The object's own matrix becomes the context.
void visit(std::span<u8> ram, u32 obj, const Query& q, u32 word) {
    if (rd32(ram, obj + 0x44) == 0)
        return;
    switch (rd32(ram, obj + 0x40)) {
    case 2:
    case 3:
    case 9:
        if (ram[obj + 0x5C] & 1)
            hit_add(ram, obj, nullptr);
        break;
    case 6:
        if (ram[obj + 0x5C] & 1)
            hit_add(ram, obj, &word);
        break;
    case 4: { // 0x195048
        const u32 head = rd32(ram, obj + 0x44);
        u32 node = rd32(ram, head + 4);
        do {
            visit(ram, rd32(ram, node), q, word);
            node = rd32(ram, node + 4);
        } while (node != head);
        break;
    }
    case 5: // 0x1950C0
        grid_query(ram, rd32(ram, obj + 0x44), load_m(ram, obj), q);
        break;
    default:
        break;
    }
}

// 0x1962A0: the grid (s32 columns +0, rows +4, cell side +8, cells of 0x1C bytes from +0xC, each a
// ring of {object, next} nodes from cell+4 back to the cell) under the owner's transform.
void grid_query(std::span<u8> ram, u32 grid, const Mat& owner, const Query& q) {
    const s32 nx = s32(rd32(ram, grid)), nz = s32(rd32(ram, grid + 4));
    const u32 side = rd32(ram, grid + 8), half = ee::mul(side, kHalf);
    const u32 fnx = ee::from_int(nx), fnz = ee::from_int(nz);
    const u32 x0 = ee::neg(ee::mul(fnx, half)), z0 = ee::neg(ee::mul(fnz, half));
    const V4 p = vec_mat(rigid_inverse(owner), q.t);
    const s32 ix0 = cell_index(ee::sub(ee::sub(p.v[0], q.rho), x0), fnx, side, nx);
    const s32 iz0 = cell_index(ee::sub(ee::sub(p.v[2], q.rho), z0), fnz, side, nz);
    const s32 ix1 = cell_index(ee::sub(ee::add(p.v[0], q.rho), x0), fnx, side, nx);
    const s32 iz1 = cell_index(ee::sub(ee::add(p.v[2], q.rho), z0), fnz, side, nz);
    const u32 xc0 = ee::add(x0, half);
    u32 cz = ee::add(ee::add(z0, half), ee::mul(side, ee::from_int(iz0)));
    for (s32 iz = iz0; iz <= iz1; iz++, cz = ee::add(cz, side)) {
        u32 cx = ee::add(xc0, ee::mul(side, ee::from_int(ix0)));
        for (s32 ix = ix0; ix <= ix1; ix++, cx = ee::add(cx, side)) {
            if (!cell_meets(cx, cz, side, p.v[0], p.v[2], q.rho))
                continue;
            const s32 cix = ix < nx ? ix : nx - 1, ciz = iz < nz ? iz : nz - 1;
            const u32 cell = grid + 0xC + 0x1C * u32(ciz * nx + cix);
            u32 node = rd32(ram, cell + 4);
            do {
                visit(ram, rd32(ram, node), q, 0);
                node = rd32(ram, node + 4);
            } while (node != cell);
        }
    }
}

// 0x1951C8: the scene's loose objects (+0x3C count, +0x40 array of 0x80-byte objects) whose x-z
// circle (+0x60/+0x68, radius +0x6C) meets the query's.
void loose_objects(std::span<u8> ram, u32 holder, const Query& q) {
    const u32 first = rd32(ram, holder + 0x40), end = first + (rd32(ram, holder + 0x3C) << 7);
    for (u32 o = first; o != end; o += 0x80) {
        if (!(ram[o + 0x5C] & 1))
            continue;
        const u32 dx = ee::sub(rd32(ram, o + 0x60), q.t.v[0]), dz = ee::sub(rd32(ram, o + 0x68), q.t.v[2]);
        const u32 d = ee::sqrt(ee::madd(ee::mul(dx, dx), dz, dz));
        if (le(ee::sub(ee::sub(d, rd32(ram, o + 0x6C)), q.rho), 0))
            hit_add(ram, o, nullptr);
    }
}

} // namespace

void scene_circle_query(std::span<u8> ram, u32 scene, const u32 (&t)[4], u32 rho) {
    const u32 entry = kScenes + 12 * scene;
    const Query q{{{t[0], t[1], t[2], t[3]}}, rho};
    const u32 root = rd32(ram, entry + 8);
    wr32(ram, kHitCount, 0);
    wr32(ram, kHitEnd, kHitList);
    store(ram, kHitCentre, q.t);
    grid_query(ram, rd32(ram, root + 0x44), load_m(ram, root), q);
    loose_objects(ram, rd32(ram, entry), q);
}

u32 scene_loose_objects(std::span<u8> ram, u32 holder, u32 q) {
    const u32 first = rd32(ram, holder + 0x40);
    const u32 count = rd32(ram, holder + 0x3C);
    const u32 end = first + (count << 7);
    if (first == end)
        return count << 7;  // v0 = count << 7 at the beq exit
    u32 v0 = 0;
    for (u32 o = first; o != end; o += 0x80) {
        if (!(rd8(ram, o + 0x5C) & 1)) {
            v0 = 0;  // the andi; the beql's delay slot is discarded when not taken
            continue;
        }
        const u32 dx = ee::sub(rd32(ram, o + 0x60), rd32(ram, q + 0x30));
        const u32 dz = ee::sub(rd32(ram, o + 0x68), rd32(ram, q + 0x38));
        const u32 d = ee::sqrt(ee::madd(ee::mul(dx, dx), dz, dz));
        v0 = le(ee::sub(ee::sub(d, rd32(ram, o + 0x6C)), rd32(ram, q + 0x40)), 0)
                 ? circle_list_add(ram, 0x2C5600, o)
                 : 0;
    }
    return v0;  // the bnel's delay slot is discarded on the exit
}

u32 scene_root_object(ByteSpan ram, u32 s) { return rd32(ram, kScenes + 12 * s + 8); }

u32 scene_holder_object(ByteSpan ram, u32 s) { return rd32(ram, kScenes + 12 * s); }

void rot_y_offset(u32 a, const u32 (&v)[4], u32 (&out)[4]) {
    const V4 x{{v[0], v[1], v[2], v[3]}};
    const V4 r = sub4(vec_mat(rot_y2(a), x), x);
    for (u32 i = 0; i < 4; i++)
        out[i] = r.v[i];
}

namespace {

// 0x1B96E8 with the position and the query centre held by value (the original reads them from
// the caller's stack and raises both to height 100.0, so the line between them is level).
// The entry is a 0x50-byte record: plane point +0x00 (also corner 0), corners +0x10..0x30,
// normal data +0x40 (x and z, negated; y dropped). The plane gate needs the two half-space
// products of the entry point, as seen from the position and from the centre, to have
// opposite signs; a failing gate returns 0, and so does a line exactly square to the normal
// (the branch to the return runs the $v0 = 0 delay slot). Then the line from the position
// through the centre must meet the entry's plane inside the entry's quad.
// What needs only the entry and the position is worked out once for all the centres looked at from there.
constexpr u32 kEyeHeight = 0x42C80000; // 100.0
struct Wall {
    V4 E0, N;
    u32 from; // the position's half-space product
    bool whole = false; // the rest is there: only for one that has passed the gate
    V4 Nn; // N normalised a second time, as in the original
    u32 nk;
    QuadFrame quad;
};
struct Look { // from the position to one centre
    V4 P, Q, Dn;
    bool turned = false; // Dn is there
};
Look look(V4 P, V4 Q) {
    P.v[1] = Q.v[1] = kEyeHeight;
    return {P, Q, {}, false};
}
void wall_of(Wall& w, ByteSpan ram, const V4& P, u32 entry) {
    w.E0 = load(ram, entry);
    const V4 nr = load(ram, entry + 0x40);
    w.N = normalize3({{ee::neg(nr.v[0]), 0, ee::neg(nr.v[2]), kOne}});
    w.from = dot3(w.N, sub4(w.E0, P));
    w.whole = false;
}
// Ordinary floats say on which side things are where it is not close; `unknown` is worked out the console's way. Its sums and products are within
// 2^-21 of the true ones, by the size of what goes in (base/certain.h); the margins here are a hundred times that and more.
float plain(u32 bits) { return std::bit_cast<float>(bits); }
bool same_side(const Wall& w, const V4& Q) { // the position and the centre are certainly on one side of the wall
    const float a = plain(w.N.v[0]) * (plain(w.E0.v[0]) - plain(Q.v[0])), b = plain(w.N.v[2]) * (plain(w.E0.v[2]) - plain(Q.v[2])), d = a + b, from = plain(w.from);
    const float size = std::abs(plain(w.N.v[0])) * (std::abs(plain(w.E0.v[0])) + std::abs(plain(Q.v[0]))) + std::abs(plain(w.N.v[2])) * (std::abs(plain(w.E0.v[2])) + std::abs(plain(Q.v[2])));
    return size < 1e9f && std::abs(plain(w.E0.v[1])) < 1e9f && std::abs(d) > 1e-4f * size + 1e-3f && std::abs(from) > 1e-3f && std::abs(from) < 1e9f && (d > 0) == (from > 0);
}
ee::Side in_wall(const Wall& w, const Look& l) { // whether the line through the wall's plane goes through the wall: within, beyond or unknown
    const float nx = plain(w.Nn.v[0]), nz = plain(w.Nn.v[2]), dx = plain(l.Dn.v[0]), dz = plain(l.Dn.v[2]), qx = plain(l.Q.v[0]), qz = plain(l.Q.v[2]);
    const float ex = plain(w.E0.v[0]), ez = plain(w.E0.v[2]), size = std::abs(ex) + std::abs(ez) + std::abs(qx) + std::abs(qz), nd = nx * dx + nz * dz;
    if (!(std::abs(nd) > 0.02f && size < 1e7f))
        return ee::Side::unknown;
    const float t = (nx * (ex - qx) + nz * (ez - qz)) / nd, x = qx + t * dx, z = qz + t * dz;
    const Mat& m = w.quad.m;
    const float X = x * plain(m[0].v[0]) + z * plain(m[2].v[0]), Y = plain(kEyeHeight), off = 1e-4f * (size + std::abs(t) + 100) / std::abs(nd); // what X may be off by
    bool sure = true;
    for (u32 i = 0; i < 4; i++) {
        const V4 &A = w.quad.T[i], &B = w.quad.T[(i + 1) % 4];
        const float ax = plain(A.v[0]) - plain(B.v[0]), ay = plain(A.v[1]) - plain(B.v[1]), x1 = X - plain(B.v[0]), y1 = Y - plain(B.v[1]);
        const float c = ax * y1 - ay * x1, by = (std::abs(ax) + std::abs(ay) + std::abs(x1) + std::abs(y1) + off) * (off + 1e-4f * (std::abs(plain(A.v[1])) + std::abs(plain(B.v[1]))));
        if (!(by < 1e15f))
            return ee::Side::unknown;
        if (c < -by)
            return ee::Side::beyond;
        sure = sure && c > by;
    }
    return sure ? ee::Side::within : ee::Side::unknown;
}
u32 entry_visible(ByteSpan ram, Wall& w, Look& l, u32 entry) {
    if (same_side(w, l.Q))
        return 0;
    if (!le(ee::mul(w.from, dot3(w.N, sub4(w.E0, l.Q))), 0))
        return 0;
    if (!l.turned)
        l.Dn = normalize3(sub4(l.Q, l.P)), l.turned = true;
    if (ee::compare(dot3(w.N, l.Dn), 0) == 0)
        return 0;
    if (!w.whole) {
        w.Nn = normalize3(w.N);
        w.nk = ee::neg(dot3(w.Nn, w.E0));
        const V4 E[4] = {w.E0, load(ram, entry + 0x10), load(ram, entry + 0x20), load(ram, entry + 0x30)};
        quad_frame(w.quad, E, w.Nn);
        w.whole = true;
    }
    if (const ee::Side side = in_wall(w, l); side != ee::Side::unknown)
        return side == ee::Side::within ? 1 : 0;
    return inside(w.quad, meet(w.Nn, w.E0, w.nk, l.Q, l.Dn)) ? 1 : 0;
}

// 0x1D5C60 on a matrix held by value: compose a Y rotation onto each row.
Mat rot_y_compose_m(const Mat& m, u32 A) {
    const auto [s, c] = sdk::vu0_sincos(A);
    const u32 cz = ee::add(0, c), ns = ee::sub(0, s);
    Mat r = m;
    for (u32 row = 0; row < 4; row++) {
        r[row].v[0] = ee::madd(ee::mul(s, m[row].v[2]), c, m[row].v[0]);
        r[row].v[2] = ee::madd(ee::mul(cz, m[row].v[2]), ns, m[row].v[0]);
    }
    return r;
}

} // namespace

u32 wall_entry_test(std::span<u8> ram, u32 pos, u32 center, u32 entry) {
    Look l = look(load(ram, pos), load(ram, center));
    Wall w;
    wall_of(w, ram, l.P, entry);
    return entry_visible(ram, w, l, entry);
}

// The original's 0x1B9898(self, ai): the AI's wall scan.
u32 ai_wall_scan(std::span<u8> ram, u32 self, u32 ai) {
    constexpr u32 kNear = 0x44BB8000;  // 1500.0 (f32@0x355040)
    constexpr u32 kFar = 0x457A0000;   // 4000.0
    constexpr u32 kStep = 0xBF490FDB;  // -pi/4 (f32@0x355044)
    for (u32 s7 = 0; s7 < 2; s7++)
        for (u32 s5 = 0; s5 < 8; s5++)
            wr32(ram, ai + 0x3CC + 0x20 * s7 + 4 * s5, 0);
    wr32(ram, ai + 0x414, 0);
    const V4 pos = load(ram, self + 0xE00);
    const u32 facing = rd32(ram, self + 0x20);
    const u32 t[4] = {pos.v[0], 0, pos.v[2], kOne};
    scene_circle_query(ram, 0, t, kFar);
    constexpr u32 kKept = 32;
    u32 kept[kKept] = {}; // whose walls these are
    Wall walls[kKept];
    for (u32 s7 = 0; s7 < 2; s7++) {
        const u32 rho = s7 == 0 ? kNear : kFar;
        Mat rot = rot_y2(facing);
        for (u32 s5 = 0; s5 < 8; s5++) {
            const V4 centre = add4(vec_mat(rot, {{0, 0, rho, kOne}}), pos);
            Look l = look(pos, centre);
            const u32 slot = ai + 0x3CC + 0x20 * s7 + 4 * s5;
            for (u32 fp = kHitList;; fp += 8) {
                if (fp == rd32(ram, kHitEnd))
                    break; // the list is spent: next direction
                const u32 obj = rd32(ram, fp);
                const u32 owner = rd32(ram, obj + 0x58);
                const u32 id = rd32(ram, obj + 0x40);
                if (id == 3 || id == 9) {
                    const u32 sub = rd32(ram, obj + 0x44);
                    const s32 count = s32(rd32(ram, id == 3 ? sub + 0x10 : sub));
                    const u32 base = id == 3 ? sub + 0x20 : sub + 0x10;
                    for (s32 i = 0; i < count; i++) {
                        const u32 entry = base + 0x50 * u32(i), at = entry / 0x50 % kKept;
                        if (kept[at] != entry)
                            wall_of(walls[at], ram, l.P, entry), kept[at] = entry;
                        const u32 hit = entry_visible(ram, walls[at], l, entry);
                        wr32(ram, slot, hit);
                        if (hit != 0)
                            break;
                    }
                }
                // The tail: a hit in the first direction of the first radius marks AI+0x414
                // with 1 when the record's +0x58 owner has a non-zero +0x6C (the beql's delay
                // slot only runs when s6 is null, so the store keeps ctxB as its base). A
                // filled slot moves to the next direction; an empty one keeps scanning.
                if (s5 == 0 && s7 == 0 && rd32(ram, slot) != 0 && owner != 0 &&
                    rd32(ram, owner + 0x6C) != 0)
                    wr32(ram, ai + 0x414, 1);
                if (rd32(ram, slot) != 0)
                    break;
            }
            rot = rot_y_compose_m(rot, kStep);
        }
    }
    return 0;
}

void body_target_to_x_frame(std::span<u8> ram, u32 out, u32 x, u32 tp) {
    const vec::V4 t = vec::sub4(vec::load(ByteSpan(ram), tp & ~15u),
                                vec::load(ByteSpan(ram), (x + 0x30) & ~15u));  // the jal 0x1D4D38
    for (u32 k = 0; k < 3; k++) {
        const vec::V4 r = vec::load(ByteSpan(ram), x + 0x10 * k);
        wr32(ram, out + 4 * k, ee::add(ee::add(ee::mul(t.v[0], r.v[0]), ee::mul(t.v[1], r.v[1])),
                                       ee::mul(t.v[2], r.v[2])));
    }
    wr32(ram, out + 12, 0x3F800000);  // the mtc1 1.0f
}

} // namespace t4r::fight
