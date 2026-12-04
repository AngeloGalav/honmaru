#pragma once

// CPU AI (J4). The facts are in docs/specs/ai.md: the AI synthesises a virtual pad button word
// for the CPU fighter, which the input glue feeds to the writer at 0x19DA48. The originals read
// the self fighter at 0x35617C and the AI block at 0x356178 through globals; the ports take the
// addresses as arguments (the caller keeps them in sync with the globals).

#include "base/bytes.h"

#include <functional>

namespace t4r::fight {

// The per-port AI state block (the original's 0x361060 + 0x480*port).
constexpr u32 kAiBlockBase = 0x361060;
constexpr u32 kAiBlockSize = 0x480;
constexpr u32 kAiQueue = 0x365CE0; // 12-byte entries: u16 fired flag, u32 payload, pointer

inline u32 ai_block(u32 port) { return kAiBlockBase + port * kAiBlockSize; }

// The original's 0x1C3E28: 1 only while the self fighter's +0x6D0 is 1 and the global frame
// counter at 0x35601C is a multiple of 24 (unsigned remainder).
s32 ai_round_gate(ByteSpan ram, u32 self);

// The original's 0x1C46C0: 1 when the self fighter's word +0x334 is above zero (unsigned).
u32 ai_self_334_nonzero(ByteSpan ram, u32 self);

// The original's 0x1D0C38: rewrite the AI button word at AI+0x6 - 0x4000 when AI+0x68 >= 0,
// else 0 when AI+0x64 < 0, else the direction bits (AI+0x8 & 0xF000). Always returns 1.
s32 ai_update_buttons(std::span<u8> ram, u32 ai);

// The original's 0x1CA168: walk the first `AI+0xA4` queue entries (re-read each round); for
// each with a zero fired flag call cb(entry, ai) and, when it returns nonzero, set the flag and
// count it. Add the count to AI+0xA8 and return it. The original re-reads the AI global per
// round, so a callback that moves 0x356178 is out of scope here.
s32 ai_queue_scan(std::span<u8> ram, u32 ai, const std::function<s32(u32 entry, u32 ai)>& cb);

// The original's 0x1CB650(p): the index of the (p+1)-th queue entry (of AI+0xA4) whose fired
// halfword is above zero (signed), scanning up from 0 when `(lhu AI+4 & 1) == lw AI+0` and down
// from AI+0xA4-1 otherwise; -1 when fewer entries qualify. Reads only.
s32 ai_queue_nth_fired(ByteSpan ram, u32 ai, s32 p);

// The original's 0x1C46D0: advance the scripted direction sequence at AI+0xC (a struct: u16
// entry limit at +2, entry base word at +4; entries are halfword pairs: direction bits, flags).
// Increments the u16 step at AI+0x10 first, clears AI+0xC once the new step (sign-extended
// halfword) reaches the limit, then maps the entry at base + 4*old_step: the highest set bit
// among bits 1..9 of the direction halfword picks the d-pad word from the table at 0x30C4D0
// (index = bit number), and flags bit 0 -> 0x80, bit 1 -> | 0x10, bit 2 -> | 0x40, bit 3 ->
// | 0x20 are OR-ed on top. The result lands at AI+0x6.
// Returns 0 (touching nothing) when AI+0xC is null, else 1.
s32 ai_step_direction(std::span<u8> ram, u32 ai);

} // namespace t4r::fight
