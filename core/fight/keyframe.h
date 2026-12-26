#pragma once

// Reaction keyframe sampling (J4): the shared callees of the position-follow and yaw steps of
// the move-setup step fn @ 0x1A25A8. The facts are in docs/specs/move_setup.md.

#include "base/bytes.h"
#include "fight/motion_work.h"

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

// The original's 0x1847D0(source, out, fighter, blend): samples the source's keyframe table at
// float `blend` into the 6-float parameter vector at out (elements at 0, 4, 8, 0x10, 0x14, 0x18
// — +0xC is a hole and left untouched). With frac/int = modff(blend): when the fighter's mode
// (+0x4C) is in [1, 7] and the global 0x2DFBBC is neither 0x2DFC44 nor 0x2DFC84, row
// (int)blend is taken directly; otherwise rows int and int+1 are lerped (int·(1−frac) +
// (int+1)·frac) unless frac is below the float global 0x355AEC (1e-5), which also takes row
// (int)blend directly. Elements 2 and 5 are negated.
void keyframe_sample(std::span<u8> ram, u32 source, u32 out, u32 fighter, u32 blend, const MotionWork& work = kMotionWork);
// fn @ 0x1A1570(fighter, source, out, blend, sp): sample a keyframe and rotate it into out.
// With mode = u32@(fighter+0x4C): mode 0 or 6 runs speed_smooth(fighter), then samples
// keyframe_sample(source, sp, fighter, blend) into the sp scratch, scales it with
// keyframe_scale, and writes out = vec3(fighter) + (kf0·c + kf2·s, kf1, kf0·s − kf2·c) with
// c/s = cosf/sinf of float(s16(−u16@(fighter+0xE))) · f32@0x354BC8 (2π/65536). Then, when
// 0 < mode < 8, out is overwritten with (vec3(fighter), 1.0) — so the rotation only survives
// mode 0 (mode 6 smooths and samples for their side effects, then the copy wins). Returns
// mode < 8 (unsigned).
u32 keyframe_sample_rotate(std::span<u8> ram, u32 fighter, u32 source, u32 out, u32 blend,
                           u32 sp);

} // namespace t4r::fight
