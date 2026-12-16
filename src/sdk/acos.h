#pragma once

// The SDK libm acosf chain (J4): the wrapper 0x297CA8 and its kernel __ieee754_acosf
// 0x298228 (docs/specs/sdk_libm.md). Raw IEEE-754 single-precision bits in and out, every
// arithmetic step through the shared PS2 float model (t4r::ee). acosf is the kernel alone, for
// callers that clamp to [-1, 1] first (the slerp 0x252D38); acosf_errno adds the wrapper's error
// path (errno = EDOM, +0.0f) for the rest, through the dispatch table.

#include "base/bytes.h"

namespace t4r::sdk {

// __ieee754_acosf (the original's 0x298228).
u32 ieee754_acosf(u32 x);

// acosf (the original's 0x297CA8) for inputs in [-1, 1], where the wrapper passes the kernel's
// result through.
u32 acosf(u32 x);

// The wrapper 0x297CA8 with its error path, on EE RAM: when the library version word u32@0x353D2C
// is not -1, x is not a NaN bit pattern and 1.0 < |x| (the FPU compare, so Inf too), it stores
// EDOM (33) at the errno pointer u32@0x304B94 and returns +0.0f; otherwise the kernel's result
// (docs/specs/sdk_libm.md).
u32 acosf_errno(std::span<u8> ram, u32 x);

} // namespace t4r::sdk
