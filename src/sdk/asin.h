#pragma once

// The SDK libm asinf chain (J8): the wrapper 0x297DA8 and its kernel __ieee754_asinf
// 0x298658 (docs/specs/sdk_libm.md). Raw IEEE-754 single-precision bits in and out, every
// arithmetic step through the shared PS2 float model (t4r::ee). asinf is the kernel alone, for
// callers that clamp to [-1, 1] first; asinf_errno adds the wrapper's error path (errno = EDOM,
// +0.0f) for the rest, through the dispatch table.

#include "base/bytes.h"

namespace t4r::sdk {

// __ieee754_asinf (the original's 0x298658).
u32 ieee754_asinf(u32 x);

// asinf (the original's 0x297DA8) for inputs in [-1, 1], where the wrapper passes the kernel's
// result through.
u32 asinf(u32 x);

// The wrapper 0x297DA8 with its error path, on EE RAM: when the library version word u32@0x353D2C
// is not -1, x is not a NaN bit pattern and 1.0 < |x| (the FPU compare, so Inf too), it stores
// EDOM (33) at the errno pointer u32@0x304B94 and returns +0.0f; otherwise the kernel's result
// (docs/specs/sdk_libm.md).
u32 asinf_errno(std::span<u8> ram, u32 x);

} // namespace t4r::sdk
