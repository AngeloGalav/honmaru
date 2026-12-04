#pragma once

// The game's LCG random (J4). The original's 0x2A2538: a pointer global at 0x304B94 selects a
// state block whose word +0x58 holds the state; each call advances it and returns the low
// 31 bits. Facts in docs/specs/move_setup.md "Shared callees".

#include "base/bytes.h"

namespace t4r::sdk {

// The original's 0x2A2538(): state = *(block+0x58) with block = *(0x304B94);
// state = state * 0x41C64E6D + 0x3039 (low 32 bits), stored back; returns state & 0x7FFFFFFF.
u32 rand_lcg(std::span<u8> ram);

} // namespace t4r::sdk
