// The body against the stage, the original's 0x187808(f) (J4, job 8), ported from the facts in
// docs/specs/juggle_walls.md §7. Every float step goes through t4r::ee in the original's operand
// order (the EE multiplier is not symmetric), so the results match the interpreter bit for bit.

#include "fight/skeleton.h"

#include "fight/body.h"
#include "fight/demo.h"
#include "fight/stage.h"
#include "fight/vec4.h"
#include "fight/yaw.h"
#include "sdk/atan2.h"
#include "sdk/sqrt.h"

#include <initializer_list>

namespace t4r::fight {

using namespace vec;

namespace {

// Per-side tables (side = f+0x3C).
constexpr u32 kState = 0x1CE6630;  // 0x310 a side, 0x70 a bone step: +0x50 the step's offset
constexpr u32 kAnchor = 0x1CE6C50; // 0x14 a side: height, fall speed, hip tilt, spine tilt, +0x10
constexpr u32 kFoot = 0x1CE6C80;   // 0x70 a side: the planted feet (below)
constexpr u32 kNearFloor = 0x1CE6D60, kNearCeiling = 0x1CE6D80; // 16 a side: now, last, gained, lost
constexpr u32 kRecord = 0x1CE6DA0; // 0x54 a side: +0x48 surface flags, +0x4C floor, +0x50 ceiling
constexpr u32 kHead = 0x1CE6E50;   // 16 a side: the head's look vector
constexpr u32 kSample = 0x1D40EA0; // the motion sample's bones (0x253F38(0)), 0x90 each
constexpr u32 kIkLen = 0x2D8270;   // 0x14 a side: leg lengths (+0, +4), arm lengths (+8, +0xC)
constexpr u32 kLowBones = 0x2D8260; // u16[5]: the bones whose lowest one finds the floor
// Globals (f32 unless noted; the [2] ones are indexed by side).
constexpr u32 kHoldTol = 0x357404, kHoldDist2 = 0x357408; // set here for the bone steps
constexpr u32 kSnap = 0x357400;                            // u32: snap the height once
constexpr u32 kLiftStart = 0x357414;
constexpr u32 kHeadPitch = 0x357B00, kBase = 0x357B08, kGate = 0x357B10, kSink = 0x357B18,
              kHeadReach = 0x357B20;
constexpr u32 kMode = 0x357830, kView = 0x357784;         // u32 (0x1BB590, 0x197DB8)
constexpr u32 kPause = 0x3580A0, kPause2 = 0x3580AC;      // u32 (0x1A8F70: either set)

// Constants (the 0x355B48.. table read through gp, and the inline ones).
constexpr u32 kOne = 0x3F800000, kMinusOne = 0xBF800000, kHalf = 0x3F000000;
constexpr u32 kDecay = 0x3F666666;                       // 0.9
constexpr u32 kPitchMax = 0x3F060A92, kPitchMin = 0xBF060A92; // +-pi/6
constexpr u32 kEps = 0x3727C5AC;                         // 1e-5 (0x355B54, B78, B80)
constexpr u32 kFall = 0xC0D11111;                        // -6.5333 (0x355B58, B68)
constexpr u32 kKeep2 = 0x3E4CCCCD, kTake8 = 0x3F4CCCCD;  // 0.2 / 0.8 (0x355B5C / B60)
constexpr u32 kFlat = 0x3F3504F3;                        // 0.7071 (0x355B64)
constexpr u32 kTiltKeep = 0x3F4CCCCD, kTiltTake = 0x3E4CCCCD, kTiltFade = 0x3F4CCCCD; // B6C/B70/B74
constexpr u32 kUpright = 0x3F7FFF58;                     // 0.99999 (0x355B7C, B84)
constexpr u32 kHeadMax = 0x3F5DB3D7;                     // 0.866 (0x355B88)
constexpr u32 kHeadKeep = 0x3F333333, kHeadTake = 0x3E99999A, kHeadFade = 0x3F333333; // B8C/B90/B94
constexpr u32 kPio2 = 0x3FC90FDB;                        // 0x355BBC
constexpr u32 kTen = 0x41200000, kHundred = 0x42C80000, kFifty = 0x42480000, k140 = 0x430C0000,
              k130 = 0x43020000, k150 = 0x43160000, k120 = 0x42F00000, k60 = 0x42700000,
              k1200 = 0x44960000;

u32 f32at(ByteSpan ram, u32 a) { return rd32(ram, a); }

// A bone of the skeleton s (0x90 bytes): local matrix +0, world matrix +0x40, parent bone +0x80.
struct Skeleton {
    std::span<u8> ram;
    u32 s;
    u32 L(u32 i) const { return s + 0x90 * i; }
    u32 W(u32 i) const { return s + 0x90 * i + 0x40; }
    u32 T(u32 i) const { return s + 0x90 * i + 0x70; } // the world matrix's translation row
    // 0x1D57C0(W(i), parent W, L(i)): world = local times the parent's world.
    void recompose(u32 i) const {
        const u32 parent = rd32(ram, L(i) + 0x80);
        store_rows(ram, W(i), mat_mul(load_m(ram, L(i)), load_m(ram, parent + 0x40)), 4);
    }
    void recompose(std::initializer_list<u32> list) const {
        for (u32 i : list)
            recompose(i);
    }
};

// 0x1D4F58(dst, a, b): a x b through the VU0 outer product (vopmula then vopmsub); w = a.w.
V4 cross_vu(const V4& a, const V4& b) {
    return {{ee::msub(ee::mul(a.v[1], b.v[2]), b.v[1], a.v[2]), ee::msub(ee::mul(a.v[2], b.v[0]), b.v[2], a.v[0]),
             ee::msub(ee::mul(a.v[0], b.v[1]), b.v[0], a.v[1]), a.v[3]}};
}
// 0x1D4ED8(dst, a, b, f12 = t): a*t + b*(1 - t), all four lanes.
V4 lerp(const V4& a, const V4& b, u32 t) {
    const u32 u = ee::sub(kOne, t);
    V4 r;
    for (u32 l = 0; l < 4; l++)
        r.v[l] = ee::madd(ee::mul(a.v[l], t), b.v[l], u);
    return r;
}
// 0x18DE08(dst, M, A): rows 0..2 of dst = A's rows 0..2 (x, y, z) times M's rows 0..2, four lanes.
void rows3(std::span<u8> ram, u32 dst, const Mat& M, const Mat& A) {
    for (u32 k = 0; k < 3; k++) {
        V4 r;
        for (u32 l = 0; l < 4; l++)
            r.v[l] = ee::madd(ee::madd(ee::mul(M[0].v[l], A[k].v[0]), M[1].v[l], A[k].v[1]), M[2].v[l], A[k].v[2]);
        store(ram, dst + 0x10 * k, r);
    }
}
// 0x18DD88(dst, M, A): dst = A times M (0x1D57C0), then dst's row 3 = A's old row 3.
void times_keep_t(std::span<u8> ram, u32 dst, const Mat& M, const Mat& A) {
    Mat r = mat_mul(A, M);
    r[3] = A[3];
    store_rows(ram, dst, r, 4);
}
// 0x18DCC0(dst, f12 = a) with 0x18D968: rows 0..2 of the rotation by a about z, (c, s, 0, 0),
// (-s, c, 0, 0), (0, 0, 1, 0). c is the VU0 sine polynomial at pi/2 -+ a; s = +-sqrt(1 - c*c)
// with the sign of a. Row 3 is left as it was.
void rot_z(std::span<u8> ram, u32 dst, u32 a) {
    constexpr u32 c0 = 0x362E9C14, c1 = 0xB94FB21F, c2 = 0x3C08873E, c3 = 0xBE2AAAA4; // f32[4]@0x2D89B0
    const bool neg = lt(a, 0);
    const u32 t = neg ? ee::add(kPio2, a) : ee::sub(kPio2, a);
    const u32 t2 = ee::mul(t, t);
    u32 c = ee::add(0, t);
    c = ee::add(c, ee::mul(ee::mul(c3, t), t2));
    c = ee::add(c, ee::mul(ee::mul(ee::mul(c2, t), t2), t2));
    c = ee::add(c, ee::mul(ee::mul(ee::mul(ee::mul(c1, t), t2), t2), t2));
    c = ee::add(c, ee::mul(ee::mul(ee::mul(ee::mul(ee::mul(c0, t), t2), t2), t2), t2));
    c = ee::add(0, c);
    const u32 q = ee::sqrt(ee::sub(kOne, ee::mul(c, c)));
    const u32 s = neg ? ee::sub(0, q) : ee::add(0, q);
    store(ram, dst, {{ee::add(0, c), ee::add(0, s), 0, 0}});
    store(ram, dst + 0x10, {{ee::sub(0, s), ee::add(0, c), 0, 0}});
    store(ram, dst + 0x20, {{0, 0, kOne, 0}});
}
// 0x252FE0(out, m): the unit quaternion of the rotation m (rows 0..2), from the largest of the
// squared components, each sign then fixed by the matching off-diagonal sums.
V4 mat_quat(const Mat& m) {
    const u32 m00 = m[0].v[0], m01 = m[0].v[1], m02 = m[0].v[2], m10 = m[1].v[0], m11 = m[1].v[1], m12 = m[1].v[2],
              m20 = m[2].v[0], m21 = m[2].v[1], m22 = m[2].v[2];
    constexpr u32 kQuarter = 0x3E800000;
    const u32 xx = ee::mul(ee::sub(ee::sub(ee::add(m00, kOne), m11), m22), kQuarter);
    const u32 yy = ee::mul(ee::sub(ee::add(ee::sub(kOne, m00), m11), m22), kQuarter);
    const u32 zz = ee::mul(ee::add(ee::sub(ee::sub(kOne, m00), m11), m22), kQuarter);
    const u32 wz = ee::mul(ee::sub(m10, m01), kQuarter), wy = ee::mul(ee::sub(m02, m20), kQuarter),
              wx = ee::mul(ee::sub(m21, m12), kQuarter);
    const u32 xy = ee::mul(ee::add(m01, m10), kQuarter), yz = ee::mul(ee::add(m12, m21), kQuarter),
              zx = ee::mul(ee::add(m20, m02), kQuarter);
    u32 x = ee::sqrt(xx), y = ee::sqrt(yy), z = ee::sqrt(zz);
    u32 w = ee::sqrt(ee::sub(ee::sub(ee::sub(kOne, xx), yy), zz));
    auto fix = [](u32& v, u32 by) {
        if (lt(by, 0))
            v = ee::neg(v);
    };
    if (lt(yy, xx) && lt(zz, xx)) { // x largest
        fix(y, xy), fix(z, zx), fix(w, wx);
    } else if (!lt(yy, xx) && lt(zz, yy)) { // y largest
        fix(z, yz), fix(x, xy), fix(w, wy);
    } else { // z largest
        fix(x, zx), fix(y, yz), fix(w, wz);
    }
    return {{x, y, z, w}};
}
// 0x252F28(dst, a, b): the quaternion product: xyz = (a x b + b*a.w) + a*b.w, w = a.w*b.w - a.b.
V4 quat_mul(const V4& a, const V4& b) {
    V4 r = add4(add4(cross_vu(a, b), scale4(b, a.v[3])), scale4(a, b.v[3]));
    r.v[3] = ee::sub(ee::mul(a.v[3], b.v[3]), dot3(a, b));
    return r;
}

// __ieee754_asinf (0x298658) for |x| <= 1, with the polynomials of acosf.
u32 asinf_kernel(u32 x) {
    const u32 ix = ee::abs(x);
    if (ix == kOne)
        return ee::add(ee::mul(x, 0x3FC90FDA), ee::mul(x, 0x33A22168));
    auto pa = [](u32 t) { // t * (pS0 + t*(pS1 + ...)), Horner as the original
        u32 p = ee::mul(t, 0x3811EF08);
        for (u32 k : {0x3A4F7F04u, 0xBD241146u, 0x3E4E0AA8u, 0xBEA6B090u}) {
            p = ee::add(p, k);
            p = ee::mul(t, p);
        }
        return ee::mul(t, ee::add(p, 0x3E2AAAAB));
    };
    auto pb = [](u32 t) {
        u32 q = ee::mul(t, 0x3D9DC62E);
        for (u32 k : {0xBF303361u, 0x4001572Du}) {
            q = ee::add(q, k);
            q = ee::mul(t, q);
        }
        q = ee::add(q, 0xC019D139);
        q = ee::mul(t, q);
        return ee::add(q, kOne);
    };
    if (ix <= 0x3EFFFFFF) { // |x| < 0.5
        if (ix <= 0x31FFFFFF)
            return x; // huge + x > 1 always holds
        const u32 t = ee::mul(x, x);
        return ee::add(x, ee::mul(x, ee::div(pa(t), pb(t))));
    }
    const u32 t = ee::mul(ee::sub(kOne, ix), kHalf);
    const u32 p = pa(t), q = pb(t);
    const u32 s = sdk::ieee754_sqrtf(t);
    u32 r;
    if (ix > 0x3F799999) { // |x| >= 0.975
        u32 v = ee::add(s, ee::mul(s, ee::div(p, q)));
        v = ee::sub(ee::add(v, v), 0x33A22168);
        r = ee::sub(0x3FC90FDA, v);
    } else {
        const u32 df = s & 0xFFFFF000u;
        const u32 c = ee::div(ee::sub(t, ee::mul(df, df)), ee::add(s, df));
        const u32 w = ee::div(p, q);
        const u32 pp = ee::sub(ee::mul(ee::add(s, s), w), ee::sub(0x33A22168, ee::add(c, c)));
        const u32 qq = ee::sub(0x3F490FDB, ee::add(df, df));
        r = ee::sub(0x3F490FDB, ee::sub(pp, qq));
    }
    return s32(x) > 0 ? r : ee::neg(r);
}

struct Ctx {
    std::span<u8> ram;
    u32 f, frame, side;
    const SkeletonHooks& h;
    u32 asinf(u32 x) const { // 0x297DA8
        if (ee::abs(x) > kOne) {
            const u32 fa[1] = {x};
            return h.call(ram, 0x297DA8, nullptr, 0, fa, 1);
        }
        return asinf_kernel(x);
    }
    u32 floor_at(u32 point) const { return stage_floor_height(ram, point); }
    u32 floor_of(const V4& p, u32 slot) const { // the point held in the frame, as the original does
        store(ram, frame + slot, p);
        return stage_floor_height(ram, frame + slot);
    }
    void mark(u32 base, u32 bits) const { wr32(ram, base + 16 * side, rd32(ram, base + 16 * side) | bits); }
};

// The planted feet (kFoot + 0x70*side): +0x00/+0x10 the foot's offset from its planted point,
// +0x20/+0x30 the planted point, +0x40/+0x50 the point after the pitch, +0x60 the frame of the
// plant, +0x64/+0x65 active, +0x66/+0x67 the bone step it drives.
void plant_feet(const Ctx& c, const Skeleton& sk) {
    std::span<u8> ram = c.ram;
    const u32 f = c.f, side = c.side;
    const u32 rec = rd32(ram, f + 0xC0), foot = kFoot + 0x70 * side, steps = kState + 0x310 * side;
    if (ram[rec + 0x30] == 0) {
        ram[foot + 0x64] = 0;
        ram[foot + 0x65] = 0;
        return;
    }
    if (s16(rd16(ram, f + 0x9C)) < 2) {
        const u32 ia[1] = {f}, fa[1] = {ee::from_int(s32(ram[rec + 0x31]) - 1)};
        c.h.call(ram, 0x253E28, ia, 1, fa, 1);
        const u32 lift = c.floor_at(kSample + 0x70);
        for (u32 k = 0; k < 2; k++) {
            ram[foot + 0x64 + k] = 1;
            const u32 b = ram[rec + 0x2C + 2 * k];
            u32 knee = 0, step = 0;
            switch (b) {
            case 8: knee = 6, step = 2; break;
            case 12: knee = 10, step = 3; break;
            case 16: knee = 14, step = 0; break;
            case 20: knee = 18, step = 1; break;
            }
            const u32 mv = rd16(ram, f + 0x154);
            const bool mv_ok = mv == 0x706 || (mv < 0x707 ? mv == 0x412 : mv == 0x800);
            if (!knee || !mv_ok) {
                ram[foot + 0x64 + k] = 0;
                continue;
            }
            V4 D = load(ram, kSample + 0x90 * b + 0x70), C = load(ram, kSample + 0x90 * knee + 0x70);
            D.v[1] = ee::add(D.v[1], lift);
            wr32(ram, foot + 0x60, rd32(ram, f + 0xA4));
            C.v[1] = ee::add(C.v[1], lift);
            store(ram, foot + 0x20 + 16 * k, D);
            V4 E = sub4(D, C);
            const u32 len = ee::sqrt(dot3(E, E));
            E = normalize3(E);
            // The pitch: the height difference to the other fighter's anchor over 1200, clamped.
            const u32 o = side == 0 ? 1 : 0;
            const u32 dy = ee::sub(ee::add(f32at(ram, kBase + 4 * side), lift),
                                   ee::add(f32at(ram, kBase + 4 * o), f32at(ram, kAnchor + 0x14 * o)));
            u32 a = sdk::atan2f(dy, k1200);
            if (lt(kPitchMax, a))
                a = kPitchMax;
            else if (lt(a, kPitchMin))
                a = kPitchMin;
            store(ram, c.frame + 0xF0, cross_vu(E, {{0, kOne, 0, 0}}));
            quat_axis(ram, c.frame + 0xE0, c.frame + 0xF0, a);
            store_rows(ram, c.frame + 0x100, identity(), 4);
            quat_matrix(ram, c.frame + 0x100, c.frame + 0xE0);
            E = scale4(vec_mat(load_m(ram, c.frame + 0x100), E), len);
            const V4 P = add4(C, E);
            store(ram, foot + 0x40 + 16 * k, P);
            store(ram, foot + 16 * k, sub4(P, D));
            ram[foot + 0x66 + k] = u8(step);
        }
        if ((rd16(ram, f + 0x15E) & 0x3C00) != 0x400)
            return;
    }
    // Blend each active foot's offset into its bone step's offset (+0x50).
    const u32 now = rd32(ram, f + 0xA4);
    for (u32 k = 0; k < 2; k++) {
        if (!ram[foot + 0x64 + k])
            continue;
        const u32 S = steps + 0x70 * ram[foot + 0x66 + k] + 0x50;
        const u32 end = ee::from_int(s32(ram[rec + 0x30]));
        if (lt(now, end)) {
            u32 t;
            if ((rd16(ram, f + 0x15E) & 0x3C00) == 0x400) {
                t = ee::div(now, end);
                store(ram, S, {{0, 0, 0, 0}});
            } else {
                const u32 at = rd32(ram, foot + 0x60), span = ee::sub(end, at);
                if (!lt(kEps, span)) {
                    store(ram, S, load(ram, foot + 16 * k));
                    continue;
                }
                t = ee::div(ee::sub(now, at), span);
            }
            store(ram, S, lerp(load(ram, foot + 16 * k), load(ram, S), t));
        } else if (lt(now, ee::from_int(s32(ram[rec + 0x31])))) {
            store(ram, S, load(ram, foot + 16 * k));
        } else {
            const V4 v = load(ram, S);
            if (lt(kOne, dot3(v, v)))
                store(ram, S, sub4(v, scale4(normalize3(v), kOne)));
            else
                store(ram, S, {{0, 0, 0, 0}});
        }
    }
}

// The anchor height (T = kAnchor+0x14*side: +0 the height, +4 the fall speed) and the targets of the
// hip and spine tilts (+8, +0xC). A fighter on a surface object takes the object's height and
// skips the rest.
void anchor_height(const Ctx& c, const Skeleton& sk, bool paused, bool sink_mode) {
    std::span<u8> ram = c.ram;
    const u32 f = c.f, side = c.side, T = kAnchor + 0x14 * side, R = kRecord + 0x54 * side;
    const u32 rec = rd32(ram, f + 0xC0);
    const u32 view = rd32(ram, kView);
    bool lift_sink = sink_mode;
    if (view != 0 && rd32(ram, kMode) == 9)
        lift_sink = true;
    if (rd32(ram, rec + 0x28) & 0x08000000) {
        // Standing on an object: the anchor height is the object's surface under (x, z).
        V4 P = load(ram, c.frame + 0xB0);
        P.v[0] = rd32(ram, f + 0x14);
        P.v[2] = rd32(ram, f + 0x1C);
        store(ram, c.frame + 0xB0, P);
        const u32 hgt = stage_object_height(ram, R + 0x48, c.frame + 0xB0, 1);
        wr32(ram, R + 0x4C, hgt);
        wr32(ram, T, hgt);
        if (rd32(ram, R + 0x48) & 0x400)
            wr32(ram, R + 0x50, stage_layer_max_height(ram, c.frame + 0xB0, 1));
        return;
    }
    if (!paused) {
        // The floor under the body.
        u32 sink = 0;
        const bool tagged = s16(rd16(ram, f + 0x40)) == 0xD && rd16(ram, rec + 0x14) == 0xA010; // 0x1A0398
        if (!tagged) {
            u32 m = f32at(ram, sk.W(20) + 4);
            if (lt(f32at(ram, sk.W(16) + 4), m))
                m = f32at(ram, sk.W(16) + 4);
            sink = ee::add(ee::add(m, m), kOne);
            if (lt(sink, 0))
                sink = ee::mul(f32at(ram, kSink + 4 * side), ee::neg(sink));
        }
        u32 floor;
        if (ram[f + 0x18F]) {
            floor = f32at(ram, kAnchor + 0x14 * (side == 0 ? 1 : 0) + 0x10);
        } else if (ram[f + 0x261] || ram[f + 0x18E] ||
                   (s16(rd16(ram, f + 0x14C)) != 0 && lt(f32at(ram, kGate + 4 * side), f32at(ram, f + 0x34)))) {
            V4 P = load(ram, c.frame + 0xB0);
            P.v[0] = rd32(ram, f + 0x14);
            P.v[2] = rd32(ram, f + 0x1C);
            floor = c.floor_of(P, 0xB0);
        } else {
            // The five low bones sorted by height; the floor is the lowest under the ones within 150.
            V4 p[5];
            for (u32 k = 0; k < 5; k++)
                p[k] = load(ram, sk.T(rd16(ram, kLowBones + 2 * k)));
            for (u32 i = 0; i < 4; i++)
                for (u32 j = i + 1; j < 5; j++)
                    if (lt(p[j].v[1], p[i].v[1])) {
                        store(ram, c.frame + 0xB0, p[i]);
                        std::swap(p[i], p[j]);
                    }
            for (u32 k = 0; k < 5; k++)
                store(ram, c.frame + 0xC0 + 16 * k, p[k]);
            floor = c.floor_at(c.frame + 0xC0);
            for (u32 k = 1; k < 4 && lt(ee::sub(p[k].v[1], p[0].v[1]), k150); k++) {
                const u32 g = c.floor_at(c.frame + 0xC0 + 16 * k);
                if (lt(g, floor))
                    floor = g;
            }
        }
        if (lift_sink)
            floor = ee::add(floor, sink);
        if (lt(floor, 0)) {
            floor = c.floor_at(sk.T(16));
            if (lt(floor, 0)) {
                floor = c.floor_at(sk.T(20));
                if (lt(floor, 0))
                    floor = 0;
            }
        }
        // Follow the floor: fall at the fall speed while above it, ease onto it otherwise.
        const u32 h = ee::add(f32at(ram, T), f32at(ram, f + 0x4));
        wr32(ram, T, h);
        if (view | rd32(ram, kSnap)) {
            wr32(ram, T, floor);
            wr32(ram, kSnap, 0);
        } else if (lt(floor, h)) {
            const u32 v = ee::add(f32at(ram, T + 4), kFall);
            wr32(ram, T + 4, v);
            if (lt(ee::add(h, v), floor))
                wr32(ram, T + 4, ee::sub(floor, h));
            wr32(ram, T, ee::add(f32at(ram, T), f32at(ram, T + 4)));
        } else {
            const bool demo = demo_active(ram); // 0x25C028
            const u32 t = f32at(ram, T);
            wr32(ram, T, demo ? ee::add(ee::mul(t, kHalf), ee::mul(floor, kHalf))
                              : ee::add(ee::mul(t, kKeep2), ee::mul(floor, kTake8)));
            wr32(ram, T + 4, 0);
        }
        // A surface object under the anchor, or a raised floor under the knees, lifts the body.
        u32 surf = f32at(ram, kLiftStart), lift = surf;
        const u32 oh = stage_object_height(ram, R + 0x48, f + 0xE40, 1);
        wr32(ram, R + 0x4C, oh);
        const u32 need = ee::add(ee::sub(oh, f32at(ram, f + 0xE44)), k140);
        if (lt(surf, need) && lt(f32at(ram, T), need))
            surf = oh, lift = need;
        if (lt(ee::abs(f32at(ram, sk.W(13) + 4)), kFlat) && rd32(ram, f + 0xC8) == 0)
            for (u32 b : {15u, 19u}) {
                const u32 g = c.floor_at(sk.T(b));
                const u32 n = ee::add(ee::sub(g, f32at(ram, sk.T(b) + 4)), k130);
                if (lt(lift, n) && lt(f32at(ram, T), n))
                    surf = g, lift = n;
            }
        if (lt(0, lift)) {
            wr32(ram, T, lift);
            wr32(ram, T + 4, kFall);
            c.mark(kNearFloor, 0x40);
            const u32 a = c.floor_at(sk.T(16)), b = c.floor_at(sk.T(20));
            V4 C;
            u32 low;
            if (lt(a, b))
                C = load(ram, sk.T(16)), low = a;
            else
                C = load(ram, sk.T(20)), low = b;
            V4 Q = load(ram, c.frame + 0xE0);
            Q.v[0] = rd32(ram, f + 0xE40);
            Q.v[1] = surf;
            Q.v[2] = rd32(ram, f + 0xE48);
            auto tilt = [&](const V4& Cp, u32 y, u32 at) {
                V4 D = sub4(Q, Cp);
                const u32 len = ee::sqrt(ee::madd(ee::madd(ee::mul(D.v[0], D.v[0]), D.v[1], D.v[1]), D.v[2], D.v[2]));
                u32 x = c.asinf(ee::div(ee::sub(surf, y), len));
                if (lt(kOne, x))
                    x = kOne;
                if (lt(x, kMinusOne))
                    x = kMinusOne;
                wr32(ram, at, ee::add(ee::mul(f32at(ram, at), kTiltKeep), ee::mul(x, kTiltTake)));
            };
            C.v[1] = low;
            tilt(C, low, T + 8);
            const V4 hip = load(ram, sk.T(3));
            const u32 hy = c.floor_of(hip, 0xC0);
            V4 Ch = hip;
            Ch.v[1] = hy;
            tilt(Ch, hy, T + 0xC);
        } else {
            wr32(ram, T + 8, ee::mul(f32at(ram, T + 8), kTiltFade));
            wr32(ram, T + 0xC, ee::mul(f32at(ram, T + 0xC), kTiltFade));
        }
        wr32(ram, T, ee::sub(f32at(ram, T), f32at(ram, f + 0x4)));
    }
    // The anchor follows the height (while paused, the height as it stands).
    wr32(ram, f + 0xE04, ee::add(f32at(ram, f + 0xE04), f32at(ram, T)));
    wr32(ram, f + 0xE44, ee::add(f32at(ram, f + 0xE44), f32at(ram, T)));
    if (rd32(ram, R + 0x48) & 0x400) {
        const u32 ceil = stage_layer_max_height(ram, f + 0xE40, 1);
        wr32(ram, R + 0x50, ceil);
        if (lt(f32at(ram, f + 0xE44), ee::add(ceil, k140)))
            c.mark(kNearCeiling, 0x40);
    }
}

// The hip (bone 13) or spine (bone 1) tilt: the bone's world rotation turned by angle about its
// side axis, written back as its local matrix relative to bone 0 (translation kept).
void tilt_bone(const Ctx& c, const Skeleton& sk, u32 b, u32 angle, const Mat& inv0) {
    std::span<u8> ram = c.ram;
    V4 axis;
    if (lt(ee::abs(f32at(ram, sk.W(b) + 4)), kUpright))
        axis = cross_vu(load(ram, sk.W(b)), {{0, kOne, 0, 0}});
    else
        axis = load(ram, sk.W(b) + 0x20);
    store(ram, c.frame + 0xD0, axis);
    quat_axis(ram, c.frame + 0xB0, c.frame + 0xD0, angle);
    const V4 q = quat_mul(mat_quat(load_m(ram, sk.W(b))), load(ram, c.frame + 0xB0));
    store(ram, c.frame + 0xB0, q);
    quat_matrix(ram, sk.L(b), c.frame + 0xB0);
    times_keep_t(ram, sk.L(b), inv0, load_m(ram, sk.L(b)));
}

// A leg: the foot's bone step, then (when it moved) the two-bone IK from the hips, the foot's local
// rotation kept, and the toe and toe-tip translations shifted by the foot's move.
void leg(const Ctx& c, const Skeleton& sk, u32 foot, u32 upper, u32 lower, u32 toe, u32 tip, u32 heel, u32 step,
         bool paused, u32 slot) {
    std::span<u8> ram = c.ram;
    const V4 before = load(ram, sk.T(foot));
    store(ram, c.frame + slot, before);
    if (!body_bone_step(ram, sk.T(foot), sk.T(tip), sk.T(heel), c.side, step, paused, 0))
        return;
    const u32 len = kIkLen + 0x14 * c.side;
    body_two_bone_ik(ram, sk.W(13), sk.L(upper), sk.L(lower), sk.T(foot), 1, rd32(ram, len), rd32(ram, len + 4));
    sk.recompose(upper);
    sk.recompose(lower);
    const Mat inv = rigid_inverse(load_m(ram, sk.W(lower)));
    store_rows(ram, c.frame + 0x10, inv, 4);
    rows3(ram, sk.L(foot), inv, load_m(ram, sk.W(foot)));
    for (u32 b : {toe, tip})
        store(ram, sk.T(b), sub3(add3(load(ram, sk.T(b)), load(ram, sk.T(foot))), before));
}

// A toe: the toe-tip point (120, 0, +-60) of the tip bone, lifted onto the floor when below it, sets
// the toe's pitch.
void toe(const Ctx& c, const Skeleton& sk, u32 foot, u32 tip, u32 toe_bone, u32 z, u32 bit, u32 slot) {
    std::span<u8> ram = c.ram;
    const u32 ty = sk.T(tip) + 4;
    wr32(ram, ty, ee::add(f32at(ram, ty), ee::sub(f32at(ram, sk.T(foot) + 4), f32at(ram, c.frame + slot + 4))));
    V4 V = vec_mat(load_m(ram, sk.W(tip)), {{k120, 0, z, kOne}});
    const u32 g = c.floor_of(V, 0);
    if (!lt(V.v[1], g))
        return;
    V.v[1] = g;
    c.mark(kNearFloor, bit);
    V = vec_mat(rigid_inverse(load_m(ram, sk.W(tip))), V);
    store(ram, c.frame, V);
    const u32 y = ee::div(V.v[1], ee::neg(f32at(ram, sk.W(foot) + 4)));
    const u32 x = ee::sqrt(ee::add(ee::mul(V.v[0], V.v[0]), ee::mul(V.v[2], V.v[2])));
    rot_z(ram, c.frame + 0x10, sdk::atan2f(y, x));
    rows3(ram, sk.L(toe_bone), load_m(ram, sk.L(toe_bone)), load_m(ram, c.frame + 0x10));
}

// An arm: the hand's bone step, then the two-bone IK from the shoulder and the hand's local rotation
// kept.
void arm(const Ctx& c, const Skeleton& sk, u32 hand, u32 shoulder, u32 upper, u32 lower, u32 step, bool paused) {
    std::span<u8> ram = c.ram;
    const u32 r = ee::add(ee::mul(ee::abs(f32at(ram, sk.W(12) + 4)), kHundred), kFifty);
    if (!body_bone_step(ram, sk.T(hand), sk.T(hand), 0, c.side, step, paused, r))
        return;
    const u32 len = kIkLen + 0x14 * c.side;
    body_two_bone_ik(ram, sk.W(shoulder), sk.L(upper), sk.L(lower), sk.T(hand), 0, rd32(ram, len + 8),
                     rd32(ram, len + 0xC));
    sk.recompose(upper);
    sk.recompose(lower);
    const Mat inv = rigid_inverse(load_m(ram, sk.W(lower)));
    store_rows(ram, c.frame + 0x10, inv, 4);
    rows3(ram, sk.L(hand), inv, load_m(ram, sk.W(hand)));
}

} // namespace

void body_collision(std::span<u8> ram, u32 f, u32 frame, const SkeletonHooks& h) {
    const u32 side = u32(s32(s16(rd16(ram, f + 0x3C))));
    const Skeleton sk{ram, rd32(ram, rd32(ram, f + 0xF08) + 0x18C)};
    const Ctx c{ram, f, frame, side, h};

    // The modes: m = 0x1BB590(); the lift-by-sink mode is m != 9 outside the modes listed.
    const u32 m = rd32(ram, kMode);
    bool sink_mode = false;
    if (!(m - 4 < 2 || m == 0xE || m == 0xF || m == 0x10 || m == 0x12 || m == 0x13 || m == 0x14 || m == 6 || m == 8))
        sink_mode = m != 9;
    wr32(ram, kHoldTol, kTen);
    wr32(ram, kHoldDist2, kHundred);
    wr32(ram, kNearFloor + 16 * side, 0);
    wr32(ram, kNearCeiling + 16 * side, 0);
    const bool paused = rd32(ram, kPause2) != 0 || rd32(ram, kPause) != 0; // 0x1A8F70

    sk.recompose({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 18, 19, 20});
    store_rows(ram, frame + 0x50, load_m(ram, sk.W(2)), 4);

    if (!paused) {
        const u32 steps = kState + 0x310 * side;
        for (s32 k = 6; k >= 0; k--)
            store(ram, steps + 0x70 * u32(k) + 0x50, scale4(load(ram, steps + 0x70 * u32(k) + 0x50), kDecay));
        plant_feet(c, sk);
    }
    anchor_height(c, sk, paused, sink_mode);

    // The hip and spine tilts, relative to bone 0.
    const Mat inv0 = rigid_inverse(load_m(ram, sk.W(0)));
    store_rows(ram, frame + 0xE0, inv0, 4);
    const u32 T = kAnchor + 0x14 * side;
    // (The spine's gate is f32@0x355B80 after a hip tilt, @0x355B78 otherwise: both 1e-5.)
    if (lt(kEps, ee::abs(f32at(ram, T + 8))))
        tilt_bone(c, sk, 13, f32at(ram, T + 8), inv0);
    if (lt(kEps, ee::abs(f32at(ram, T + 0xC))))
        tilt_bone(c, sk, 1, f32at(ram, T + 0xC), inv0);
    sk.recompose({0, 13, 14, 15, 16, 18, 19, 20, 17, 21, 23, 25, 24, 26});

    // The legs and the toes.
    leg(c, sk, 16, 14, 15, 17, 24, 23, 0, paused, 0x90);
    leg(c, sk, 20, 18, 19, 21, 26, 25, 1, paused, 0xA0);
    toe(c, sk, 16, 24, 17, k60, 1, 0x90);
    toe(c, sk, 20, 26, 21, ee::neg(k60), 2, 0xA0);

    // The pelvis: its bone step, then bone 2's local frame re-aimed at the moved point.
    sk.recompose({1, 2, 3, 4});
    if (body_bone_step(ram, sk.T(3), sk.T(3), 0, side, 4, paused, k120)) {
        const V4 d = sub4(load(ram, sk.T(3)), load(ram, sk.T(2)));
        const V4 x = normalize3(vec_mat(rigid_inverse(load_m(ram, sk.W(1))), d));
        store(ram, sk.L(2), x);
        const V4 z0 = load(ram, sk.L(2) + 0x20);
        const V4 z = normalize3(sub4(z0, scale4(x, dot3(z0, x))));
        store(ram, sk.L(2) + 0x20, z);
        store(ram, sk.L(2) + 0x10, cross_vu(z, x));
        sk.recompose({2, 3, 4});
    }
    sk.recompose({5, 9, 6, 10, 7, 11, 8, 12});

    // The head: its look point's bone step pitches the neck (bone 3).
    {
        const V4 look = load(ram, kHead + 16 * side);
        const u32 reach = ee::sqrt(dot3(look, look));
        const V4 V = vec_mat(load_m(ram, sk.W(4)), look);
        store(ram, frame, V);
        const u32 pitch = kHeadPitch + 4 * side;
        if (!paused) {
            if (body_bone_step(ram, frame, frame, 0, side, 5, 0, f32at(ram, kHeadReach + 4 * side))) {
                u32 x = ee::div(ee::abs(ee::sub(f32at(ram, frame + 4), V.v[1])), reach);
                if (lt(kHeadMax, x))
                    x = kHeadMax;
                if (lt(f32at(ram, sk.W(2) + 0x14), 0))
                    x = ee::neg(x);
                const u32 a = c.asinf(x);
                wr32(ram, pitch, ee::add(ee::mul(f32at(ram, pitch), kHeadKeep), ee::mul(a, kHeadTake)));
            } else {
                wr32(ram, pitch, ee::mul(f32at(ram, pitch), kHeadFade));
            }
        }
        rot_z(ram, frame + 0x10, f32at(ram, pitch));
        times_keep_t(ram, sk.L(3), load_m(ram, frame + 0x10), load_m(ram, sk.L(3)));
    }

    // The arms.
    arm(c, sk, 12, 9, 10, 11, 3, paused);
    arm(c, sk, 8, 5, 6, 7, 2, paused);

    // The near masks: last frame's word, then the bits gained and lost.
    for (u32 base : {kNearFloor, kNearCeiling}) {
        const u32 a = base + 16 * side;
        const u32 now = rd32(ram, a), last = rd32(ram, a + 4), diff = now ^ last;
        wr32(ram, a + 0xC, diff & last);
        wr32(ram, a + 8, diff & now);
        wr32(ram, a + 4, now);
    }
}

} // namespace t4r::fight
