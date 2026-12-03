#pragma once

// The SDK libm atan chain (J4). The facts are in docs/specs/sdk_libm.md: the atan2f wrapper
// (the original's 0x297EA8), its core (0x2989F8) and atanf (0x2976E0). Everything works on raw
// IEEE-754 single-precision bits and runs every arithmetic step through the shared PS2 float
// model (t4r::ee), so the port and the interpreter agree bit for bit.

#include "base/bytes.h"

namespace t4r::sdk {

// atanf (the original's 0x2976E0).
u32 atanf(u32 x);

// atan2f (the original's 0x297EA8). The wrapper's (0, 0) domain-error path writes errno in the
// original (not ported, a side effect only); its return value, +0.0f, is reproduced here.
u32 atan2f(u32 y, u32 x);

} // namespace t4r::sdk
