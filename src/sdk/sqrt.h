#pragma once

// The SDK libm sqrtf (J4): __ieee754_sqrtf at 0x299310 — the integer-restoring square root
// with round-to-nearest (docs/specs/sdk_libm.md). This is what acosf calls; it can differ
// from the hardware sqrt.s model in t4r::ee by 1 ulp, so acosf must use this one. Raw
// IEEE-754 single-precision bits in and out.

#include "base/bytes.h"

namespace t4r::sdk {

// __ieee754_sqrtf (the original's 0x299310).
u32 ieee754_sqrtf(u32 x);

} // namespace t4r::sdk
