#pragma once

// The SDK libm sinf/cosf family (J4): the originals' 0x297B30 (sinf), 0x297988 (cosf), their
// range reducer 0x298F30 and the two polynomial kernels 0x299EF0 / 0x299448. Facts in
// docs/specs/sdk_libm.md. Raw IEEE-754 single-precision bits in and out, every arithmetic step
// through the shared PS2 float model (t4r::ee), so the port and the interpreter agree bit for
// bit. Bit-exact for |x| <= 201.060546875; beyond that the original switches to a Payne-Hanek
// routine (0x2995A0) that is not ported — no fight-core caller gets there (angles stay within
// +-pi), but the port diverges there.

#include "base/bytes.h"

namespace t4r::sdk {

// cosf (the original's 0x297988).
u32 cosf(u32 x);

// sinf (the original's 0x297B30).
u32 sinf(u32 x);

// __kernel_cosf (the original's 0x299448): cos of a value already reduced to |x| <= pi/4,
// with y the reduction's correction term. The original's third argument is ignored (it
// re-derives everything from |x|).
u32 kernel_cosf(u32 x, u32 y);

// __kernel_sinf (the original's 0x299EF0). reduced selects the original's a1 != 0 form, the
// one used after range reduction (the direct form folds y = 0 differently).
u32 kernel_sinf(u32 x, u32 y, bool reduced);

// __ieee754_rem_pio2f (the original's 0x298F30): reduces x into r + c (r + c ~= x - n*pi/2,
// |r + c| <= pi/4) and returns the quadrant n (negative when x is). The Payne-Hanek band
// (finite |x| > 201.060546875) falls through the small-n path here instead.
struct RemPio2 {
    s32 n;
    u32 r, c;
};
RemPio2 rem_pio2f(u32 x);

} // namespace t4r::sdk
