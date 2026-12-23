#pragma once

// The SDK libm modff (J4): the original's 0x297A90. Splits a float into integer and fractional
// parts; works on raw IEEE-754 single-precision bits (facts in docs/specs/move_setup.md).

#include "base/bytes.h"

namespace t4r::sdk {

// modff(x, &iptr) (the original's 0x297A90): returns {fraction bits, integer-part bits}.
// |x| >= 2^23 gives fraction ±0 and integer x; |x| < 1 gives fraction x and integer ±0;
// otherwise the mantissa bits below the binary point are split off and the fraction is
// computed as x − integer with the PS2 float model.
std::pair<u32, u32> modff(u32 x);

} // namespace t4r::sdk
