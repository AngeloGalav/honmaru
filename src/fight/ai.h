#pragma once

// CPU AI (J4). The facts are in docs/specs/ai.md: the AI synthesises a virtual pad button word
// for the CPU fighter, which the input glue feeds to the writer at 0x19DA48. The originals read
// the self fighter at 0x35617C and the AI block at 0x356178 through globals; the ports take the
// addresses as arguments (the caller keeps them in sync with the globals).

#include "base/bytes.h"
#include "fight/requirements.h"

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
// halfword) reaches the limit, then maps the entry at base + 4*old_step (see
// ai_direction_entry_word). Returns 0 (touching nothing) when AI+0xC is null, else 1.
s32 ai_step_direction(std::span<u8> ram, u32 ai);

// The entry mapping shared by 0x1C46D0 and 0x1C4458: from the halfword pair at `entry` (the
// direction halfword, then the flags halfword) build the button word - the highest set bit
// among bits 1..9 of the direction halfword picks the d-pad word from the table at 0x30C4D0
// (index = bit number), and flags bit 0 -> 0x80, bit 1 -> | 0x10, bit 2 -> | 0x40, bit 3 ->
// | 0x20 are OR-ed on top - and store it at AI+0x6.
void ai_direction_entry_word(std::span<u8> ram, u32 ai, u32 entry);

// The original's 0x1C4458: install a direction sequence - AI+0x10 = 1, and AI+0xC = seq unless
// its entry limit is 1 (a one-entry sequence is applied now and not kept); then apply the entry
// at lw(seq+4) immediately (see ai_direction_entry_word). Returns 0.
s32 ai_install_direction(std::span<u8> ram, u32 ai, u32 seq);

// The original's 0x1C3458: arm the AI+0x44 timer - AI+0x54 = v + 0x28, AI+0x48 = 0,
// AI+0x44 = v. Returns the AI address (the original's v0).
u32 ai_set_timer_44(std::span<u8> ram, u32 ai, s32 v);

// The original's 0x1C4548(id, flags, payload): fire a queued action, with id and flags taken
// as halfwords (the originals mask both):
// - id 0x8001 / 0x8002 install the direction sequence header living at the global address
//   0x356190 / 0x356198 (limit and entry base read from those words);
// - id > 0x8004 installs the sequence at lw(lw(self+0x58) + 0x12C) + 8*id - 0x40028;
//   those paths store payload at AI+0x84 and return -1;
// - otherwise the button word is the d-pad word (table copy at 0x30C508, same contents as
//   0x30C4D0) for the highest set bit among bits 1..9 of id (0 when none), OR-ed with the
//   staging word - for each of flags bits 0..3 set, the OR of the halfword at
//   0x356188 + 2*i. The word lands at AI+0x6, payload at AI+0x84; returns the word.
s32 ai_fire_action(std::span<u8> ram, u32 ai, u32 self, u32 id, u32 flags, u32 payload);

// The original's 0x1CB5B0(payload): when lw(payload+8) has bit 0x00400000, bump AI+0xF4. When
// lbu(payload+0x30) == 0 return 0. Else draw the RNG, set AI+0x5C = -1, AI+0x8C = lh(AI+0x33C)
// + lh(AI+0x33C + 2*((rng & 3) + 1)), clear AI+0x60 to -1 when it was > 0, then AI+0x64 = -1,
// AI+0x54 = 0x28, AI+0x48 = 0, AI+0x44 = 0. Returns the AI address (the original's v0).
s32 ai_action_notify(std::span<u8> ram, u32 ai, u32 payload);

// The original's 0x1CB720(): pick a random fired queue entry and fire it. -1 when AI+0xA8 <= 0
// or the pick fails; else draw the RNG, advance 0x3569D8 = state*5 + 3, p = count * ((rng +
// state) & 0x7FFF) with the negative fixup, idx = ai_queue_nth_fired(p >> 15), then for entry
// e = 0x365CE0 + 12*idx call ai_fire_action(lhu[e+8], lhu[e+8]+2, lw e+4) and
// ai_action_notify(lw e+4); return idx.
s32 ai_queue_pick(std::span<u8> ram, u32 ai, u32 self);

// The originals' 0x1D2860 / 0x1D2958 - probability-gated callbacks; `slot` is the AI field
// holding the callback pointer (0xAC / 0xB0). Return 0 when (s32)AI+0xC4 >= 0, when the slot
// is 0, or when (rand() & 0xFFF) >= (s16)AI+0x374 (signed). Else call cb(ai, ptr) (the original jalrs the
// slot's pointer with a0 = AI) and dispatch on its result r: -1 -> 0; -2 -> 1; -3 -> 0 when
// AI+0xA8 <= 0, else 1 when ai_queue_pick succeeds; anything else writes AI+6 = r (and also
// arms ai_set_timer_44(0x10) when r is 0x2000 or 0x8000) and returns 1.
s32 ai_prob_callback(std::span<u8> ram, u32 ai, u32 self, u32 slot,
                     const std::function<s32(u32 ai, u32 ptr)>& cb);

// The original's 0x1CD1A8(): when lh(self+0x88) != 0 return 0. Else arm AI+0x54 = 0x28,
// AI+0x64 = -1, clear AI+0x48/0x44, and return 0x8000 when (lw AI+0x330 ^ 0x217) == 0,
// else 0xC000.
u32 ai_self88_arm(std::span<u8> ram, u32 ai, u32 self);

// The original's 0x1D3468(): 0 when lbu(self+0x176) == 0 or lw AI+0xA4 <= 0. Else scan the
// queue with the original's callback (lw [entry+8]+0xC tested for bits 0x1400); when the scan
// counts anything run ai_queue_pick (result discarded) and return 1, else 0.
s32 ai_scan_1400_pick(std::span<u8> ram, u32 ai, u32 self);

// The original's 0x1D34C0(): 0 when AI+0x268 == 0. Else decrement AI+0x26C; when the new
// count is not -1: clear AI+0x268 when it is a deeper negative (a nonnegative count keeps it)
// and return 1. At -1: call ai_self88_arm, clear AI+0x268 either way, then return 0 when the
// arm returned 0, else write it to AI+6 and return 1.
s32 ai_countdown_268(std::span<u8> ram, u32 ai, u32 self);

// The original's 0x1CD268(): 0 when AI+0x78 == 0 or AI+0xA4 == 0. Else scan the queue with a
// always-true callback when lw AI+0x298 < lbu(lw(self+0xC0)+0x30) - lh(self+0x94) (signed), or
// AI+0x18 >= 3, or lh(self+0x88) == 2; when the scan counts anything, ai_queue_pick and set
// AI+0x8C = -1 when the pick succeeds. Returns 1 in every surviving case.
s32 ai_scan_always_pick(std::span<u8> ram, u32 ai, u32 self);

// The original's 0x1CD1F0(): like ai_self88_arm (arm when lh(self+0x88) == 0, same arms) but
// returning 0x8000 when lw AI+0x330 is one of 0x217 / 0x31F / 0x412, else 0xC000.
u32 ai_self88_arm_2(std::span<u8> ram, u32 ai, u32 self);

// The original's 0x1C50B8(): 1 when lhu(lw(self+0xC0)+0x14) (the context state id) is one of
// 75 ids, else 0. The original is a binary-search switch over exactly this set (verified by a
// full 65536-id sweep against the interpreter).
u32 ai_state_id_in_set(std::span<u8> ram, u32 self);

// The original's 0x1AD8F0(a0, a1): 1 when a0's context state id lhu(lw(a0+0xC0)+0x14) is one of
// 0xCF5F, 0xCF60 (the original's +0x30A1 wrap trick), 0xCF6A, 0xCF6C, 0xCF95, 0xCF96, 0xCFA0 or
// 0xCFA2; else 1 when a1's context state id is 0x1C34 or 0x1C37 (a1's record is only read on
// that path). Meaning of the id sets unknown.
u32 ai_state_pair_hit(ByteSpan ram, u32 a0, u32 a1);

// The original's 0x254EB0(a0, a1), called from the AI decider 0x253FF0: decrements u32@(a0+0x118),
// ors 0xF0 into u32@(a1) (always — the store is a delay slot) and then classifies f32@(a0+0x100):
// > 16.0 stores 3 to u32@(a0) and returns 3; > 4.0 stores 2 and returns 2; else, with
// x = f32@(a0+0x50) and z = f32@(a0+0x58), x² + z² > 16.0 (the add is a delay slot, always run)
// also stores 2 and returns 2. Otherwise nothing is stored to a0 and the return is the dirty OR'd
// a1 word. Field meanings unknown.
u32 ai_speed_state(std::span<u8> ram, u32 a0, u32 a1);

// The original's 0x1C9F58(record, idx, extra): the difficulty-class flag test. flags = lw record+8
// with the low half cleared; when flags & 0x1C0000 == 0 it gains 0xC0000; return 1 when
// flags & lw(0x2B4F00 + 4*(idx + 6*extra)) is nonzero (idx is the AI level, lw AI+0x18, 0..5
// in play). The original's third argument rides the R5900 mult-writes-rd quirk into the index;
// the only caller passes 0.
u32 ai_move_flag_test(std::span<u8> ram, u32 record, u32 idx, u32 extra);

