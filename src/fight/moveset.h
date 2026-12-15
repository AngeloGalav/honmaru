#pragma once

// Moveset record addressing (J4). The facts are in docs/formats/skeleton.md §5.3: a move id maps
// to a stride-0x34 record through the fighter's moveset headers; the record's +0x00 is the motion
// pointer and +0x1c the frame count byte. These routines read a byte image of EE RAM indexed by
// EE address.

#include "base/bytes.h"

namespace t4r::fight {

// The move-record indirection table (the original's 0x1A0360): header + 0x14 + i * 4.
u32 moveset_indirect(ByteSpan ram, u32 header, u32 i);

// The record's hit-condition list scan (the original's 0x1A13A8): the record's +0x18 table holds
// stride-12 entries {requirement-list ptr, damage, reaction ptr}; return the first entry whose
// requirement list starts with 0x107 (the requirement-list terminator: an unconditional entry)
// or 0 (end of table). docs/specs/frame_data.md.
u32 move_attr_entry(ByteSpan ram, u32 record);

// The requirement evaluator behind the hit-condition walk: whether the requirement pair {u16 id,
// u16 param} at req passes for this attacker/defender. The original's is 0x1B5088, ported as
// req_condition_pass (fight/conditions.h); a callback so tests can substitute it.
using HitRequirement = bool (*)(std::span<u8> ram, u32 req, u32 attacker, u32 defender);

// The hit-condition walk (the original's 0x1A4298, docs/specs/frame_data.md "Damage"): walk the
// record's +0x18 list and take the first entry whose requirement list passes (all pairs,
// short-circuiting on the first failure; the id is re-read after each evaluation). Zero
// attacker+0x32c; on the chosen entry write the 0x18/0xe9 requirement flags to defender+0x32e/
// +0x32c and (entry+4 damage u16) & 0x3fff to attacker+0x152; return the entry pointer.
u32 move_hit_condition(std::span<u8> ram, u32 attacker, u32 defender, u32 record,
                       HitRequirement req_pass);

// The move record for a move id (the original's 0x1A0250). The fighter's current-context header is
// at fighter+0xb8, its own-character header at fighter+0x54, the opponent fighter at fighter+0x60.
// Ids with bit 0x8000 look up the own header's indirection table first (only bit 0x8000 is
// cleared, upper bits survive); in-range ids use the context header; out-of-range ids fall back to
// own or opponent by the counts at header+0x120.
u32 moveset_record(ByteSpan ram, u32 fighter, u32 id);

// The original's 0x1A0308 with its helper 0x1A0360: like moveset_record but always through the
// own-character header at fighter+0x54 (no context/opponent fallback).
u32 moveset_record_alt(ByteSpan ram, u32 fighter, u32 id);

// fn @ 0x185650(bank, idx): the u16 behind entry idx of a motion or hand bank (fighter_setup.md
// "Hand banks" — the callers pass f+0xEB0/0xEBC/0xEC0/0xED4 with the move word masked to 14 bits,
// and compare the result against a frame counter). With i = idx when 0 <= idx < u16@(bank+2) and 0
// otherwise, it returns u16@(bank + (u32@(bank + 4·i + 8) & ~1)) — the same directory indirection
// as the moveset setup (word >> 1, times 2, from bank). It returns 0 when bank is odd, when
// u16@(bank+4) < u16@(bank+6), or when u16@(bank+4) >= 0x101; what those two words mean is unknown.
u32 bank_entry_u16(ByteSpan ram, u32 bank, u32 idx);

} // namespace t4r::fight
