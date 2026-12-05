#pragma once

// SDK float conversion helpers (J4). The original treats the bit pattern as plain IEEE-754
// binary32 here, not with the EE FPU's rules. Facts in docs/specs/ai.md.

#include "base/bytes.h"

namespace t4r::sdk {

// The original's 0x29F110 (with its decomposer 0x29E780): convert IEEE-754 bits to u32,
// truncating toward zero. Zero, subnormals, NaN and any negative give 0; +Inf and finite
// values with unbiased exponent >= 32 give 0xFFFFFFFF.
u32 fptoui_sat(u32 x);

} // namespace t4r::sdk
