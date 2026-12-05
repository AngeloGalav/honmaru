#pragma once

// The game's LCG random (J4). The original's 0x2A2538: a pointer global at 0x304B94 selects a
// state block whose word +0x58 holds the state; each call advances it and returns the low
// 31 bits. Facts in docs/specs/move_setup.md "Shared callees".

#include "base/bytes.h"

namespace t4r::sdk {

// The original's 0x2A2538(): state = *(block+0x58) with block = *(0x304B94);
// state = state * 0x41C64E6D + 0x3039 (low 32 bits), stored back; returns state & 0x7FFFFFFF.
u32 rand_lcg(std::span<u8> ram);

// The original's 0x20E038(n): weighted pick over n choices, shared by many callers.
// r = rand_lcg(); state = lw 0x3569D8; 0x3569D8 = state*5 + 3; p = n * ((r + state) & 0x7FFF)
// (32-bit wrap - the original's mult writes rd = low); p = p >= 0 ? p : p + 0x7FFF;
// returns p >> 15 (arithmetic).
s32 rand_pick(std::span<u8> ram, s32 n);

} // namespace t4r::sdk