// The original's 0x1CBA60(): set self+0x58 = self+0xB8, then walk the move list at
// lw(lw(AI+0x80)+0xC) (see ai_move_list_walk) and store up to 4 sub-entry pointers whose
// record has bit 0x100000 of lw record+0x28 into AI+0x12C..; AI+0x128 = count, returned.
s32 ai_collect_12c(std::span<u8> ram, u32 ai, u32 self);

// The original's 0x1CBB98(): draw fp = rand() & 0xFFF first, then walk the same move list and
// store up to 0x30 sub-entry pointers into AI+0x14C.. when their record passes, in order:
// (lw AI+0x294 != 0 and lw rec+8 & 0x400000) reject; else when neither lw rec+8 & 0x200000
// nor lw rec+4 & 0x80000 is set: reject unless lw rec+8 & 0x400000 and a fresh
// rand() & 0xFFF < lh AI+0x34E (signed); reject when lw rec+4 & 0x20000; reject when
// lbu rec+0x1D != 0, lh(self+0x40) == 0 and fp >= 0xD; reject when
// ai_move_flag_test(rec, lw AI+0x18) is 0. AI+0x148 = count, returned.
s32 ai_collect_14c(std::span<u8> ram, u32 ai, u32 self);

// The original's 0x1CBD98(): when lw AI+0x214 != 0 clear it and return 0 (nothing else
// written). Else clear AI+0x24C and walk the same move list, keeping sub-entries with
// lbu sub+0x10 == 1 and lbu sub+0x11 == lbu sub+0x12; a record with lw rec+0x28 bit 0x100000
// is dropped when rand() & 0xFFF < lh AI+0x380 (signed). Store up to 10 pointers into
// AI+0x220..; when lbu sub+0x11 < 0x3C raise AI+0x24C to it (unsigned max).
// AI+0x21C = count, returned.
s32 ai_collect_220(std::span<u8> ram, u32 ai, u32 self);

// The original's 0x1C8FA8(): fill the action queue at kAiQueue from the move list at
// lw(lw(AI+0x80)+0xC) (see ai_move_list_walk). Per sub-entry: the frame window lh(self+0x94)
// must lie within lbu sub+0x10..lbu sub+0x11; the gate value
// (lhu sub+8 + lh(self+0x40)*0xC00 + 1) & 0xFFFF picks a probability class (the switch table
// in ai.md - default pass, three never ids, three rand()&0xFFF thresholds, one rand()&0xA0,
// one rand()&0x70, and 36 ids gated on AI+0x3C4 that draw only when it is set); a passing
// gate runs the entry's requirement list (the original's 0x1A4460, whose evaluator 0x1B5088
// is passed as `eval` like the transitions hook - req_condition_pass in the game). An
// accepted sub-entry stores moveset_record(lhu sub+8) at queue+4 - even when that record's
// +4 has bit 0x800000 and the entry is then dropped - else the fired halfword clears, the sub
// pointer lands at queue+8 and the count grows. The walk aborts once 0xB4 are accepted,
// before the 181st writes anything. `core` is the global 0x356180. Returns the count.
s32 ai_queue_fill(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval);

// The original's 0x1D0C70(): when lhu AI+0x320 == 0x7402, lbu [self+0xC0]+0x30 == 0 and the
// state id is not in the ai_state_id_in_set set: arm AI+0x54 = 0x28 / AI+0x48 = AI+0x44 = 0 /
// AI+0x64 = -1 / AI+0xA8 = 0, set AI+0x80 = [self+0xC0] and fill the queue (ai_queue_fill,
// `core`/`eval` as there); AI+0xA4 = count. Then: count <= 0 -> AI+0x6 = 0, return 1; a draw
// < lh AI+0x39E (signed) scans with the original's 0x1CAE88 callback (always 0 - the branch
// is dead in practice) and on a count fires AI+0x8C = -1 / AI+0xDC = AI+0xD8 = 1 plus
// ai_queue_pick and returns 1; a draw >= lh AI+0x39C clears AI+0x6 and returns 1; else scan
// with the original's 0x1CAE78 callback (lw [entry+8]+0xC & 0x400) and ai_queue_pick on a
// count, AI+0x6 = 0 otherwise. Returns 0 only when the opening tests fail.
s32 ai_fill_and_pick(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval);

// The original's 0x1CFEE0(): when lw AI+0x94 < 0 the core's context byte gates: with
// b = lbu [core+0xC0]+0x30, b != 0 and (b - 30) >= lh core+0x94 (signed) returns 0; every
// other path runs the AI+0x9C test (the b != 0 pass reloads it in a delay slot): AI+0x9C == 0
// goes to the self+0x17F block, else the AI+0x90 test: AI+0x90 == 0 runs ai_self88_arm -
// zero returns 0, else AI+0x6 = the value (halfword) and 1; nonzero goes to the self+0x17F
// block: lbu self+0x17F == 0 returns 0 when AI+0x90 == 0 else AI+0x6 = lhu AI+0x8 & 0xF000
// and 1; else ai_self88_arm_2 - zero returns 0, else one draw passes when (rng & 0xFFF) <
// lh AI+0x356 with lw AI+0x320 bit 0x01000000 set, else < lh AI+0x3A4; on pass AI+0x6 = the
// value and 1, on fail 0.
s32 ai_button_arm(std::span<u8> ram, u32 ai, u32 self, u32 core);

// The original's 0x1CD0A8(id): stores lw self+0xB8 into self+0x58, then walks the entry
// table at lw (lw self+0xC0)+0xC (stride 0x14, 0x8000-terminated). A 0x8003 entry checks
// the count records at lw (lw self+0x58)+0x10C + 0x14*lhu entry+8 (count lbu entry+0x12;
// count 0 aborts the whole scan with 0); any other entry is one record itself. 1 when
// req_list_has matches id & 0xFFFF in any of them.
s32 ai_move_list_has_req(std::span<u8> ram, u32 self, u32 id);

// The original's 0x1D0DD0(): the frame-decide leaf. Gates on lbu self+0x261, lw AI+0x320 &
// 0x404 and ai_state_id_in_set (all -> AI+0x318 = AI+0x40 = 0, return 0); bumps AI+0x314;
// the 0x1CD0A8(0x51) branch decrements AI+0x98 (always stored) or reloads it from
// AI+0x334 + 2*(draw & 3) with AI+6 = 0x10; else fills the queue (AI+0x80 = lw self+0xC0
// first, AI+0xA4 = count always) and runs the gate ladder over AI+0x32C/0x330/0x328, the core's
// context bytes +0x30/+0x31/+0x1D and AI+0x18/0x1C/0x2C/0x8C/0x298, ending in the tail:
// rand_pick(6) retries until the mask table at 0x30C3B0 hits a bit of the code, then the
// jump table at 0x30C3E0 writes AI+6 (0x1000/0x8000 return 0), scans the queue with one of
// the 0x1CA2F8/0x1CA478/0x1CA8F8 callbacks and runs ai_queue_pick. Facts: docs/specs/ai.md.
s32 ai_frame_decide(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval);

// The original's 0x1CA218(cb): walk the first `lw AI+0xA4` queue entries (re-read each round),
// skipping entries whose fired halfword is negative; call cb(entry) on the others and, when it
// returns nonzero, write -1 to the halfword and count the entries whose old value was above
// zero. AI+0xA8 -= count; return count. The original calls the code pointer stored at
// AI+0xB4; the caller checks that field and passes the pointed-to routine as `cb`.
s32 ai_queue_cancel(std::span<u8> ram, u32 ai, const std::function<s32(u32 entry)>& cb);

// The original's 0x1C7130(): the second queue fill. Draws r = rand() & 7 first (while r is
// nonzero the first accepted sub-entry whose record equals lw AI+0x88 is skipped once and r
// clears), then walks the move list at lw(lw AI+0x80)+0xC like ai_queue_fill (same frame
// window, same gate classes, same requirement list) and stores accepted sub-entries at
// kAiQueue (queue+4 = moveset_record(lhu sub+8) always; the entry lands when lw rec+4 has no
// bit 0x00800000, with the fired halfword cleared). Aborts at 180 stored. When the entry
// table's 0x8000 terminator itself passes the frame window and its +8 move id maps to a
// record other than lw self+0xC0, the record's own list at lw rec+0xC is scanned next - with
// the rule lbu sub+0x10 < 2 instead of the frame window - after pointing self+0xB8 at
// lw self+0x54 when the id has bit 0x8000 (self+0xB8 is restored afterwards). At exit, when
// lw AI+0xB4 != 0: AI+0xA4 = count, then count -= ai_queue_cancel(cancel). Returns count.
s32 ai_queue_fill_2(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval,
                    const std::function<s32(u32 entry, u32 ptr)>& cancel);

