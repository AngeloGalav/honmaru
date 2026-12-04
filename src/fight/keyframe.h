#pragma once

// Reaction keyframe sampling (J4): the shared callees of the position-follow and yaw steps of
// the move-setup step fn @ 0x1A25A8. The facts are in docs/specs/move_setup.md.

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x182CC8(buf, fighter): scales the 6-float parameter vector at buf in place —
// elements 0, 8, 0x10, 0x18 by (float fighter+0xDB4 + float fighter+0x100), elements 4 and 0x14
// by float fighter+0xDB8.
void keyframe_scale(std::span<u8> ram, u32 buf, u32 fighter);

// The original's 0x184508(source, dst, row, count): fetch one keyframe row from a compressed
// keyframe table into dst (count s16 values). Block 0 holds a u16 row count at +0x00 and the
// base row at +0x02; a row index below count-1 copies the base row then applies
// `s16((row-1) & 0xF) + 1` chained delta ops per element from the group bitstream (u16
// word-offset table at +0x116, one entry per 16-row group; each element's control word carries
// the next control word's word offset in its low 9 bits and 7 payload bits above). Any other
// row copies the raw block at +0x8C verbatim. Delta codes (4-bit): 0 none; 1/2/3 =
// (−84/−20/−4 + 6/4/2-bit value) << s1 added; 4/5/6 = (1/5/21 + 2/4/6-bit value) << s1 added;
// 7 = 12-bit signed absolute value << s1. A second nibble n after a code ≥ 8 repeats that code
// n+1 times total. s1 = 4 when bit (element/3) of 0xFF00FFBC is set, else 2.
void keyframe_row_decode(std::span<u8> ram, u32 source, u32 dst, s32 row, s32 count);

} // namespace t4r::fight
