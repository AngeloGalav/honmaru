// The SDK libm sinf/cosf family, ported routine by routine from the facts in
// docs/specs/sdk_libm.md. Every float step goes through t4r::ee so the port matches the
// interpreter bit for bit; integer steps mirror the original's integer arithmetic exactly
// (including the exponent-field tricks).

#include "sdk/trig.h"

#include <bit>

#include "base/ee_float.h"

namespace t4r::sdk {

namespace {

// The multi-word pi/2 split (constants inline in the original; they sum to pi/2 to ~46 bits).
constexpr u32 kPiO2_1 = 0x3FC90F80u; // 1.5707855
constexpr u32 kPiO2_1t = 0x37354443u; // 1.0804e-05
constexpr u32 kPiO2_2t = 0x37354400u; // 1.0804e-05
constexpr u32 kPiO2_3t = 0x2E85A308u; // 6.077e-11
constexpr u32 kPiO2_3tP = 0x2E85A300u; // 6.077e-11 (level-3 variant)
constexpr u32 kPiO2_4t = 0x248D3132u; // 6.123e-17

// The original's table at 0x353BB0: float(n * pi/2) with the low byte cleared, n = 1..31
// (verified against the ROM). Computed here from pi rather than copied.
u32 ipio2_top(int n) {
    const float v = float(n * 1.57079632679489661923195840395);
    return std::bit_cast<u32>(v) & 0xFFFFFF00u;
}

} // namespace

u32 kernel_cosf(u32 x, u32 y) {
    const u32 ax = x & 0x7FFFFFFFu;
    // |x| <= 0x31FFFFFF (~2.35e-9): (int)x == 0 (cvt.w.s truncates) -> exactly 1.0f.
    if (!(0x31FFFFFFu < ax) && ee::to_int(x) == 0)
        return 0x3F800000u;

    const u32 z = ee::mul(x, x);
    u32 p = ee::mul(z, 0xAD47D74Eu);
    p = ee::add(p, 0x310F74F6u);
    p = ee::mul(z, p);
    p = ee::add(p, 0xB493F27Cu);
    p = ee::mul(z, p);
    p = ee::add(p, 0x37D00D01u);
    p = ee::mul(z, p);
    p = ee::add(p, 0xBAB60B61u);
    p = ee::mul(z, p);
    p = ee::add(p, 0x3D2AAAABu); // + 1/24
    const u32 zp = ee::mul(z, p); // the original's f1, set in a delay slot on both paths

    if (0x3E999999u < ax) {
        // |x| > 0.3: split 1 - (z/2 - (z^2*p - x*y)) around a pivot f4 so the intermediates
        // stay near 1. f4 = 0.28125f for |x| > 0.78125, else the bits of |x|/2 (exponent - 1).
        const u32 f4 = (0x3F480000u < ax) ? 0x3E900000u : (ax - 0x01000000u);
        u32 f2 = ee::sub(ee::mul(z, zp), ee::mul(x, y));
        u32 f0 = ee::sub(ee::mul(z, 0x3F000000u), f4);
        const u32 f1 = ee::sub(0x3F800000u, f4);
        f0 = ee::sub(f0, f2);
        return ee::sub(f1, f0);
    }
    u32 f1 = ee::sub(ee::mul(z, zp), ee::mul(x, y));
    const u32 f0 = ee::sub(ee::mul(z, 0x3F000000u), f1);
    return ee::sub(0x3F800000u, f0);
}

u32 kernel_sinf(u32 x, u32 y, bool reduced) {
    const u32 ax = x & 0x7FFFFFFFu;
    if (!(0x31FFFFFFu < ax) && ee::to_int(x) == 0)
        return x;

    const u32 z = ee::mul(x, x);
    const u32 x3 = ee::mul(z, x);
    u32 p = ee::mul(z, 0x2F2EC9D3u);
    p = ee::add(p, 0xB2D72F34u);
    p = ee::mul(z, p);
    p = ee::add(p, 0x3638EF1Bu);
    p = ee::mul(z, p);
    p = ee::add(p, 0xB9500D01u);
    p = ee::mul(z, p);
    p = ee::add(p, 0x3C088889u); // + 1/120

    if (!reduced) {
        u32 f0 = ee::add(ee::mul(z, p), 0xBE2AAAABu); // - 1/6
        return ee::add(x, ee::mul(x3, f0));
    }
    u32 f0 = ee::sub(ee::mul(y, 0x3F000000u), ee::mul(x3, p));
    f0 = ee::mul(z, f0);
    f0 = ee::sub(ee::sub(f0, y), ee::mul(x3, 0xBE2AAAABu));
    return ee::sub(x, f0);
}

RemPio2 rem_pio2f(u32 x) {
    const u32 s0 = x & 0x7FFFFFFFu; // |x| bits
    const bool pos = s0 == x;       // the original branches on the raw bits (blez)

    // |x| <= pi/4: no reduction.
    if (!(0x3F490FD8u < s0))
        return {0, x, 0u};

    // pi/4 < |x| <= 3pi/4: n = +-1, subtract pi/2 in two or three words. The original adds
    // signed copies of the split words (x - pi/2 for x > 0, x + pi/2 for x < 0).
    if (!(0x4016CBE3u < s0)) {
        const u32 sgn = pos ? 0x80000000u : 0u; // flip the constants for x > 0
        u32 f12 = ee::add(x, kPiO2_1 ^ sgn);
        u32 c = kPiO2_1t ^ sgn;
        if ((s0 & 0xFFFFFFF0u) == 0x3FC90FD0u) {
            // |x| within 16 ulps of pi/2: three-word split.
            f12 = ee::add(f12, kPiO2_2t ^ sgn);
            c = kPiO2_3t ^ sgn;
        }
        const u32 r = ee::add(f12, c);
        const u32 e = ee::add(ee::sub(f12, r), c);
        return {pos ? 1 : -1, r, e};
    }

    // inf/NaN: the original stores x - x and returns 0.
    if (0x7F7FFFFFu < s0) {
        const u32 nan = ee::sub(x, x);
        return {0, nan, nan};
    }

    // |x| > 3pi/4 (finite): n = trunc(|x| * 2/pi + 0.5), then the correction chain.
    // (For finite |x| > 201.060546875 the original takes a Payne-Hanek path instead; here
    // this chain runs for every n — see the header.)
    const u32 fn = ee::from_int(ee::to_int(ee::add(ee::mul(s0, 0x3F22F984u), 0x3F000000u)));
    u32 f3 = ee::mul(fn, kPiO2_1t);
    u32 f4 = ee::sub(s0, ee::mul(fn, kPiO2_1));
    u32 r = ee::sub(f4, f3);
    const s32 n = ee::to_int(fn);

    if (n < 32 && (s0 & 0xFFFFFF00u) != ipio2_top(n)) {
        // |x|'s top 24 bits differ from n*pi/2's: no cancellation, the two-word split is
        // enough. (A table MATCH means cancellation and falls through to the levels, as does
        // every n >= 32.)
        u32 e = ee::sub(f4, r);
        e = ee::sub(e, f3);
        return pos ? RemPio2{n, r, e} : RemPio2{-n, ee::neg(r), ee::neg(e)};
    }

    // Level 2: add the pi/2 second-word correction when r lost >= 9 leading bits.
    const s32 exp_x = s0 >> 23;
    u32 f1 = r;
    if (exp_x - s32((r >> 23) & 0xFF) >= 9) {
        const u32 f5 = f4;
        const u32 g3 = ee::mul(fn, kPiO2_2t);
        f1 = ee::mul(fn, kPiO2_3t);
        f4 = ee::sub(f4, g3);
        u32 f0 = ee::sub(ee::sub(f5, f4), g3);
        f3 = ee::sub(f1, f0);
        r = ee::sub(f4, f3);
        // Level 3: add the third-word corrections when r lost >= 26 leading bits.
        if (exp_x - s32((r >> 23) & 0xFF) >= 0x1A) {
            const u32 f5b = f4;
            const u32 g3 = ee::mul(fn, kPiO2_3tP);
            u32 g2 = ee::mul(fn, kPiO2_4t);
            f4 = ee::sub(f4, g3);
            u32 f0 = ee::sub(ee::sub(f5b, f4), g3);
            f3 = ee::sub(g2, f0);
            r = ee::sub(f4, f3);
        }
    }
    u32 e = ee::sub(f4, r);
    e = ee::sub(e, f3);
    if (pos)
        return {n, r, e};
    return {-n, ee::neg(r), ee::neg(e)};
}

u32 cosf(u32 x) {
    const u32 ax = x & 0x7FFFFFFFu;
    if (!(0x3F490FD8u < ax))
        return kernel_cosf(x, 0u);
    if (0x7F7FFFFFu < ax)
        return ee::sub(x, x);
    const RemPio2 q = rem_pio2f(x);
    switch (u32(q.n) & 3u) {
    case 0: return kernel_cosf(q.r, q.c);
    case 1: return ee::neg(kernel_sinf(q.r, q.c, true));
    case 2: return ee::neg(kernel_cosf(q.r, q.c));
    default: return kernel_sinf(q.r, q.c, true);
    }
    return 0; // unreachable
}

u32 sinf(u32 x) {
    const u32 ax = x & 0x7FFFFFFFu;
    if (!(0x3F490FD8u < ax))
        return kernel_sinf(x, 0u, false);
    if (0x7F7FFFFFu < ax)
        return ee::sub(x, x);
    const RemPio2 q = rem_pio2f(x);
    switch (u32(q.n) & 3u) {
    case 0: return kernel_sinf(q.r, q.c, true);
    case 1: return kernel_cosf(q.r, q.c);
    case 2: return ee::neg(kernel_sinf(q.r, q.c, true));
    default: return ee::neg(kernel_cosf(q.r, q.c));
    }
    return 0; // unreachable
}

u32 sin_poly(u32 x) {
    using namespace ee;
    // The table at 0x2B6330 (verified against the disc): the public Sony VU0 sinf
    // coefficients, the same four the VU0 form at 0x1D4C60 loads.
    constexpr u32 kC0 = 0x362E9C14u, kC1 = 0xB94FB21Fu, kC2 = 0x3C08873Eu,
                kC3 = 0xBE2AAAA4u;
    const u32 x2 = mul(x, x);
    const u32 x3 = mul(x2, x);
    u32 acc = add(0u, x);  // adda.s with f3 = 0
    const u32 x5 = mul(x3, x2);
    acc = madd(acc, x3, kC3);
    const u32 x7 = mul(x5, x2);
    acc = madd(acc, x5, kC2);
    const u32 x9 = mul(x7, x2);
    acc = madd(acc, x7, kC1);
    return madd(acc, x9, kC0);
}

u32 cos_poly(u32 x) {
    constexpr u32 kPio2 = 0x3FC90FDBu;  // the float at 0x355158
    const u32 a = ee::compare(x, 0u) < 0 ? ee::add(x, kPio2) : ee::sub(kPio2, x);
    return sin_poly(a);
}

u32 sin_poly_fold(u32 x) {
    constexpr u32 kPio2 = 0x3FC90FDBu;  // the float at 0x355150
    constexpr u32 kPi = 0x40490FDBu;    // the float at 0x355154
    if (ee::compare(kPio2, x) < 0)
        x = ee::sub(kPi, x);
    else if (ee::compare(x, kPio2 ^ 0x80000000u) < 0)
        x = ee::sub(kPi ^ 0x80000000u, x);
    return sin_poly(x);
}

} // namespace t4r::sdk