// The original's 0x1CBF50(): the core's collect-and-fill leaf. Clears AI+0xA8/0xA4; when
// lw AI+0x14 != 0 arms AI+0x80/0x70/0x258/0x26C/0x268 from self and runs one collector:
// lw AI+0x124 > 0 -> ai_collect_12c, else lw AI+0x144 > 0 -> ai_collect_14c, else (lw AI+0x78
// == 0) the context byte lbu [self+0xC0]+0x30 == 0 clears AI+0xF8/0x21C/0x148/0x128/0x218/
// 0x144/0x124, else ai_collect_220 (raising AI+0x218 on a count, clearing 0x218/0x21C on 0).
// A nonzero collector result sets the return to 1 and AI+6 = lhu AI+8 & 0xF000; a zero one
// clears the pair of timer words it consumed (0x124/0x128, 0x144/0x148). lw AI+0x78 != 0
// runs no collector at all. Then AI+0x70 = lh self+0x94 (before the fill) and
// AI+0xA4 = ai_queue_fill_2's return; lw AI+0x34 < 0xDD returns the leaf result; else a
// queue scan with the always-1 callback 0x1CA2D0, and on a count: lw AI+0x430 in {3, 4}
// with lw AI+0x18 > 0 returns the leaf result, anything else runs ai_queue_pick and
// returns 1.
s32 ai_collect_and_fill(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval,
                        const std::function<s32(u32 entry, u32 ptr)>& cancel);

// The original's 0x1D0028(): behavior leaf 0x11 of the AI core - arms the AI+6 button mask
// from the context bytes and frame counters. Returns 0 when lw AI+0x74 != 0. Head: with
// lbu(lw core+0xC0)+0x1D != 0 and lw AI+0x1C < 2, a rand & 0xFFF < lh AI+0x382 gate; passing
// it, lh(self+0x82) < 0x4000 with lw AI+0x2C < -10 stores AI+6 = 0x6000 and returns 1; else
// (lbu(lw core+0xC0)+0x1E) - lh(core+0x94) < 0x15 or lh(self+0x82) < 0x4001 falls into the
// shared tail, and AI+6 = 0x2000 returns 1. The head also falls to the tail when the context
// byte is 0, lw AI+0x1C >= 2, or the gate fails. Tail: with lh(self+0x82) >= 0x6001 and
// lw AI+0x1C < 2: lbu(core+0x261) != 0 clears AI+6 and returns 1; lw AI+0x294 != 0 stores
// AI+6 = ((lhu AI+4 & 1) == lw AI+0) ? 0x4040 : 0x4020 and returns 1; a failing
// rand & 0xFFF < lh AI+0x380 stores AI+0x8C = -2 and returns 0, while passing gives
// AI+6 = 0x2000 (lh(self+0x40) != 7) or 0x2000/0x8000 by lh(self+0x82) < 0x4000. Every other tail path (lh(self+0x82) < 0x6001 or lw AI+0x1C >= 2) runs the
// 0x1001 chain: return 0 when lh(self+0x82) < 0x1001, when a full rand < lh(self+0x82)
// fails, or when a rand & 0xFFF < lh AI+0x380 passes; else ai_set_timer_44(8), then with
// lh(self+0x40) == 7 store AI+6 = (lh(self+0x82) < 0x4000) ? 0x2000 : 0x8000 and return 1;
// with lw AI+0x29C != 0 and a rand & 7 == 0 store AI+6 = ai_self88_arm() and return 1;
// else lw AI+0x1C >= 3 gives AI+6 = 0x2000, and a final rand & 1 picks 0x8000 or 0x2000.
s32 ai_behavior_1d0028(std::span<u8> ram, u32 ai, u32 self, u32 core);

// The original's 0x1D35C0(): behavior leaf 0x16 of the AI core. Returns 0 when
// lw AI+0xC4 >= 0 or lw AI+0xAC == 0; else draws one rand (the gate compares
// rand & 0xFFF < lh AI+0x374) and calls the constant -1 leaf 0x1C2D58. That leaf makes the
// result mapping always take the -1 arm to the return-0 exit, so the queue-pick and the
// AI+6 button stores behind it (the -2/-3 arms and the v1 store/timer block) are dead code:
// the leaf's whole observable effect is the rand draw and a 0 return.
s32 ai_behavior_1d35c0(std::span<u8> ram, u32 ai);

// The original's 0x1D2CC8(): behavior leaf 0x15 of the AI core, the "queued special" leaf.
// Returns 0 when lw AI+0x258 < 1. The entry at lw AI+0x25C has the queue sub-entry layout:
// frame window lbu entry+0x10/+0x11 around lh self+0x94 (fail: clear AI+0x258, return 0),
// gate halfword entry+8 through the shared ai_move_gate classes (move_gate_pass), then the
// requirement list at entry+4 (req_list_all). If both pass: lh self+0x82 must be < 0x2000
// (fail: clear AI+0x258, return 0); the move record of lhu(entry+8) must have
// lbu rec+0x30 == 0 or <= lw AI+0x298 (else clear AI+0x258, return 0); lh self+0x94 <
// lw AI+0x264 returns 1 without firing; else fire ai_fire_action(lhu entry+0, lhu entry+2,
// lw AI+0x260), ai_action_notify(lw AI+0x260), clear AI+0x258 and return 1. Every other
// exit clears AI+0x258 and returns 0.
s32 ai_behavior_1d2cc8(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval);

// The original's 0x1C54B8(): 1 when lhu(lw core+0xC0 + 0x14) (the context's state id) is in
// {0xCF3F} u [0xCF41, 0xCF53] u {0xCF75} u [0xCF77, 0xCF89].
bool ai_state_set_1c54b8(std::span<u8> ram, u32 core);

// The original's 0x1C5538(): with x = lhu(lw self+0xC0 + 0x14), 1 when x - 0xCF3F (unsigned)
// is < 0x47 and in {0, 6, 11, 16, 54, 60, 65, 70} (the ROM table at 0x30BFC0).
bool ai_state_set_1c5538(std::span<u8> ram, u32 self);

// The original's 0x1C5588(): 0 unless lhu core+0x94 is in [8, 16]; then with
// x = lhu(lw core+0xC0 + 0x14), 1 when x - 0xCF41 (unsigned) is < 0x49 and in
// [0,3] u [5,8] u [10,13] u [15,18] u [0x36,0x39] u [0x3B,0x3E] u [0x40,0x43] u
// [0x45,0x48] (the ROM table at 0x30C0E0).
bool ai_state_window_1c5588(std::span<u8> ram, u32 core);

// The original's 0x1C55F0(): draws one rand; when (rand & 0xFFF) < s16(AI+0x34A)/2 (rounded
// toward zero, as the shift sequence does) it consults the state id x = lhu(lw core+0xC0+0x14)
// through the ROM table at 0x30C210: index x - 0xCF41 in [0, 0x49) picks one of three arms -
// draw again and return 10/2 (set A), draw again and return 5/1 (set B), or return 0; out of
// range returns 0. When the first draw fails, draw again: >= 0x28 returns 0, else the bit-0
// global 0x35601C picks 1 or 2.
s32 ai_state_pick_1c55f0(std::span<u8> ram, u32 ai, u32 core);

// The original's 0x1C53C8(): 1 iff the context state id lhu(lw core+0xC0 + 0x14) is 0xB4 or
// 0xB7.
s32 ai_state_set_1c53c8(std::span<u8> ram, u32 core);

// The original's 0x1C5470(): 1 iff the context state id lhu(lw core+0xC0 + 0x14) is one of
// {0xA95F, 0xA95B, 0xA95E, 0x9DD6, 0x9DD4}.
s32 ai_state_set_1c5470(std::span<u8> ram, u32 core);

// The original's 0x1D0DA0(): with u16 AI+0x328 neither 0 nor 0x607 returns 1; else 1 iff
// lw AI+0x2A0 > 0.
s32 ai_mode_gate_1d0da0(std::span<u8> ram, u32 ai);

// The original's 0x1D3528(): 0 while a demo plays or the global lw 0x2A8BF8 is 7 or 8; else
// the count of the 20 words at AI+0x2C0 that equal lw core+0xC0, but only when
// lbu(lw core+0xC0 + 0x30) != 0 (else 0).
s32 ai_context_count_1d3528(std::span<u8> ram, u32 ai, u32 core);

// The original's 0x1D2AE0(param): with param == -1 it decides a side flag: when lw
// AI+0x40C != 0 or lw AI+0x410 != 0 it is !(s16(AI+0x41C) < s16(AI+0x41E)); else it is 0 when
// u32(u16(core+0x80) - 0x101) < 0x7EFF, 1 when ((u16(core+0x80) + 0x7FFF) & 0xFFFF) <
// 0x7EFE, else bit 4 of a rand draw; the flag is flipped when lw core+0xDA8 < lw
// self+0xDA8. Any other param is used as the flag as-is (callers pass 0 or 1). Then
// ai_install_direction(flag * 8 + 0x30C520), AI+0x64 = -1, AI+0x54 = 0x28, AI+0x48 =
// AI+0x44 = 0. Returns -1 (the v0 left by the AI+0x64 store).
s32 ai_direction_pick_1d2ae0(std::span<u8> ram, u32 ai, u32 self, u32 core, s32 param);

// The original's 0x1CAC98(entry): 0 when the entry's action halfword lhu(lw entry+8) is
// 0x8002 (a direction action); else 1 iff the low halfword of lw(lw entry+4 + 4) is 0x1052.
s32 ai_entry_test_1cac98(std::span<u8> ram, u32 entry);

