#pragma once

// The SDK libm acosf chain (J4): the wrapper 0x297CA8 and its kernel __ieee754_acosf
// 0x298228 (docs/specs/sdk_libm.md). Raw IEEE-754 single-precision bits in and out, every
// arithmetic step through the shared PS2 float model (t4r::ee). The wrapper's POSIX
// error-handling paths (NaN/Inf inputs and finite |x| > 1, which set errno and return the
// handler's value — +0.0f for |x| > 1, verified in the interpreter) are not reproduced: the
// only fight-core caller, the quaternion slerp at 0x252D38, clamps its input to [-1, 1]
// first, so with the library version word [0x353D2C] = 1 the wrapper is a passthrough there.

#include "base/bytes.h"

namespace t4r::sdk {

// __ieee754_acosf (the original's 0x298228).
u32 ieee754_acosf(u32 x);

// acosf (the original's 0x297CA8); identical to the kernel for every input the fight core
// can produce — see the note above about the error paths.
u32 acosf(u32 x);

} // namespace t4r::sdk
