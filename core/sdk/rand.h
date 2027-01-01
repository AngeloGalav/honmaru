#pragma once

// The game's LCG random (J4). The original's 0x2A2538: a pointer global at 0x304B94 selects a
// state block whose word +0x58 holds the state; each call advances it and returns the low
// 31 bits. Facts in docs/specs/move_setup.md "Shared callees".

#include "base/bytes.h"

namespace t4r::sdk {

// The original's 0x2A2538(): state = *(block+0x58) with block = *(0x304B94);
// state = state * 0x41C64E6D + 0x3039 (low 32 bits), stored back; returns state & 0x7FFFFFFF.
u32 rand_lcg(std::span<u8> ram);
constexpr u32 rand_next(u32 state) { return state * 0x41C64E6Du + 0x3039u; } // the draw is its low 31 bits
u32 rand_skip(std::span<u8> ram, u32 n); // n draws that somebody else makes, from the state it gives back
u32 rand_unit(u32 r);                    // a draw as rand_float_0_to_1 has it

// The original's 0x2A2528(v): stores v to block+0x58 (the LCG state), with block = *(0x304B94);
// the seed setter of rand_lcg. The return value (0x30000000) is incidental, callers ignore it.
void rand_lcg_seed(std::span<u8> ram, u32 v);

// The original's 0x1D4520(): draws rand_lcg(), converts it with cvt.s.w and divides by 2^31
// (0x4F000000); rand_lcg returns the low 31 bits, so the f32 result bits are in [0, 1).
u32 rand_float_0_to_1(std::span<u8> ram);

// The original's 0x20E038(n): weighted pick over n choices, shared by many callers.
// r = rand_lcg(); state = lw 0x3569D8; 0x3569D8 = state*5 + 3; p = n * ((r + state) & 0x7FFF)
// (32-bit wrap - the original's mult writes rd = low); p = p >= 0 ? p : p + 0x7FFF;
// returns p >> 15 (arithmetic).
s32 rand_pick(std::span<u8> ram, s32 n);

// The original's 0x2A1868(): returns u32@0x304B94, the libc block whose word +0 is errno; the
// libm error handlers store errno there (docs/specs/sdk_libm.md).
u32 errno_location(ByteSpan ram);

// fn @ 0x29A290(rec): one of the exception handlers the libm wrappers call with a pointer to
// the exception record (name string at +4, a double at +8 — docs/specs/sdk_libm.md). It reads
// the double at rec+8, compares it with itself through double_compare_regs and discards the
// answer — the compiler's leftover of a NaN check — then returns 0; the errno write is the
// sibling handlers' job. Meaning of the leftover check unknown.
u32 libm_error_handler(std::span<u8> ram, u32 rec);

} // namespace t4r::sdk
