#pragma once

// Opponent choice (J4): the pending-opponent swap of the move-setup step fn @ 0x1A25A8 and the
// two picker routines it falls back to. Facts in docs/specs/move_setup.md "fn @ 0x1B3D18" and
// its "Shared callees" note on fn @ 0x1B3108.

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x25C0C0(): the fighter-list base with fallbacks —
// *(*(0x357468)+0x7A4)+4 when that block pointer is set, else *(*(0x357468)+0x1754),
// else the list entry at 0x2A9424.
u32 fighter_list_base(ByteSpan ram);

// fn @ 0x1827F8(f): the per-side opponent context pointer — *(0x2A9420) when s16 f+0x3C != 0,
// *(0x2A9424) when it is zero (move_setup.md: the blend context).
u32 opponent_context_ptr(ByteSpan ram, u32 f);

// The original's 0x1B2F60(fighter): fallback opponent pick. Walks the same candidate list as
// opponent_pick (list entry (fighter+0x3E+1)&1 of 0x2A9420 first, then *(0x2A9428) +
// k*0xF20 for k = 0..count-1; with count <= 0 the original loops on the caller's a1 —
// unspecified, this port returns the initial best) through the same gates (u8 +0x19B
// set, s32 +0x6BC >= 1, mode in {0, 6}, not the stored opponent at fighter+0x68, and not
// (u16 +0x2E4 < 60 with float +0xE04 at least 1000.0 above the fighter's and float +0x20C below
// the float global 0x354F7C = 1500.0)), and returns the candidate with the smallest float
// +0x20C below the initial best (float global 0x3560C8); the initial best pointer is
// fighter_list_base() itself.
u32 opponent_fallback_pick(ByteSpan ram, u32 fighter);

// The original's 0x1B3108(fighter): nearest-angle opponent pick. Same candidate list and gates
// plus float +0x20C <= 2000.0. The reference angle is the
// s16 of atan2(dx, dz) * 65536/2pi (float 0x354F80) from the fighter's anchor (+0xE00/+0xE08)
// to the stored opponent's (fighter+0x68); each candidate's angle is taken the same way (scale
// float 0x354F88) and, with delta = s16(angle - reference), the winner minimises
// u16(delta < 0 ? ~delta : delta) under 0x3FFF — the absolute difference, negative deltas
// counted as |delta| - 1 (the ~ sits in the bltzl delay slot, nullified when delta >= 0).
// Returns the winner, or opponent_fallback_pick() when none qualifies.
u32 opponent_pick(ByteSpan ram, u32 fighter);

// The original's 0x1B3D18(fighter): when the global pending opponent at 0x3577FC is set, the
// reaction record's (fighter+0x334) flag word bit 0x00080000 is clear (a null record counts as
// clear), the move record's (fighter+0xC0) flag word bit 0x00080000 is clear, and the reaction
// class (fighter+0x324 & 0x3C00) is neither 0x1C00 nor 0x1800, keeps the pending pointer as the
// stored opponent (fighter+0x68) when its u8 +0x19B is set and its u16 +0x27E is below 60, else
// re-picks with opponent_pick; the global is cleared on both paths (but not on the early-outs).
void opponent_pending_swap(std::span<u8> ram, u32 fighter);

} // namespace t4r::fight