// The original's 0x1CACC8(entry): 1 iff bit 0 of lw(lw entry+4 + 4) is set and
// lbu(lw entry+4 + 0x30) == 0.
s32 ai_entry_test_1cacc8(std::span<u8> ram, u32 entry);

// The original's 0x1CAD48(entry): 1 iff the entry's action halfword lhu(lw entry+8) is
// 0x8002.
s32 ai_entry_test_1cad48(std::span<u8> ram, u32 entry);

// The original's 0x1CAFC0(): the queue behaviour the fight-AI dispatcher calls. Returns 0
// when sdk::fptoui_sat(f32 global 0x357858) > 0xB86. With lw AI+0x2AC != 0: count =
// ai_queue_scan(test_1cacc8) unless the state lw AI+0x330 is 0x217 or lw AI+0x3C4 == 0;
// return count when lw AI+0x1C < 3, else count + ai_queue_scan(test_1cad48). With
// lw AI+0x29C == 0 the tail decides (below). Otherwise by state lw AI+0x330: 0x31F -
// rand_pick(0x3FFF) == 0 stages the guard (AI+0x268 = 1; d = lbu(context+0x30) -
// s16(core+0x94); AI+0x26C = 0 for d <= 0, rand_pick(4) for 0 < d <= 4, rand_pick(d-4)+4
// for d > 4) and returns -1, else scan(test_1cac98) then the tail; 0x10F - with
// lw AI+0x1C >= 3 scan(test_1cad48) then the tail, else stage the guard and return -1
// (AI+0x26C = 0 too when a demo plays, 0x1C5470 holds and rand bit 0..2 == 0); 0x217 - scan(test_1cac98) then the tail; 0x412 - lhu self+0xC8 in {0x2821, 0x3029}
// scans test_1cacc8 then the tail; else scan(test_1cac98), then on (rand & 0xFFF) % 50 == 0
// or rand % 2 + 5 - lw AI+0x3C4 < ai_context_count_1d3528: v = lw AI+0x3C4, and when v != 0
// add scan(test_1cacc8), v = lw AI+0x1C; otherwise v = lw AI+0x1C; then v >= 3 adds
// scan(test_1cad48), and the tail decides. Other states go straight to the tail. The tail:
// with lw AI+0x2C >= -70 return the count; else lw AI+0x1C < 3 returns
// ai_queue_scan(test_1cad48), or the count. context = lw core+0xC0.
s32 ai_queue_behaviour_1cafc0(std::span<u8> ram, u32 ai, u32 self, u32 core);

// The original's 0x1C56E0(): writes lw self+0x58 = lw self+0xB8, then walks the sub-entry
// list at lw(lw self+0xC0 + 0xC), collecting into out (one word each) the sub-entry
// pointers that pass the gate and whose requirements hold; returns the count. A 0x8000 entry
// head ends the walk; a 0x8003 head expands to lbu(entry+0x12) records of
// lw(lw self+0x58 + 0x10C) + lhu(entry+8) * 0x14, each advanced by 0x14; any other head is
// one record. The gate is the usual move-gate table (same classes and values as the queue
// fills, verified by walking all 65536 values of the original's tree). req_list_all must
// return nonzero to accept. Stops after storing 6 entries and returns 6.
s32 ai_move_candidates_1c56e0(std::span<u8> ram, u32 ai, u32 self, u32 core, u32 out,
                              ReqEval eval);

// The original's 0x1C5E68(): when lw AI+0xF4 < 0 returns the AI address without doing
// anything. Then two gates, each returning 0 on failure: lw AI+0xF4 < s16(AI+0x346) - 1, and
// (rand & 0xFFF) < s16(AI+0x34C). Then collect candidates with ai_move_candidates_1c56e0
// into buf (the original uses 6 words of stack): with none, AI+0x11C = -1, AI+0x120 = 0,
// AI+0xF4 = -1 and the AI address is returned. Otherwise AI+0xF4++, draw again, and with
// g = lw 0x3569D8 (replaced by g * 5 + 3) pick buf[((rand + g) & 0x7FFF) * count >> 15];
// AI+0x100 = lw self+0xC0, AI+0x11C = lbu(ptr+0x10) + 1, AI+0x120 = ptr, and that same
// lbu(ptr+0x10) + 1 is returned.
s32 ai_candidate_pick_1c5e68(std::span<u8> ram, u32 ai, u32 self, u32 core, u32 buf,
                             ReqEval eval);

// The original's 0x1C47E0(): writes lw self+0x58 = lw self+0xB8, then walks the same
// sub-entry list as the collector (0x8000 end, 0x8003 groups) and keeps records whose frame
// window lbu(sub+0x10) <= s16(self+0x94) <= lbu(sub+0x11) holds, whose move gate passes
// (same table as the queue fills, verified over all 65536 values) and whose requirement list
// contains 0x5C, 0x5A, 0x5B or 0x5D; up to 16 pointers go to buf, then sdk::rand_pick
// selects one. Its requirement decides the return: 0x5C -> 3, 0x5A -> 1, 0x5B -> 2; else
// with head = lhu(sel): 0x5D absent -> head; head < 0x8005 -> lhu(sel+2) & 0xF; else
// ai_install_direction(lw(lw self+0x58 + 0x12C) + head * 8 - 0x40028) and return 0x8005.
// Empty list returns 0.
u16 ai_move_select_1c47e0(std::span<u8> ram, u32 ai, u32 self, u32 buf);

// The original's 0x1C5F68(): the queued-move behaviour of the AI core. With s16(self+0x14C)
// == 0 and both state-set predicates (0x1C54B8 on core, 0x1C5538 on self) false, clear
// AI+0x11C/0x120/0x100/0xF4 and return 0. Otherwise AI+0x54 = 0x28, AI+0x48 = AI+0x44 = 0,
// AI+0x64 = -1, and `changed` = lw self+0xC0 != lw AI+0x100. When s16(self+0x14C) > 0: run
// the candidate pick (0x1C5E68) when changed; then if s16(self+0x94) == lw AI+0x11C fire
// ai_fire_action(lhu(ptr), lhu(ptr+2), moveset_record_alt(self, 0)) with ptr = lw
// AI+0x120, else clear AI+6; return 1. When s16(self+0x14C) <= 0: with 0x1C54B8 true,
// 0x1C5588 false clears AI+6, else ai_state_pick_1c55f0 fires (0, code) when nonzero; with
// 0x1C54B8 false but 0x1C5538 true: draw rand; return 1 unless (rand & 0xFFF) < the signed remainder
// of (s16(AI+0x34A) + 0x28) / 0x1000 (round-toward-zero sequence as the original), unless
// bit 0 of the global 0x35601C is set; else draw again, m = rand % 4 (trunc), and fire
// (0, 5/1/2/6) for m = 1/0/2/3 (other m return 1). Else (!changed) clear AI+6; or AI+0xF4--,
// AI+0x100 = lw self+0xC0, return 1 unless (rand & 0xFFF) < s16(AI+0x34A), then
// ai_move_select_1c47e0: 0x8005 returns 1, 0 clears AI+6, else fire (0, code). Always
// returns 1 past the first block. buf is scratch for the pick (6 words) and select
// (16 words), used one at a time.
s32 ai_move_request_1c5f68(std::span<u8> ram, u32 ai, u32 self, u32 core, u32 buf,
                           ReqEval eval);

// The original's 0x1C3A28(): the per-frame AI tick (globals self/context are parameters).
// In order: AI+0x4C = ((lw AI+0x320 & 0x205) == 1); when AI+0x84 != 0 and AI+0x64 < 0 copy
// lbu(payload+0x1D) into AI+0x64 when nonzero; then decrement AI+0x64 when >= 0, and each of
// AI+0x44, 0x54, 0x7C, 0x60, 0x5C, 0x58, 0xC4, 0xC8, 0x310 when >= 0; AI+0x2A8 = AI+0x29C;
// when AI+0x9C != 0 and AI+0xA0 != lw(self+0xC0) clear both. Then with a1 = lhu AI+0x320:
// when AI+0x50 != 0 it becomes 1 iff a1 is 0x1052 or 0x3029, and AI+0xEC clears if it fell
// to 0; when clear it becomes (a1 == 0x1052 || a1 == 0x3029) and
// AI+0xEC clears. When lbu(self+0x254): AI+0x54 = 0x28, AI+0x64 = -1, clear
// AI+0xF8/0x48/0x44/0x218/0x124/0x144. When lbu(self+0x259) and AI+0x1C < 3: AI+0x7C = 0x1E.
// When lbu(context+0x259) and AI+0x18 < 2 and a rand draw & 0xFFF < lh AI+0x35A (s16):
// AI+0x8C -= 3. Then draw again: when it fails the lh AI+0x380 gate and lw(self+0x6BC) <
// AI+0x38: AI+0x8C -= 3, shift the four words at AI+0x27C up by one (dropping the top), push
// lw(context+0xC0) into AI+0x27C and set AI+0x288 = 1 iff it equals the shifted AI+0x284.
// AI+0x38 = lw(self+0x6BC). Finally, when lbu(self+0x254) and lw(0x2A8BF8) is neither 1 nor
// 0xA: AI+0x54 = 0x28, AI+0x64 = -1, AI+0x48 = AI+0x44 = 0, and the halfword bumps at
// AI+0x356/0x35A (and, when AI+0x2B0 > 0, AI+0x364/0x360) land through a chain of branches
// whose skipped delay slots leave stale halfwords — see the comments in the definition.
void ai_frame_tick(std::span<u8> ram, u32 ai, u32 self, u32 context);

