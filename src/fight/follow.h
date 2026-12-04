#pragma once

// Reaction movement follow (J4): the position steps of the move-setup step fn @ 0x1A25A8 —
// the reaction position follow (the original's 0x1A0DE0) and the opponent snap (0x1A1188).
// The facts are in docs/specs/move_setup.md. Like the other ports these work on a byte image
// of EE RAM indexed by EE address.

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x1A0DE0(fighter, source, flag, t): place the fighter at its reaction anchor
// (fighter+0x14/+0x1C when flag == 0, +0xE00/+0xE08 otherwise) offset by the keyframe-sampled
// position deltas at blend t and t-1, rotated by the fighter's facing. With mode fighter+0x4C
// outside {0, 6} it degrades: mode < 8 copies +0xE00/+0xE08 to +0x00/+0x08, mode >= 8 does
// nothing. frame is the address to use as the original's stack frame (0x60 bytes of scratch
// there, like the original's sp); the caller owns that region.
void reaction_follow(std::span<u8> ram, u32 fighter, u32 source, u32 flag, u32 t, u32 frame);

// The original's 0x1A1188(fighter, other, flag): snap the fighter next to the other fighter
// for a reaction. flag != 0 copies other+0x14/+0x1C to fighter+0x00/+0x08; flag == 0 samples
// the reaction keyframes at frame 0, rotates the first two parameters by the other fighter's
// facing and places the fighter at its anchor +0x14/+0x1C offset by that, seeds +0x30C/+0x310
// with 1/16 of the remaining offset and stores 16 at +0x2BC. With mode fighter+0x4C outside
// {0, 6}: mode < 8 copies other+0xE00/+0xE08 to fighter+0x00/+0x08, mode >= 8 does nothing.
// frame is the address to use as the original's stack frame (0x1C bytes of scratch there).
void reaction_snap(std::span<u8> ram, u32 fighter, u32 other, u32 flag, u32 frame);

} // namespace t4r::fight
