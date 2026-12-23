// The SDK libm asinf chain, ported routine by routine from the facts in
// docs/specs/sdk_libm.md: the wrapper 0x297DA8 (a passthrough for finite |x| <= 1 while the
// library version word [0x353D2C] = 1) and its kernel 0x298658. Every float step goes
// through t4r::ee so the port matches the interpreter bit for bit.

#include "sdk/asin.h"

#include "base/ee_float.h"
#include "sdk/sqrt.h"

namespace t4r::sdk {

namespace {

constexpr u32 kOne = 0x3F800000u;
constexpr u32 kHalf = 0x3F000000u;
constexpr u32 kPiO2Hi = 0x3FC90FDAu;
constexpr u32 kPiO2Lo = 0x33A22168u;
constexpr u32 kPiO4 = 0x3F490FDBu;    // pi/4, the full word (the kernel does not split it)
constexpr u32 kForce = 0x7149F2CAu;   // the FORCE_EVAL addend on the tiny path (~4.08e29)

// The kernel's two Horner chains — the same constants and order as the acos kernel's A and B
// (core/sdk/acos.cpp): A the numerator, B the denominator (ends + 1.0f).
u32 poly_a(u32 u) {
    u32 p = ee::mul(u, 0x3811EF08u);
    p = ee::add(p, 0x3A4F7F04u);
    p = ee::mul(u, p);
    p = ee::add(p, 0xBD241146u);
    p = ee::mul(u, p);
    p = ee::add(p, 0x3E4E0AA8u);
    p = ee::mul(u, p);
    p = ee::add(p, 0xBEA6B090u);
    p = ee::mul(u, p);
    return ee::add(p, 0x3E2AAAABu);
}

u32 poly_b(u32 u) {
    u32 p = ee::mul(u, 0x3D9DC62Eu);
    p = ee::add(p, 0xBF303361u);
    p = ee::mul(u, p);
    p = ee::add(p, 0x4001572Du);
    p = ee::mul(u, p);
    p = ee::add(p, 0xC019D139u);
    p = ee::mul(u, p);
    return ee::add(p, kOne);
}

} // namespace

u32 ieee754_asinf(u32 x) {
    const u32 ix = ee::abs(x);
    if (ix == kOne) // |x| == 1: x·pio2_hi + x·pio2_lo (the signed ±pi/2, 0x298690-0x2986B4)
        return ee::add(ee::mul(x, kPiO2Hi), ee::mul(x, kPiO2Lo));
    if (kOne < ix) // |x| > 1, inf, NaN: (x - x) / (x - x)
        return ee::div(ee::sub(x, x), ee::sub(x, x));

    if (!(0x3EFFFFFFu < ix)) { // |x| <= 0.499999970
        if (!(0x31FFFFFFu < ix)) {
            // FORCE_EVAL (0x298700-0x298728): x + kForce is always > 1.0 for these magnitudes,
            // so the original always returns x here; the bc1f fallthrough into the polynomial
            // is unreachable (its z = x·x was the nullified bnel delay slot).
            return x;
        }
        // asin(x) = x + x·(z·A(z)/B(z)), z = x·x.
        const u32 z = ee::mul(x, x);
        const u32 r = ee::div(ee::mul(z, poly_a(z)), poly_b(z));
        return ee::add(x, ee::mul(x, r));
    }

    // 0.5 < |x| < 1: t = (1 - |x|)·0.5, s = the libm sqrtf(t), r = (t·A(t))/B(t).
    const u32 t = ee::mul(ee::sub(kOne, ix), kHalf);
    const u32 num = ee::mul(t, poly_a(t)); // the A chain's last mul is the jal sqrtf delay slot
    const u32 s = ieee754_sqrtf(t);
    const u32 r = ee::div(num, poly_b(t));
    u32 res;
    if (0x3F799999u < ix) { // |x| > 0.975: pio2_hi - (2·(s + s·r) - pio2_lo)
        u32 f1 = ee::mul(s, r);
        f1 = ee::add(s, f1);
        f1 = ee::add(f1, f1);
        res = ee::sub(kPiO2Hi, ee::sub(f1, kPiO2Lo));
    } else { // 0.5 < |x| <= 0.975: the pi/4 split around s_hi = s with the low 12 bits cleared
        const u32 s_hi = s & 0xFFFFF000u;
        const u32 corr = ee::div(ee::sub(t, ee::mul(s_hi, s_hi)), ee::add(s, s_hi));
        const u32 f21 = ee::sub(ee::mul(ee::add(s, s), r), ee::sub(kPiO2Lo, ee::add(corr, corr)));
        res = ee::sub(kPiO4, ee::sub(f21, ee::sub(kPiO4, ee::add(s_hi, s_hi))));
    }
    // Sign fixup at 0x2989C8: bgtz on the raw bits of x (only finite 0.5 < |x| < 1 gets here).
    return (s32(x) > 0) ? res : ee::neg(res);
}

u32 asinf(u32 x) { return ieee754_asinf(x); }

u32 asinf_errno(std::span<u8> ram, u32 x) {
    const u32 r = ieee754_asinf(x);
    if (rd32(ram, 0x353D2C) == 0xFFFFFFFFu)
        return r;
    if ((x & 0x7FFFFFFFu) > 0x7F800000u) // 0x29A3A0: a NaN bit pattern
        return r;
    if (!(ee::compare(kOne, ee::abs(x)) < 0))
        return r;
    wr32(ram, rd32(ram, 0x304B94), 33); // errno = EDOM (0x2A1868 returns the pointer)
    return 0; // the error record's double 0 narrowed back: +0.0f
}

} // namespace t4r::sdk