// The original's 0x1C9F58(sub, idx, sel): mask = lw sub+8 & 0xFFFF0000, or-ed with
// 0xC0000 when bits 18..20 are clear; 1 iff the mask meets lw(0x2B4F00 + 4 * idx +
// 0x18 * sel).
s32 ai_flag_hit_1c9f58(std::span<u8> ram, u32 sub, u32 idx, u32 sel);

// The original's 0x1A43A0(self, core, sub): walk the node list whose first node is
// lw(sub+0x18) in 0xC steps; each node's +0 points at req pairs (id, param)
// terminated by 0x107 and evaluated in order while the running result holds (an empty
// chain passes). Return the first node whose chain passes, advancing by 0xC on failure.
u32 ai_req_chain_first_1a43a0(std::span<u8> ram, u32 self, u32 core, u32 sub, ReqEval eval);

// The original's 0x1CAAA8(entry): queue-scan callback. 0 when lw(sub+8) & 0x400000, when
// the 0x1A43A0 node's s16 +4 is <= 0, when lw(sub+4) has bit 23, when lbu(sub+0x30) == 0,
// when lbu(sub+0x1D) != 0 without bit 27 of lw(sub+4), when lbu(sub+0x30) >=
// lw AI+0x298, or when lw(sub+4) has bit 17; else ai_flag_hit_1c9f58(sub, lw AI+0x18, 0).
s32 ai_entry_test_1caaa8(std::span<u8> ram, u32 ai, u32 self, u32 core, u32 entry,
                         ReqEval eval);

// The original's 0x1D1EE8(): ai_queue_scan (0x1CA168) with the 0x1CAAA8 callback; returns
// the count.
s32 ai_queue_scan_1d1ee8(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval);

// The original's 0x1B3F80(self): 1 when the mode getter 0x197A28 (lw 0x357D44) is 0x13,
// the game flow 0x1BB590 (lw 0x357830) is 0x15, lw 0x3577F8 == self, or lw(blk + 0x68) ==
// self with blk = lw 0x2A9420 when its byte 0x19D is 0, else lw 0x2A9424.
s32 ai_self_scripted_1b3f80(std::span<u8> ram, u32 self);

// The original's 0x1C5088(): reads self from the global 0x35617C and returns 1 iff
// x = lhu(lw self+0xC0 + 0x14) is 0xAA9D or 0xAA9E.
s32 ai_context_gate_1c5088(std::span<u8> ram);

// The original's 0x1D1F08(): the queue-side fight-AI behaviour. Demo gate (AI+0x428
// 0x1C71/0x42C, core+0x14C), the scripted-self gate 0x1B3F80 on lhu self+0x2E4 < 0x5A,
// the 0x1C53C8 state gate (return 0 when it fails) unless AI+0x29C != 0 with AI+0x2B0 >= 0
// and lw AI+0x1C < 4, and the 0x1C5470 gate during a demo. Then with lw AI+0xDC == 0 a draw
// must be < lh AI+0x360; lw AI+0x298 must be in [2, 0x1E) for the 0x1D1EE8 scan +
// ai_queue_pick (return 1 on success). Else the tail: unless lw AI+0x74 == 0 with the
// 0x1D0DA0 gate holding and (AI+0xE8 != 0 or a draw < lh AI+0x364) and lh core+0x82 <
// 0x5000, the 0x1C5088 gate decides; the queue behaviour 0x1CAFC0 then decides (pick on
// a positive count, 1 when its count != 0 and lw AI+0x3C4 < 3, else arm 0x1CD1A8 into
// AI+6 and return 1). The 0x1C5088-false tail: a draw < lh AI+0x35E, lw AI+0x298 in
// {9,10,11}, lh self+0x82 < 0x4000 and bit 22 of lw AI+0x320 clear, else 0; then 1 when
// lw AI+0x1C < 2, else the direction pick 0x1D2AE0(-1), lw AI+0x8C -= 10 and 1.
s32 ai_behavior_1d1f08(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval);

// The original's 0x1CE380(): the action-list select. Return 0 when lw AI+0x124 <= 0, or the
// demo gates (same pair as 0x1D1F08), or lhu self+0x2E4 < 0x5A with 0x1B3F80(self) == 0.
// Then for each of lw AI+0x128 entries at lw(AI+0x12C+4i): skip unless
// lbu entry+0x10 <= lh self+0x94 <= lbu entry+0x11; with
// id = (lhu entry+8 + lh self+0x40 * 0xC00 + 1) & 0xFFFF the move-id gate decides
// (default yes; no for 0xFC/0x3D61; rand&0xFFF < 0xCC / < 0x199 / < 0x400-after-AI+0x3C4,
// rand&0xA0 == 0, rand&0x70 != 0 on the listed ids and ranges); a yes runs the entry's
// requirement list 0x1A4460(entry, self, core) and collects the entry on a pass. An empty
// list, or a non-empty one with lh self+0x82 >= 0x2000: AI+0x124/0x128 = 0, AI+0x13C = 1,
// return 0. Else one draw: unless (r & 0xFFF) < lh AI+0x36A, AI+6 = lhu AI+8 & 0xF000 and
// return 1; else a second draw picks entry = picked[rand_pick(n)]. With
// rec = 0x1A0250(self, lhu entry+8) and lbu rec+0x30 != 0: when lh AI+0x368 <
// lw AI+0x124 + 1 reset (AI+0x124/0x128 = 0, AI+0x13C = 1) and return 0; else AI+0x124++
// (a delay slot) and when lw AI+0x298 < lbu rec+0x30 reset and return 0. Else fire
// 0x1C4548(lhu entry, lhu entry+2, rec), notify 0x1CB5B0(0x1A0250(self, lhu entry+8))
// and return 1.
s32 ai_move_select_1ce380(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval);

// The original's 0x1CE298(rec): the rand-gated record check shared by 0x1CEC80 and
// 0x1CF5C8. Draw 1: (r & 0xFFF) < lh AI+0x380 -> 0. Draw 2: (r & 0x1F) == 0 -> 0. With
// a = lw AI+0x18: a < 2 with lw AI+0x7C >= 0 -> 1; a >= 4 -> 1. Else 1 when lw AI+0x32C
// bit 4 is set, lbu core+0x261 == 0, lw rec+8 has no bit 0x10000 and lhu rec+4 is
// neither 0x10F nor 0x51F (the bnel at 0x1CE348 carries s1 = 1 in its taken delay
// slot); otherwise the tail runs (every jump path reaches it with v1 = self) and returns
// 1 exactly when lh self+0x82 >= 0x3801.
u32 ai_rec_gate_1ce298(std::span<u8> ram, u32 ai, u32 self, u32 core, u32 rec);

// The original's 0x1CEC80(): sibling of 0x1CE380 on the AI+0x144/0x148/0x14C list (same
// demo/scripted gates, same frame window, same move-id switch). Return 0 when
// lw AI+0x144 <= 0 or the gates hold. Empty list or lh self+0x82 >= 0x2000: AI+0x144 =
// AI+0x148 = 0, return 0. Else one draw picks picked[rand_pick(n)]; with
// rec = 0x1A0250(self, lhu entry+8): lw rec+8 bit 0x200000 -> AI+0x144++; when
// lbu rec+0x30 != 0 and (lw AI+0x298 < lbu rec+0x30, or lh AI+0x36C < lw AI+0x144, or
// lw AI+0x250 >= lw AI+0x254, or 0x1CE298(rec)) -> sh AI+6 = (lhu AI+8 & 0xF000, or 0 in
// the first case), AI+0x144 = AI+0x148 = 0, return 1. Else fire (unless lw rec+4 bit
// 0x80000, a draw (r & 0xFFF) < lh AI+0x36E must hold; a failing gate clears the list
// first but fires anyway): 0x1C4548(lhu entry, lhu entry+2, rec), notify
// 0x1CB5B0(0x1A0250(self, lhu entry+8), 1), return 1.
s32 ai_move_select_1cec80(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval);

// The original's 0x1CF5C8(): sibling of 0x1CE380 on the AI+0x218/0x21C/0x220 list (same
// demo/scripted gates, same frame window, same move-id switch). Return 0 when
// lw AI+0x218 < 0 or the gates hold. Empty list or lh self+0x82 >= 0x2000: AI+0x21C =
// AI+0x218 = 0, return 0. Else one draw: unless (r & 0xFFF) < lh AI+0x372,
// AI+6 = lhu AI+8 & 0xF000 and return 1; else a second draw picks picked[rand_pick(n)].
// With rec = 0x1A0250(self, lhu entry+8) and lbu rec+0x30 != 0: when lw AI+0x218 >=
// lh AI+0x370, or lw AI+0x250 >= lw AI+0x254, or lw AI+0x298 < lbu rec+0x30, or
// 0x1CE298(rec) -> AI+0x21C = AI+0x218 = 0, return 0. Else fire 0x1C4548(lhu entry,
// lhu entry+2, rec), notify 0x1CB5B0(0x1A0250(self, lhu entry+8), 1) and return 1.
s32 ai_move_select_1cf5c8(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval);

