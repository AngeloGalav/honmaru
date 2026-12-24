// The SDK libm acosf chain, ported routine by routine from the facts in
// docs/specs/sdk_libm.md: the wrapper 0x297CA8 (a passthrough for finite |x| <= 1 while the
// library version word [0x353D2C] = 1) and its kernel 0x298228. Every float step goes
// through t4r::ee so the port matches the interpreter bit for bit.

#include "sdk/acos.h"

#include "base/ee_float.h"
#include "base/memo.h"
#include "sdk/sqrt.h"

namespace t4r::sdk {

namespace {

constexpr u32 kOne = 0x3F800000u;
constexpr u32 kHalf = 0x3F000000u;
constexpr u32 kPi = 0x40490FDBu;    // acos(-1)
constexpr u32 kPiHi = 0x40490FDAu;  // pi with the low 12 mantissa bits cleared
constexpr u32 kPiO2 = 0x3FC90FDBu;  // pi/2
constexpr u32 kPiO2Hi = 0x3FC90FDAu;
constexpr u32 kPiO2Lo = 0x33A22168u;

// The kernel's polynomials (constants inline in the original's lui/ori pairs), evaluated in
// the original's Horner order. A is the numerator, B the denominator (ends + 1.0f); all
// three bands use the same two chains.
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

static u32 ieee754_acosf_of(u32 x) {
    const u32 ix = ee::abs(x);
    if (ix == kOne)
        return (x & 0x80000000u) ? kPi : 0u; // acos(-1) / acos(+1)
    if (kOne < ix) // |x| > 1, inf, NaN: (x - x) / (x - x)
        return ee::div(ee::sub(x, x), ee::sub(x, x));

    if (!(0x3EFFFFFFu < ix)) { // |x| <= 0.499999970
        if (!(0x23000000u < ix))
            return kPiO2; // |x| <= 2^-122: pi/2 exactly
        // acos(x) = (pio2_hi + pio2_lo) - x - x*(u*A(u)/B(u)) with u = x*x, the two pi/2
        // words folded around x in the original's order: pio2_hi - (x - (pio2_lo - x*r)).
        const u32 u = ee::mul(x, x);
        const u32 r = ee::div(ee::mul(u, poly_a(u)), poly_b(u));
        u32 f0 = ee::sub(kPiO2Lo, ee::mul(x, r));
        f0 = ee::sub(x, f0);
        return ee::sub(kPiO2Hi, f0);
    }

    // 0.5 < |x| < 1: t = (1 - |x|)/2 (built as 1-x or x+1, then halved), s = sqrt(t), and
    // the correction r = t*A(t)/B(t) scales s.
    const bool neg = (x & 0x80000000u) != 0;
    const u32 t = neg ? ee::mul(ee::add(x, kOne), kHalf) : ee::mul(ee::sub(kOne, x), kHalf);
    const u32 s = ieee754_sqrtf(t);
    if (neg) {
        // acos(x) = pi_hi - 2*(s + s*r - pio2_lo), r = t*A(t)/B(t)
        const u32 r = ee::div(ee::mul(t, poly_a(t)), poly_b(t));
        u32 f0 = ee::sub(ee::mul(r, s), kPiO2Lo);
        f0 = ee::add(s, f0);
        return ee::sub(kPiHi, ee::add(f0, f0));
    }
    // x > 0.5: s_hi is s with the low 12 mantissa bits cleared; (t - s_hi*s_hi)/(s + s_hi)
    // is the exact leftover of the square root.
    const u32 s_hi = s & 0xFFFFF000u;
    const u32 corr = ee::div(ee::sub(t, ee::mul(s_hi, s_hi)), ee::add(s, s_hi));
    const u32 r = ee::div(ee::mul(t, poly_a(t)), poly_b(t));
    u32 f0 = ee::add(ee::mul(r, s), corr);
    f0 = ee::add(s_hi, f0);
    return ee::add(f0, f0);
}
u32 ieee754_acosf(u32 x) {
    static constinit Memo32<> s_last;
    u32 r[1];
    s_last.get(x, r, [x](u32* to) { *to = ieee754_acosf_of(x); });
    return r[0];
}

u32 acosf(u32 x) { return ieee754_acosf(x); }

u32 acosf_errno(std::span<u8> ram, u32 x) {
    const u32 r = ieee754_acosf(x);
    if (rd32(ram, 0x353D2C) == 0xFFFFFFFFu)
        return r;
    if ((x & 0x7FFFFFFFu) > 0x7F800000u) // 0x29A3A0: a NaN bit pattern
        return r;
    if (!(ee::compare(kOne, ee::abs(x)) < 0))
        return r;
    wr32(ram, rd32(ram, 0x304B94), 33); // errno = EDOM (0x2A1868 returns the pointer)
    return 0;
}

} // namespace t4r::sdk
