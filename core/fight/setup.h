#pragma once

// Move-setup leaves (J4): the small per-frame helpers called only by the move-setup step
// fn @ 0x1A25A8 — reaction frame bookkeeping, the move clock, the position copy and the
// reaction-block application. The facts are in docs/specs/frame_data.md "Move-setup leaves".

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x1A09B0(fighter): while the reaction class at fighter+0x324 is 0x5C..0x5E,
// counts frames at fighter+0x2CC while the class stays the same (zeroed when the limit at
// fighter+0x2CE is 0, left alone when the class changed), then stores the class at
// fighter+0x31E and the reaction record's (fighter+0x334) frame count (+0x1C) plus 10 at
// fighter+0x2CE.
void reaction_frame_count(std::span<u8> ram, u32 fighter);

// The original's 0x1A0AD0(fighter): false when the fighter is in state 3 (fighter+0x178);
// otherwise the reaction record allows leaving: no leave frame (record+0x30 is 0), or the
// record's total frames (+0x1C) reach it and the current frame (fighter+0x94) has not passed
// record+0x31.
u32 reaction_exit_ok(ByteSpan ram, u32 fighter);

// The original's 0x1A0C28(fighter): the move clock — 0 when the move record (fighter+0xC0)
// flag word (+0x28) has bit 2, else the s16 sum of fighter+0x286 and fighter+0x2C2 halved
// toward zero, capped at 0x42 (negative sums pass through). Also copies the reaction record's
// frame count to fighter+0x2C4.
s32 move_clock(std::span<u8> ram, u32 fighter);

// The original's 0x1A0C88(a, b): sets a's clock target a+0x2C4 from b's reaction record —
// b's record+0x1F plus a's record frame count when that byte is set, else b's frame count,
// then clamped to [0, 0x12C] — and clamps a+0x2C2 into [0x22, 0x42].
void move_clock_blend(std::span<u8> ram, u32 a, u32 b);

// The original's 0x1A1350(fighter): copies the fighter's position pair over the live pair at
// +0x00/+0x08 — the desired pair at +0x14/+0x1C when the mode (fighter+0x4C) is 0 or 6, the
// recorded pair at +0xE00/+0xE08 when the mode is below 8, nothing otherwise.
void pos_from_source(std::span<u8> ram, u32 fighter);

// The original's 0x1A13D0(fighter, anim): applies the reaction block at fighter+0x338 for the
// low-6-bit anim id. The block's sub-record pointer (slot +0x00 for most ids, +0x04 for 0x1C,
// +0x08 for 0x1D, +0x0C for 0x1E) goes to fighter+0x314 with its fields at +0x2AE/+0x2B0/+0x2B4
// (+0x2B2), its +0x02 as a float at +0x2E8 and its +0x08 at +0x2B8; the angle delta
// (block base minus block+0x1C/1E/20/22, sign-flipped) goes to +0x2B4/+0x2B2. When the mode
// (fighter+0x4C) is not 1, 4 or 5 the facing pair +0x0E/+0x7E is turned by the block's
// s16 at +0x28/+0x2A/+0x2C/+0x2E.
void reaction_block_apply(std::span<u8> ram, u32 fighter, u32 anim);

// The original's 0x1A4C18: zero the three words at fighter+0x104.
void setup_clear_104(std::span<u8> ram, u32 fighter);

// The original's 0x1B94B0: zero the first word of the four 12-byte rows at fighter+0x118.
void setup_clear_118(std::span<u8> ram, u32 fighter);

// The original's 0x189798: zero +0x04 of the fighter's 0x14-byte row in the table at 0x1CE6C50,
// indexed by s16 fighter+0x3C.
void setup_clear_pad_row(std::span<u8> ram, u32 fighter);

} // namespace t4r::fight