// The original's 0x1C3440(a0, a1): store a0 at AI+0x44, a1 at AI+0x48 and a0 + 0x3C at
// AI+0x54 (the jr delay slot). No return value.
void ai_set_target_1c3440(std::span<u8> ram, u32 ai, u32 a0, u32 a1);

// The original's 0x1C2C38(a0, a1): walk the halfword-pair list at lw(a0+0x24) (8-byte
// entries) and return 1 when an entry with a non-zero first halfword has second halfword
// a1; the first zero first-halfword ends the walk with 0 (also when lw(a0+0x24) is 0).
s32 ai_pair_list_hit_1c2c38(ByteSpan ram, u32 a0, u32 a1);

// The original's 0x1C2D38(arg): ai_pair_list_hit_1c2c38 on the list at
// lw(lw(arg+0xC0)+0x24) looking for 0x8049.
s32 ai_context_pair_hit_1c2d38(ByteSpan ram, u32 arg);

// The original's 0x1C2C78(core): return 1 when lh(core+0x14C) == 0 or the list at
// lw(lw(core+0xC0)+0x24) is null. Else walk its 8-byte entries {u16 marker, u16 cmd}:
// a zero marker ends with 1; a cmd outside 0x8022..0x8025 advances; for an in-range cmd,
// with f = lh(core+0x94) and mark = the entry's marker: when lh(core+0x14A) < 0 return 0
// if mark < f, else return 0 if f < mark; both paths then advance.
s32 ai_queue_hit_8022_1c2c78(ByteSpan ram, u32 core);

// The original's 0x1CAF08(obj): with rec = moveset_record(self, lhu obj+8) and f4 =
// lw rec+4: 0 when lbu rec+0x1D != 0 with bit 19 of f4 clear and bit 21 of lw rec+8
// clear, when lbu rec+0x30 == 0, when lw rec+8 has bit 22, or when f4 has bit 17 (the
// bnez delay slot resets v0 there). Else 1 when ai_flag_hit_1c9f58(rec, lw AI+0x18, 0)
// hits (a0 is the stale rec pointer, not the AI block) or f4 has bit 16; else 0.
u32 ai_rec_flags_1caf08(std::span<u8> ram, u32 obj);

// The original's 0x1CAE90(ptr): with obj = lw(ptr+8): 0 unless lbu obj+0x10 == 1 with
// lbu obj+0x12 < lbu obj+0x11 (unsigned), lbu obj+0x12 != 1 and lbu obj+0x11 != 0xFF
// (the beq delay slot resets v0 there); else 1 iff ai_rec_flags_1caf08(obj) is non-zero.
s32 ai_rec_gate_1cae90(std::span<u8> ram, u32 ptr);

// The original's 0x1CAD30(entry): 1 when lhu(lw entry+8) is 0x8001. Queue-scan callback.
s32 ai_entry_test_1cad30(ByteSpan ram, u32 entry);

// The original's 0x1CA990(entry): 0 when lw(sub+8) has no bit 22 (sub = lw entry+4);
// else 1 when (lw(lw entry+8) & 0x8200) ^ 0x200 is non-zero. Queue-scan callback.
s32 ai_entry_test_1ca990(ByteSpan ram, u32 entry);

// The original's 0x1CA958(entry): 0 when lw(sub+8) has no bit 22; else 1 when
// lw(lw entry+8) & 0xBFE0 is zero. Queue-scan callback.
s32 ai_entry_test_1ca958(ByteSpan ram, u32 entry);

// The original's 0x1CAB78(entry): queue-scan callback like 0x1CAAA8 but without the
// lbu sub+0x1D test: 0 when lw(sub+8) has bit 22, when the 0x1A43A0 node's s16 +4 is
// <= 0, when lw(sub+4) has bit 23, when lbu(sub+0x30) == 0, when lhu(sub+8) == 0x412,
// when lbu(sub+0x30) >= lw AI+0x298, or when lw(sub+4) has bit 17; else
// ai_flag_hit_1c9f58(sub, lw AI+0x18, 0). self/core come from the globals.
s32 ai_entry_test_1cab78(std::span<u8> ram, u32 ai, u32 entry, ReqEval eval);

// The original's 0x1CB4F0(): two queue scans. With pick = (rand() >> 1) & 0xFFF and
// mode = lw AI+0x18: when mode is 2 with pick < 0x20, or 3 with pick < 0x400, first
// scan with the 0x1CAD30 callback; then always scan with the 0x1CAB78 callback when
// lw AI+0x32C has bit 0, else the 0x1CAAA8 callback. Return the summed counts.
s32 ai_queue_scan_1cb4f0(std::span<u8> ram, u32 ai, ReqEval eval);

// The original's 0x1CB440(): 0 when lw AI+0x18 < 2. Gate (rand() & 0xFFF) < lh AI+0x34E:
// on failure return 0 when lw AI+0x18 (reloaded) >= 2, else the 0x1CA958 scan count. On
// pass scan with the 0x1CA990 callback; when that count is > 0 set AI+0xF8 = 1 and return
// it; else when the reloaded lw AI+0x18 < 2 set AI+0xF8 = 1 and return it; else return
// the 0x1CA958 scan count.
s32 ai_queue_scan_1cb440(std::span<u8> ram, u32 ai, ReqEval eval);

// The original's 0x1CB7E8(): the fired-queue pick with the record gate. -1 when
// lw AI+0xA8 <= 0 or ai_queue_nth_fired(pick(count)) fails. With e = 0x365CE0 +
// 12*idx: when ai_rec_gate_1cae90(e) is 0, or when (rand() & 0xFFF) >= lh AI+0x3A6,
// fire ai_fire_action(lhu[lw e+8], lhu[lw e+8]+2, lw e+4), ai_action_notify(lw e+4)
// and return idx. Else set AI+0x258 = 1, clear AI+6, and with rec = lw(e+8),
// frame = lh self+0x94: when lbu(rec+0x12) < frame, AI+0x264 = pick(lbu(rec+0x11)
// - frame); else AI+0x264 = lbu(rec+0x12) - frame + 1 + ((lbu(rec+0x11) - lbu(rec+0x12))
// >> 1) + pick((lbu(rec+0x11) - lbu(rec+0x12)) >> 1) - both differences read the action
// descriptor. Then AI+0x25C = lw(e+8), AI+0x260 = lw(e+4); return idx. The draws are
// inline second-LCG picks (movn keyed on the product), not sdk::rand_pick. The
// 0x1CB648 calls are side-effect-free and omitted.
s32 ai_queue_pick_1cb7e8(std::span<u8> ram, u32 ai, u32 self);

// The original's 0x1CC0E8(move_id): is the move currently performable? Scans the action
// list at lw(lw self+0xC0 + 0xC) (0x8003 entries expand to lbu+0x12 consecutive table
// entries at lw(lw self+0x58 + 0x10C) + lhu+8*0x14): each entry must match the move id
// through lw rec+0x14, sit in the frame window (lbu+0x10/+0x11 vs lh self+0x94), pass the
// queue-fill gate table (both copies of the binary search verified equal to ai_move_gate)
// and the entry's requirement list. A pass returns 1. At the list end (two 0x8000 markers)
// with no pass: if the terminator's record differs from self+0xC0 and passes the frame
// window, self+0x58/+0xB8 are re-pointed (through self+0x54 when lhu terminator+8 has bit
// 0x8000) and the same scan repeats over the record's own list lw(rec+0xC) with an extra
// lbu entry+0x10 == 1 test; those exits restore self+0xB8. Returns 0 when nothing passes.
s32 ai_move_check_1cc0e8(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval,
                         u32 move_id);

// The original's 0x1CA2D8(entry): lw(lw entry+4 + 0x28) & 0x7FFFFFFF & 0x100000 (so 0 or
// 0x100000). Queue-scan callback.
s32 ai_entry_test_1ca2d8(ByteSpan ram, u32 entry);

// The original's 0x1CAD60(entry): lw(lw entry+4 + 4) & 0x20000 (0 or 0x20000).
// Queue-scan callback.
s32 ai_entry_test_1cad60(ByteSpan ram, u32 entry);

// The original's 0x1CA9C8(entry): with x = lw(lw entry+4 + 8): 0 unless x has bit 16 or
// (x & 0xFFFF) == 0x51F; else 1 when bit 22 of x is clear (sltiu v0, 1).
// Queue-scan callback.
s32 ai_entry_test_1ca9c8(ByteSpan ram, u32 entry);

// The original's 0x1CAA08(entry): like 0x1CA9C8 but also passing when
// (x & 0xFFFF) == 0x10F. Queue-scan callback.
s32 ai_entry_test_1caa08(ByteSpan ram, u32 entry);

// The original's 0x1CAA50(entry): 0 unless req_list_has(lw(lw entry+4 + 0xC), 0x55);
// else 1 when bit 22 of lw(lw entry+4 + 8) is clear. Queue-scan callback.
s32 ai_entry_test_1caa50(ByteSpan ram, u32 entry);

