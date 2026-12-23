#pragma once

// Requirement lists and the command matcher (J4). The facts are in docs/specs/requirements.md:
// a transition entry (0x14 bytes, §1) carries a {dir, btn} command and a requirement list of
// {u16 id, u16 param} pairs ended by id 0x107 (§2). Like the other ports these work on a byte
// image of EE RAM indexed by EE address.

#include "base/bytes.h"

namespace t4r::fight {

// The requirement evaluator for one {id, param} pair at req, for fighters a and b (the
// original's 0x1B5088, requirements.md §3). A callback so tests can substitute it; the port is
// req_condition_pass (fight/conditions.h).
using ReqEval = bool (*)(std::span<u8> ram, u32 req, u32 a, u32 b);

// The command matcher (the original's 0x19DD08, requirements.md §4): does the entry's
// {dir, btn} command match the fighter's input words this frame? Entries with +0x13 != 0 need
// no input. Single steps return the raw match value (non-zero = match: the 0x4002/0x4003
// buttons return K & 0xF / K & 0xF0); dashes 0x8001/0x8002 and command sequences >= 0x8005
// (table at u32(fighter+0x58)+0x12C) return 0 or 1.
u32 command_match(ByteSpan ram, u32 fighter, u32 entry);

// The original's 0x1B5058: zero the 17 s16 hit-direction class cache slots at fighter+0x1A2.
void req_class_cache_clear(std::span<u8> ram, u32 fighter);

// The original's 0x1B4FC8: 1 if the entry's requirement list contains id.
u32 req_list_has(ByteSpan ram, u32 entry, u16 id);

// The original's 0x1B4F38: 1 if the entry's requirement list has a positional id (>= 0xEB
// without bit 15).
u32 req_list_positional(ByteSpan ram, u32 entry);

// The original's 0x1B4F80(_self, _stop, entry): 1 if the entry's requirement list has a
// condition id (0xF9..0x7FFF — the positional tail and the conditions; bit-15 effect ids are
// skipped), 0 when the terminator 0x107 comes first. The original overwrites its second
// argument with 0x107 in a delay slot and never uses the caller's value.
u32 req_list_has_condition(ByteSpan ram, u32 entry);

// The original's 0x1A4460(entry, a, b): AND of the entry's requirement list. Evaluates pairs
// until the first failure, then only walks to the 0x107 terminator. An empty list passes.
u32 req_list_all(std::span<u8> ram, u32 entry, u32 a, u32 b, ReqEval eval);

} // namespace t4r::fight
