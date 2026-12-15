#pragma once

// The fighter roster (J4 support): the count and pointer list the per-frame loops walk.
// Facts in docs/specs/frame_data.md.

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x1B9DF8: how many fighters are in play.
u32 fighter_count(ByteSpan ram);

// The original's 0x1BA050(): refreshes the fighter count — with r = u32@0x1B33B10 (the
// flow_get_1b33b08(1) roster block), sets u32@0x3560E0 = r ? u32@(r+0x48) : 0 and returns it.
u32 fighter_count_refresh(std::span<u8> ram);

// The original's 0x1B9E08: the i-th fighter's struct pointer — entry 2 + i of the list at
// 0x2A9420 (other code reads entries 1 + id there too).
u32 fighter_at(ByteSpan ram, u32 i);
// fn @ 0x199D28(v): writes v to fighter_at(0) + k·0xF20 + 0x6D0 for each of the u32@0x3560E0
// extra fighters (input.md: the +0x6D0 setter for the extra fighters; meaning of the word there).
void fighter_extra_set_6d0(std::span<u8> ram, u32 v);
// fn @ 0x1A5720(): the closing byte pass (frame_spine.md). For both fighters
// u32@0x2A9420/24 it clears bytes +0x25C, +0x25E and +0x25D, then, when s16@(f+0x14C) is
// nonzero, sets +0x25E on the fighter and on its opponent u32@(f+0x64). Finally the same
// three bytes are cleared on each of the fighter_count() fighters from fighter_at(0).
// Meaning unknown.
void fighters_clear_25c_25e(std::span<u8> ram);
// fn @ 0x1AEB38(f): the fighter reset's +0x3A8/+0x3AC pair fill (round_flow.md step 9).
// When u32@(f+0x4C) is 0: with table = u32@(0x2AFD70 + 4·s16@(f+0x42)), each of the 14 slots
// k takes f+0x3AC + 20k = s16@(table + 2k) and f+0x3A8 + 20k = its square. When u32@(f+0x4C)
// is 1..7 the slots take the constants 0x3D090 and 500 instead (the xori/beqz there tests a
// register that is always 0, so that branch never fires); larger values do nothing. Meaning
// of the pairs unknown.
void fighter_reset_3a8_pairs(std::span<u8> ram, u32 f);
// fn @ 0x1B3DE0(f, g): when demo_active() (the jal 0x25C028), u32@(f+0x140) ≠ 0,
// u32@(f+0x4C) == 0 and u8@(f+0x19D) ≠ 0, stores u32@(f+0x140) at u32@(g+0x144) — a demo-mode
// copy of the +0x140 word between fighters (move_setup.md neighbourhood; meaning unknown).
void fighter_copy_140_to_144_if_demo(std::span<u8> ram, u32 f, u32 g);

// fn @ 0x1BAE60(): for each of the u32@0x3560E0 extra fighters at fighter_at(0) + k·0xF20,
// copies f32@f+0x0 → f+0xE00, f32@f+0x8 → f+0xE08 and f32@f+0x8 → f+0x14 (a position-like
// snapshot of the extra roster).
void fighter_extra_pos_copy(std::span<u8> ram);

// fn @ 0x1B1188(f, a1): unless s16@(f+0x42) = 9 with a1 = 0, sets u16@(f+0xEE2) = 0,
// u16@(f+0xEE0) = 0 and u32@(f+0xEDC) = 0 and returns 9. With s16@(f+0x42) = 9 and a1 = 0 it
// returns 1, and those three are cleared only when u16@(f+0xEE0) was 2 — then u16@(f+0xEE0) = 1.
// Called with a1 = 1 for acts 2, 3, 4, 0x12, 0x16, 0x18 (round_flow.md). Meaning unknown.
u32 fighter_clear_edc_ee0_ee2(std::span<u8> ram, u32 f, u32 a1);
// fn @ 0x225658(f): clears u32@(f+0xEF8), u32@(f+0xF00), u32@(f+0xF04) and sets u32@(f+0xEF4) to
// 8 when u32@(f+0x44) is 5, 7, 8, 0xA or 0x15, to 2 when it is 0x13, and to 0 otherwise
// (round_flow.md, the round actions). Meaning unknown.
void fighter_set_ef4_clear_ef8_f00_f04(std::span<u8> ram, u32 f);

// fn @ 0x1B2208(f, act): the fighter-reset step on the float scale f+0x670 (round_flow.md):
// writes 1.0 first (its swc1 rides the range test's delay slot, so it always runs), then — only
// for act 2..0x15 whose entry in the jump table at 0x30A6C0 is the check block (2, 3, 6, 7, 8,
// 0xE, 0x15) — clears f+0x670 when the character id s16@f+0x48 is one of 0x41, 0x3C, 0x3E,
// 0x20, 0x21. Every other act (outside 2..0x15 or with the other table entry) returns right
// away. The v0 the original leaves is modelled (0, the table base, or the compare constant
// loaded after the matching one); the caller (0x199E08) ignores it. Meaning of the id set and
// of +0x670 beyond "scales f+0x660" unknown.
u32 fighter_set_670_act(std::span<u8> ram, u32 f, u32 act);

} // namespace t4r::fight