// The original's 0x1C9FA8(sub, sel): classify the move lhu sub+8 against the state
// word lw AI+0x32C: pass when (state & 0xFFFF) == 0x7402, else on state bit 10 with
// 0x412/0x217/0x31F, bit 2 with 0x10F/0x51F; sel 0 then on bit 0 with 0x217 or bit 1
// with 0x10F, sel 1 on bit 0 with 0x217/0x10F or bit 1 with 0x10F/0x217/0x412.
// Any other selector returns 0.
s32 ai_move_state_class_1c9fa8(std::span<u8> ram, u32 ai, u32 sub, u32 sel);

// The original's 0x1CA2F8(entry): pass when lw entry+8's desc word starts 0x8001; else
// after the lbu sub+0x1D / bit 19 / bit 21 gate, lbu sub+0x30 != 0, no bit 22 in
// lw sub+8, no bit 17 in lw sub+4, and then ai_flag_hit_1c9f58 or bit 16 set.
s32 ai_entry_test_1ca2f8(std::span<u8> ram, u32 ai, u32 entry);

// The original's 0x1CA3B8(entry): like 0x1CA2F8 without the desc word: after the same
// lbu/bit19/bit21 gate, lbu sub+0x30 != 0, lhu(lw sub+8) not 0x412/0x706, no bit 22,
// no bit 17, then ai_flag_hit_1c9f58 or bit 16 set.
s32 ai_entry_test_1ca3b8(std::span<u8> ram, u32 ai, u32 entry);

// The original's 0x1CA4B0(entry): 0 when the 0x1A43A0 chain node's s16 +4 is <= 0,
// lw sub+4 has bit 23, lbu sub+0x30 is 0, lbu sub+0x1D is set, lw sub+8 has bit 22,
// lbu sub+0x30 >= 12, or lw sub+4 has bit 17; then ai_flag_hit_1c9f58, else 1 when
// lw sub+4 has bit 16. Queue-scan callback.
s32 ai_entry_test_1ca4b0(std::span<u8> ram, u32 ai, u32 entry, ReqEval eval);

// The original's 0x1CA590(entry): no bit 17/22, lbu 0x30 set, lbu 0x1D clear, the
// 0x1A43A0 node's s16 +4 >= 0, no bit 23, ai_flag_hit_1c9f58; then by lw AI+0x32C bits
// 1/0/2 the move id must differ from 0x412, from 0x412/0x10F, or from 0x412/0x217.
s32 ai_entry_test_1ca590(std::span<u8> ram, u32 ai, u32 entry, ReqEval eval);

// The original's 0x1CA6B8(entry): 0 unless lw(lw entry+4 + 4) has bit 19 and lbu sub+0x1D
// is 0; else 1 when bit 17 is clear. Queue-scan callback.
s32 ai_entry_test_1ca6b8(ByteSpan ram, u32 entry);

// The original's 0x1CA6F0(entry): lbu sub+0x30 set, lbu sub+0x1D clear, no bit 22 in
// lw sub+8, no bit 17 in lw sub+4, ai_flag_hit_1c9f58, then ai_move_state_class_1c9fa8
// with selector 1. Queue-scan callback.
s32 ai_entry_test_1ca6f0(std::span<u8> ram, u32 ai, u32 entry);

// The original's 0x1CA788(entry): like 0x1CA6F0 but also rejecting lhu(lw sub+8) == 0x412.
s32 ai_entry_test_1ca788(std::span<u8> ram, u32 ai, u32 entry);

// The original's 0x1CA830(entry): lbu sub+0x30 set, no bit 17, the 0x1A43A0 node's
// s16 +4 >= 0, no bit 23, no bit 22, lbu 0x1D clear, ai_flag_hit_1c9f58; then 1 when
// lhu(lw entry+8) & 0x3FE0 is zero. Queue-scan callback.
s32 ai_entry_test_1ca830(std::span<u8> ram, u32 ai, u32 entry, ReqEval eval);

// The original's 0x1CA8F8(entry): 1 when the desc word lhu(lw entry+8) == 0x8001; else
// lw sub+4 bit 19 set, lw sub+8 has no bits 21/22, and lw sub+4 bit 17 is clear.
s32 ai_entry_test_1ca8f8(ByteSpan ram, u32 entry);

// The original's 0x1CAD88(entry): 0 when lbu sub+0x30 or lbu sub+0x1D is set or lw sub+4
// has bit 17; else 1 (the 0x1CAD78 tail is a zero stub). Queue-scan callback.
s32 ai_entry_test_1cad88(ByteSpan ram, u32 entry);

// The original's 0x1CAC38(entry): 1 when lbu sub+0x30 is set and lw sub+4 has bit 0 and no
// bit 17 (the 0x1C9F58 flag test it then runs is discarded, both arms returning 1). Else 0.
// Queue-scan callback.
s32 ai_entry_test_1cac38(std::span<u8> ram, u32 ai, u32 entry);

// The original's 0x1CADE0(entry): 0 unless lbu sub+0x1D is set and lw sub+4 has no bit
// 17; then 1 when lw sub+4 has bit 19 or lw sub+8 has bit 21. Queue-scan callback.
s32 ai_entry_test_1cade0(ByteSpan ram, u32 entry);

// The original's 0x1CAE30(entry): 0 unless lbu sub+0x30 is set and (lw sub+4 has bit 19
// or lw sub+8 has bit 21); else 1 when lw sub+4 bit 17 is clear. Queue-scan callback.
s32 ai_entry_test_1cae30(ByteSpan ram, u32 entry);

// The original's 0x1CACF8(entry): 1 when lw(lw entry+4 + 8) has bit 16, lbu(lw entry+4 +
// 0x1D) is 0 and lbu(lw entry+4 + 0x30) is 0. Queue-scan callback.
s32 ai_entry_test_1cacf8(ByteSpan ram, u32 entry);

// The original's 0x1CD318(entry): the move-request cascade. Reads the AI block from
// 0x356178, self from 0x35617C and the core from 0x356180; `entry` (s3) is the compare
// value of the inline second-LCG gates and becomes -1 at several early gates. Cancels
// the queue through the 0x1CA2D8 callback when lw AI+0x13C != 0, runs the AI+0x94 timer
// block, a chain of rand gates on the AI+0x350..0x382 thresholds, then the queue-scan
// cascade over the ported callbacks (with ai_direction_pick_1d2ae0, ai_install_direction
// and the 0x30BDD0 per-character direction table walk feeding ai_move_check_1cc0e8).
// Returns a scan count or a small status; side effects hit AI+0x58/0x5C/0x60/0x8C/0x94/
// 0xE4/0x144 and the second LCG state at 0x3569D8.
s32 ai_move_request_1cd318(std::span<u8> ram, u32 entry, ReqEval eval);

// The original's 0x1CDF00(): the core's behaviour code 0x12 leaf. Reads the AI block from
// 0x356178, self from 0x35617C and the core from 0x356180. Demo gate (AI+0x428/0x42C,
// core+0x14C), the 0x1B3F80 scripted gate on lhu self+0x2E4 < 0x5A, then the AI+0x430 in
// {3,4} gate (lw AI+0x18 > 0 returns 0) and the AI+0x6C countdown (decrement, AI+6 = the
// direction bits, return 1); lw AI+0x5C >= 5 arms AI+6 and returns 1. Then a1 = lw AI+0x18
// must be < 4 with lw AI+0x2BC == 0 and lw AI+0x250 < lw AI+0x254; a1 >= 3 draws the
// second-LCG pick(12) (nonzero returns 0) and a1 >= 2 draws pick(8) (zero returns 0).
// lw AI+0x48 == 0 goes to the request; else lw AI+0x94 > 0 or (lw AI+0x29C != 0 with
// lw AI+0x1C < 4) arms AI+6 = 0x8000 and returns 1, else bit 2 of lw AI+0x32C must be set
// and pick(4096) >= 0x100. Request: 0x1CD318(lw AI+0x8C) < 0 arms AI+0x64 = -1 / AI+0x54 =
// 0x28 / AI+0x48 = AI+0x44 = 0 and returns 1; else 0x1CB7E8() picks (negative returns 0),
// rec = lw(queue + 12*idx + 4) is armed the same way; the bit-20 path of lw rec+0x28 writes
// AI+0x124 = 1, the rand paths only AI+0x144 = 1. Tail: with v1 = lw AI+0x84 ? lhu(h+4) : 0,
// v1 in {0x2821, 0x3029} stores AI+0x6C = 12, and every path stores AI+0x88 = rec only when
// lbu rec+0x30 != 0 or lw rec+4 has bit 19. Returns 0/1.
s32 ai_behavior_1cdf00(std::span<u8> ram, ReqEval eval);

// The original's 0x1C6200(): the core's per-frame state update (see the spec section "Frame
// state update"). Reads AI/SELF/CORE from the globals 0x356178/7C/80; refreshes the presence
// flags AI+0x14/0x28C, the frame counters AI+0x250/0x2B0, the distance class AI+0x18/0x30,
// the state code AI+0x1C, the watch counters AI+0x29C..0x2A4/0xB8/0xBC/0x94, the anchor flags
// AI+0x2B4/0x2BC, the behaviour flags AI+0x68..0x90/0xC0/0xE8/0xF0/0x294/0x298 and the demo
// aim words AI+0x428/0x42A. Always returns 0 (the core's bnez after the call never fires).
s32 ai_frame_update_1c6200(std::span<u8> ram);

