// The SDK libm sqrtf, ported routine by routine from the facts in docs/specs/sdk_libm.md:
// __ieee754_sqrtf at 0x299310. The integer steps mirror the original's integer arithmetic
// exactly (including the signed compares and the arithmetic shifts); the few float steps go
// through t4r::ee.

#include "sdk/sqrt.h"

#include "base/ee_float.h"

namespace t4r::sdk {

u32 ieee754_sqrtf(u32 x) {
    if ((x & 0x7F800000u) == 0x7F800000u) // inf/nan: x*x + x
        return ee::add(ee::mul(x, x), x);
    if (s32(x) <= 0) {
        if ((x & 0x7FFFFFFFu) == 0)
            return x; // +-0 -> x
        return ee::div(0u, 0u); // negative: (x - x) / (x - x)
    }

    s32 a1 = s32(x);
    s32 a2 = a1 >> 23; // the exponent field (0 for subnormals)
    if (a2 == 0) { // subnormal: shift left until bit 23 (the implicit 1's place), count
        s32 shifts = 0;
        while ((u32(a1) & 0x00800000u) == 0) {
            a1 <<= 1;
            ++shifts;
        }
        a2 = 1 - shifts;
    }
    a2 -= 0x7F; // the unbiased exponent
    const u32 parity = u32(a2) & 1u;
    a2 >>= 1; // sra: half the exponent for the result
    u32 m = (u32(a1) & 0x7FFFFFu) | 0x800000u; // the mantissa with the implicit 1
    m <<= parity; // odd exponents shift the mantissa (the sqrt takes an even power of 2)
    const s32 t0 = a2 << 23;
    u32 rem = m << 1;

    // The restoring integer square root (the original's loop, 25 passes from 2^24 down):
    // the compare is the original's signed slt, and the remainder is shifted once more on
    // the last pass. The remainder stays below the trial value, so it never overflows.
    u32 acc = 0, root = 0;
    for (u32 bit = 0x01000000u; bit; bit >>= 1) {
        const u32 trial = root + bit;
        if (s32(rem) >= s32(trial)) {
            rem -= trial;
            root = trial + bit;
            acc += bit;
        }
        rem <<= 1;
    }
    if (rem != 0)
        acc += acc & 1u; // round to odd, so the shift down rounds to nearest
    acc = u32(s32(acc) >> 1);
    return acc + 0x3F000000u + u32(t0);
}

} // namespace t4r::sdk