// The original's 0x1C53F8(): 1 iff the opponent context state id lhu(lw core+0xC0 + 0x14) is
// one of {0x13C, 0x13D, 0xB7, 0x163, 0x9E0E, 0x9E0F, 0x91B3, 0x91B4, 0x3D70, 0x3D71, 0x3685}.
u32 ai_state_set_1c53f8(std::span<u8> ram, u32 core);

// The original's 0x1CA0E0(param): returns 0 unless lw AI+0x29C != 0, the timer uint
// sdk::fptoui_sat(f32 global 0x357858) < 0xB87, s16 core+0x82 < 0x5000 and lw AI+0x90 == 0;
// else ai_move_flag_test(lw core+0xC0, lw AI+0x1C, param).
u32 ai_flag_test_1ca0e0(std::span<u8> ram, u32 ai, u32 core, u32 param);

// The original's 0x1D2A50(): arm the idle timers - AI+0x64 = -1, AI+0x54 = 0x28, AI+0x48 = 0,
// AI+0x44 = 0 - and return 0 when ((lhu AI+4 & 1) ^ lw AI) == 0, else 0x2000.
u32 ai_arm_idle_1d2a50(std::span<u8> ram, u32 ai);

// The original's 0x1D1360(): the fight-AI state pick, the dispatcher selector 0..10 for
// 0x1D2190 (see the spec section "State pick"). Demo and scripted gates, the 0x1C53C8/
// 0x1C5470 state gates, the AI+0xF0 staging (selectors 2/4/5/7/8/9), the 0x298 behaviour
// windows with the 0x1CA0E0 rand gates, the 58-id opponent-state tree, the 0x1D0DA0 watch
// block arming AI+0xE8, the AI+0x288 draws and the 0x412 tail.
s32 ai_state_pick_1d1360(std::span<u8> ram, u32 ai, u32 self, u32 core);

// The original's 0x1D2190(): the fight-AI dispatcher. v = ai_state_pick_1d1360; v >= 11
// returns 0; else a jump table on v (0/3 -> the shared tail only, 1 -> the 0x1CA4B0/0x1CAB78/
// 0x1CAAA8 queue scans, 2 -> the 0x1CAFC0 behaviour, 4 -> the AI+0xF0 machine with the
// 0x30C460 pick table and the 0x30C4B0 switch, 5 -> the direction pick with AI+0x8C -= 10,
// 6/7 -> zero-stub scans, 8/9 -> the 0x30BDD0 direction installs, 10 -> the 0x1CACC8 scan).
// The shared tail returns the staged flag and, when the scan count is positive, fires a random
// queue entry (0x1CB720) and arms the idle timers on success.
s32 ai_fight_dispatch_1d2190(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval);

// The original's 0x1D02E0(): the reaction-delay pick. One second-LCG draw a1 =
// sdk::rand_pick(0x1000) (0..0xFFF); with lw AI+0x8C <= 0x23 the switch on lw AI+0x18
// (table 0x30C340) else on lw AI+0x1C (table 0x30C360) maps a1 to a small code through
// threshold blocks, and the tails gate codes 3/6 on rand vs lh AI+0x386/0x380 (see the
// spec section "Reaction-delay pick"). Returns 0..10.
s32 ai_reaction_delay_1d02e0(std::span<u8> ram, u32 ai);

// The original's 0x1D2BB8(param): with param != -1 store AI+6 = param == 1 ? 0x1000 :
// 0x4000 and return it. With param == -1 a flag a3 is decided from the AI+0x40C/0x410
// halfword compares (else the lhu core+0x80 window test and a rand bit), and AI+6 = 0x1000
// when a3 == (lw core+0xDA8 < lw self+0xDA8), else 0x4000; returns it.
u32 ai_side_flag_1d2bb8(std::span<u8> ram, u32 ai, u32 self, u32 core, s32 param);

// The original's 0x1D05F0(): the reaction-timer update the core calls in the behaviour
// chain. Returns 0 when lw AI+0xC4 >= 0; a negative lw AI+0x44 goes to the timer gate
// (lw AI+0x74, then the AI+0x68/0x64/0x60/0x54 non-negative gate and the 0x1D02E0 pick
// dispatch, table 0x30C380); else the AI+0x48 staging machine with the 0x1CA0E0 gate, the
// 0x1D2BB8 side flag and the 0x1C3440/0x1C3458 timer arms (see the spec section
// "Reaction-timer update").
s32 ai_reaction_update_1d05f0(std::span<u8> ram, u32 ai, u32 self, u32 core);

// The original's 0x1C3E60(): the AI core, run once per frame with the globals AI/self/core
// (see the spec section "The AI core"). In order: AI+0x84 = 0; AI+0x3C = (s16)self+0x94 with
// AI+4++ when it changed; the context snapshots AI+0x31C..0x324 from lw self+0xC0 (+8, +4,
// lhu +8) and AI+0x328..0x32C from lw core+0xC0 (+8, +4), and AI+0x330 keeps the lhu value
// loaded before the wall scan (its store rides the jal delay slot, so the call's return is
// discarded); the wall scan; AI+0x40C = any-nonzero over the 16 scan slots AI+0x3CC..0x40B
// (two 8-word scans, the second skipped when the first hits) with AI+0x410 and the eight
// halfwords AI+0x418..0x426 cleared; AI+0x418++ when AI+0x3CC is set; then, only when no demo
// plays, AI+0x418++ for each of AI+0x3E8/0x3D0; then the shared counter chain - AI+0x41A for
// 0x3E0/0x3DC/0x3D8, AI+0x41C for 0x3E8/0x3E4/0x3E0, AI+0x41E for 0x3D0/0x3D4/0x3D8, AI+0x420
// for 0x408/0x3EC/0x3F0, AI+0x422 and AI+0x424 each for 0x408/0x404/0x400 and AI+0x426 for
// 0x3F0/0x3F4/0x3F8. Then the behaviour dispatcher: a nonzero ai_step_direction
// zeroes the state global 0x356174 and skips the chain; else the first handler that returns
// nonzero writes its code to 0x356174 - in order ai_frame_update_1c6200 (1), ai_round_gate
// (0x18), ai_move_request_1c5f68 (2, `buf` its scratch), ai_fill_and_pick (3),
// ai_self_334_nonzero (5), ai_frame_decide (4), ai_prob_callback slot 0xAC (6),
// ai_behavior_1d35c0 (0x16), ai_prob_callback slot 0xB0 (7), ai_countdown_268 (0x17),
// ai_button_arm (8), ai_collect_and_fill (0xA), ai_scan_1400_pick (0x16),
// ai_scan_always_pick (0xB), ai_behavior_1d1f08 (0xC), ai_fight_dispatch_1d2190 (0xD),
// ai_move_select_1ce380 (0xE), ai_move_select_1cec80 (0xF), ai_move_select_1cf5c8 (0x10),
// ai_behavior_1d2cc8 (0x15), ai_behavior_1d0028 (0x11), ai_behavior_1cdf00 (0x12),
// ai_reaction_update_1d05f0 (0x13) and ai_update_buttons (0x63); when even that returns 0
// the global keeps its old value. `eval`, `prob_cb` and `cancel` are the callbacks the
// callees take. Then ai_frame_tick always runs; and when the state global differs from
// AI+0x430 and is not 9, the 22-word history AI+0x430..0x484 shifts up one (entries
// 0..20 -> 1..21) and the new state lands at AI+0x430. Returns 0.
s32 ai_core_1c3e60(std::span<u8> ram, u32 ai, u32 self, u32 core, u32 buf, ReqEval eval,
                   const std::function<s32(u32 ai, u32 ptr)>& prob_cb,
                   const std::function<s32(u32 entry, u32 ptr)>& cancel);

// Hook for the AI core call (the jal 0x1C3E60).
struct AiCoreCallHooks {
    u32 (*call)(std::span<u8> ram, u32 addr, const u32* args, u32 n);
};
// fn @ 0x1C3940(f, &state_out, &edge_out): the per-port AI input synthesis (ai.md). With
// port = u16@(f+0x3E) it stores the globals self = u32@(0x2A9420 + 4·port) at 0x35617C and
// the AI block 0x361060 + 0x480·port at 0x356178 (the 3-operand mult writes port·0x480 to
// a3). The context fighter is u32@(f+0x60), or u32@(f+0x68) when a
// demo plays (the jal 0x25C028) and u32@(self+0x4C) == 6; it goes to 0x356180 in the AI
// core call's delay slot (the jal 0x1C3E60 through the hook). Then with new = u16@(AI+6)
// and prev = u16@(AI+8): edge_out = new & (new ^ prev), AI+8 = new, state_out = new; the
// return is the edge.
u32 ai_frame_input(std::span<u8> ram, u32 f, u32 state_out, u32 edge_out,
                   const AiCoreCallHooks& h);

} // namespace t4r::fight
