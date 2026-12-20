#pragma once

// The fight frame spine (J4, job 9): the sub-mode 13 handler and the per-frame fight update, as the
// sequence of subsystem calls the original makes. Facts in docs/specs/frame_spine.md. Every callee goes
// through FrameHooks, so a caller can run a port or the original for each one; the spine itself only
// orders the calls, picks their arguments and keeps the few words it writes. Works on a byte image of EE
// RAM indexed by EE address.

#include "base/bytes.h"

namespace t4r::fight {

// A call out of the spine: addr is the original's entry point, args its integer arguments, from the
// spine routine making the call (its original address: 0x1DFE80, 0x19AA48, 0x19A3E8, 0x19A460,
// 0x19A790, 0x19A7B0).
struct FrameHooks {
    u32 (*call)(std::span<u8> ram, u32 from, u32 addr, const u32* args, u32 n);
};

// 0x1DFE80(ctx): sub-mode 13, the live fight. Runs the frame update; when its game-flow state is 0x1D
// or more, dispatches on u32 ctx+0 to the round-end handler. Returns 0.
u32 fight_tick(std::span<u8> ram, u32 ctx, const FrameHooks& h);
// fn @ 0x197C90(): the global frame counter, the u32 at 0x356018.
u32 frame_counter(ByteSpan ram);
// fn @ 0x197CC0(): the always-0 gate the original's build stubs out (round_flow.md).
u32 gate_zero();
// fn @ 0x1C557C(): a constant-0 leaf reached through function-pointer tables (no direct callers).
u32 leaf_zero();
// fn @ 0x1CA2D0() and fn @ 0x2695A8(): constant-1 leaves; the first is the always-true queue-scan
// callback (ai.md), the second a stub the round ports note as always returning 1.
u32 leaf_one();
// fn @ 0x1D3DD8() and fn @ 0x1D3DE0(): two identical constant -1 leaves reached through
// function-pointer tables (no direct callers).
u32 leaf_minus_one();
// fn @ 0x1EE2C8(a0): the identity leaf, returns a0 unchanged.
u32 leaf_identity(u32 v);
// fn @ 0x1EF128(): clears the halfword at 0x356888, a load-path flag (fighter_setup.md §1).
void flow_clear_356888(std::span<u8> ram);
// fn @ 0x1EF420(v): u32@0x35688C = v, a load-path word (fighter_setup.md §1).
void flow_set_35688c(std::span<u8> ram, u32 v);
// fn @ 0x202728(): the u32 at 0x35796C, stored by the per-slot load handler
// (fighter_setup.md §1).
u32 flow_get_35796c(ByteSpan ram);
// fn @ 0x209170() and fn @ 0x2106F8(): no-op leaves; they return without touching anything (v0
// keeps its value).
void leaf_noop();
// fn @ 0x20E4B0(): the u32 at 0x3579B4, a load-path word (fighter_setup.md §1).
u32 flow_get_3579b4(ByteSpan ram);
// fn @ 0x213F80(): the collision-object list pointer u32@0x3579D8 (juggle_walls.md).
u32 flow_get_3579d8(ByteSpan ram);
// fn @ 0x215590(): the u32 at 0x356C10, maintained by the main loop tail (main_loop.md).
u32 flow_get_356c10(ByteSpan ram);
// fn @ 0x2155E0(v): u32@0x356C08 = v, the collision-off switch (stage_floor.md).
void flow_set_356c08(std::span<u8> ram, u32 v);
// fn @ 0x2257E0(ignored, ignored): the u32 at 0x357A10; the stub ignores its two arguments
// (round_flow.md).
u32 flow_get_357a10(ByteSpan ram);
// fn @ 0x222D48 / 0x222D90(tag = 0x40 / 0x50, n, b1, b2, b3): appends the four-byte sound command
// tag|n and three operand bytes to the per-frame command stream (sound.md §6.2): the bytes go at
// the write pointer u32@0x357A00, the pointer advances by 4 and the length at 0x357A04 grows by 4.
void sound_cmd_emit_3(std::span<u8> ram, u32 tag, u32 n, u32 b1, u32 b2, u32 b3);
// fn @ 0x222FE8(idx, unused, mode, a3, seed): the announcer sound selector (round_flow.md: KO
// and round intro). With e = 0x31ACA8 + 24·idx (43 rows): idx ≥ 0x2B or a3 ≥ 9 returns 0 (the
// sltiu's 0; callers ignore it). mode 0: with b1 = u32@(e+8), a null b1 returns the leftover
// table base 0x31ACA8; else with gate = u32@(e+0x10) it emits sound_cmd_emit_3(0x50, 0, b1,
// u32@(e+0xC), gate = 0 ? −1 : u32@(e+4) + s32(seed) % 3) — the bnez delay slot overwrites
// the divisor with 3, the word at e+0x10 only gates the random offset — and returns the new
// stream length u32@0x357A04. mode 1 emits (0x50, 0, 0, −1, −1) and returns the length. Any
// other mode returns 1. Meaning of the table beyond that unknown.
u32 sound_announce_select(std::span<u8> ram, u32 idx, u32 mode, u32 a3, u32 seed);
// fn @ 0x222E50(n, v1, v2): appends the five-byte sound command 0x70|n with the two s16 operands
// v1 and v2 (low byte first) to the per-frame command stream (sound.md §6.2): write pointer
// u32@0x357A00 advances by 5, length u32@0x357A04 grows by 5.
void sound_cmd_emit_s16_2(std::span<u8> ram, u32 n, u32 v1, u32 v2);
// fn @ 0x222F80(a, b, c): when u32@0x356EFC is not 0, emits the 0x70|c sound command with the s16
// a and b (sound_cmd_emit_s16_2), and then clears u32@0x356EFC when (s32)a < 0 (round_flow.md
// calls it with a = −1 to fire the command and reset the gate; meaning of the gate unknown).
void sound_70_gate_356efc(std::span<u8> ram, u32 a, u32 b, u32 c);
// fn @ 0x223D48(id): the index of the record of the 36-entry table at 0x1CCA6B8 (stride 0xC, the
// per-channel state of sound.md §6) whose u16@+0 equals id — 0 when the head matches, else the
// index of the first match among 1..0x23, or -1 when there is none.
s32 sound_channel_index(ByteSpan ram, u32 id);
// fn @ 0x223CF0(): sound_channel_index with id = 10 — the index of the first of the 36 channel
// records whose u16@+0 is 10, or -1 when none is. Meaning unknown.
s32 sound_channel_index_10(ByteSpan ram);
// fn @ 0x223C88(): the index of the first free record of the same 36-entry channel table — free
// is u16@+0 == 0 and s16@+0xA == 0 — or -1 when all 36 are in use. Meaning unknown.
s32 sound_channel_find_free(ByteSpan ram);
// fn @ 0x223D90(id, flags): resolve a channel through the three queries above, in an order
// picked by a static jump table at 0x31B0B0 (read from ram, like the original). With
// id 6 or 8 the flag bit 0 is added first (6→6/7, 8→8/9), and idx = id − 1 must be < 0x14
// or the answer is −1. The table holds three distinct handlers: for idx 0 and 1 (and 9) try
// find_free, then index_10, then index(id), returning the first result ≥ 0; for idx 2..8
// and 10..19 try index(id) first, then find_free, then index_10; a fourth block (find_free
// then index_10, no index) exists at 0x223E6C but the static table never points at it.
// Meaning unknown.
s32 sound_channel_query(std::span<u8> ram, u32 id, u32 flags);
// fn @ 0x224A48(ignored, packed, record, flags) -> v0: the hit-effect voice trigger
// (requirements.md calls it with the fighter's packed id bytes). With s1 = byte 1 of packed
// and s4 = byte 0 (a0 is unused): kind = sound_cmd_kind(s1); if flow_eq_0_1_3(0) is 0 the
// answer is s1 − 1 (it never is — a0 = 0 always gives 1); s1 must be 1..50 or the answer is
// 0; record = 0 gives 4. When kind ≠ 4 it emits sound_cmd_emit_s16_2(record+8, 0x80, 1) and
// sound_cmd_emit_3(0x40, record+8, s1, s4, kind). Then with bit = 1 << ((record + 0x14) & 31):
// flags bit 0 = 0 clears the bit of u32@0x1CCA8C4, and with flags bit 0 set the collision-off
// flag u32@0x356C08 decides — 1 clears, else sets. u32@0x1CCA8EC becomes 1 and the answer is
// 1. Meaning of the bit field unknown.
s32 sound_voice_trigger(std::span<u8> ram, u32 a0, u32 packed, u32 record, u32 flags);
// fn @ 0x224140(id, a1, mode, mute, f12, f13, t0 = kind, t1 = quiet): queue one sample on a channel
// (sound.md §6.3): finds the bank holding the sample id, picks a channel (0x223D90), fills its
// record and, while the command list has room, appends a 24-byte play command. Returns 1, or 0
// when no bank holds the id or no channel is free.
u32 sound_request_queue(std::span<u8> ram, u32 id, u32 a1, u32 mode, u32 mute, u32 f12, u32 f13,
                        u32 kind, u32 quiet);
// fn @ 0x224758(id, a1, flags, a3, f12, f13): the sound request (sound.md §6.3).
u32 sound_request(std::span<u8> ram, u32 id, u32 a1, u32 flags, u32 a3, u32 f12, u32 f13);
// fn @ 0x2248A0(id, a1, flags): sound_request(id, a1, flags, 0, 1.0, 1.0).
u32 sound_play(std::span<u8> ram, u32 id, u32 a1, u32 flags);
// fn @ 0x224508(id): frees every record of the 36-entry channel table at 0x1CCA6B8 whose u16@+0
// equals id, and queues which slots they were (sound.md §6). It walks the table (stride 0xC) and,
// on a match, clears that record's u16@+0 and sets bit `slot` — slots 0..11 in a high word, slots
// 12..35 as bits slot − 12 of a low word. When either word is non-zero and s32@0x1CCA8D8 < 12, the
// pair [low, high] is stored at the write pointer u32@0x1CCA8E4, which then advances by 8 while
// the count grows by 1. id = 0 does nothing. The callers pass the sound ids 2, 3 and 8..0x10;
// meaning of the queue unknown.
void sound_channels_free(std::span<u8> ram, u32 id);
// fn @ 0x224BA8(): sound_channels_free(8) and then sound_channels_free(9) — the two ids the
// caller's jal delay slots put in a0 (the incoming a0 is dead).
void sound_channels_free_8_9(std::span<u8> ram);
// fn @ 0x224BD0(): sound_channels_free for the ten ids 2, 3 and 0xB..0x12, in that order (each
// jal delay slot puts the id in a0, so the incoming a0 is dead). The round-end state 0x1D calls it
// (round_flow.md §5).
void sound_channels_free_batch(std::span<u8> ram);
// fn @ 0x2245F8(id, f12, f13): queues an update for every record of the same 36-entry table whose
// u16@+2 equals id and whose u16@+0 is non-zero (sound.md §6). Both float factors must sit in
// [0, 1] — four compares against 0.0 and 1.0 return without touching anything otherwise. For each
// match, while s32@0x1CCA8DC < 12, the three words [record index, (int)(f12 · u16@+6),
// (int)(f13 · u16@+8)] go at the write pointer u32@0x1CCA8E8, which then advances by 0xC while the
// count grows by 1; the conversions are the FPU's cvt.s.w and truncating cvt.w.s. The caller
// 0x2246E8 scales both factors by a table value before the call. Meaning of the queue unknown.
void sound_channels_queue_id(std::span<u8> ram, u32 id, u32 f12, u32 f13);
// fn @ 0x2246E8(id, f12, f13): sound_channels_queue_id with both factors scaled by
// (float)(int)u32@0x2CC79C · u32@0x2CC7AC · 0.03125 — the scale is built once, the f13 product
// rides before the call and the f12 one in its delay slot. id = 0 does nothing (sound.md §6).
void sound_channels_queue_scaled(std::span<u8> ram, u32 id, u32 f12, u32 f13);
// fn @ 0x2225F8(p): sound_channels_queue_scaled for the id u16@p+4 with both factors 1.0 — the
// record's own id, played at full scale (sound.md §6).
void sound_channels_queue_at(std::span<u8> ram, u32 p);
// fn @ 0x2224E8(rec, sp): crossfades two sound channels by how far the camera is from a line. The
// camera slot 0 position goes on this routine's own frame (the jal 0x2166C0), then
// flow_dist_point_line(rec+0x10, rec+0x20, that point) is the distance d — the helper keeps its
// four vectors one frame below, so the port claims 0x80 bytes. With lo, mid, hi the three
// floats at 0x3557D8/DC/E0 the ramp is t = 1.0 for d ≤ lo, (hi − (d − lo)) / hi while mid > d, and
// 0.0 from mid up — the subtraction rides the branch's delay slot. Then
// sound_channels_queue_scaled(rec.u16@+4, t, 0.0) and sound_channels_queue_scaled(rec.u16@+6,
// 0.0, t): the two ids crossfade as the camera passes between the two points.
void sound_channels_fade_line_dist(std::span<u8> ram, u32 rec, u32 sp);
// fn @ 0x206310(list): insertion-sorts the 8-byte records of a growable list (the caller keeps the
// end pointer at u32@list, so the records run from list + 4 to that pointer and the count is
// (u32@list − 4 − list) >> 3). Each record is {pointer, word}; the compare is fn 0x206468, which
// returns s16@(*a + 0x48) − s16@(*b + 0x48), and a record moves down while the one before it
// compares greater. The key rides the routine's own frame (the ldl/ldr pair), the shift copies one
// record at a time, and a list of fewer than two records is left alone.
void sort_records_by_48(std::span<u8> ram, u32 list);
// fn @ 0x2249E0(id): the command kind of a sound id — walks the 4-entry, 0x10-byte table at
// 0x1CCA468 (sound.md §6) and returns u32@entry+8 of the first entry whose u32@+4 equals id, or
// 4 when none does (the exit branch of the search skips the load, so the initial a2 = 4 is the
// default kind). The caller 0x224A48 compares the result with 4 and 8 and passes it as the third
// operand of the 0x40|n command.
u32 sound_cmd_kind(ByteSpan ram, u32 id);
// fn @ 0x1EE6B0(obj, a1, a2, a3, t0, t1, t2): a 64-bit packed word — the OR of a1, t2 << 32,
// ((u8@obj+0x11 − 1) << 2), t0 << 9, a3 << 6, a2 << 5 and t1 << 19 (every argument truncated to
// 32 bits first; the shifted fields can spill into the upper half). The caller stores it whole
// (sd). Meaning unknown.
u64 obj_flag_pack_11(ByteSpan ram, u32 obj, u32 a1, u32 a2, u32 a3, u32 t0, u32 t1, u32 t2);
// fn @ 0x1EE580(hdr, a1, a2, a3, t0, t1, t2) -> v0 (full 64-bit): packs an object's swizzle
// descriptor. With block3 = u8@(0x356878 + (u8@hdr+0x13 & 7)), block6 = u8@(0x356878 +
// (u8@hdr+0x12 & 7)) and size = u16@hdr+0x14: the OR of a1, obj_size_blocks64(size, block3)
// << 14, block3 << 20, ceil_log2_u32(size) << 26, ceil_log2_u32(u16@hdr+0x16) << 30,
// a2 << 34, a3 << 35, t0 << 37, block6 << 51, t1 << 56 and t2 << 61 (every argument
// truncated to 32 bits first). Meaning unknown; the caller stores it whole (sd).
u64 obj_pack_descriptor(ByteSpan ram, u32 hdr, u32 a1, u32 a2, u32 a3, u32 t0, u32 t1, u32 t2);
// fn @ 0x1DCC00(obj): pack every descriptor word of an object — stores the
// obj_pack_descriptor word (args 0, 1, 0, 0, 0, 1) at obj+0x18 and the obj_flag_pack_11 word
// (args 1, 0, 0, 0, 0, 0) at obj+0x20, then hands the two obj_pack_blocks words (t0 = 0 and
// t0 = 1) to obj_pair_set_if_11_ge2(obj, ·, ·, 3), which stores them at obj+0x30/+0x38 when
// u8@obj+0x11 ≥ 2.
void obj_pack_all(std::span<u8> ram, u32 obj);
// fn @ 0x1EF298() -> v0 (full 64-bit): rebuilds the 25-entry descriptor table at 0x392600.
// When slot_1c_eq3(0x4B) is 0 it does nothing and returns 0. Otherwise it takes the object
// obj_addr_walk_if_6_gt_i(record_block_checked(0, 0x371000), 0), packs its descriptor
// (obj_pack_descriptor with args 0, 1, 0, 0, 0, 1), replaces the low 14 bits with those of
// managed_buffer_base(0xA) and keeps only bits 0..15 and 48..63 (the AND with
// 0xFFFF00000000FFFF). Each entry i is that base ORed with (u32@0x3926C8 + 4i & 0x3FFF) << 37,
// stored as a 64-bit word at 0x392600 + 8i; the return is the last word stored.
u64 obj_pack_descriptor_table(std::span<u8> ram);
// fn @ 0x1EFD20(x, y, colour, font, string, hold, f32 start_scale) -> v0: queue an announcement
// text (hud.md §6) into the first free slot of the 16 × 0x74 table at 0x392730 — a slot whose
// first word is 0. The slot gets state 1 (+0), x << 4 (+8), y << 4 (+0xC),
// colour (+0x10), font (+0x14) and the Shift-JIS copy of the string at +0x18 (text_copy_sjis).
// When the copied length (text_byte_len, including the 0) is >= 0x40 the slot is left half-set
// and the return is 0; otherwise the zoom fields follow: 8 frames (+4), 0.125 (+0x6C), hold (+0x70),
// the start
// scale (+0x58, +0x64), 1.0 (+0x5C), a 0 counter (+0x68) and the step ((1.0 − scale) / 8.0,
// chopped, +0x60). Returns 1 then. With no free slot nothing happens and the return is 0.
u32 flow_announce_text(std::span<u8> ram, u32 x, u32 y, u32 colour, u32 font, u32 str, u32 hold,
                       u32 scale_bits);
// fn @ 0x1866D8(f): reset one side's planted-feet record and recompute the IK gates (juggle_walls.md
// §7). With side = s16 f+0x3C and skel = u32@(u32@(f+0xF08) + 0x18C): zeroes the record at
// 0x1CE6C80 + 0x70·side through +0x67; gate = f32@(f+0xDB0) · f32@0x355B0C → 0x357B10[side];
// base = gate + f32@skel+0x150 + f32@skel+0x1E0 → 0x357B08[side]; sink = f32@skel+0xD20 +
// f32@skel+0x930 + f32@skel+0x8A0 + f32@skel+0x810 − gate → 0x357B18[side] (all chopped); and
// when f32@skel+0xC98 < 10.0 it becomes 150.0.
void flow_reset_feet_set_gates(std::span<u8> ram, u32 f);
// fn @ 0x225818(f, other, a2): set or clear the round-result flags f+0xEFC / other+0xEFC from
// the raw pad word u32@(0x356020 + 4·s16 f+0x3C) (input.md) and the input-source bytes
// u8@+0x19D (round_flow.md). With pad = that word: pad & 0x4000 → f+0xEFC = 1 when u8@f+0x19D
// is 0, and other+0xEFC = 1 when u8@other+0x19D is not; else pad & 0x1000 → the same two tests
// store 0 instead; else a2 == 0 clears f+0xEFC. Meaning of the bits unknown.
void flow_efc_pad_set(std::span<u8> ram, u32 f, u32 other, u32 a2);
// fn @ 0x225898(a, b, s1, n): record round n (round_flow.md: called 0x225898(A, B, 1, n) at the
// round end). When n > 0 it first requires flow_state() == 4. In a replay (flow_replay_mode())
// both +0xEFC go to 0 and, for unsigned n < 10, bit 2n / 2n+1 of u32@0x357A10 raise them again.
// Otherwise: s1 == 0 clears u32@0x357A10; flow_efc_pad_set runs for both orders; with s1 == 0,
// n < 0 or n >= 10 it stops; else a nonzero a+0xEFC sets bit 2n of 0x357A10 and a nonzero
// b+0xEFC sets bit 2n+1.
void flow_record_round_result(std::span<u8> ram, u32 a, u32 b, u32 s1, s32 n);
// fn @ 0x25B148(f, i): load a demo record's per-entry table over the fighter (the caller is
// the demo path 0x1BA508). With s3 = u32@(f+0xF0C): when u16@s3+0x14 is not 0 it only clears
// s3+0x34 and stops. Otherwise s4 = flow_get_1d42af0_12_gate(i); with s4 == 0 it runs
// flow_set_1cc9420(3, 4), clears u32@(f+0xF0C)+0x34 and stops. Else s3+0x34 = s4, and the
// scale f0 is f32@s4+4 · f32@0x355E00 when demo_active(), else 1.0 — stored at f+0xDB0/4/8.
// Then for each of the u16@s3+0x18 entries: the u16 at s4+0x70+32k copies to
// u32@s3+0x1C + 2k, vec::identity_to(u32@s3+0x20 + 64k) and the three floats at
// s4+0x70+32k+4/8/0xC go to u32@s3+0x20 + 64k + 0x30/0x34/0x38.
void flow_demo_record_setup(std::span<u8> ram, u32 f, u32 i);
// fn @ 0x1BB9F0(): queue the round-result announcement (round_flow.md states 0xA/0xB at
// t = 0x82, hud.md §6); nothing happens in mode 9 (a demo). With one = u32@0x356104 (set by
// 0x1BB840) and colour = u32@0x356108: one == 1 announces the single line at 0x361000 —
// x = (640 − 52·text_byte_len(0x361000)) >> 1, y = 194, font 3, hold 120, scale 1.25.
// Otherwise it announces 0x361000 at y = 164 and 0x361020 at y = 224 the same way (each x
// centred on its own length).
void flow_announce_result(std::span<u8> ram);
// fn @ 0x236EE8(rec, block, o) (no table entry; the caller 0x235850 walks a block's record
// table): patch one record chain, meaning unknown. Sets u16 rec+0x50 = 0, u16 rec+0x52 = 1,
// f32 rec+0x5C = 1.0, and rec+8 = u32@(block + 0x30 + 4·(s32)u32@rec+8) when that index is
// ≥ 0, else 0. With n = u32@rec+0xC ≤ 0 it stops; else for s2 = rec + 0x60, n passes:
// s2+4 = s2 + 0x10 and s2+8 = s2 + u32@s2+8; then for each of the s32@s2+0xC entries e at
// s2 + 0x10 + 16k: size = (u32@e << 5) + 0x10, e+8 = u32@block+0x2C + size (the jal delay
// slot, so before the callee) and e+0xC = obj_addr_walk_if_6_gt_i(o, u32@e+4)'s return. Then
// walk u32@s2+0 nodes from the new s2+8, each step node += (u32@(node+4) << 4) + 0x30, and
// repeat from the last node while the pass counter (first n, then one less each pass) stays
// above 0.
void flow_record_chain_patch(std::span<u8> ram, u32 rec, u32 block, u32 o);
// fn @ 0x235850(block, o) (no table entry; the callers call it directly): turn a block's record
// table from relative offsets into addresses and patch every record. With n = u32@block+0x28,
// while the reloaded count is > the pass number (unsigned) each u32@block+0x30+4i += block; then
// u32@block+0x2C += block (the blez delay slot, so always); then, while (s32)n > 0, call
// flow_record_chain_patch(u32@block+0x30+4k, block, o) once per entry (the s0 − 1 rides the jal
// delay slot, so it happens before the callee).
void flow_record_block_patch(std::span<u8> ram, u32 block, u32 o);
// fn @ 0x2495B8(obj): the 0x2D6C18 block setup. With first = obj + u32@(obj+0x4) (the addu rides
// the bnez delay slot, so it is computed even for a null obj): a null obj clears u32@0x2D6C1C
// and stops (the b at 0x2495EC lands past the sh at 0x249708). Else u32@0x2D6C18 = first (the sw
// in the bnez delay slot); a null
// first clears u32@0x2D6C1C too and stops; else for i < u16@(first+6) (reloaded every pass)
// obj_pack_all takes obj_addr_walk_if_6_gt_i(first, i). With blk = obj + u32@(obj+0xC) stored
// to u32@0x2D6C1C (the beqz delay slot): a null blk stops too (the beqz at 0x249650 also lands
// on the epilogue). Else
// flow_record_block_patch(blk, u32@0x2D6C18); then for k < 4 a found obj_find_by_54(blk, k)
// gets u16@entry+0x52 = 0 (the bnel delay slot, taken only); a found key-0xB entry goes to
// u32@0x2D6D04 with f32@0x2D6D08 = 0.25 and u32@0x2D6D0C = 0; the key-0xA and key-0xB entries
// have 20.0 chopped off f32@entry+0x40 (the stores ride the next jal's delay slot, so they
// happen even for a null entry, at address 0x40); the key-0xC entry gets u16@entry+0x52 = 0.
void block_2d6c18_setup(std::span<u8> ram, u32 obj);
// fn @ 0x21E040(_, dst1, dst2, obj1, obj2, mode, doClamp): fill two 16-byte records and clamp
// their second words. With mode != 0 each record is the flow_copy16_by_3c row of the table at
// 0x2CA540 (indexed by s16 obj+0x3C); with mode == 0 it is the bone-0 world position of the
// fighter (bone_world_pos_copy, bone 0). Then, when doClamp != 0, v(i) = flow_f32_by_3c of the
// object plus 968.0 (chopped), and u32@dst(i)+4 is raised to v(i) when it is below it (the
// c.lt.s / bc1f and bc1tl pairs). The first argument is unused.
void flow_copy_pair_and_clamp_968(std::span<u8> ram, u32 dst1, u32 dst2, u32 obj1, u32 obj2,
                                  u32 mode, u32 do_clamp);
// fn @ 0x21E280(_, dst, obj1, obj2, mode, doClamp): the midpoint of the two 0x21E040 records —
// builds them (flow_copy_pair_and_clamp_968 into the routine's own frame) and stores
// (record1 + record2) * 0.5 (chopped) at dst+0/+4/+8 and 1.0 at dst+0xC. The first argument
// is unused.
void flow_midpoint_pair(std::span<u8> ram, u32 dst, u32 obj1, u32 obj2, u32 mode, u32 do_clamp);
// fn @ 0x21E170(_, dst, target, obj1, obj2, mode, doClamp): blend the two 0x21E040 records by
// their distances to target. With d(i) = flow_dist_3d(record(i), target) and
// t = d1 / (d1 + d2) (chopped), dst = record1 + (record2 − record1) * t (xyz scaled, w added
// then overwritten with 1.0). The NaN paths of the two distances run the SDK sqrt error
// wrapper 0x298110 through `call`, as flow_dist_3d does. The first argument is unused.
void flow_lerp_pair_by_dist(std::span<u8> ram, u32 dst, u32 target, u32 obj1, u32 obj2, u32 mode,
                            u32 do_clamp,
                            u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x20D850(o): with v = obj_addr_walk_if_6_gt_i(o, 0), stores u32@0x3579A0 = v and
// packs every descriptor word of the walked object (obj_pack_all).
void flow_set_3579a0_pack(std::span<u8> ram, u32 o);
// fn @ 0x19B260(): u32@0x357E18 = u32@0x357A10 (via the 0x2257E0 getter, whose arguments it
// passes but which ignores them) and returns it (round_flow.md).
u32 flow_sync_357e18(std::span<u8> ram);
// fn @ 0x248490(): clears the flag u32@0x357384 (round_flow.md).
void flow_clear_357384(std::span<u8> ram);
// fn @ 0x24F078(): clears the flag u32@0x357AFC (round_flow.md).
void flow_clear_357afc(std::span<u8> ram);
// fn @ 0x1FAB38(): flow_set_1cc9060_1(0x58), flow_clear_357afc(), then u32@0x3568FC = 0
// (round_flow.md state 0x1D; meaning unknown).
void flow_set_1cc9060_58_clear_357afc_3568fc(std::span<u8> ram);
// fn @ 0x2001A0(n): the s8 at 0x2C0988 + 2n for signed n < 0x6F, else 4 (a per-bone byte table;
// meaning unknown).
u32 flow_s8_2c0988(ByteSpan ram, u32 n);
// fn @ 0x2001C8(n): the twin of the above reading the s8 at 0x2C0989 + 2n (the second byte of
// each table entry).
u32 flow_s8_2c0989(ByteSpan ram, u32 n);
// fn @ 0x22C380(p): with c = u32@0x357A54: u32@0x357A54 = c + 1, u16@p = ((c + 2) & ~1 − p) >> 1
// (arithmetic) and the function returns (c + 2) & ~1 (a counter hand-off; meaning unknown).
u32 flow_357a54_diff_sh1(std::span<u8> ram, u32 p);
// fn @ 0x22C488(dst, font): copies the 8-byte font descriptor at 0x31F1D8 + 8·font (text.md §4)
// to dst+0xC and sets u16@(dst+8) = font; returns the descriptor's low word.
u32 text_font_desc_copy(std::span<u8> ram, u32 dst, u32 font);
// fn @ 0x245058(r): turns the self-relative pointers at r+0x10, r+0x14 and r+0x1C into absolute
// addresses (each becomes r + its old value); returns the new r+0x10. The model record loader
// 0x245080 calls it (fighter_setup.md).
u32 model_record_resolve_ptrs(std::span<u8> ram, u32 r);
// fn @ 0x244F00(list, recs, n) -> u32: resolve a key list into record pointers. With
// table = u32@(list+0x30): u32@table is the entry count and entry k is the pointer
// u32@(table + 4 + 4k). Each entry's word is a key — high 16 bits hi (sign-extended) and
// low 16 bits lo — and the entry is replaced with the first record rec = recs + 0x130·j
// (j < n) with u32@(rec+0x124) == hi and u32@(rec+0x128) == lo, or with 0 when none
// matches (n ≤ 0 always fails). Returns 1 when any entry failed, 0 when all matched. The
// caller 0x243BE8 passes the block-9 record array u32@(rig+0x1D0) (fighter_setup.md §2.2).
u32 record_key_resolve_list(std::span<u8> ram, u32 list, u32 recs, u32 n);
// fn @ 0x25BEA8(delta, base, slot): relocate a self-relative pointer and the two linked
// lists reachable through it. The word at slot holds p (the object sits at p + base);
// lw(slot) += delta, and with s = p + base (nothing when p = 0): if lw(s+4) ≠ 0 it gets
// += delta and the chain from node lw(s+4)+base is walked — each node's +0 word += delta,
// next node = its old value + base — until a 0 word; then the same walk over the chain
// headed by lw(s) itself. The return is always delta (the caller 0x25BF40 ignores it).
void self_rel_lists_relocate(std::span<u8> ram, u32 delta, u32 base, u32 slot);
// fn @ 0x25BF40(delta, base, slot): relocate the slot's object fully. With p = lw(slot)
// (nothing when 0): lw(slot) += delta, and with obj = p + base the callee
// self_rel_lists_relocate(delta, base, obj+8) runs first (the jal — obj+8 is another
// self-relative pointer with its two chains), then the chain headed by lw(obj) is walked
// like the callee walks its own (+0 words += delta, next = old value + base). The callee
// also gets the node count in $a3, which it ignores, and this function's own count is
// dead; the return is unused. The caller 0x25BFD0 runs it on slot+0xC and slot+0x10.
void self_rel_relocate_walk(std::span<u8> ram, u32 delta, u32 base, u32 slot);
// fn @ 0x25BFD0(delta, base, hdr): self_rel_relocate_walk on the two slots
// lw(hdr+0xC) and lw(hdr+0x10) in that order; the return is unused.
void self_rel_relocate_pair(std::span<u8> ram, u32 delta, u32 base, u32 hdr);
// fn @ 0x209788(obj): relocates the self-relative table at obj+0x78 — lw(obj+0x64) entries
// of stride 0x10 {u32 r0, u32 n, u32 rel8, u32 relC}. Per entry: rel8 and relC become
// 0 or rel + obj, then the n self-relative words at the relocated relC each become
// 0 or word + obj (n = 0 skips the walk even when relC = 0; a relocated 0 walks from
// address 0). Meaning unknown.
void self_rel_table_relocate(std::span<u8> ram, u32 obj);
// fn @ 0x209828(obj): relocate-once guard — when the s8 flag obj+0x10 is 0 it runs
// self_rel_table_relocate(obj) and stores 1 there, returning 1; otherwise it stores nothing
// and returns the flag itself. The original's extra arguments are dead (0x209788 ignores
// them).
u32 self_rel_table_relocate_once(std::span<u8> ram, u32 obj);
// fn @ 0x21CDA8(a, b): the 10-float dot product — f0 = sum a[i]·b[i] for i < 10 (0x28 bytes
// each), multiplied pairwise and summed in index order; returns the f0 bits. a0 is unused.
// Callers weight the camera director block 0x2CA540 (camera.md §6) with converted u16
// tables; meaning of the weights unknown.
u32 dot10_f32(std::span<u8> ram, u32 a, u32 b);
// fn @ 0x22B120(text, pattern) -> s32: compare text against the pattern string (chrtk4.md:
// the "CHRTK4 " magic check). Per pattern byte c until its NUL: with lead =
// text_lead_table_byte(c), the text byte must equal c (as lb vs lbu — a byte ≥ 0x80 never
// equals, so a lead byte in the pattern returns -1 and the lead recheck is unreachable);
// mismatch → -1. At the end, return 0 when both strings end together, else 1.
s32 text_tag_cmp(std::span<u8> ram, u32 text, u32 pattern);
// fn @ 0x22B078(dst, src) -> dst: append src to the SJIS string at dst. The write cursor
// starts at dst + text_byte_len(dst) (the jal 0x22B330); per source byte the lead test
// (the jal 0x1EC678) marks lead bytes, and after a lead byte the next source byte is
// copied unconditionally — even if it is 0, the walk then continues past it. The copy
// ends when a tested byte is 0 (the trail 0 does not end it) and a 0 is stored at the
// cursor. Empty sources only store the 0.
u32 text_append_sjis(std::span<u8> ram, u32 dst, u32 src);
// fn @ 0x25DAD8(ctx, rec): finalize the record's self-relative pair. First stores
// lw(0x357468) = rec and lw(0x35746C) = rec+0xC. When s32@(ctx+0x3C) < 3: f32@rec = 0
// and return 1 (the slti result). When f32@rec == 1.0f: with h = u16@(rec+0x18) return
// h when h ≠ 0;
// else run self_rel_relocate_pair(rec, rec, rec) (delta = base = hdr = rec, so the
// stored self-relative pointers become absolute), set u16@(rec+0x18) = 1 and return 1.
// Otherwise (f32@rec ≠ 1.0f, any NaN included): lw(rec+0xC) = 0, lw(v0+4) = 0 and
// u16@(v1+8) = 0 with v0 = v1 = lw(0x35746C) (= rec+0xC without aliasing), and the
// return is v0.
u32 self_rel_pair_finalize(std::span<u8> ram, u32 ctx, u32 rec);
// fn @ 0x243BE8(rig): the kind-0x15 model-record step (fighter_setup.md §2.2). With
// block9 = u32@(rig+0x1CC), v1 = u32@(rig+0x1BC) and recs = u32@(rig+0x1D0): when v1 ≠ 0
// runs record_key_resolve_list(u32@(v1+0x1C), recs, u32@(block9+0x30)) and returns its
// failure flag; when v1 = 0 nothing is bound and the return is block9 (the lw of
// block9+0x30 still runs in the branch delay slot).
u32 rig_block9_bind_records(std::span<u8> ram, u32 rig);
// fn @ 0x256D38(i): the u32 at 0x1D42AF0 + 12·i when signed i < u32@0x357BD0, else the entry at
// 0x1D42AF0 (i is forced to 0 otherwise; a gated 12-byte record table; meaning unknown).
u32 flow_get_1d42af0_12_gate(ByteSpan ram, u32 i);
// fn @ 0x257D48(i, h): the data block h + u32@(h + 8i + 4) when signed i < u32@h, else 0
// (fighter_setup.md: header +0x178 + 8i lists the data blocks, signed count compare).
u32 record_block_checked(ByteSpan ram, u32 i, u32 h);
// fn @ 0x224E28(a0, a1, a2): a pure store function (it reads nothing). a0 == 3 or 4 writes
// the record [a1, a1 + 0x1F, a2, 0] at 0x1CCA868 + 16·a0; a0 == 0 writes the slot at
// 0x1CCA868 but lands past the tail's a1 + 0x1F store, so +0 and +4 both get a1. a0 == 2
// writes the fixed slot at 0x1CCA888: +0 = a1, +8 = a2, +0xC = 0, and +4 = 0x1B / 0x1C /
// 0x1D when a1 is 0x64 / 0x65 / 0x67, a1 + 1 when a1 < 0x1B (the sw rides a branch delay
// slot), untouched for other a1. Every other a0 (1, ≥ 5, negative) leaves the internal
// pointer at 0, so a1 lands at address 0 and 0 at address 0xC — a quirk of the original,
// reproduced. Meaning of the table unknown; the static setup tree (0x202D78) feeds it.
void flow_record_1cca868(std::span<u8> ram, u32 a0, u32 a1, u32 a2);
// fn @ 0x224EF8(a0, a1, a2): fills one of the four sound-id records at 0x1CCA468 (sound.md —
// 0x2249E0 later scans them for u32@+4 == id and returns u32@+8). With slot = 0x1CCA468 +
// 0x10·a0: a0 = 0 writes [a1, u32@(0x356F00 + 4·a1), a2, 0] at the slot; a0 = 1 reads the id
// from u32@(0x31B620 + 8·a1); a0 = 2 and 3 read it from u32@(0x31B560 + 8·a1). Any other a0
// leaves the record pointer at 0, so a1 lands at address 0 and 0 at address 0xC (the same
// quirk as flow_record_1cca868). Meaning of the ids and kinds unknown.
void flow_record_1cca468(std::span<u8> ram, u32 a0, u32 a1, u32 a2);
// fn @ 0x233548(): the round-start reset of the node pools (round_flow.md, the round-start
// sequence). The allocator head block at 0x1CD7B60 becomes [self, 0, 0, 0] and the header at
// 0x1CD7C20 [0, u32@0x357264, 0, 0]. With a1 = u32@0x357264 ≠ 0 the 0xC0-byte nodes at
// a1 + 0xC0·k are threaded: node 0 gets +0 = 0x1CD7C20 and +4 = node 1; then, while the
// counter from 1 stays below s32@0x357268 − 1, each node k gets +0 = prev and +4 = next (the
// +4 store rides the loop body, so the last pass still points at the next node). The tail
// block at 0x2335E0 then closes the list on the node PAST the last one: +0 = prev, +4 = 0
// (for count ≤ 2 that is node 1, written even when the count is 0 or 1). All nodes take
// +8 = +0xC = 0. Then u32@0x357A68 = u32@0x35726C = u32@0x357278 = 0 and the three callees
// run: flow_clear_flagged_records_1cdafa0, flow_view_build_357330, flow_clear_357384.
void flow_reset_node_alloc(std::span<u8> ram);
// fn @ 0x2332E8(): clears the node-pool globals: u32@0x357274 = u32@0x357264 = 0, then
// flow_set_357330_pair(0, 0) (the sw to 0x357268 rides that jal's delay slot, so it runs
// before the callee), then flow_reset_node_alloc — with the array pointer at 0 that only
// moves the head/header blocks, the view block and the three tail callees.
void flow_clear_node_pool(std::span<u8> ram);
// fn @ 0x2454B8(dst, arr, n): stores u32@dst = arr and u32@(dst+4) = n, then, for n > 0,
// fills the 16-byte records at arr + 16·i (i = 0..n−1) with the four Lagrange basis values
// of the nodes {−1, 0, 1, 2} at t = 1 + (i+1)/n — +0 = −t(t−1)(t−2)·k, +4 =
// ½(t+1)(t−1)(t−2), +8 = −½(t+1)t(t−2), +0xC = (t+1)t(t−1)·k — with k = f32@0x355A64
// (the 1/6 denominator, read each call) and t riding the original's mul.s chain. The Catmull-
// Rom weight table for n steps; meaning beyond that unknown. Returns 0 (the slt's 0 at the
// loop exit).
u32 flow_catmull_rom_weights(std::span<u8> ram, u32 dst, u32 arr, s32 n);
// fn @ 0x245610(rec, w1, w2, t0, a3): stores [t0, w1, w2, a3] at rec+0/4/8/0xC (the last in
// the jal's delay slot), then builds the fixed 4-step Catmull-Rom table
// flow_catmull_rom_weights(0x357360, 0x1CE0470, 4). The 5th argument arrives in $t0. Returns 0.
void flow_build_1ce0470_table(std::span<u8> ram, u32 rec, u32 w1, u32 w2, u32 t0, u32 a3);
// fn @ 0x1FECD0(p): fill the 64-entry table at 0x39B128 and its count at 0x39B228 from the
// record header p (the static setup tree). n = s32@p; the count stored is min(n, 0x3F);
// slots 0..min−1 take record_block_checked(i, p) (the jal 0x257D48) and the remaining slots
// up to 63 take u32@0x356984 (a non-positive count fills all 64). Meaning unknown.
void flow_fill_39b128_records(std::span<u8> ram, u32 p);
// fn @ 0x26AA50(f): writes one sample record of the fighter (meaning of the arrays unknown).
// With side = s16@(f+0x3C), obj = u32@(f+0xF08) and t3 = u32@(u32@(obj+0x1BC)+0x1C) (return
// when either is 0): the counter u32@(0x2E0748 + 4·side) advances to (old + 1) % 0x12C (the
// divu keeps the remainder) and the destination is 0x1D840C0 + 0x57E40·side + 0x4B0·slot.
// Then, while s32@u32@(t3+0x1C) > 0, that many 12-byte records copy from u32@(t3+0x24) with
// stride 0x60 to the destination with stride 0xC.
void flow_record_sample_write(std::span<u8> ram, u32 f);
// fn @ 0x25DAB0(a, p): sets u32@(u32@0x357468 + 8) = p (the demo recorder block), then, when
// signed u32@(a+0x3C) < 3, sets u16@p = 0, else u16@(p+2) = 0x40 (meaning unknown).
void flow_set_357468_8_flag(std::span<u8> ram, u32 a, u32 p);
// fn @ 0x268CB0(q, p): with x = u32@q and n = s32(u32@p + (x << 6)), stores n at p and then
// stores the signed remainder n % x there (0 when x = 0, per the hardware div model). Returns
// x itself ($v0 keeps the divisor). The HiFilm (demo) code uses it as a positive modulo when
// n ≥ −64x.
u32 add_scale64_mod(std::span<u8> ram, u32 q, u32 p);
// fn @ 0x267730(o): after add_scale64_mod(o, o+0xC), returns u32@(o+8) + 0x50·u32@(o+0xC) —
// the 80-byte slot the updated word at o+0xC selects.
u32 add_scale64_mod_slot(std::span<u8> ram, u32 o);
// fn @ 0x2677B8(o): like add_scale64_mod_slot, but the working value stays on the original's
// stack (o+0xC is left alone) and starts one below it: returns u32@(o+8) + 0x50·((u32@(o+0xC) − 1
// + u32@o·64) mod u32@o).
u32 add_scale64_mod_prev_slot(std::span<u8> ram, u32 o);
// fn @ 0x206810(obj): for each of the u32@(obj+0x30) records at stride 0xC, turns the relative
// pointer u32@(rec+0x3C) into an absolute one (rec = obj + i·0xC): stores 0 for 0, else
// u32@(rec+0x3C) + obj. The return value is left undefined by the original.
void obj_0c_records_3c_absolute(std::span<u8> ram, u32 obj);
// fn @ 0x20E090(): seeds the SDK LCG (0x2A2528, sdk::rand_lcg_seed) with c1·hw + c2 + hw,
// where c1, c2 are two reads of the frame counter (0x197C90) and hw is the hardware counter
// word at 0x10000000, read twice (the engine passes its own timer; the interpreter's MMIO
// reads all-ones). Returns the seed. round_flow.md step 1.
u32 rand_seed_from_counters(std::span<u8> ram, u32 hw,
                            u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x20E9E8(x, y): u32@0x3569E8 = 0; when flow_get_356c10() (0x215590) is nonzero and
// s16@(x+0x88) is 1, u32@0x3569E8 = 1 and u32@0x3579BC = y. Meaning unknown.
void flow_set_3569e8_gate_356c10(std::span<u8> ram, u32 x, u32 y);
// fn @ 0x206860(obj): the one-shot wrapper — when the s8 flag at obj+0x10 is 0, runs
// obj_0c_records_3c_absolute and sets the flag to 1. Returns the flag as it found it (sign
// extended) when set, 1 otherwise; the return value is the original's, callers ignore it.
s32 obj_0c_records_3c_absolute_once(std::span<u8> ram, u32 obj);
// fn @ 0x20AFD8(obj, i, node): appends the i stride-0xC nodes starting at `node` to the circular
// doubly-linked list whose sentinel is obj+0xC (links +0x4 next / +0x8 prev), in order, at the
// tail; obj+0x18 records the end of the appended range (node + i·0xC) and bounds the loop. The
// return value is left undefined by the original.
void obj_list_0c_append(std::span<u8> ram, u32 obj, u32 i, u32 node);
// fn @ 0x1FF368(list, base): for each of the u32@(list+4) words at list+8, word = word·0x130 +
// base — the offset→address fixup of a stride-0x130 record list (the count is re-read every
// pass and compared unsigned). Meaning unknown.
void obj_list_130_fixup(std::span<u8> ram, u32 list, u32 base);
// fn @ 0x1FF3C0(hdr, base): run 0x1FF368 over each packed list — the first is u32@(hdr+0x3C) and
// each next one sits 8 + 4·u32@(list+4) bytes after the last, for u32@(hdr+0x38) lists (count
// re-read after every call, unsigned compare; a zero count does nothing). The block-9 setup of
// fighter_setup.md (0x243AA0's lists). Meaning beyond that unknown.
void obj_lists130_fixup_all(std::span<u8> ram, u32 hdr, u32 base);
// fn @ 0x20E6B8(p, out, t): out = [p+0x10] × inv([t]) (inv = the rigid inverse 0x1D58F0, built in
// the original's stack frame), then [p+0x10] = [t] (0x1D5990). So out carries t's transform since
// the last call; meaning beyond that unknown.
void flow_mat_mul_inv_copy(std::span<u8> ram, u32 p, u32 out, u32 t);
// fn @ 0x269E78(p): the f32 bits of the 1-5-10 half float at u16@p — sign, exponent + 0x70
// shifted to 23, 10-bit mantissa shifted to 13 (the GIF V0 vertex form, values in [−2, 2);
// no zero/subnormal special cases, the bits are just assembled).
u32 half_float_decode(ByteSpan ram, u32 p);
// fn @ 0x269E18(p, f12 = f): the inverse — stores the 1-5-10 half of f at u16@p and returns it.
// Exponent − 0x70 truncated, mantissa >> 13; exponent below 0x70 flushes to ±0 (no subnormals),
// exponent at or above 0x70 + 0x20 (and every NaN) becomes the ±0x1F.3FF infinity pattern.
u32 half_float_encode(std::span<u8> ram, u32 p, u32 f);
// fn @ 0x269F20(p, q): decodes the four half floats at u16@p, p+2, p+4, p+6 to the four f32 at
// q, q+4, q+8, q+12 (each through half_float_decode, i.e. the original's jal 0x269E78).
void half_float_decode4(std::span<u8> ram, u32 p, u32 q);
// fn @ 0x26A9C0(table, rec): fills a record from a 0x14-byte-entry table. With
// p = table + 0x14·s16@(rec+0x3C) + 8 it decodes the three half floats at p, p+2, p+4
// (the jal 0x269E78) and stores each one twice — at rec+0x00/+0x14, rec+0x04/+0x18,
// rec+0x08/+0x1C (the second copy rides the delay slots) — copies u32@(p+8) to rec+0xC0,
// and copies the halfwords at p+0xC/+0xE/+0x10 to rec+0x168/+0x2DE/+0x2C8. Meaning
// beyond that unknown.
void half_float_record_fill(std::span<u8> ram, u32 table, u32 rec);
// fn @ 0x20E950(out, rec, table): build a transform record. With i = s16@(rec+0x8A):
// i < 0 → copy_m(out, rec+0x10) (the jal 0x1D5990); else out = (rec+0x10) × the 0xC0-byte
// table entry at table + 0xC0·i (the jal 0x1D57C0, row i of the left matrix times the
// entry). Then the VU0 block stores at (out+0x50) & ~15 the affine image p.x·out[0] +
// p.y·out[1] + p.z·out[2] + out[3] with p = the 16 bytes at rec & ~15 (lqc2/sqc2 masked;
// the vmaddw rides vf0.w = 1.0, and vf16.w — untouched by the .xyz ops — stores p.w), and
// finally f32@(out+0x5C) = 1.0f. Meaning beyond that unknown.
void obj_xform_record_build(std::span<u8> ram, u32 out, u32 rec, u32 table);
// fn @ 0x26A120(rec, out): fills the 0x40 matrix at out from a 20-byte record — identity
// first (0x1D59D8), then the rotation of the quaternion rec+0..7 (four half-floats, decoded
// into the original's stack buffer, here a local array) via quat_matrix (0x252C28), and the
// three floats at rec+8..16 copied to out+0x30..0x38 (the translation row). Shape inferred
// from the callees; where the record comes from is unknown.
void mat_from_halfquat_rec(std::span<u8> ram, u32 rec, u32 out);
// fn @ 0x269F80(table, f): write the 22 bone rotation matrices. With
// base = table + 0xB0·(s16 f+0x3C) + 8 (the character id, as in 0x26A198) and dst =
// u32@(u32@(f+0xF08)+0x18C) (the rig's bone records, stride 0x90, character_render.md):
// for i = 0..0x15 decode the four half floats at base + 8i into a quaternion (the
// original's stack buffer, here a local array) and store its rotation matrix
// (quat_matrix, 0x252C28) at dst + 0x90·i. Returns 0. The caller 0x198130 passes the
// static half-float quaternion table 0x2DFEE8.
void bone_halfquat_matrices(std::span<u8> ram, u32 table, u32 f);
// fn @ 0x269760(dst, src0, src1): copies the field group at +0xEB4..+0xEE2 of two source
// records (fighters in the callers seen: the speed-mode floats/halfwords of move_setup.md
// and the round-message halfwords of round_flow.md) into two 32-byte records at dst and
// dst+0x20: float +0xEB4 → +8, u16 +0xEB8/+0xEBA → +0xC/+0xE, floats +0xEC4/+0xEC8 →
// +0x10/+0x14, u16 +0xECC/+0xECE → +0x18/+0x1A, u16 +0xED0/+0xED2 → +0x1C/+0x1E, float
// +0xEDC → +0x20, u16 +0xEE0/+0xEE2 → +0x24/+0x26 (src1's set in the second record). Bytes
// +0..+7 of each record are left as they were. Returns the last read u16, src1+0xEE0.
// Meaning of the packed pair unknown.
u32 flow_copy_two_field_records(std::span<u8> ram, u32 dst, u32 src0, u32 src1);
// fn @ 0x269878(records, f0, f1): the inverse of flow_copy_two_field_records — copies each of
// the two 32-byte records at records and records+0x20 back into a fighter: +8 → float f+0xEB4,
// +0xC/+0xE → u16 f+0xEB8/f+0xEBA, +0x10/+0x14 → f+0xEC4/f+0xEC8, +0x18/+0x1A →
// f+0xECC/f+0xECE, +0x1C/+0x1E → u16 f+0xED0/f+0xED2, +0x20 → f+0xEDC and +0x24/+0x26 →
// u16 f+0xEE0/f+0xEE2. Returns u16 records+0x26+0x20.
u32 flow_apply_two_field_records(std::span<u8> ram, u32 records, u32 f0, u32 f1);
// fn @ 0x26A8C8(records, f): fills the fighter's 0x14-byte round message record at
// records + 8 + 0x14·s16(f+0x3C) (frame_spine.md §4). With id = s16(f+0x42), the first and third
// of the three half floats come from f+0x14 and f+0x1C when the id is 8, 0x10 or 0x11 and from
// f+0x0 and f+0x8 otherwise (the bnel's delay slot loads the f+0x0 one on that path); the middle
// is flow_f32_by_3c(0x2CA540, f). Then u32@record+8 = u32@(f+0xC0), and the halfwords at +0xC,
// +0xE and +0x10 are f+0x168, f+0x2DE and f+0x2C8. The original leaves bytes +6..7 and +0x12..0x13
// as stack garbage; T4R zeroes them (frame_spine.md §4.1). v0 is the f+0x2DE halfword.
u32 round_message_record_fill(std::span<u8> ram, u32 records, u32 f);
// fn @ 0x26A198(records, f): mat_from_halfquat_rec on the 0x14-byte record at
// records + 8 + 0x14·(s16 f+0x3C) (character id at f+0x3C; the round message block of
// frame_spine.md §4) — the R5900 mult writes rd, so the stride is 0x14 — writing the fighter
// root matrix at f+0xDD0 (bone 0's parent, fighter_setup.md).
void fighter_root_mat_from_records(std::span<u8> ram, u32 records, u32 f);
// fn @ 0x26A1C8(records, f): mat_to_halfquat_rec on the 0x14-byte record at
// records + 8 + 0x14·(s16 f+0x3C) — the writer twin of fighter_root_mat_from_records, taking
// the fighter root matrix at f+0xDD0. Returns the record's end (record + 0x10). `sp` (>= 0x10)
// is the original's stack frame, holding the quaternion local.
u32 fighter_root_mat_to_records(std::span<u8> ram, u32 records, u32 f, u32 sp);
// fn @ 0x26A018(records, f): the writer twin of bone_halfquat_matrices — for i = 0..0x15 the
// quaternion of the matrix at lw(lw(f+0xF08)+0x18C) + 0x90·i (quat_from_matrix, the jal
// 0x252FE0, into the stack local) encodes to the four half floats at
// records + 8 + 0xB0·(s16 f+0x3C) + 8·i (the jal 0x269EB8). Returns 0 (the loop's slti). `sp`
// (>= 0x10) is the original's stack frame, holding the quaternion local.
void bone_matrices_to_halfquats(std::span<u8> ram, u32 records, u32 f, u32 sp);
// fn @ 0x269EB8(p, q): the inverse of the above — encodes the four f32 at q, q+4, q+8, q+12 to the
// four half floats at u16@p, p+2, p+4, p+6 (each through half_float_encode, the original's jal
// 0x269E18). v0 is always 0 at return: the loop's slti leaves 0 there and the exit branch is a
// branch-likely, so the delay slot that would reload v0 does not run. Meaning unknown.
void half_float_encode4(std::span<u8> ram, u32 p, u32 q);
// fn @ 0x26A0B0(out, m): builds a 0x14-byte halfquat record — the writer that
// mat_from_halfquat_rec reads back. The quaternion of the matrix m (quat_from_matrix, the jal
// 0x252FE0, into the original's stack local) encodes to the four half floats at
// u16@out..out+6 (the jal 0x269EB8), then the three f32s at m+0x30 copy to out+8, out+0xC and
// out+0x10. Returns out + 0x10 (the copy loop's final v0). `sp` (>= 0x10) is the original's
// stack frame holding the quaternion local.
u32 mat_to_halfquat_rec(std::span<u8> ram, u32 out, u32 m, u32 sp);
// fn @ 0x2A6D30() and 0x2A6D70(): the address of the static block 0x3548B8 (meaning unknown;
// 0x2A6D70 just tail-calls 0x2A6D30).
u32 block_3548b8_ptr();
// fn @ 0x2A6EE8(p, q) (the a2 and a3; a0 and a1 are unused): 0 when p = 0; -1 when q = 0;
// else (u8@p ≠ 0). Every store goes to the routine's own stack frame — invisible; only $v0 is.
s32 byte_nonzero_or_neg1(ByteSpan ram, u32 p, u32 q);
// fn @ 0x1A9F40(): with v = s32@0x3577F0 — for v = 1 or 3, returns s32@0x3577F4 − 1 and stores
// it there when the old value was positive; returns 2 for v < 2 (so v ≤ 0) and 3 otherwise
// (meaning unknown).
s32 flow_dec_3577f4_if_3577f0_1_or_3(std::span<u8> ram);
// fn @ 0x1FBB58(c): the index of the character c (s8) in the 54-entry table at 0x310430
// ("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!&()*+,-./:;?@^_<>"), or -1 when absent.
s32 glyph_index_310430(ByteSpan ram, s32 c);
// fn @ 0x21D9A0(a, b): 0x10000 − (u16)trunc(atan2f(b, a) · f@0x35577C) — the 16-bit turn angle
// of (a, b) (the scale float at 0x35577C is 65536/2π).
u32 atan2_turn_16(ByteSpan ram, u32 a, u32 b);
// fn @ 0x2436E8(o): when s16@(o+0x20) ≠ 0 and u32@(o+0x30) ≠ 0, increments u32@(o+0x24) and
// returns the result of calling u32@(o+0x30)(o) through call; else returns s16@(o+0x20).
u32 obj_call_30_gate_20(std::span<u8> ram, u32 o,
                        u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x2433E8(call): reset-or-tick of the seven-entry blocks at 0x2D3630/0x2D3C50. When
// u32@0x357354 is nonzero it clears the flag and zeroes bytes +0x20..+0x21 and +0x60..+0x67 of
// every stride-0x70 entry at 0x2D3630, 0x2D3940 (+0x310), 0x2D3C50 and 0x2D3F60, and returns
// 0x2D4200 (the last loop address). Otherwise it runs obj_call_30_gate_20 over the fourteen
// entries at 0x2D3630 + 0x70·i and 0x2D3940 + 0x70·i (the outer loop's two passes; the addiu
// at 0x24350C overwrites the caller's s2 before it is ever read) and returns 0.
u32 block_2d3630_reset_tick(std::span<u8> ram,
                            u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x243568(call): the sibling of 0x2433E8 with flag u32@0x357350 and the tick over the
// fourteen entries at 0x2D3C50 + 0x70·i and 0x2D3F60 + 0x70·i. The reset path is identical
// (same four blocks, same bytes, same 0x2D4200 return).
u32 block_2d3c50_reset_tick(std::span<u8> ram,
                            u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x21CBC8(a, f13 = b, f14 = c) -> f0: the sine ease b → c over a ∈ [0, 1] —
// b + (c − b)·sinf(a·pi·0.5) with pi at 0x355730 and the SDK sinf (0x297B30). Raw f32 bits.
u32 ease_sin_lerp(u32 a, u32 b, u32 c);
// fn @ 0x206AD8(a, b, c): 1.0 when a < b; otherwise +0.0 when a − c ≥ 0 and (c − a)/(c − b)
// when a − c < 0. Meaning unknown.
u32 progress_ratio(u32 a, u32 b, u32 c);
// fn @ 0x218580(a, b, c): 1 when the s32 at u32@(a+0x38) equals s16@(b+0x14C) − 1 or
// s16@(b+0x14C) + 1 while u32@(a+0x3C) equals s16@(c+0x14C) + 1, or when it equals
// s16@(b+0x14C) + 1 while u32@(a+0x3C) equals s16@(c+0x14C) − 1; else 0. Meaning unknown.
u32 obj_adjacent_pair_14c(ByteSpan ram, u32 a, u32 b, u32 c);
// fn @ 0x218518(a, b, c): the sign cousin of the above — 1 when s32@(a+0x38) and s16@(c+0x14C)
// are both positive while u32@(a+0x3C) and s16@(b+0x14C) are both negative, or the four signs are
// all flipped; 0 when s32@(a+0x38) is 0 or the signs do not line up. Meaning unknown.
u32 obj_sign_pair_14c(ByteSpan ram, u32 a, u32 b, u32 c);
// fn @ 0x21D3D8(a1 = o, a2): v = 2 when s16@(o+0x14C) ≠ 0, u8@(o+0x261) = 0 and the bit
// u32@(o+0xC8) & 4 is clear, 1 in the other cases of that test; else 4 when u8@(o+0x261) ≠ 0
// and 3 or 0 by that bit — returns (v XOR a2) == 0. Meaning unknown.
u32 obj_flag_xor_eq_21d3d8(ByteSpan ram, u32 o, u32 a2);
// fn @ 0x21D428(a0, a1, a2, a3): the test on two objects — it returns 1 when
// obj_flag_xor_eq_21d3d8(a1, a3) is non-zero (a1 reaches the callee untouched), else the result
// of the same call on a2. a0 is passed but unused.
u32 obj_flag_xor_eq_21d428(ByteSpan ram, u32 a1, u32 a2, u32 a3);
// fn @ 0x25B2E0(a0, a1, f12 = x, f13 = base, f14 = lim) -> f0: rate limit — base when a0 ≠ 0,
// x when a1 ≠ 0, else base + clamp(x − base, −lim, +lim) — two c.lt.s/bc1tl min/max pairs
// (bc1tl nullifies its delay slot when not taken). Raw f32 bits.
u32 approach_clamp(u32 snap, u32 pass, u32 x, u32 base, u32 lim);
// fn @ 0x2674E0(o, p): advances a wrapping cursor. With m = u16@(p+2) and v the cursor u32@(o+0x48)
// rounded down to a multiple of m ((v − 1 + m) & −m, so v = 0 when m = 0): if the space
// u32@(o+0x4C) − (v − u32@(o+0x44)) is below u32@(p+4) (unsigned) nothing is written and 0 is
// returned; else u32@(o+0x48) = v + u32@(p+4) and v is returned. Meaning unknown (a
// stream/buffer allocator).
u32 obj_48_advance_wrap(std::span<u8> ram, u32 o, u32 p);
// fn @ 0x216830(): 1 when the game mode (u32@0x2A8BF8) is 9 and the sub-mode 0x197A28() is 0x13,
// else whether the camera working block's first word s32@0x1CC9620 is < 4 (camera.md §3,
// frame_spine.md step 4 gate).
s32 flow_submode_13_or_1cc9620_lt4(std::span<u8> ram,
                                   u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x21F500(o, v): u32@o = v, then calls 0x218460 when the sign-extended v is < 0 or == 2,
// and always 0x216FC0 and 0x216FD0 (they clear 0x1CC98FC and 0x1CC9900). Part of the camera
// director family of camera.md §6; the field meanings are unknown.
void obj_store_0_call_218460_gate(std::span<u8> ram, u32 o, u32 v,
                                  u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x1D49F8(a): how often a = (a + 1) >> 1 must be applied to reach 1 — ceil(log2 a) —
// or -1 for a = 0. a is the sign-extended u32; a = 0xFFFFFFFF would spin the original forever.
s32 steps_to_one_halve_up(u32 a);
// fn @ 0x1A4BD0(f, slot): f+0x286 = the s16 at slot+0x26 negated when negative (the applied
// damage, frame_data.md hit slots); the flag bytes slot+0x29/0x2B/0x2C/0x2D go to
// f+0x256/0x257/0x25A/0x25B; and the same s16 is stored at s16@(u32@slot + 0x164).
void fighter_store_slot_damage(std::span<u8> ram, u32 f, u32 slot);
// fn @ 0x1A4C48(o, v): push v onto o's three-entry list at +0x104..0x10C — the first empty slot
// takes it, dropped when full (frame_data.md).
void fighter_push_list_104(std::span<u8> ram, u32 o, u32 v);
// fn @ 0x1B0E78(f): f+0xEB8 = f+0xEBA = 0 (16-bit), f+0xEB4 = 1.0f, and f+0x2D2 = the signed
// remainder of sdk::rand_lcg() by 60 (round_flow.md).
void fighter_reset_2d2_rand(std::span<u8> ram, u32 f);
// fn @ 0x257D70(p): returns the u32 stored at address p (lw at p+0); ai.md calls it as
// "returns AI+0".
u32 deref_u32(ByteSpan ram, u32 p);
// fn @ 0x1978A0(): the global mode word u32@0x357D38 (main_loop.md).
u32 flow_mode(ByteSpan ram);
// fn @ 0x197A18(v): u32@0x357D48 = v, the sub-mode request (round_flow.md).
void flow_set_submode(std::span<u8> ram, u32 v);
// fn @ 0x197888(mode, sub): pending mode u32@0x357D3C = mode, pending sub u32@0x357D48 = sub
// (main_loop.md; the mode request).
void flow_request_mode_sub(std::span<u8> ram, u32 mode, u32 sub);
// fn @ 0x197A28(): the current sub-mode, the u32 at 0x357D44 (main_loop.md).
u32 flow_submode(ByteSpan ram);
// fn @ 0x197A58(v): u32@0x357D90 = v, the play flag of the frame spine (frame_spine.md).
void flow_set_play(std::span<u8> ram, u32 v);
// fn @ 0x197A98(ignored, ignored): the ground/physics state code u32@0x357D5C (move_setup.md);
// the stub ignores its two arguments.
u32 flow_get_357d5c(ByteSpan ram);
// fn @ 0x197AD8(): the tie-break winner u32@0x357D60 (round_flow.md §5.4); the HUD meter routine
// 0x1EAFE8 draws from the snapshot 0x357864 only after a tie-break, and the round decider
// returns this for submode 3.
u32 flow_get_357d60(ByteSpan ram);
// Hook for the unported HUD segment drawer 0x1F2100 (flow_meter_tiebreak_draw).
struct HudDrawHooks {
    u32 (*call)(std::span<u8> ram, u32 addr, const u32* args, u32 n);
};
// fn @ 0x1EAFE8(a0, a1 both unused): the HUD meter draw after a tie-break (round_flow.md): with
// the meter snapshot s = u32@0x357864, returns 0 when s is 0; else, with no tie-break winner
// (u32@0x357D60 == 0) calls the drawer 0x1F2100(0x4E, 0x19C, s) — that branch skips the product —
// and with a winner uses width class w = 4 for s >= 100, 3 for 10 <= s < 100, 2 for s < 10 — the
// compares are **signed** (slti), and the bnez at 0x1EB020 lands on the addiu $a1, 2 while the
// movz picks the 3 — calling
// 0x1F2100(0x254 - 0x22*w, 0x19C, s). Returns the drawer's result.
u32 flow_meter_tiebreak_draw(std::span<u8> ram, const HudDrawHooks& h);
// Hook for the predicate pointer of find_first_failing_record.
struct RecordPredHooks {
    u32 (*call)(std::span<u8> ram, u32 addr, const u32* args, u32 n);
};
// fn @ 0x206790(ctx, records, count, stride, fn): scans `count` records of `stride` bytes at
// `records`, calling fn(record, ctx) on each; returns the address of the first record whose fn
// call returns 0, or 0 when count is 0 or every call is nonzero. Meaning depends on the caller's
// predicate (caller 0x209348 not yet ported).
u32 find_first_failing_record(std::span<u8> ram, u32 ctx, u32 records, u32 count, u32 stride,
                              u32 fn, const RecordPredHooks& h);
// fn @ 0x197B18(): the u32 at 0x357D68, read by an AI gate (ai.md).
u32 flow_get_357d68(ByteSpan ram);
// fn @ 0x197B38(): the u32 at 0x357D6C, tested when a hit slot is filled (frame_data.md).
u32 flow_get_357d6c(ByteSpan ram);
// fn @ 0x197B78(): the rounds to win, the u32 at 0x357D74 (round_flow.md).
u32 flow_rounds_to_win(ByteSpan ram);
// fn @ 0x197B98(): the round limit, the u32 at 0x357D78 (round_flow.md).
u32 flow_round_limit(ByteSpan ram);
// fn @ 0x19AAA8(): the replay flag, the u32 at 0x2AC868 (round_flow.md).
u32 flow_replay_mode(ByteSpan ram);
// fn @ 0x2119B0(): the s8 at 0x1B34D64, sign-extended (replay data; read only by 0x220600).
s32 flow_get_1b34d64(ByteSpan ram);
// fn @ 0x220600(i): is port i (0..3) a live player? Larger ports return 0. In replay mode
// the value is (i ^ flow_get_1b34d64) == 0; else pad_active(i) wins, and with no pad the
// answer is flow_get_2af248() == 10 when the game mode lw 0x2A8BF8 is 7, else 0. The answer
// only reaches the caller when the byte at lw(0x2A9420 + 4·i) + 0x19B is 1 (the player
// marker; round_flow.md cites P0/P1+0x19B as the per-player globals).
u32 flow_port_is_player(std::span<u8> ram, u32 i);
// fn @ 0x2206C8(i, v): record_kind_slot_set (the jal 0x220560) for the live player ports —
// port i itself when i is 0 or 1 (and flow_port_is_player(i)), both tables 0 and 1 when i is
// 2 (each gated on its own flow_port_is_player), nothing for negative i or i ≥ 3.
void flow_record_kind_for_players(std::span<u8> ram, s32 i, u32 v);
// fn @ 0x220BA0(f, i): broadcast the record kinds of the fighter f's state flags to the live player
// ports through flow_record_kind_for_players — 0x11 for u8 f+0x256; then, with t = (s16) f+0x29A,
// 0x12 when 0 < t < 0x15 or 0x13 when t ≥ 0x15 (and only then 0x15 for u8 f+0x25B and 0x16 for
// u8 f+0x25A); then 0x14/0x19/0x17/0xB/0x10 for u8 f+0x255/+0x263/+0x264/+0x265/+0x277; and 0x11
// again when (s16) f+0x40 = 0x10, u16@(u32(f+0xC0)+0x14) = 0xC12A and (s16) f+0x9C = 1. Returns the
// bit mask 0x1 (f+0x256 or the last triple), 0x2/0x4 (the t range), 0x8 (f+0x25B), 0x10 (f+0x25A).
// The movement phase tail 0x220D00 calls it per fighter. Meanings of the flags: unknown.
u32 flow_record_fighter_flag_kinds(std::span<u8> ram, u32 f, s32 i);
// fn @ 0x220F38(side, which): the six-case broadcast over flow_record_kind_for_players
// (the jal 0x2206C8) — nothing when which ≥ 6 (the jump table at 0x31A1D0 maps each index
// to its case in order). which 0: side gets 0x18 and side^1 gets 0xA; which 1: side 0xF,
// side^1 0x1C; which 2/3/4/5: side gets 0x1A/0xC/0xD/5. Meaning unknown.
void flow_record_kinds_by_case(std::span<u8> ram, u32 side, u32 which);
// fn @ 0x1D6668(out, angles, trans): builds the 4x4 matrix of the Euler angles
// A = f32@angles, B = f32@angles+4, C = f32@angles+8 (three jals 0x1D4C60 =
// sdk::vu0_sincos). Rows 0..2 at out+0x00/0x10/0x20 are Rx(A)·Ry(B)·Rz(C) composed in the
// original's order — row (1,0,0), (0,cA,sA), (0,−sA,cA), then the (x,z) pair
// x' = cB·x + sB·z, z' = cB·z − sB·x, then the (x,y) pair x' = cC·x − sC·y,
// y' = sC·x + cC·y — row 3 is the 16-byte quad at trans with its last word overwritten by
// 1.0 (the lq/sq + sw). Meaning beyond "rotation + translation matrix" unknown.
void flow_mat_euler_build(std::span<u8> ram, u32 out, u32 angles, u32 trans);
// fn @ 0x253D50(f) (and its byte-identical twin 0x256600): one frame of the root-push blend (juggle_walls.md §1, the f+0xE74
// group). With s = s32 f+0xE74: s == 1 rewinds — with p = s32 f+0xE98 and step = |s32 f+0xCC|
// (the bltzl/negu), p > 0 gives f+0xE98 = p − step and f+0xE94 − 1, p < 0 zeroes both, p == 0
// does nothing. s = 2/3 seeks toward t = s32 f+0xE90: p > t gives f+0xE98 = t and
// f+0xE94 = f+0xE8C, p < t gives f+0xE98 = p + step and f+0xE94 + 1, p == t nothing. s == 0
// zeroes f+0xE8C/0xE90/0xE94/0xE98 (the sw riding the beql's delay slot first). s < 0 or ≥ 4:
// nothing.
void fighter_step_root_push(std::span<u8> ram, u32 f);
// fn @ 0x253650(f) (and its byte-identical twin 0x2560C8): arms the root push above (the
// f+0xE6C group). With t0 = u32 f+0xC0 and cur = u32 f+0xE78: cur == t0 needs lbu f+0x178
// == 3 to go on (else return 0) and, with
// lbu f+0x25F == 0, returns lbu f+0x26E untouched. Otherwise a3 = max(lbu(t0+0x1C) −
// s16 f+0x94, 0); a3 == 0 gives a2 = 0, else with b = lbu(t0+0x30): b == 0 gives
// a2 = s16 f+0x14C > −1 ? 4 : 0x10, b ≠ 0 with s16 f+0x94 < b − 1 gives a2 = b − s16 f+0x94
// − 1 capped to 0x10 when ≥ 0x11, and a2 stays 0 otherwise. a2 = min(a2, a3); a2 ≥ 2
// writes f+0x26E = 1, f+0xE74 = 1, f+0xE70 = a2 << 12 and f+0xE6C = a2. Returns lbu f+0x26E
// (0 on the early exit). Meaning of the distance unknown.
u32 fighter_arm_root_push(std::span<u8> ram, u32 f);
// fn @ 0x1EB328(rec, port): the HUD top-line kind (hud.md §5 — the game kind that selects
// one of 15 cases at the table 0x30F6B0). With g = flow_get_3578b4_if(port) (the jal
// 0x1E8930): g ≠ 0 → kind 1. Else pad_active(port) (the jal 0x197BF0) ≠ 0 → with
// b29 = u8@(rec+0x29): port ≠ b29 or u8@(rec+0x27) ≠ 1 → kind 0, except that
// u8@(rec+0x2C) ≠ 0 and u8@(rec+0x2E) == port give kind 2 unless the fighter at
// u32@(0x2A9420 + 4·port) has u8@+0x19D set (the movn); port == b29 and u8@(rec+0x27) == 1
// → kind 4. Else round_human_lost() (the jal 0x1BB6C8) gives kind 3 when 0, else 1. The
// tail always runs: flow_submode() (the jal 0x197A28) ^ 0F — when 0 the return is 2, else
// the kind.
u32 flow_hud_kind(std::span<u8> ram, u32 rec, u32 port);
// fn @ 0x21CCD0(a1 = dst, f12 = x): the ten degree-9 Bernstein basis values at the f32 x —
// f32@(dst + 4·k) = C(9,k)·(1−x)^(9−k)·x^k for k = 0..9 (constants 1, 9, 36, 84, 126, 126,
// 84, 36, 9, 1 from the lui pairs 0x4110/0x4210/0x42A8/0x42FC). The powers ride the
// original's exact mul.s chain (x² = x·x, then x·x², ...; y = 1 − x likewise), the mixed
// terms as y⁴·x⁵, y⁵·x⁴, y³·x⁶, y·x⁸, y⁸·x, y⁷·x², y⁶·x³, y²·x⁷, and the tails y·y⁸,
// x·x⁸. Feeds the dot10_f32 (0x21CDA8) right after it.
void flow_bernstein9_to(std::span<u8> ram, u32 dst, u32 x);
// fn @ 0x21CE48(a0, A, B, n) with x in f12 → f0: the piecewise-linear curve through the n f32
// knots (A = the x knots, ascending; B = the values). x ≤ A[0] gives B[0], x ≥ A[n−1] gives
// B[n−1]; a binary search on A returns B[k] where A[k] is exactly x, and otherwise the loop stops
// on the bracket lo, lo+1 (n = 2 skips the search) and the result is the f32
// B[lo] + (x − A[lo])/(A[lo+1] − A[lo])·(B[lo+1] − B[lo]). The first argument is dead: the routine
// overwrites a0 with the search index. The stage-side camera curves (docs/specs/camera.md) are its
// callers, e.g. A = [−4810, −3500, −2000, 2000, 4810] → B = [1375, 1075, 500, 500, 1375].
u32 flow_curve_lookup(std::span<u8> ram, u32 a_arr, u32 b_arr, u32 n, u32 x);
// fn @ 0x220EF0(v): flow_record_kind_for_players(2, v + 1) — broadcast v + 1 to both live
// player ports (the five-instruction wrapper's a0 = 2 rides the jal delay slot).
void flow_record_all_players(std::span<u8> ram, u32 v);
// fn @ 0x1A4500(v): sign-extends the low 16 bits of v (sll 16 then sra 16).
s32 sext16(u32 v);
// fn @ 0x1A8FB0(): the u32 at 0x3580A0, the round-tick halt word (round_flow.md §2).
u32 flow_get_3580a0(ByteSpan ram);
// fn @ 0x1A8F70(): 1 when either pause word (u32@0x3580AC or u32@0x3580A0) is non-zero — the
// game is paused or replaying (round_flow.md; the frame spine's play = (this == 0)).
u32 flow_paused(ByteSpan ram);
// fn @ 0x1A8FC0(): the pause reason word u32@0x3580A8, written by 0x1A9100 (round_flow.md).
u32 flow_get_3580a8(ByteSpan ram);
// fn @ 0x1A8FE0(v): u32@0x3580AC = v, the second pause word of 0x1A8F70 (round_flow.md).
void flow_set_pause2(std::span<u8> ram, u32 v);
// fn @ 0x1A90A0(): the pause flag u32@0x3580E0, written by 0x1A9100 (round_flow.md).
u32 flow_get_3580e0(ByteSpan ram);
// fn @ 0x1A90E0(): the pause block word u32@0x3580B0 (round_flow.md).
u32 flow_get_3580b0(ByteSpan ram);
// fn @ 0x1A90F0(v): u32@0x3580B0 = v, the setter of the pause block word (round_flow.md).
void flow_set_3580b0(std::span<u8> ram, u32 v);
// fn @ 0x1AA0D0(v): u32@0x2AE618 = v, the act-0xF / transition override word (round_flow.md).
void flow_set_2ae618(std::span<u8> ram, u32 v);
// fn @ 0x1AA0E0(): the u32 at 0x2AE618, the transition override word (transitions.md §3).
u32 flow_get_2ae618(ByteSpan ram);
// fn @ 0x1AA0F0(v): u32@0x2AE61C = v, the transition override sub-id (transitions.md §3).
void flow_set_2ae61c(std::span<u8> ram, u32 v);
// fn @ 0x1AA100(): the u32 at 0x2AE61C, the transition override sub-id (transitions.md §3).
u32 flow_get_2ae61c(ByteSpan ram);
// fn @ 0x1AC2D8(): the u32 at 0x2AF1F8, a mode gate read by the pose code (frame_data.md).
u32 flow_get_2af1f8(ByteSpan ram);
// fn @ 0x1AC2E8(): the u32 at 0x2AF248, a mode gate read by requirement 0x7f (requirements.md).
u32 flow_get_2af248(ByteSpan ram);
// fn @ 0x1AC398(): the mode block word u32@0x2AF218, cleared by the mode reset 0x1AC580
// (frame_data.md).
u32 flow_get_2af218(ByteSpan ram);
// fn @ 0x1AD440(): the attract-mode block word u32@0x2AF5AC, cleared by the attract setup
// (round_flow.md state 0x10).
u32 flow_get_2af5ac(ByteSpan ram);
// fn @ 0x1AD460(): the u32 at 0x2AF5B0, the requirement-0x86 pointer (requirements.md).
u32 flow_get_2af5b0(ByteSpan ram);
// fn @ 0x1AD4B0(): the u32 at 0x2AF140, the practice-mode infinite-time flag (hud.md).
u32 flow_get_2af140(ByteSpan ram);
// fn @ 0x1AC2F8(defender) -> u32: the counter gate of the slot classification
// (frame_data.md): 1 when u32@0x2A8BF8 = 7, flow_get_2ae618 = 0, flow_get_2af140 = 0,
// u32@0x2AF1F8 ∈ {0, 2}, u32@0x2AF214 ≠ 0, s16@(defender+0x88) = 0 and u32@0x2AF254 = 0;
// 0 otherwise.
u32 flow_counter_gate(ByteSpan ram, u32 defender);
// fn @ 0x1A4738(def, att, slot): classifies a hit into the slot's flag bytes (frame_data.md
// "Slot classification"). When (s16)att+0x152 == 0: slot+0x2F = 1, answer 1. When guarded —
// u16 def+0x156 & u16 att+0x154 non-zero and u16 def+0x82 < 0x4000: slot+0x29 = 1; slot+0x2A
// = 1 when flow_get_357d6c() or u32 att+0x2C8 is non-zero; the answer is flow_get_357d6c()'s
// value in the first case, else u32 att+0x2C8. Otherwise slot+0x2B = 1 (clean hit) and slot+0x2C = 1 when any of:
// (s16)def+0x152 ≠ 0 with (s16)def+0x94 < u8 def.rec+0x30 (defender in its attack's startup);
// (s16)def+0x2C8 ≠ 0; u32 att+0x2C8 ≠ 0; u32 def+0x6BC == 0; or flow_counter_gate(def) ≠ 0
// (the gate runs on every clean-hit path). Then always slot+0x2E = 1 when u8 def+0x261 ≠ 0 or
// u32 def+0xC8 & 0x400; the clean path answers 1.
u32 flow_classify_hit_slot(std::span<u8> ram, u32 def, u32 att, u32 slot);
// fn @ 0x1A4AA8(f): picks which of the defender's two hit slots (f+0x544 and f+0x574) wins.
// Score a slot by the weights 1..7 of its non-zero bytes +0x2F, +0x29, +0x2A, +0x2D, +0x2B,
// +0x2C, +0x2E (the classifier's flags); the second slot competes only when its in-use byte
// +0x28 ≠ 0 and wins when its score is higher, or the scores tie and its s16 applied damage
// +0x26 is bigger. Returns the winner's address (the original loops twice over the pair;
// the second pass re-runs the same comparison and changes nothing).
u32 fighter_pick_better_hit_slot(std::span<u8> ram, u32 f);
// fn @ 0x1AD788(): 1 when the transition override u32@0x2AE618 is set with sub-id
// u32@0x2AE61C = 0, or when the practice infinite-time word u32@0x2AF140 is set (the gate that
// ends the body wall push early, juggle_walls.md §5.4 step 3).
u32 flow_wall_gate_2ae618_2af140(ByteSpan ram);
// fn @ 0x20DD68(v): u32@0x2C7A24 = v — the second word of the block at 0x2C7A20 that the phase-7
// routine 0x20DE20 consumes. frame_spine.md §4.2.
void flow_set_2c7a24(std::span<u8> ram, u32 v);
// fn @ 0x1AE420(id, table1, table2): apply the end-pose vector tables to move id
// (frame_spine.md §4.2): copy the 12 bytes at table2 to 0x1B21850 + 16·id, set
// u32@(0x357970 + 4·id) = 1, and for i = 0, 1, 2 set u32@(0x1B21870 + 12·id + 4i) = 1 and copy the
// 12 bytes at table1 + 16i to 0x1B21890 + 0x30·id + 16i. The original's four small writers
// (0x207AC8, 0x207AF0, 0x207AA0, 0x207A70) are inlined; only this port calls them.
void move_end_vectors_apply(std::span<u8> ram, u32 id, u32 table1, u32 table2);
// fn @ 0x1AE4A0(): the phase-7 end-pose setup (frame_spine.md §4.2). Sets the CPU-side fighter's
// end animation (f+0x40/+0x42) from the move table or to 9 behind the wall gate, and applies the
// end-pose vectors of both fighters' current moves when u32@0x2AF210 is set.
void flow_phase7_end_pose(std::span<u8> ram);
// fn @ 0x1D3DE8(sel, key): the first of the 20 stride-12 records at 0x30C950 whose first word is
// key; returns u32@(rec+4) when sel ≠ 0 and u32@(rec+8) when sel = 0, and 0 when none matches.
// The original's third argument is dead (a2 is overwritten before it is read). Meaning unknown.
u32 flow_find_30c950(ByteSpan ram, u32 sel, u32 key);
// fn @ 0x1B4C50(flag, entry): the look-ahead marker — u32@0x3560CC = flag, u32@0x3560D0 = entry
// (transitions.md §6).
void flow_set_look_ahead(std::span<u8> ram, u32 flag, u32 entry);
// fn @ 0x1BB580(): the round tick's first step — copies the pending round state 0x357834 to
// 0x357830 and returns it (round_flow.md §1).
u32 flow_state_sync(std::span<u8> ram);
// fn @ 0x1BB598(s): u32@0x357834 = s, the pending round state setter (round_flow.md).
void flow_set_pending_state(std::span<u8> ram, u32 s);
// fn @ 0x1BE5C0(): the round result flags u32@0x357838 masked with 0x1E (round_flow.md §5).
u32 flow_result_flags(ByteSpan ram);
// fn @ 0x1BE4B0(p): one round result flag bit — u32@0x357838 anded with the bit picked by the
// jump table at 0x30B970: p 0..5 → 1, 2, 0x20, 4, 8, 0x10; other p → 0 (requirements.md 0xc8).
u32 flow_result_flag_bit(ByteSpan ram, u32 p);
// fn @ 0x1E2050(): the address of the options and progress block, 0x36C2B8 (saves.md).
u32 options_block_ptr();
// fn @ 0x1E2248(): the options block byte u8@0x36C2F1 (block+0x39), a progress counter
// (menus.md §3.1).
u32 flow_get_36c2f1(ByteSpan ram);
// fn @ 0x205DE8(): the address of the fighter-setup ext block, 0x39B400 (fighter_setup.md).
u32 ext_block_ptr();
// fn @ 0x205FA0(side): the side's staging buffer address, 0x71E300 + 0x21980·side
// (fighter_setup.md: the compressed moveset staging buffer).
u32 staging_buffer_ptr(u32 side);
// fn @ 0x205FD0(side, h): decompresses the side's staging buffer (staging_buffer_ptr) into
// the moveset buffer h (fighter_setup.md §2.3) with the Namco LZ decompressor; returns the
// number of bytes written.
u32 moveset_decompress(std::span<u8> ram, u32 side, u32 h);
// fn @ 0x206960(dst, src): copies the three floats at src+0/4/8 to dst+0/4/8 (meaning unknown).
void copy_float3(std::span<u8> ram, u32 dst, u32 src);
// fn @ 0x205DF8(): the address 0x5CB000, a high-RAM block read by the slot handler
// (fighter_setup.md §1; purpose unknown).
u32 block_5cb000_ptr();
// fn @ 0x205E08(): the address 0x5CD940, the sibling block of 0x5CB000 (fighter_setup.md §1).
u32 block_5cd940_ptr();
// fn @ 0x205F60(): the address 0x645240, a zero-terminated word list walked by 0x23A2E0
// (main_loop.md; meaning unknown).
u32 block_645240_ptr();
// fn @ 0x2062E0(): the address 0x1B21640, a high-RAM block read by the slot handler's callee
// 0x20AEC8 (fighter_setup.md §1; purpose unknown).
u32 block_1b21640_ptr();
// fn @ 0x2065A0(entry, object): the circle-list link — *entry = object, object+0x54 = entry
// (juggle_walls.md §5.5).
void circle_list_link(std::span<u8> ram, u32 entry, u32 object);
// fn @ 0x206B40(x): 1 when x is 1, 2 or 3 (unsigned), else 0. The slot handler's move walker
// runs it on the move-record byte +0x2F (fighter_setup.md §1).
u32 move_2f_in_1_to_3(u32 x);
// fn @ 0x20B730(): the flag word u32@0x1B33AE0 in the record manager's block at 0x1B30000
// (fighter_setup.md §1; meaning unknown).
u32 flow_get_1b33ae0(ByteSpan ram);
// fn @ 0x20E4D8(): the address 0x1B349D0, a block used by the rig-side 0x209868
// (fighter_setup.md §1; purpose unknown).
u32 block_1b349d0_ptr();
// fn @ 0x20E4E8(): the address 0x1B348D0, the sibling block read by the rig functions
// (fighter_setup.md §1; purpose unknown).
u32 block_1b348d0_ptr();
// fn @ 0x20F908(): the address 0x1B348E0, +0x10 into the 0x1B348D0 block (fighter_setup.md §1).
u32 block_1b348e0_ptr();
// fn @ 0x213F88(): the address of the stage collision object, 0x1B3D710 (stage_floor.md).
u32 scene_ptr();
// fn @ 0x215580(v): setter of the word u32@0x1CC9254 (fighter_setup.md §1; meaning unknown).
void flow_set_1cc9254(std::span<u8> ram, u32 v);
// fn @ 0x2155B0(v): setter of the sibling word u32@0x1CC9248 (fighter_setup.md §1).
void flow_set_1cc9248(std::span<u8> ram, u32 v);
// fn @ 0x2155C0(): the address of the collision-off flag u32@0x356C08 (stage_floor.md).
u32 collision_off_addr();
// fn @ 0x2155D0(): 1 when the collision-off flag u32@0x356C08 is non-zero (stage_floor.md).
u32 collision_off(ByteSpan ram);
// fn @ 0x215628(): sets the global u32@0x356C0C to 1 and returns 1 (fighter_setup.md §1;
// meaning unknown).
u32 flow_set_356c0c_1(std::span<u8> ram);
// fn @ 0x215638(): the address of the global u32@0x356C18 (fighter_setup.md §1; meaning unknown).
u32 flow_addr_356c18();
// fn @ 0x20DDB0(): clears u32@0x3579A8 and its sibling +4, sets 0x1CC9248 = 1, the collision-off
// flag 0x356C08 = 0 and 0x356C18 = 1 (through the flow accessors; meaning unknown).
void flow_clear_3579a8_pair_set_flags(std::span<u8> ram);
// fn @ 0x2167D0(v): stores the f32 v (raw bits) to 0x1CC969C (fighter_setup.md §1; meaning unknown).
void flow_set_f_1cc969c(std::span<u8> ram, u32 bits);
// fn @ 0x2167E0(): the address of the word 0x1CC969C (fighter_setup.md §1).
u32 flow_addr_1cc969c();
// fn @ 0x2167F0(v): stores the f32 v (raw bits) to 0x1CC96A0 (fighter_setup.md §1; meaning unknown).
void flow_set_f_1cc96a0(std::span<u8> ram, u32 bits);
// fn @ 0x216800(): the address of the word 0x1CC96A0 (fighter_setup.md §1).
u32 flow_addr_1cc96a0();
// fn @ 0x216810(v): setter of the first word of the camera working block, u32@0x1CC9620
// (camera.md §2; the round flow writes 2 or 0).
void flow_set_1cc9620(std::span<u8> ram, u32 v);
// fn @ 0x216820(): the first word of the camera working block, u32@0x1CC9620 (camera.md §2).
u32 flow_get_1cc9620(ByteSpan ram);
// fn @ 0x216FC0(): clears the word u32@0x1CC98FC in the camera block area (camera.md §2.4;
// meaning unknown).
void flow_clear_1cc98fc(std::span<u8> ram);
// fn @ 0x216FD0(): clears the word u32@0x1CC9900 (camera.md §2.4; meaning unknown).
void flow_clear_1cc9900(std::span<u8> ram);
// fn @ 0x216FE0(): the word u32@0x1CC98FC (camera.md §2.4; meaning unknown).
u32 flow_get_1cc98fc(ByteSpan ram);
// fn @ 0x216FF0(): the word u32@0x1CC9900 (camera.md §2.4; meaning unknown).
u32 flow_get_1cc9900(ByteSpan ram);
// fn @ 0x217050(): the f32 at 0x1CC98E0, as raw bits (camera.md §2.4; meaning unknown).
u32 flow_get_f_1cc98e0(ByteSpan ram);
// fn @ 0x2251D8(v): stores the f32 v (raw bits) to 0x2CC7AC (frame_spine.md §3; meaning unknown).
void flow_set_f_2cc7ac(std::span<u8> ram, u32 bits);
// fn @ 0x22B6C0(b): resets a text record builder — b+0x10 = b+0x14 — and returns b+0x14
// (text.md §3.1).
u32 text_builder_reset(std::span<u8> ram, u32 b);
// fn @ 0x22B6D0(b): flush a text record builder (text.md §3.1). With s = b+0x14 (the string
// buffer start): when the cursor u32@(b+0x10) is still s nothing is emitted; otherwise the
// string is terminated at the cursor, a record is built at the text queue (the jal 0x22C3D0,
// text_record_build, with fp = 0x1CD07A0 and the builder's u16 +0/+2/+4 and u8 +6/+7/+8),
// the builder's x at +0 grows by text_run_width (the jal 0x22C2B0) of the string in the
// builder's font, and text_builder_reset (the jal 0x22B6C0) rewinds the cursor. Returns s.
u32 text_builder_flush(std::span<u8> ram, u32 b);
// fn @ 0x22B768(b, v): flush the builder (the jal 0x22B6D0, text_builder_flush) and store
// the u8 v at b+7; returns what the flush returned (b+0x14).
u32 text_builder_flush_set_7(std::span<u8> ram, u32 b, u32 v);
// fn @ 0x22B7A0(b, font): flush the builder (the jal 0x22B6D0), store the u8 font at b+6
// (the flush call's delay slot), take the font descriptor 0x31F1D8 + 8·font (the jal
// 0x22C210) and store its u8 +4 >> 1 at b+9 and its u8 +5 at b+0xA; returns the descriptor
// address.
u32 text_builder_flush_set_font(std::span<u8> ram, u32 b, u32 font);
// fn @ 0x22B7F0(b, v): flush the builder (the jal 0x22B6D0) and store the u16 v at b+4;
// returns b+0x14.
u32 text_builder_flush_set_4(std::span<u8> ram, u32 b, u32 v);
// fn @ 0x22B828(b, v): flush the builder (the jal 0x22B6D0), store the u16 v at b+0xC and
// at b+0 (the x); returns b+0x14.
u32 text_builder_flush_set_x(std::span<u8> ram, u32 b, u32 v);
// fn @ 0x22B860(b, v): flush the builder (the jal 0x22B6D0), store the u16 v at b+0xE and
// at b+2 (the y); returns b+0x14.
u32 text_builder_flush_set_y(std::span<u8> ram, u32 b, u32 v);
// fn @ 0x22B898(b, v): flush the builder (the jal 0x22B6D0) and store the u8 v at b+8;
// returns b+0x14.
u32 text_builder_flush_set_8(std::span<u8> ram, u32 b, u32 v);
// fn @ 0x22C798(q): rewinds the text queue — q+0 = q+8 — and returns q+8 (text.md §3.1).
u32 text_queue_rewind(std::span<u8> ram, u32 q);
// fn @ 0x22C7A8(wp): terminates the text queue — stores a 0 u16 at the write pointer wp+0 —
// and returns the pointer (text.md §3.1).
u32 text_queue_terminate(std::span<u8> ram, u32 wp);
// fn @ 0x233328(): sets the global u32@0x357278 to 1 and returns 1 (round_flow.md §1; meaning
// unknown).
u32 flow_set_357278_1(std::span<u8> ram);
// fn @ 0x23E908(a, b): sets u32@0x357330 = a and u32@0x357334 = b (round_flow.md §1; meaning
// unknown).
void flow_set_357330_pair(std::span<u8> ram, u32 a, u32 b);
// fn @ 0x23E918(): builds a view over the record array named by the u32 pair 0x357330 (base)
// / 0x357334 (count) - see flow_set_357330_pair. With base = lw(0x357330) and n =
// lw(0x357334): stores {base, n, 0xC0, 0} at 0x1CDE5A0 and the stride-0xC0 record pointers
// base + 0xC0*i (i < n, signed) at 0x1CDE5B0 + 4*i; stores 0x1CDF5B0 at 0x1CDF670 (its own
// +0xC0) and 0 at 0x1CDF63C (its +0x8C); then clears the byte at +0xA6 of each record.
// Meaning unknown.
void flow_view_build_357330(std::span<u8> ram);
// fn @ 0x245100(rec, key): initializes a stride-0x40 record from the global float block at
// 0x355A30: f32@(rec+0x24) = lw(0x355A30) and f32@(rec+0x00+4i) = lw(0x355A34+4i) for i < 8,
// u32@(rec+0x20) = key, f32@(rec+0x38) = 10.0f, and the halfwords +0x2C = 0x14, +0x2E = 0x1E,
// +0x30 = 5, +0x32 = 0x50, +0x34 = 0xA, +0x36 = 1, +0x28 = +0x2A = +0x3C = 50. The caller
// 0x2451A0 re-initializes a record with a new key. Field meanings unknown.
void rec40_init_from_355a30(std::span<u8> ram, u32 rec, u32 key);
// fn @ 0x2451A0(arr, key): over the array {s32 count at lw(arr), stride-0x40 records at
// arr+4} whose records rec40_init_from_355a30 fills: return the first of the count records
// with u32@(rec+0x20) = key, leaving the array untouched. When none matches, initialize the
// free slot just past the records (arr+4 when count ≤ 0) with rec40_init_from_355a30(·, key),
// store count+1 back at lw(arr) and return that record.
u32 rec40_array_claim(std::span<u8> ram, u32 arr, u32 key);
// fn @ 0x23F660(): clears u32@0x357338 and u32@0x35733C (round_flow.md §1; meaning unknown).
void flow_clear_357338_pair(std::span<u8> ram);
// fn @ 0x2566D8(): sets the global u32@0x357434 to 1 and returns 1 (fighter_setup.md §1;
// meaning unknown).
u32 flow_set_357434_1(std::span<u8> ram);
// fn @ 0x2598E8(): clears u32@0x357460 and u32@0x357464 (fighter_setup.md §6 tail).
void flow_clear_357460_pair(std::span<u8> ram);
// fn @ 0x259C88(id, out, fighter, f12): sample the blend table at u32@0x357BF8 (u32@0x357464
// stride-8 [id, records] entries) into the 0x20-byte record at out. Scan the entries for one
// with u32@entry == id; if there is none (or the count is ≤ 0) hand everything to
// keyframe_sample(id, out, fighter, f12) (the jal 0x1847D0; the float argument rides the mov.s
// delay slot). With idx = (int)f12 (cvt.w.s) clamped to count − 1 when it is not below count
// (the movz), records = u32@(entry+4) and rec = records + 4 + idx·0x170: when u32@0x2DFBBC is
// neither 0x2DFC44 nor 0x2DFC84, copy the two quads at rec to out. Otherwise split f12 with
// modff (the jal 0x297A90; the integer part is dropped on the stack): a fraction below
// f32@0x355DC8 copies rec as well; else with idx < count − 1 the pair of vec::lerp4_to calls
// blends rec+0x170 into rec at the fraction, and with no next record rec is copied.
void table_357bf8_sample(std::span<u8> ram, u32 id, u32 out, u32 fighter, u32 fbits);
// fn @ 0x2623B8(v): stores the f32 v (raw bits) to 0x2DD7C4 (fighter_setup.md §1; meaning unknown).
void flow_set_f_2dd7c4(std::span<u8> ram, u32 bits);
// fn @ 0x2623C8(list): fighter_setup.md §1 block 0x2DCDD0. Stores list to 0x2DD6F4 and 1 to
// 0x2DD6F8, then for i < 4: v = obj_find_by_54(list, u32@(0x32A9A0 + 4i)), stores v to
// 0x2DD6FC + 4i (the store sits in the bnez delay slot, so it always happens) and clears
// 0x2DD6F8 when v == 0 — the flag survives only if all four lookups hit. Then stores 0.0f
// to 0x2DD7C4 (the jal 0x2623B8). The leftover v0 = 0x002E0000 is dead.
void block_2dcdd0_find4(std::span<u8> ram, u32 list);
// fn @ 0x262470(list): the demo-only sibling of block_2dcdd0_find4 (fighter_setup.md §1)
// — runs only when demo_active() (the jal 0x25C028). Stores list to 0x2DD75C and 1 to
// 0x2DD760, then does ONE lookup (the loop's blez tests s1 after its increment, so it
// never re-loops): v = obj_find_by_54(list, u32@0x3574F0), stores v to 0x2DD764 (the bnez
// delay slot, so always) and clears 0x2DD760 when v == 0; then stores 0.0f to 0x2DD7C4.
// The leftover v0 = 0x2E0000 is dead.
void block_2dcdd0_find1_demo(std::span<u8> ram, u32 list);
// fn @ 0x267458(): the address of the global u32@0x357598 (round_flow.md §5).
u32 flow_addr_357598();
// fn @ 0x267488(): the address of the global u32@0x3575A4 (round_flow.md §5).
u32 flow_addr_3575a4();
// fn @ 0x269E08(base, off): the byte u8 at base+off+8 (round_flow.md §7).
u32 byte_at_plus8(ByteSpan ram, u32 base, u32 off);
// fn @ 0x26AC88(): clears the word u32@0x2E0750 (frame_spine.md §4; meaning unknown).
void flow_clear_2e0750(std::span<u8> ram);
// fn @ 0x26AC98(): the word u32@0x2E0750 (frame_spine.md §4; meaning unknown).
u32 flow_get_2e0750(ByteSpan ram);
// fn @ 0x27FBB0(): the address 0x1E375E0, a block read by the slot handler's callee 0x27D830
// (fighter_setup.md §1; purpose unknown).
u32 block_1e375e0_ptr();
// fn @ 0x18FD20(node, v): marks a scene-graph node — node+0 = 1, node+1 = v's low byte — and
// returns 1 (requirements.md, the 0x8b/0x8c commands).
u32 scene_node_mark(std::span<u8> ram, u32 node, u32 v);
// fn @ 0x193A90(o, v): with node = u32@(o+0x1BC), returns scene_node_mark(u32@(node+0x1C), v)
// when node is set, 0 otherwise (requirements.md: the callers pass o = fighter+0xF08, the scene
// graph object).
u32 scene_mark_via_1bc(std::span<u8> ram, u32 o, u32 v);
// fn @ 0x1CAEF8(entry): the queue-scan callback of ai_scan_1400_pick — returns
// u32@(u32@(entry+8)+0xC) & 0x1400 (ai.md).
u32 ai_scan_1400_test(ByteSpan ram, u32 entry);
// fn @ 0x1CA478(entry): the queue-scan callback of the mask-0x10 scan — with P =
// u32@(entry+4) and w = u32@(P+8), 1 when (w & 0xFFFF) = 0x10F or w & 0x10000, else 0
// (ai.md).
u32 ai_scan_10f_test(ByteSpan ram, u32 entry);
// fn @ 0x20D660(): the address 0x2C7A34, the separate object a side-99 (non-fighter) model is
// built in (fighter_setup.md §1).
u32 block_2c7a34_ptr();
// fn @ 0x20D670(): the address 0x2C7A40, in the same side-99 object block (fighter_setup.md §1).
u32 block_2c7a40_ptr();
// fn @ 0x215E50(mask): 1 when u32@0x3579E0 & mask ≠ 0, else 0 (main_loop.md; draw-path gate).
u32 flow_test_3579e0(ByteSpan ram, u32 mask);
// fn @ 0x215E78(mask): 1 when u32@0x3579E4 & mask ≠ 0, else 0 (main_loop.md; load-poll flag).
u32 flow_test_3579e4(ByteSpan ram, u32 mask);

// The original's 0x2632B0: is the demo replay switch at 0x1D83E28 set?
u32 flow_test_1d83e28(ByteSpan ram);
// fn @ 0x216528(): clears u32@0x3579F0 and u32@0x3579F4 (round_flow.md §7; meaning unknown).
void flow_clear_3579f0_pair(std::span<u8> ram);
// fn @ 0x216538(i): the sound-effect request of requirements 0x01..0x04 (requirements.md):
// u32@0x3579F0 = u32@(0x2C9EC8 + 4·i), u32@0x3579F4 = 0, then flow_record_all_players(i).
void flow_sound_request(std::span<u8> ram, u32 i);
// fn @ 0x2186E8(p): reset of a 0xDC-byte flow block (meaning of the fields unknown). Zeroes
// words 0x00–0x3C, 0x50, 0x54, 0x58, 0x80, 0x84, 0x88, 0xB0, 0xB4, 0xB8, 0xD0, 0xD4 and the
// 16-byte chunks at 0x40, 0x60, 0x70, 0x90, 0xA0, 0xC0 (the sq of a stack quad that mem_set
// just zeroed); then p+0x5C = −1234 and p+0xD8 = 1. Fields 0x8C and 0xBC are left alone.
void flow_reset_block_2186e8(std::span<u8> ram, u32 p);
// fn @ 0x21E630(p): flow_reset_block_2186e8 on p+0xB0, p+0x190 and p+0x270 — the addiu in
// each jal's delay slot sets a0 before the callee runs, so the base block itself is NOT
// reset — then p+0x8 = 0 and p+0xC = 0x3C. Meaning of the group unknown.
void flow_reset_block_group(std::span<u8> ram, u32 p);
// fn @ 0x2165A8(): the frame step over the same pair (frame_spine.md). For each slot i in {0, 1}
// with cursor p = u32@(0x3579F0 + 4i) ≠ 0: u32@(0x1CC9694 + 4i) = (s8@p) << 6 (32-bit wrap);
// then, when u32@(u32@0x2DFBBC + 0x20) (a flag of the round object's state record) is non-zero,
// the cursor advances to p+1 and is cleared when s8@(p+1) = -128 (the string's terminator).
// Meaning beyond that unknown.
void flow_advance_3579f0_pair(std::span<u8> ram);
// fn @ 0x216FA0(): sets the global u32@0x1CC98FC to 1 and returns 1 (camera.md §2; meaning unknown).
u32 flow_set_1cc98fc_1(std::span<u8> ram);
// fn @ 0x216FB0(): sets the global u32@0x1CC9900 to 5 and returns 5 (camera.md §2; meaning unknown).
u32 flow_set_1cc9900_5(std::span<u8> ram);
// fn @ 0x22C370(rec): stores rec+0xB (the address of the record's string field) into
// u32@0x357A54 and returns rec (text.md §3.1).
u32 text_record_str_addr(std::span<u8> ram, u32 rec);
// fn @ 0x22C3A8(src): copy a string into the current record's string field — the cursor
// u32@0x357A54 that text_record_str_addr (0x22C370) set — with text_copy_sjis, then set the
// cursor to the address of the written terminator and return that address.
u32 text_record_str_copy(std::span<u8> ram, u32 src);
// fn @ 0x22C3D0(fp, w2, w4, w6, b8, b9, bA, str): build a text record at p = u32@(fp):
// text_record_str_addr(p) (the jal 0x22C370) sets the string cursor, then p+2/p+4/p+6 get
// w2/w4/w6 (u16) and p+8/p+9/p+0xA get b8/b9/bA (u8), the string `str` is copied through
// text_record_str_copy (the jal 0x22C3A8), and finally u32@(fp) = flow_357a54_diff_sh1(p)
// (the jal 0x22C380), which is also the return (text.md §3.1).
u32 text_record_build(std::span<u8> ram, u32 fp, u32 w2, u32 w4, u32 w6, u32 b8, u32 b9,
                      u32 bA, u32 str);
// fn @ 0x22B750(b, byte): appends a byte at the builder's write cursor b+0x10, advances the
// cursor by one and returns the new cursor (text.md §3.1).
u32 text_builder_put_byte(std::span<u8> ram, u32 b, u32 byte);
// fn @ 0x22C210(font): the address of the font descriptor, 0x31F1D8 + 8·font (text.md §4).
u32 text_font_desc_addr(u32 font);
// fn @ 0x1EC678(b): the lead-byte test (text.md §1) — 0 when bit 0x80 is clear, else the byte
// at 0x30F9D0 + (b & 0x7F); non-zero means b is a lead byte.
u32 text_lead_table_byte(ByteSpan ram, u32 b);
// fn @ 0x22B330(p): the byte length of the string at p (round_flow.md: the round text is
// "measured by 0x22B330"). Calls text_lead_table_byte on each byte, except that the byte
// right after a lead byte skips the call (its trail byte) — the count includes every byte
// up to and including the terminating 0. Trap: a 0 that sits right after a lead byte is a
// trail byte and does **not** end the walk — the scan runs on past it until a 0 that is
// not a trail byte; the port reproduces that.
s32 text_byte_len(ByteSpan ram, u32 p);
// fn @ 0x22B1C0(dst, src) -> u32: the Shift-JIS-aware string copy (saves.md). Copies bytes
// from src to dst; a byte the lead test (text_lead_table_byte) accepts is a lead and the
// next byte is copied as its trail **without** being tested — even when it is 0. The walk
// ends at the first 0 that is not a trail byte, and that 0 is stored at dst; the return is
// the dst address it was written to. The first byte is tested before anything is copied,
// and an empty string only stores the 0.
u32 text_copy_sjis(std::span<u8> ram, u32 dst, u32 src);
// fn @ 0x234A90(dst, src) -> u32: copy a text run from src to dst. The class
// (byte_class_31faa0) of the byte at src is checked first — the entry branches straight to
// that check — and while it is 0 the byte at src is copied, or the byte and its trail byte
// when the lead test (0x1EC678) says it is a lead, and the class is re-checked. A non-zero
// class writes a 0 terminator at dst and returns src — one byte further when the class was
// 1, else the class byte itself is left unconsumed. The class table makes 0 → 4 (the NUL
// stop), 3 → 1 (consumed), 5 → 4, 0xA → 2, 0x17 → 3 and every other byte 0, so the run
// ends at a NUL, 3, 5, 0xA or 0x17. a0 is unused.
u32 text_copy_lead_run(std::span<u8> ram, u32 dst, u32 src);
// fn @ 0x1EEFD0(size, type): ceil(size/64) in 64-byte blocks, rounded up to an even count when
// type is 0x13 or 0x14 ((v + 1) & ~1); object code (meaning of the pair unknown).
u32 obj_size_blocks64(u32 size, u32 type);
// fn @ 0x1EE708(hdr, a1, a2, a3, t0) -> v0 (full 64-bit): packs an object's block descriptor.
// 0 when u8@(hdr+0x11) < 2. Otherwise with n = u8@(hdr+0x11) − (3·t0 + 1) clamped to ≤ 3
// (signed; n ≤ 0 skips the packing), size = u16@(hdr+0x14) and block = u8@(0x356878 +
// (u8@(hdr+0x13) & 7)): the answer starts as a1 | (a2 << 20) | (a3 << 40) and ORs in
// obj_size_blocks64(size >> i, block) << (20·i + 14) for i = 0..n−1 — the 64-byte block
// counts of the object and its sub-objects (size halved per step) at bits 14, 34 and 54.
// The original's first call (ceil_log2_u32 of the size) is dead. Meaning of the descriptor
// unknown; the only caller in reach passes a1 = a2 = a3 = 0 and t0 = 0.
u64 obj_pack_blocks(std::span<u8> ram, u32 hdr, u32 a1, u32 a2, u32 a3, u32 t0);

// fn @ 0x1EF000(fmt, a1, a2): the tail offset inside a swizzled texture block image, for a
// pixel-format id fmt (jump table at 0x30FC10, 45 entries; everything but 2, 10, 19 and 20 —
// and fmt ≥ 45 — shares the default path). Each path is one rounding pass giving x from a1/a2
// and y from the other: default x = (a1+7)/8, y = (a2+7)/8; fmt 2/10 x = (a2+7)/8,
// y = (a1+15)/16; fmt 19 x = (a1+15)/16, y = (a2+15)/16; fmt 20 x = (a2+15)/16,
// y = (a1+31)/32. Then with t4 = (x+7)/8, t3 = (y+3)/4, a3 = 8−x, t0 = 4−y it returns
// 32·t4·t3 − v, where v interleaves the low bits of a3 and t0; fmt = 10 masks a3 to 3 bits,
// maps {2, 3} to 4 and uses a different interleave.
u32 obj_swizzle_tail_offset(u32 fmt, u32 a1, u32 a2);
// fn @ 0x231AE8(): sets the flag u8@0x1CD58C3 to 1 and returns 1 (display-area callers;
// meaning unknown).
u32 flow_set_1cd58c3_1(std::span<u8> ram);
// fn @ 0x1EAA48(i, j): with p = 0x36EE5C + j·4 + i·0x10, increments u32@p unless it already is
// 0xFFFFFFFF, then calls 0x231AE8() (flow_set_1cd58c3_1) through call. Meaning unknown.
void flow_bump_36ee5c(std::span<u8> ram, u32 i, u32 j,
                      u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x1EAB28(s): flow_bump_36ee5c(s % 19, 0) — the row is the signed remainder (signed
// div + mfhi, so a negative s takes a negative row), the quotient discarded (saves.md: called
// with the save-file index).
void flow_bump_36ee5c_mod19(std::span<u8> ram, u32 s,
                            u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x1E8B08(G): the round-end handler, sub-mode 13 table entry 0 (frame_spine.md §1,
// round_flow.md §5.8). With file = flow_player_file(u8 G+0x29) and id = file_char_id(file),
// by u8 G+0x27 (the mode): 0 or > 2 request sub-mode 0xE; 2 requests sub-mode 1; 1 is the
// player match — if the winner u8 G+0x2D ≠ u8 G+0x29 it bumps the mod-19 counter for id,
// moves u32 G+0x38 (frames fought) into u32 G+0x3C, disables the loser's pad (u8 G+0x2E)
// and requests sub-mode 0x12; else it accumulates the frames into u32 G+0x40, clears
// G+0x3C/G+0x38, and with round u32 G+0x30 += 1 still below the count u8 G+0x24 requests
// sub-mode 1. On the last round: unlock the character (0x1EC1A0), bump the mod-19 counter,
// disable the winner's pad, clear the round intro flag and request mode 9 sub 0.
void flow_round_end_entry0(std::span<u8> ram, u32 g,
                           u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x1EC070(f, idx, mask): sets u8@(f + 0x60 + idx) |= mask (the save costume-group flag,
// saves.md §5.2.2 type-0 entry), then marks 0x1CD58C3 via 0x231AE8; returns 1.
u32 flow_or_u8_set_1cd58c3(std::span<u8> ram, u32 f, u32 idx, u32 mask);
// fn @ 0x1EC0B8(f, bit): the type-1 cousin (saves.md §5.2.2): sets bit (bit & 31) of the u64
// at f+0x58 and marks 0x1CD58C3 via 0x231AE8 (whose 1 is the return). The sllv is a 32-bit
// shift whose result sign-extends, so bit 31 sets the whole upper half of the stored u64.
u32 flow_or_bit_u64_set_1cd58c3(std::span<u8> ram, u32 f, u32 bit);
// fn @ 0x1EC100(f, list): applies a 3-byte unlock entry list (saves.md §5.2.2), list =
// {u32 count, u32 ptr} then count entries {u8 kind, u8 b1, u8 b2}: kind 0 →
// flow_or_u8_set_1cd58c3(f, b1, b2), kind 1 → flow_or_bit_u64_set_1cd58c3(f, b1), other
// kinds do nothing. Returns nothing (the count ≤ 0 case skips the loop).
void unlock_entries_apply(std::span<u8> ram, u32 f, u32 list);
// fn @ 0x1EC1A0(f): unlock a character from save file f (saves.md §5.2.2 chain). With
// s1 = options_block_ptr() and id = file_char_id(f): sets bit (id & 31) of the u64 at
// s1+0x40 (the sllv sign-extends, so bit 31 sets the upper half too) and returns the bit
// when it was already set; else takes the first free bit a1 of the u64 at s1+0x50, sets it,
// applies the unlock list at 0x30F7A0 + 8·a1 to the options block (the jal 0x1EC100; the
// bnel is branch-likely, so its a1++ delay slot is discarded and the index is not bumped)
// and marks 0x1CD58C3 (the jal 0x231AE8, whose 1 is the return). All nine bits set returns
// 256 without applying anything. Meaning of the +0x50 slot count unknown.
u32 options_unlock_char(std::span<u8> ram, u32 f);
// fn @ 0x201338(o, a1) -> -1: initializes the 0x30-byte block at o — [0,0x20) zeroed (two
// sq), u32@+0x20 = u32@+0x24 = 0, u16@+0x28 = 0, byte@+0x2C = 0, byte@+0x2A = byte@+0x2B = 3
// — then walks the stride-0x30 entry chain at 0x2C0FB8 + 4·u32@0x357D5C (the ground state
// code, move_setup.md): with e the chain head, when lw(e+0x10) is not -1 it stores e to
// o+0x24 whenever lw(e+0x10) == a1 (the beql only fires when taken) and advances e by 0x30
// until lw(e+0x10) == -1. A null head or lw(head+0x10) == -1 skips the walk. Always
// returns -1. Meaning of the entry table unknown.
s32 obj_init_scan_201338(std::span<u8> ram, u32 o, u32 a1);
// fn @ 0x20AC28(o): collect and stage matrices. With s1 = u32@(o+0x70), n =
// obj_collect_type3_68(u32@(o+0x58), s1+0x40, 3) (the jal 0x20C958) — up to three kind-3
// item pointers land at s1+0x40 — stores n at s1+0x4C, then per collected item a2: the
// item's 64-byte matrix is copied (vec::copy_m, the jal 0x1D5990) into the pool slot
// u32@0x2C6EA0 + 64·u32@0x2C6EA4, a2+0x9C takes that pool slot address (the store rides
// the jal delay slot, so it is the caller's v0, not the callee's result) and u32@0x2C6EA4
// increments. The return is 0 when nothing was collected (n << 2) and the counter
// u32@0x2C6EA4 after the walk otherwise. Meaning of the pool unknown.
u32 obj_list_collect_mats_20ac28(std::span<u8> ram, u32 o);
// fn @ 0x213E70(heap, size, tag, align) -> allocated address or 0: the bump allocator
// (main_loop.md: only the fight modes allocate). With mode = flow_mode() the jal 0x1978A0:
// unless mode − 4 (unsigned) is < 10 and in the jump table's allocate set {4,6,7,9,11,13}
// it returns 0. The heap entry is {u32 +0 ?, u32 +4 limit, u32 +8 cursor} at
// 0x1B3D6C0 + 12·heap (the mult's rd form sets a0 = 12·heap itself, trap 12):
// the cursor drops by size and, when align ≠ 0, down to a multiple of align (and −align);
// the new cursor is stored even when the allocation fails, and the return is the new
// cursor or 0 when it fell below the limit (sltu). tag is unused.
u32 heap_alloc(std::span<u8> ram, u32 heap, u32 size, u32 align);
// fn @ 0x20CB60(rec, n): stores n at rec+4, allocates 32·n bytes from heap slot 2
// (tag 0x40050, align 0x10) through heap_alloc (the jal 0x213E70), stores the block at
// rec+0 (0 on failure) and runs arr20_clear_10(rec) (the jal 0x20CBB0). Returns that
// call's v0: 0 when n > 0, else n.
s32 arr20_alloc_clear_20cb60(std::span<u8> ram, u32 rec, u32 n);
// fn @ 0x20CBE8(): copies u32@0x1B34720 to +8 and u32@0x1B348B4 to +8 of their records,
// zeroes 0x1B348C0..C8 and gets s5 = flow_get_1b33b08(2) (the jal 0x20CAB8(2)); returns 0
// when s5 = 0 and s5 when u32@(s5+0x50) = 0. Then points the two records at their inline
// headers (0x1B3471C = 0x1B34710, 0x1B348B0 = 0x1B348A4, the 0x1B33B28/0x1B34730 links),
// sets u32@0x1B348C0 = 1 and runs arr20_alloc_clear_20cb60(0x1B33B20, n) (the jal 0x20CB60)
// for n = u32@(s5+0x50), returning its result when n <= 0. For each of the n entries at
// u32@(s5+0x54) + 0x70i it searches the node list at u32@(s5+0x5C) (key +0, next +8) for
// u32@(entry+0x64), stores the node (or 0) at entry+0x68 and the destination entry at
// entry+0x6C, and fills the destination entry (block u32@0x1B33B20, stride 0x20): +0x14 =
// node + 0xC, +0x18 = 0 with bytes +0x1C..+0x1E, and +0x10 = 0x186A0 when the node key (or
// u32@0 when not found) is in (0x1869F, 0x30D3F] signed. Returns the last (0x30D3F < key).
s32 flow_setup_1b33b20(std::span<u8> ram);
// fn @ 0x20E610(): clears u32@0x3579BC, allocates 0x8A0 bytes from heap slot 2 (tag
// 0x40000, align 0x10) through heap_alloc (the jal 0x213E70) and stores the block and the
// two 0x2E0-bytes-later sub-buffers (0x8A0 = 3·0x2E0) into u32@0x1B348D0, +4, +8 — all 0
// when the allocation fails. The leftover v0 is dead. Meaning unknown.
void flow_alloc_1b348d0_3(std::span<u8> ram);
// fn @ 0x267498(p, lo, word, hi): writes the 8-byte record {u16 lo, u16 hi, u32 word} at
// p+0/p+2/p+4 and returns p (callers build stack records this way; meaning unknown).
u32 store_u16_u32_u16(std::span<u8> ram, u32 p, u32 lo, u32 word, u32 hi);
// fn @ 0x267530(table, obj): the u32 at table + 4·u16(obj+0) + 4 — a table indexed by the u16
// at obj+0 (callers in the record area; meaning unknown).
u32 flow_u32_by_0(ByteSpan ram, u32 table, u32 obj);
// fn @ 0x267608(table, rec) -> 0/1: with p = flow_u32_by_0(table, rec) (the jal
// 0x267530) returns 0 when p = 0; else, when the u16 tag at rec matches the one at p,
// copies the record — mem_copy(rec, p, u32@(p+4)) (the jal 0x2A2314), the length being
// the u32 at p+4 — and returns 1. A tag mismatch returns 1 without copying. Meaning
// unknown.
u32 flow_record_copy_by_0(std::span<u8> ram, u32 table, u32 rec);
// fn @ 0x268FB8(?, table, rec): a thunk for flow_record_copy_by_0(table, rec); the first
// argument is unused.
u32 flow_record_copy_by_0_thunk(std::span<u8> ram, u32 unused, u32 table, u32 rec);
// fn @ 0x267548(table, rec): place a record in the table's slot. With t = flow_u32_by_0
// (the jal 0x267530): when t ≠ 0 it copies rec over t (the jal 0x2A2314, mem_copy, length
// u32@(rec+4)) when the u16 tags at rec and t match, and returns 1 either way. When t = 0
// it allocates p = obj_48_advance_wrap(table, rec) (the jal 0x2674E0); a null p returns 0,
// else p takes the u16 tag at rec, the record is copied over p, u32@(table + 4·tag + 4) = p
// (the slot flow_u32_by_0 read) and 1 is returned.
s32 flow_record_place_by_0(std::span<u8> ram, u32 table, u32 rec);
// fn @ 0x268FD8(?, table, rec): a thunk for flow_record_place_by_0(table, rec); the first
// argument is unused.
s32 flow_record_place_by_0_thunk(std::span<u8> ram, u32 unused, u32 table, u32 rec);
// fn @ 0x2684F0(p, v): if u32@(p+0xF8) is 0, set it to v; return the old value (round_flow.md;
// the round object's event word).
u32 flow_event_word_set_if_zero(std::span<u8> ram, u32 p, u32 v);
// fn @ 0x273FB0(a, b): sets u32@0x1E34C70 = a and u32@0x1E34C74 = b (fighter_setup.md §1;
// meaning unknown).
void flow_set_1e34c70_pair(std::span<u8> ram, u32 a, u32 b);
// fn @ 0x275998(a, b): sets u32@0x1E34D10 = a and u32@0x1E34D14 = b (fighter_setup.md §1;
// meaning unknown).
void flow_set_1e34d10_pair(std::span<u8> ram, u32 a, u32 b);
// fn @ 0x274DA8(a, b): sets u32@0x1E34CC0 = a and u32@0x1E34CC4 = b, then clears u16@p+0x52 for
// each of the u32@(b+0x28) pointers at b+0x30 (the count is re-read every pass and compared
// unsigned). Meaning unknown.
void flow_set_1e34cc0_pair_clear_52(std::span<u8> ram, u32 a, u32 b);
// fn @ 0x272908(a, b): sets u32@0x1E346B0 = a and u32@0x1E346B4 = b, and only when resource slot
// 0x6B is ready (slot_1c_eq3(0x6B), the 0x201A88 call) clears u16@p+0x52 for each of the
// u32@(b+0x28) pointers at b+0x30 (as flow_set_1e34cc0_pair_clear_52). Meaning unknown.
void flow_set_1e346b0_pair_clear_52(std::span<u8> ram, u32 a, u32 b);
// fn @ 0x270518(a0): the loading progress of the 0x1E346B0 block (meaning of the fields
// unknown). With decode(v) = cvt.s.w(v) for v ≥ 0 and 2·cvt.s.w((v >> 1) | (v & 1)) for
// v < 0 (the same packed form body.cpp's progress uses): f0 = decode(a0),
// f1 = f(0x1E346F8) · (f0 − decode(u32@0x1E346FC)), and the quotient f1 / f0 is stored at
// u32@0x357C34 (the swc1 rides the jal delay slot). The return is slot_1c_eq3(0x6B), the
// resource-slot readiness of flow_set_1e346b0_pair_clear_52 (the jal 0x201A88). a0 = 0
// divides by zero; the game never passes it.
u32 flow_progress_357c34(std::span<u8> ram, s32 a0);
// fn @ 0x277620(a, b): like flow_set_1e346b0_pair_clear_52 with the pair at u32@0x1E34DB0/
// 0x1E34DB4 and resource slot 0x69 gating. Meaning unknown.
void flow_set_1e34db0_pair_clear_52(std::span<u8> ram, u32 a, u32 b);
// fn @ 0x276658(a, b): sets u32@0x1E34D60 = a and u32@0x1E34D64 = b (the store rides the
// slot_1c_eq3(0x67) jal delay slot, the 0x201A88 call) and returns 0 when that slot is not
// ready. Otherwise, as flow_set_1e34db0_pair_clear_52, clears u16@p+0x52 for each of the
// u32@(b+0x28) pointers at b+0x30, then sets u16@0x1E34D74 = u16@0x1E34D72 = 0xFFFF,
// u8@0x1E34D6D = 1, u32@0x3576C0 = u32@0x3576C4 = 1 and returns the block address
// 0x1E34D60. Meaning unknown.
u32 flow_set_1e34d60_pair_clear_52(std::span<u8> ram, u32 a, u32 b);
// fn @ 0x273930(a, b): sets u32@0x1E34C20 = a and u32@0x1E34C24 = b, clears u16@p+0x52 for each of
// the u32@(b+0x28) pointers at b+0x30 (as the above), and then stores u8@0x1E34C2D = 1 and
// u16@0x1E34C30 = 0xFFFF. Meaning unknown.
void flow_set_1e34c20_pair_clear_52(std::span<u8> ram, u32 a, u32 b);
// fn @ 0x257D78(k, data): the u32 at data + 8·k + 8 — the size of block k in a record's block
// directory (rig.h, record_block).
u32 record_block_size(ByteSpan ram, u32 k, u32 data);
// fn @ 0x202CE8(out, rec) -> u32: locate block T = u32@(0x39B248 + 4·u16@(rec+2)) of a
// record's block directory. With data = u32@(rec+0x34) and
// S = u32@(0x2C1148 + 0x54·u32@(rec+0x28) + 0x34) (the resource slot's block-directory
// pointer, menus.md §4):
// T == −1 means "no block" — the original returns data and its b skips the store, so out
// keeps its value. Otherwise it stores u32@(data + 8T + 8) at out (the block size — the
// jal 0x257D78) and returns u32@(S + 8T + 4) + S. Meaning beyond that unknown.
u32 record_block_locate(std::span<u8> ram, u32 out, u32 rec);
// fn @ 0x291CB0(p, v): writes the 12-byte group {v, v, 0} at p+0/p+4/p+8 (callers build a stack
// descriptor this way; meaning unknown).
void store_v_v_0(std::span<u8> ram, u32 p, u32 v);
// fn @ 0x291D18(p): (u32@(p+0) − u32@(p+4)) >> 4 — the number of 16-byte elements between the
// two pointers (callers use it as a record count; meaning unknown).
u32 range_count_16(ByteSpan ram, u32 p);
// fn @ 0x291CC0(p): advances u32@p to the next 16-byte boundary (writing 0 at the unaligned
// head and at each +4 up to it), and when u32@(p+8) is not 0 adds ((u32@p − u32@(p+8)) >> 4 − 1)
// to the word at that base and clears u32@(p+8). Returns the advanced pointer, which it also
// stores at u32@p. Meaning unknown.
u32 obj_align16_bump_count(std::span<u8> ram, u32 p);
// fn @ 0x291D30(ctl, a1, a2, a3): the partner of the above — first 0x291CC0(ctl), then writes the
// 16-byte record {a3 | 0x10000000, 0, a1, a2} at the (now 16-aligned) cursor u32@ctl, stores that
// cursor at u32@(ctl+8) and advances u32@ctl by 0x10; returns the new cursor. The record's field
// meanings are unknown.
u32 obj_push_record16(std::span<u8> ram, u32 ctl, u32 a1, u32 a2, u32 a3);
// fn @ 0x291E40(ctl, a1, a2, a3): the sibling of the above, identical but for the record's first
// word, a3 | 0x70000000 (the flag field at bits 28..30 is 7 where the above sets 1).
u32 obj_push_record16_7000(std::span<u8> ram, u32 ctl, u32 a1, u32 a2, u32 a3);
// fn @ 0x291DA8(ctl, a1, a2, a3, t0, t1): the six-argument sibling — 0x291CC0(ctl), then
// writes the 16-byte record {t1 | a2 | 0x30000000, a1 & 0x9FFFFFFF, a3, t0} at the
// aligned cursor and advances u32@ctl by 0x10 (no ctl+8 store, unlike the others);
// returns cursor+4. Field meanings unknown.
u32 obj_push_record16_3000(std::span<u8> ram, u32 ctl, u32 a1, u32 a2, u32 a3, u32 t0, u32 t1);
// fn @ 0x20C318(ctl, head, start): walks the object chain at head — record size (u32@(rec+0x50) &
// 0x7fff) * 16 + 0x60, the last record flagged by bit 15 of that word — patching every record's
// 64-bit word at +0x10 (bits 32..45 replaced with ((word >> 32) & 0x3fff) + start −
// (u32@(head+0x14) & 0x3fff), the same value for every record) and pushing obj_push_record16_3000
// records whenever the running count s2 = prev + 6 + (size & 0x7fff) passes 0xffff:
// {count | 0x30000000, a3 & 0x9fffffff, 0x10000000, count | 0x51000000} with a3 the last flushed
// record (the head before any flush) and count the running total before this record; the count then
// restarts at 6 + (size & 0x7fff). The last record always ends with one more push with the final
// count. Returns (s5 << 8 + s6 + round) >> 8 with s5 = the last record's patched bits 32..45
// value, s6 = its (size & 0x7fff) << 4 and round = 0x100 when the low byte is non-zero.
// Meaning unknown.
u32 obj_chain_flush_records(std::span<u8> ram, u32 ctl, u32 head, u32 start);
// fn @ 0x20C488(ctl, head, start): obj_chain_flush_records, then one more obj_push_record16_3000
// {0x30000002, 0x2c7540 & 0x9fffffff, 0x10000000, 0x50000002} — a terminator record pointing at the
// static descriptor at 0x2c7540 with count 2. Returns the walker's value.
u32 obj_chain_flush_end(std::span<u8> ram, u32 ctl, u32 head, u32 start);
// fn @ 0x233968(out, src, start, sp): flushes the src record chain into the out record and writes
// the composed 64-bit descriptor there. ctl = {out, out, 0} at sp (the jal 0x291CB0), then the
// obj_chain_flush_end walk (its value is the return) and the 0x291CC0 align+bump. Then with
// a = u64@src+0x10, b = u64@src+0x30 and c = u64@(src + ((u32@(src+0x50) & 0x7FFF) << 4) + 0x70),
// u64@out+0x30 = (a >> 32) & 0x3FFF | ((a >> 48) & 0x3F) << 14 | ((a >> 56) & 0x3F) << 20
//   | (ceil-log2(b & 0xFFF) << 32) >> 6 | bit 34
//   | (ceil-log2(b >> 32 & 0xFFF) << 32) >> 2 | ((c >> 32) & 0x3FFF) << 37
//   | ((c >> 56) & 0x3F) << 51 | bit 61
// (the ceil-log2 is the jal 0x1D49F8, -1 for 0, widened to u64 before the << 32),
// u32@out+0x38 = 0 and u32@out+0x3C = src. Meaning of the register unknown.
u32 obj_record_flush_build(std::span<u8> ram, u32 out, u32 src, u32 start, u32 sp);
// fn @ 0x233CE0(out, list, records, start, sp): one obj_record_flush_build per list entry. With
// n = u32@list: u32@out+4 = records and u32@out = n - 1 (the blez delay slot runs on both paths),
// then for i = 1..n-1 the flush of records + 0x40·(i - 1) from the chain u32@(list + 8i + 4).
// Then u32@out+8 = u32@(list+4) when u32@(list+8) != 0 else 0, u32@out+0xC = 1, and the return
// is the advanced records pointer (records + 0x40·(n-1), or records when the loop did not run).
u32 obj_record_list_build(std::span<u8> ram, u32 out, u32 list, u32 records, u32 start, u32 sp);
// fn @ 0x20C4E0(buf, head, start): builds a display list at buf with the ctl block on the
// original's stack (sp here): {buf, buf, 0} at ctl, an obj_push_record16_7000(ctl, 0, 0, 0) header,
// the obj_chain_flush_end walk, then 0x291CC0 and OR-ing ((cursor − buf) >> 4 − 1) — the record
// count less one — into u32@buf. Returns the walk's value.
u32 obj_chain_build(std::span<u8> ram, u32 buf, u32 head, u32 start, u32 sp);
// fn @ 0x20C570(buf, x, y): obj_chain_build with the last two arguments swapped — the chain is at
// y and the start value is x (rig_textures passes the texture block as y). Everything else is the
// byte-identical twin of 0x20C4E0.
u32 obj_chain_build_swap(std::span<u8> ram, u32 buf, u32 x, u32 y, u32 sp);
// fn @ 0x209260(head, start, buf): builds the list at buf twice — first {buf, buf, 0} at ctl (sp),
// the obj_chain_flush_end walk, an obj_push_record16_7000(ctl, 0, 0, 0) and 0x291CC0, then the
// 0x180470 GIF spin (0x1000a000, no memory writes, omitted here), then a full obj_chain_build at
// buf over the same ground. Returns the first walk's value.
u32 obj_chain_build_pair(std::span<u8> ram, u32 head, u32 start, u32 buf, u32 sp);
// fn @ 0x209300(buf, head, start): obj_chain_build_pair with the arguments permuted — the pair
// builder is called (head, start, buf). Returns its value.
u32 obj_chain_build_pair_to(std::span<u8> ram, u32 buf, u32 head, u32 start, u32 sp);
// fn @ 0x20E518(rec): build a display list per data block of the record rec. With n = u32@rec the
// block count, for i = 0..n−1: when the block size u32@(rec + 8i + 8) is nonzero, take the block
// head = rec + u32@(rec + 8i + 4) (record_block_checked), run the 0x180470 GIF spin (no writes,
// omitted), store the running value s2 at u32@(0x1B348D0 + 4i) + 0x238, and rebuild the list at
// +0x240 with obj_chain_build_pair_to(head, s2) — s2 starts at managed_buffer_base(5) and takes
// each build's return. Then u32@0x3579B0 = 0, and when flow_mode() != 9 flow_set_356c0c_1().
// Returns the last s2. sp is the ctl frame for the pair builders.
u32 flow_build_block_lists(std::span<u8> ram, u32 rec, u32 sp);
// fn @ 0x291EE8(ctl): closes the last record16 push. With p = u32@(ctl+0xC) (the a2 the last
// obj_push_record16 stored there) and cursor = u32@(ctl+0): n = (cursor − p) >> 3 (8-byte
// words), flag = (u32@p >> 26) & 3; a2 = n − 2, halved (logical) unless flag is 1; when flag
// is 2 the patch value is a2 itself, else d = u32@p >> 28 (0x10 when 0) and the patch value
// is ceil(a2/d) = (a2 + d − 1) / d (unsigned). Then u32@(ctl+0xC) = 0, the u64 at p gains
// the patch value, the words from the cursor up to the next 16-byte boundary are zeroed
// (cursor unchanged when already aligned) and u32@(ctl+0) takes the aligned cursor.
// Returns the low word of the patched u64 on the aligned path, 0 when words were zeroed.
// The interpreter's set32 on subu/sra/srl/addu is what the arithmetic mirrors. Meaning unknown.
u32 obj_record16_patch_last(std::span<u8> ram, u32 ctl);
// fn @ 0x269998(ctl, a1, a2, a3, f12, f13): append to a 2-entry list of stride-20 records whose
// count is u32@(ctl+8): nothing when count ≥ 2; else at e = ctl + 0x14·count write
// u16 ← a1 & 0xFFFF (+0xC), u32 ← a2 (+0x10), u32 ← a3 (+0x14), f32 ← f12 (+0x18), f32 ← f13
// (+0x1C) — the last three land in the next record's first words — and store count + 1. Returns
// count + 1 (0 on the full-list return). Field meanings unknown.
u32 obj_push_record20(std::span<u8> ram, u32 ctl, u32 a1, u32 a2, u32 a3, u32 f12, u32 f13);
// fn @ 0x291EB8(p, n): adds 4·n to the pointer at u32@(p+0) and returns its old value (a word
// cursor advance; meaning unknown).
u32 cursor_add_words(std::span<u8> ram, u32 p, u32 n);
// fn @ 0x1A4CD0(f): sets f+0x20C, f+0x210 and u32@0x356060 to the f32 1000.0 (0x447A0000) at
// the fighter reset (round_flow.md §7).
void flow_set_1000_triple(std::span<u8> ram, u32 f);
// fn @ 0x205CD0(i, v): u32@(0x1B213C0 + 4·i) = v — one entry of the buffer-pointer table
// (hud.md §2).
void buffer_table_set(std::span<u8> ram, u32 i, u32 v);
// fn @ 0x1FA710(a0..t2, f12): append a record to the queue at 0x3568FC (meaning unknown) —
// nothing when s32@0x3568FC ≥ 8 or u32@a0 ≥ 5. Else with base = buffer_table_get(0x64) (the
// jal 0x205CE8) and count = u32@0x3568FC, the entry at base + 0x28·count takes the seven
// words a0..t2 at +0x00..+0x18 and the float f12 at +0x1C, and 0x3568FC becomes count + 1.
void flow_push_record_3568fc(std::span<u8> ram, u32 a0, u32 a1, u32 a2, u32 a3, u32 t0, u32 t1,
                             u32 t2, u32 f);
// fn @ 0x1FA858(): the per-frame tick of the five fade records at 0x39AE40 (stride 0x14: id +0,
// state +4, counter +8, angle f32 +0xC, result f32 +0x10). When not paused it first bumps the
// frame counter u32@0x35792C and returns while that counter is below 300 (0x12C), so the loop
// only runs from frame 300 on. For each record s1 = 0..4 (state = s32 rec+4):
//   state 0: unless paused, counter −= 1; when the (re-read) counter <= 0 it starts: state 1,
//            counter 45, angle π (f32@0x35539C); v1 = the new state.
//   state 1: result = (cosf(angle) + 1) * 0.5 (the jal 0x297988) stored at +0x10; unless paused
//            angle += π/45 (f32@0x3553A0) and counter −= 1; when the counter <= 0 it ends:
//            result 1.0, state += 1; v1 = the state used for the gate below.
//   state >= 2 or negative: v1 = state (no field changes).
// Then when v1 > 0 it appends flow_push_record_3568fc(rec+0, 2, tbl+4, tbl+8, 0x0FFF0FF0, 256,
// 256, result) with tbl = 0x310210 + s1*0x10. Returns 1 on the early return, else 20.
u32 flow_39ae40_fade_tick(std::span<u8> ram);
// fn @ 0x221938(pa, pb, pc, f12): the distance of the point pc from the line through pa and
// pb (the caller's f12 is saved and restored, unused). On stack scratch: v0 = pa − pc,
// v1 = pb − pc, v2 = pb − pa (vec::sub4_to, the three jals 0x1D4D38), the fourth components
// set to 1.0, v3 = v0 × v1 (vec::cross_vu_to, the jal 0x1D4F58), and the return is the f32
// len3(v3) / len3(v2) (the two jals 0x1D4690, then div.s).
u32 flow_dist_point_line(std::span<u8> ram, u32 pa, u32 pb, u32 pc, u32 sp);
// fn @ 0x25B078(f, a2): resets the fighter's rig matrices (character_render.md: f+0xDD0 is
// bone 0's parent world matrix). With s1 = u32@(f+0xF0C): s1+0x16 = 0, s1+0x34 = 0,
// s1+0x18 = 0x12, the matrix at f+0xDD0 becomes the identity (the jal 0x1D59D8), s1+0x14 =
// a2 (the sh riding that jal's delay slot), and f+0xE00/f+0x14 take f32@f+0 while
// f+0xE08/f+0x1C take f32@f+8. Then the 0x12 slots k zero the u16 at u32@(s1+0x1C) + 2k and
// identity the 0x40-byte matrix at u32@(s1+0x20) + 0x40k (the jal 0x1D59D8 each round).
// Finally f+0xDB0/DB4/DB8 = 1.0 and s1+8 = s1+0xC = 0.
void fighter_reset_rig_matrices(std::span<u8> ram, u32 f, u32 a2);
// fn @ 0x25B280(): fighter_reset_rig_matrices on every fighter in play — the base is
// u32@0x2A9428 and the stride 0xF20 rides after each call (the entry branch lands on the
// count check, the jal 0x1B9DF8 re-read each round), with a1 = the index and a2 = 0.
// Part of the fighter-object setup (fighter_setup.md rec 1016).
void fighters_reset_rig_matrices(std::span<u8> ram);
// fn @ 0x25A080(f): the rig reset. Zeroes the float triples f+0x30/0x34/0x38 and
// f+0xE7C/0xE80/0xE84, runs fighter_clear_root_push (the jal 0x255E08, with s1 = u32 f+0xF0C
// read in its delay slot), then f+0xDC0 = 0 and on the rig block s1: s1+0x38/0x3C = 0,
// s1+0x40/0x44/0x5C = 0.0, s1+0x4C = 1.0, and the 23 stride-0x10 records at u32 s1+0x2C and
// again at u32 s1+0x30 each become [0, 0, 0, 1.0] (identity-quaternion shape; meaning
// unknown).
void fighter_reset_rig_quaternions(std::span<u8> ram, u32 f);
// fn @ 0x205CE8(i): returns u32@(0x1B213C0 + 4·i) — one entry of the buffer-pointer table
// (hud.md §2).
u32 buffer_table_get(ByteSpan ram, u32 i);
// fn @ 0x20CAB8(i): returns u32@(0x1B33B08 + 8·i) — one word of the 8-byte-entry table there
// (fighter_setup.md §1; juggle_walls.md §5.7b).
u32 flow_get_1b33b08(ByteSpan ram, u32 i);
// fn @ 0x214308(i): returns u32@(0x1B3D7A8 + 4·i) — one entry of the table there (meaning
// unknown).
u32 flow_get_1b3d7a8(ByteSpan ram, u32 i);
// fn @ 0x215510(i, v): u32@(0x1CC9420 + 4·i) = v — one entry of the table in the camera block
// area (camera.md §2; meaning unknown).
void flow_set_1cc9420(std::span<u8> ram, u32 i, u32 v);

// fn @ 0x2154F0(i): 1 when u32@(0x1CC9420 + 4·i) is non-zero, else 0 (the camera block table).
u32 flow_test_1cc9420(ByteSpan ram, u32 i);

// fn @ 0x214340(a): stores the 8 KiB page numbers (x >> 13) of a and a + 0x1A4000, a + 0x118000,
// a + 0x230000, a + 0x234000 to the five words at 0x1B3D7A8..0x1B3D7B8 (high-RAM block; meaning
// unknown).
void flow_set_1b3d7a8_pages(std::span<u8> ram, u32 a);
// fn @ 0x214428 / 0x2144C8: flow_set_1b3d7a8_pages(0) (the jal 0x214340 with a0 = 0), then
// u32@0x1B3D7D0 = 0x11B, u32@0x1B3D7D8 = d8 and u32@0x1B3D7DC = dc — 0x214428 passes
// 0x11B/0x1A7, 0x2144C8 passes 0x1DB/0x1FB (the siblings 0x2143A0/0x214460/0x214508 write
// more words of the same block; meaning of these words unknown).
void flow_init_1b3d7a8_3(std::span<u8> ram, u32 d8, u32 dc);
// fn @ 0x214508: flow_set_1b3d7a8_pages(0) (the jal 0x214340 with a0 = 0), then
// u32@0x1B3D7D0 = u32@0x1B3D7D8 = 0x1DB, u32@0x1B3D7DC = 0x1FB and u32@0x1B3D7E4 = 0x11B.
void flow_init_1b3d7a8_e4(std::span<u8> ram);
// fn @ 0x214460: flow_set_1b3d7a8_pages(0) (the jal 0x214340 with a0 = 0), then the loop writes
// 0x11B to u32@0x1B3D7C4 and u32@0x1B3D7C8, and u32@0x1B3D7D0 = u32@0x1B3D7D8 = 0x11B and
// u32@0x1B3D7DC = 0x13B.
void flow_init_1b3d7a8_c4(std::span<u8> ram);
// fn @ 0x2143A0: flow_set_1b3d7a8_pages(0) (the jal 0x214340 with a0 = 0), then
// u32@0x1B3D7BC = 0x11B, u32@0x1B3D7C0 = 0x15B, u32@0x1B3D7DC = 0x1FB, and 0x1DB to
// u32@0x1B3D7C4..0x1B3D7D8 (the loop covers the first two) and to u32@0x1B3D7E0.
void flow_init_1b3d7a8_14(std::span<u8> ram);

// fn @ 0x2215C0(p, out, sp): project the vector at p through camera slot 0 — with
// m = camera_slot_80_ptr(0) (the jal 0x216670(0)), scratch = p · m (the jal 0x1D5750,
// at sp+0), then scratch · (1/w) (the jal 0x1D4DF8 at sp+0x10, w = scratch's 4th word).
// out+0 = int(scratch[0]) − 0x6C0, out+4 = int(scratch[1]) − 0x720, out+8 = the
// cvt.w.s bits of scratch[2] (the truncated integer, stored as a float word),
// out+0xC = 0; int() is the truncating cvt.w.s (ee::to_int). `sp` is the port's stack
// frame (0x50 bytes); the two 16-byte scratch slots sit at sp+0 and sp+0x10.
void flow_project_2215c0(std::span<u8> ram, u32 p, u32 out, u32 sp);

// fn @ 0x1B1AC0(p) as f32 bits: one Lorenz-style integration step of the three floats at
// p+0x48/+0x4C/+0x50 (x, y, z). With dt = f32@0x354F68 and beta = f32@0x354F6C, in this
// order: x += (y − x)·10·dt; y += (x·(28 − z) − y)·dt; z += (x·y − z·beta)·dt (the
// immediates are 10.0 and 28.0 — the Lorenz system's sigma and rho, beta = 8/3 in the
// captures). Returns f0 = (x′ + 40)/80 — not dead: the caller 0x1B1B50 uses that f0
// (without reloading it) for its history write, so the leaf must return it.
u32 flow_lorenz_step(std::span<u8> ram, u32 p);

// fn @ 0x1B1B50(p): the per-frame tick of a Lorenz oscillator with a 0x400-entry float
// history ring at p+0x5C. First p+4 += 1 always. With n = s32 p+0x40: n = 0 writes 0.0f to the
// ring; n > 0 runs n flow_lorenz_step() and writes its last f0; n < 0 with m = −n writes to the
// ring at p+4 mod m == 0 a step (p+0x58 = p+0x54 first, then p+0x54 = the step's f0 = the ring
// value), else the interpolation f3 + (f3 − f p+0x58)·(rem/m) with f3 = f p+0x54, which the
// bnel delay slot loads before the jump. The ring index p+0x44 then wraps at 0x400 and is the
// return value.
u32 flow_lorenz_history_tick(std::span<u8> ram, u32 p);

// fn @ 0x1B20B0(): ticks the three 0x1060-byte Lorenz records at 0x3580F0 + 0x1060·i: each one
// gets flow_lorenz_history_tick when its first word is non-zero. Returns 0.
u32 flow_tick_lorenz_records(std::span<u8> ram);

// fn @ 0x21CC70(x, y, z) as f32 bits: with k1 = f32@0x35573C and k2 = f32@0x355740, returns
// y + (z - y) * 0.5 * (1 - sinf(x * k1 + k2)) — a sine-driven blend of y and z (sinf = 1
// gives y, 0 the midpoint, -1 gives z). The 0.5 multiply is the jal's delay slot, so it uses
// the 0.5 loaded before the call, not the sinf result (sinf = sdk::sinf, the jal 0x297B30).
u32 flow_sin_lerp(ByteSpan ram, u32 x, u32 y, u32 z);

// fn @ 0x1E9C30(p): splits the frame count s32@p into the HUD time of hud.md §5's
// "%02d:%02d:%02d": minutes = n/60/60 at u32@(p+4), seconds = (n/60)%60 at u32@(p+8) and
// hundredths of a second = (n%60)*100/60 at u32@(p+0xC) (all divisions truncating toward zero).
// When the minutes reach 100 the three become 99, 59 and 99.
void flow_frames_to_time(std::span<u8> ram, u32 p);

// fn @ 0x215528(i): u32@(0x1CC9060 + 4·i) = 1 (meaning unknown; the return value is unused).
void flow_set_1cc9060_1(std::span<u8> ram, u32 i);
// fn @ 0x216640(slot): the slot matrix address, 0x1CC96B0 + 0x150·slot (camera.md §1).
u32 camera_slot_ptr(u32 slot);
// fn @ 0x216658(slot): the slot focal-length address, 0x1CC96F0 + 0x150·slot = slot_ptr + 0x40
// (camera.md §1: the focal length in pixels).
u32 camera_slot_focal_ptr(u32 slot);
// fn @ 0x216670(slot): 0x1CC9730 + 0x150·slot = slot_ptr + 0x80 (camera.md §1; meaning unknown).
u32 camera_slot_80_ptr(u32 slot);
// fn @ 0x209178(p): builds a 0x80-byte view record from the three pointers of the table at
// 0x1B21770 (next to the buffer-pointer table, hud.md §2). Zeroes p..p+0x3F and p+0x40..p+0x7F
// (the two jal 0x1D61A8), then for i = 0, 1, 2 copies the 16 bytes at u32@0x1B21774 + 16i to
// p + 16i and the 16 bytes at u32@0x1B21778 + 16i to p + 0x40 + 16i (lq/sq, so every address
// is read and written at & ~15; the two table words are re-read on every pass), transposes the
// 4x4 at p in place (the jal 0x1D58A8 — row 3 stayed zero, so column 3 of the result is zero),
// and copies the 16 bytes at u32@0x1B21780 to p + 0x70. The original leaves that last quad in
// v0; its caller 0x180498 ignores it and transposes the record again into its own block.
void view_record_build(std::span<u8> ram, u32 p);
// fn @ 0x216688(i): the working block's result float, f32@(0x1CC9620 + 0x150·i + 0x70)
// (camera.md §1: the view builder's result float, written at 0x1CC9690 for i = 0).
u32 camera_result_float(ByteSpan ram, u32 i);
// fn @ 0x216768(i): f32@(0x1CC9620 + 0x150·i + 0x34) — the working block's +0x34 float, copied
// from +0x64 by the view builder (camera.md §1; meaning unknown).
u32 flow_get_1cc9620_34(ByteSpan ram, u32 i);
// fn @ 0x2167A8(pa, pb, w, f12 = f): copies the 16-byte quads *pa → 0x1CC9660 and *pb →
// 0x1CC9670 (lq/sq, so the sources are read at & ~15), then sets u32@0x1CC9680 = w and
// f32@0x1CC9684 = f (camera block; meaning unknown).
void flow_set_1cc9660_pair_word_f(std::span<u8> ram, u32 pa, u32 pb, u32 w, u32 f);
// fn @ 0x216788(i): f32@(0x1CC9620 + 0x150·i + 0x64) — the working block's +0x64 float, the one
// the view builder copies to +0x34 (camera.md §1; meaning unknown).
u32 flow_get_1cc9620_64(ByteSpan ram, u32 i);
// fn @ 0x2166C0(dst, i): copies the 16 bytes at (0x1CC9630 + 0x150·i) & ~15 to dst & ~15 —
// the working block's +0x10 float4 (camera.md §1: the position) of slot i.
void camera_slot_10_copy(std::span<u8> ram, u32 dst, u32 i);
// fn @ 0x2166E0(dst, i): copies the 16 bytes at (0x1CC9660 + 0x150·i) & ~15 to dst & ~15 —
// the working block's +0x40 float4 (camera.md §1: the position source copied to +0x10).
void camera_slot_660_copy(std::span<u8> ram, u32 dst, u32 i);
// fn @ 0x216718(dst, i): copies the 16 bytes at (0x1CC9640 + 0x150·i) & ~15 to dst & ~15 —
// the working block's +0x20 float4 (camera.md §1: the target).
void camera_slot_640_copy(std::span<u8> ram, u32 dst, u32 i);
// fn @ 0x216738(dst, i): copies the 16 bytes at (0x1CC9670 + 0x150·i) & ~15 to dst & ~15 —
// the working block's +0x50 float4 (camera.md §1: the target source).
void camera_slot_670_copy(std::span<u8> ram, u32 dst, u32 i);
// fn @ 0x217000(p, q, f): copies the 16 bytes at p & ~15 to 0x1CC98C0, the 16 bytes at
// q & ~15 to 0x1CC98D0 and the f32 f to 0x1CC98E0 — the copy-in for the camera block's
// flow_copy_1cc98c0/flow_copy_1cc98d0 pair (camera.md §1).
void flow_set_1cc98c0_quads_f(std::span<u8> ram, u32 p, u32 q, u32 f);
// fn @ 0x21D528(_, dst, f, bone): copies the 16-byte world position of the fighter's bone —
// the quad at skel + 0x90·bone + 0x70, skel = u32@(u32@(f+0xF08) + 0x18C) — to dst & ~15
// (the translation row of the bone's world matrix, character_render.md). First arg unused.
void bone_world_pos_copy(std::span<u8> ram, u32 dst, u32 f, u32 bone);
// fn @ 0x224120(v): v when v < 0x280 (signed), else 0 (meaning unknown).
u32 pass_lt_280(u32 v);
// fn @ 0x236D98(p, v): when u32@(p+0x14) is zero, stores the 8 bytes of v at p+0x18 (the hook
// passes a u32, so the high word is 0) and sets u32@(p+0x14) = 1; always returns 1
// (meaning unknown).
u32 set_if_unset_14(std::span<u8> ram, u32 p, u32 v);
// fn @ 0x236CD8(T): walks a nested block list and tags each entry object. With N =
// s32(lw T+0xC): N ≤ 0 returns N. From block = T+0x60, N rounds: each of the
// s32(lw block+0xC) entries at block+0x10 + 0x10·j feeds lw(entry+8) to the jal 0x236D98
// (set_if_unset_14 with the tag 0x0003180B); then the chain a0 = lw(block+8) is walked
// s32(lw block+0) times as a0 = a0 + 16·lw(a0+4) + 0x30 and the final a0 is the next
// block. Returns 0. Meaning of the arena and the tag unknown.
u32 flow_tag_entries_3180b(std::span<u8> ram, u32 T);
// fn @ 0x244F98(a): three passes over the float at +0x58 (meaning unknown). With
// n = s32(lw a+0x1C) and base = lw(a+0x24): zero +0x58 of the n records at base + 0x60·i;
// then with m = s32(lw a+0x28) and list = lw(a+0x2C), for each of the m entries the float
// at lw(a+4)+8 is added to the +0x58 float of the two objects at list + 0x10·j + 0 and +4;
// finally the n records take 0.5f / (that float). The return is loop residue.
void flow_recip_58_after_adds(std::span<u8> ram, u32 a);
// Hook for the round-close state handler (the jalr at 0x269470).
struct RoundCloseHooks {
    u32 (*call)(std::span<u8> ram, u32 addr, const u32* args, u32 n);
};
// fn @ 0x2693F0(p0, p1): the frame-spine closing (frame_spine.md). Does nothing unless the
// round object R = 0x2DFBB8 has its current state record u32@(R+4) equal to R+0x8C or
// R+0xCC. Otherwise, with O = u32@R: builds the stack record {u16 4, u16 0x10, u32 0x30}
// at the frame scratch sp (the jal 0x267498, store_u16_u32_u16), computes
// slot = add_scale64_mod_slot(O) (the jal 0x267730) and calls the state handler
// u32@(O+0x24) — the jalr — with (O + s16@(O+0x20), slot, sp); then half_float_record_fill
// (the jal 0x26A9C0) fills both fighters from that record. The return is residue.
void flow_round_close_2693f0(std::span<u8> ram, u32 p0, u32 p1, u32 sp,
                             const RoundCloseHooks& h);
// fn @ 0x269248(p0, p1): the frame-spine round message (frame_spine.md §4). Does nothing unless
// the round object's current state record u32@(0x2DFBB8+4) equals 0x2DFBB8+0x60. Otherwise:
// builds the stack record {u16 4, u16 0x10, u32 0x30} at the frame scratch sp (the jal 0x267498,
// store_u16_u32_u16), fills both fighters' 0x14-byte records there with round_message_record_fill
// (the jal 0x26A8C8 pair), and calls the state handler u32@(O+0x1C) — the jalr — with
// (O + s16@(O+0x18), add_scale64_mod_slot(O) (the jal 0x267730), sp), where O = u32@0x2DFBB8 is
// re-read after the fills. The return is residue.
void flow_round_message(std::span<u8> ram, u32 p0, u32 p1, u32 sp, const RoundCloseHooks& h);
// fn @ 0x183F18(a0): two passes (a3 = 0, 1). Each pass zeroes halfword a0+0xECC+2·a3, word
// a0+0xEC4+4·a3 and halfword a0+0xED0+2·a3, then writes (0, 0, 0, 1.0f) over 15 records of
// 16 bytes at [[a0+0xF08]+0x1B4] + (15·a3 + k)·16 for k = 14 down to 0 (the pointers are
// re-read before every store, as the original reloads them), and finally stores −1.0f at
// 0x1D42AC0+4·a3+8·i, −1 at 0x1D42AD0+4·a3+8·i and −1 at 0x1D42AE0+4·a3+8·i with
// i = s16(a0+0x3C) re-read each time. So 30 records and both words of each global slot end
// set. v0 = 0x1D42AD4 + 8·i. Meaning unknown (the arrays at 0x1D42AC0 are indexed by the
// s16 at a0+0x3C).
u32 flow_clear_30_records(std::span<u8> ram, u32 a0);
// fn @ 0x2162A8(angle, out): writes the 0x40-byte rotation matrix for a u16 angle. With
// a = u16(angle): values <= 0x7FFF become float(a) and larger ones the sign-extended 16-bit
// value float(a - 0x10000), each multiplied by its own scale global — 0x355510 / 0x355514 for
// the sine and 0x355518 / 0x35551C for the cosine. Then s = sdk::sinf (the jal 0x297B30) and
// c = sdk::cosf (the jal 0x297988), and out holds the rows (c, s, 0, 0), (−s, c, 0, 0),
// (0, 0, 1, 0), (0, 0, 0, 1). The game's scales keep the argument inside sdk::sinf's bit-exact
// band (|x| <= 201.06, sdk/trig.h); the diff test seeds scales that respect it.
void flow_angle16_rot_matrix(std::span<u8> ram, u32 angle, u32 out);
// fn @ 0x1A0A10(f): the reaction start frame (transitions.md §6, move_setup_step.md). With
// c = u16@(f+0x324) & 0x3C00: c = 0x400 returns s16@(f+0x322); c ≠ 0x800 returns 0; else with
// s = u16@(f+0x326) and lo = s & 0xFF it returns, in bit order, s16@(f+0x322) + lo when s has
// 0x1000, s16@(f+0x322) − lo with 0x2000, s16@(f+0x322) + (u16@(f+0x9C) − u16@(f+0x94)) + lo
// with 0x4000, that difference − lo with 0x8000 and lo when it has none — each s16 sum taken
// as the original does, through the sll/sra pair.
s32 flow_reaction_start_frame(std::span<u8> ram, u32 f);
// fn @ 0x1A4278(f): the thunk, exactly flow_reaction_start_frame (the jal 0x1A0A10).
s32 flow_reaction_start_frame_thunk(std::span<u8> ram, u32 f);
// fn @ 0x26F468(a0, a1): stores a0 to u32@0x2E0F60 and a1 to u32@0x2E0F64, finds the first
// entry with u32@(entry+0x54) == 7 in a1's list (the jal 0x2358F8, obj_find_by_54), tags
// that entry's arena (the jal 0x236CD8, flow_tag_entries_3180b) and returns
// slot_1c_eq3(0x6B) (the jal 0x201A88). Meaning of the globals unknown.
u32 flow_set_2e0f60_pair_tag_54_7(std::span<u8> ram, u32 a0, u32 a1);
// fn @ 0x2515B8(p): zeroes u32@(p+0/4/8) and sets f32@(p+0xC) = 1.0 (meaning unknown).
void zero3_set_one_f(std::span<u8> ram, u32 p);
// fn @ 0x226DE0(i): the address 0x31CC00 + 0x28·i — one entry of the 40-byte table there
// (meaning unknown).
u32 flow_addr_31cc00(u32 i);
// fn @ 0x226E10(i, j): the address 0x31D1E4 + 0x14·i + 8·j — an 8-byte field of the 0x14-byte
// entry i of the table at 0x31D1E4 (meaning unknown).
u32 flow_addr_31d1e4(u32 i, u32 j);
// fn @ 0x2240B8(ignored, i, j): a random pick from one of the tables behind the 0x31D1E4 entries.
// With idx = i when (s32)i < 7, else u32@(u32@0x1CCA8D0 + 0x10) (the jal 0x226E10 picks the entry
// 0x31D1E4 + 0x14·idx + 8·(j ≠ 0), whose +0 is a count and +4 a u16 table), r = sdk::rand_lcg()
// (the jal 0x2A2538) and the result is the u16 at table + ((count · (r & 0xFF)) >> 8) · 2 — the
// random byte scaled into the table. Meaning unknown.
u32 flow_rand_u16_pick(std::span<u8> ram, u32 i, u32 j);
// fn @ 0x225108(a0): 1 when a0 is 0, 1 or 3, else 0 (the compares are signed). The a0 == 0 path
// reads flow_mode() (u32@0x357D38): 1 directly when it is 6, else flow_mode() is read a second
// time, ignored, and 1 is returned — the getter is pure, so only the value matters. Meaning
// unknown (callers 0x224758/0x224A48 not yet ported).
u32 flow_eq_0_1_3(ByteSpan ram, u32 a0);
// fn @ 0x224038(ignored, group): a random u16 from the fixed table at 0x31B6D0 — with
// row = group when (s32)group < 7, else u32@(u32@0x1CCA8D0 + 0x10) (as flow_rand_u16_pick),
// and pick = (sdk::rand_lcg() & 0xFF) >> 6 (0..3), returns u16@(0x31B6D0 + row·12 + pick·2).
// Meaning unknown.
u32 flow_rand_u16_row(std::span<u8> ram, u32 group);
// fn @ 0x249E08(p, f): sets word 1 of the quad at (p + 0x40) & ~15 to f; the other three
// words are read and written back unchanged (meaning unknown).
void quad40_set_word1_f(std::span<u8> ram, u32 p, u32 f);
// fn @ 0x251088(i): u32@(0x1D40E80 + 4·i) for i < 3, u32@0x1D40E80 for i ≥ 3 (meaning unknown).
u32 flow_get_1d40e80(ByteSpan ram, u32 i);
// fn @ 0x2510A8(p, i): with i clamped as in 0x251088, stores p into u32@(0x1D40E80 + 4·i) when
// p < the uncached (| 0x20000000) form of 0x1CF6E80 / 0x1D00E80 / 0x1D40E80 for i = 0 / 1 / 2.
// Nothing otherwise.
void flow_set_1d40e80_if_lt(std::span<u8> ram, u32 p, u32 i);
// fn @ 0x253FD0(side): the scene transform matrix of the fighter on that side —
// u32@(u32@(0x2A9420 + 4·side) + 0xF10) + 0x1010 (requirements.md: the matrix fn 0x255B38
// transforms world vectors with).
u32 scene_transform_addr(ByteSpan ram, u32 side);
// fn @ 0x1B0CB0(f): copies the 16 bytes at (f+0xE00) & ~15 to (f+0x630) & ~15 and sets
// f32@(f+0x674/678/67C) = f32@(f+0x0/4/8) — the position copy of the round reset
// (round_flow.md step 9).
void fighter_copy_e00_630_pos_674(std::span<u8> ram, u32 f);
// fn @ 0x1B0CD8(f): f+0x640 = (f+0xE00) − (f+0x630) as four floats (the movement delta:
// the new position minus the copy made last reset), then 0x1B0CB0(f) (the position copy).
void fighter_pos_delta_640(std::span<u8> ram, u32 f);
// fn @ 0x1BF2F0(f): f32@(f+0x538/53C/540) = f32@(f+0xE00/04/08) — the position copy of the
// round reset (round_flow.md step 6: f+0x538..540 = position).
void copy_e00_to_538(std::span<u8> ram, u32 f);
// fn @ 0x1BF2A8(f): f+0x534 = 100.0f; the eight 16-byte points at f+0x4B4..0x533 each take the
// three position floats f+0xE00/04/08; 0x35784C = 0 (round_flow.md).
void copy_e00_to_4b4_points(std::span<u8> ram, u32 f);
// fn @ 0x199D88(f): round reset step 6 (round_flow.md) — f32 f+0x650/654/658 = 0 and
// f+0x6B0/6B4/6B8 = 0; the 16 bytes at f+0xE00 go to f+0x630..63F and to each of the six
// 16-byte slots at f+0x5B0..62F; then copy_e00_to_4b4_points and copy_e00_to_538.
void fighter_reset_e00_copies(std::span<u8> ram, u32 f);
// fn @ 0x1EE4F0(o, i): u32@(o+8) when u8@(o+0x11) == 1, else u32@(o + 4·i + 0x40) (meaning
// unknown).
u32 obj_word_by_index_or_8(ByteSpan ram, u32 o, u32 i);
// fn @ 0x1EE4C8(o): o + u16@(o+0xC) + u32@(o+8) when u32@(o+4) != 0, else 0 (a loader record's
// data address when the record is valid; meaning unknown).
u32 obj_addr_if_4_set(ByteSpan ram, u32 o);
// fn @ 0x1EE460(o, i): the same record family — 0 when u8@(o+0x11) < i + 1, else o + u16@(o+0xC)
// plus the sum of the first i u32 words at o+0x40. The sum is skipped when u8@(o+0x11) == 1 or
// i <= 0; the loop's blez reads the whole 64-bit register, so i is a 32-bit count as the callers
// leave it. Meaning unknown.
u32 obj_addr_sum_if_11_gt_i(ByteSpan ram, u32 o, u32 i);
// fn @ 0x1EE2D0(o, i): 0 when u16@(o+6) <= i (as s32). Else walk i u32 words — a = the address
// (o + 0x8F) & ~0x7F when u8@(o+5) != 0, else (o + 0x1F) & ~0xF, and i <= 0 just returns it;
// otherwise i times: a += u32@a. The returned address (meaning unknown; the same record family).
u32 obj_addr_walk_if_6_gt_i(ByteSpan ram, u32 o, u32 i);
// fn @ 0x20C958(x, dst, cap): collect from the block list at u32@(x+0x68) + 0xC — blocks chain
// through u32@blk+4, each holds u32@blk entries of 8 bytes {u32 kind, u32 payload} at blk+8 —
// the payloads of the kind-3 entries: up to cap (signed) non-zero payloads go to dst (stride 4,
// the count returned). Walking continues after the cap is reached; zero payloads are skipped.
// Meaning of the list (fighter+0x68 is the opponent pointer) unknown.
u32 obj_collect_type3_68(std::span<u8> ram, u32 x, u32 dst, u32 cap);
// fn @ 0x20C6A8(o): resolves o's seven self-relative pointers at +0x34, +0x3C, +0x44, +0x4C,
// +0x54, +0x5C and +0x64 in place — each nonzero field f becomes o + f, zero fields stay 0
// (the addu + movz pair). Returns the resolved +0x64 field (the last temporary left in v0).
u32 obj_resolve_self_rel_34_64(std::span<u8> ram, u32 o);
// fn @ 0x20E3E8(arr, byte): for each i < the s32 count u32@(arr+0x80), take the entry
// u32@(arr+0x40+4·i); skip zero entries and entries whose rig u32@(entry+0xF0C) has
// u16@+0x18 == 0; else store byte into u8@(b + 0xA6 + 0xC0·k) for k = 0..n-1, from the store
// base b = u32@(arr + 4·i) of the arr+0x00 array (n, the entry pointer and the count are
// re-read from memory each round — the stores may alias them). Meaning unknown. The original
// leaves v0 untouched when the count is not positive.
void obj_set_byte_in_rig_slots(std::span<u8> ram, u32 arr, u32 byte);
// fn @ 0x20E168(dst): copies the stage rig list of the block 0x1B348E0 (the jal 0x20F908,
// fighter_setup.md): count = u32@block goes to dst+0x80 (dst+0x84 = 0 always), and for each
// i < count the word at the pointer u32@(u32@(block+0x10) + 4·i) is copied to u32@(dst + 4·i)
// while u32@(dst+0x40+4·i) is cleared — the count is re-read from dst+0x80 each round. Then
// obj_set_byte_in_rig_slots(dst, u32@0x3569DC) (a no-op here, the rig array just being zeroed).
void obj_load_rig_list(std::span<u8> ram, u32 dst);
// fn @ 0x20E1E8(dst, v): appends v to the rig list's parallel array — while the count u32@dst+0x84 is
// below the capacity u32@dst+0x80, v goes to u32@dst+0x40+4·count and the count grows by one.
void rig_list_append(std::span<u8> ram, u32 dst, u32 v);
// fn @ 0x201A88(i): 1 when u32@(0x2C1148 + 0x54·i + 0x1C) == 3 — a state word of the resource
// slot i (menus.md §4 slot table; the meaning of the value 3 is unknown).
u32 slot_1c_eq3(ByteSpan ram, u32 i);
// fn @ 0x201B68(i): for slot 0x2C1148 + 0x54·i (menus.md §4): 1 when u32@+0x48 == 0 and
// u32@+0x1C is 3 or 4, else 0 (field meanings unknown).
u32 slot_48_zero_1c_in_3_4(ByteSpan ram, u32 i);
// fn @ 0x201BA0(): 1 when all 120 resource slots pass slot_48_zero_1c_in_3_4, else 0 — the
// first slot that fails stops the scan (inferred: "all resources loaded").
u32 slots_all_48_zero_1c_in_3_4(ByteSpan ram);
// fn @ 0x26D640(): slot_1c_eq3(107) — slot 107 (a 432×32 strip set, menus.md §4) has state 3.
u32 slot_107_eq3(ByteSpan ram);
// fn @ 0x201E38(i, a1, a2): for slot 0x2C1148 + 0x54·i (menus.md §4) sets u32@+0x1C = 3,
// u32@+0x10 = a1, u32@+0x30 = a2 and u32@+0x20 = 3 (field meanings unknown).
void slot_set_10_30_and_1c_20_3(std::span<u8> ram, u32 i, u32 a1, u32 a2);
// fn @ 0x20ABE0(o, list): o's key at +0x58 picks an entry of list's array (count s32@+0x50,
// base u32@+0x54, stride 0x70): the address of the first entry whose u32+0x60 equals the key, or
// 0 when the key is -1, the count is not positive, or nothing matches. Stored back at o+0x58.
void obj_list_find_60_set_58(std::span<u8> ram, u32 o, u32 list);
// fn @ 0x20ACD0(count, items, list, out): for each of the count stride-0x60 items at
// items, run obj_list_find_60_set_58(item, list) (the jal 0x20ABE0), and when the item
// resolved (u32@(item+0x58) ≠ 0) and s16@(item+0x48) ≠ −1, append the 8-byte record
// {item, u16 0} at the cursor lw(out) and advance the cursor by 8. Nothing when
// count ≤ 0; the return is undefined.
void obj_list_60_collect_8(std::span<u8> ram, u32 count, u32 items, u32 list, u32 out);
// fn @ 0x20AD70(count, items, list): for each of the count stride-0x80 items at items, run
// obj_list_find_60_set_58(item, list) and, when the item resolves (lw(item+0x58) ≠ 0) and
// s16@(item+0x48) ≠ −1, add obj_collect_type3_68(lw(item+0x58), lw(item+0x70) + 0x40, 3) to
// the running total. Returns the total (0 when count ≤ 0). Field meanings unknown.
u32 obj_list_items_collect_type3(std::span<u8> ram, u32 count, u32 items, u32 list);
// fn @ 0x220560(which, index): with kind = u32@(0x31A1E8 + 16·index + 8), when kind < 4 store
// index into the kind-th slot of table `which`: table 0 at 0x1CC9A28, table 1 at 0x1CC9A38
// (+0x10 past the first), and which = 2 stores into both. Nothing when which < 0 or kind ≥ 4.
// The return is the written slot's base (1 when kind ≥ 4, the caller's v0 when which < 0); the
// only reachable caller ignores it. Meaning of the two tables unknown.
void record_kind_slot_set(std::span<u8> ram, u32 which, u32 index);
// fn @ 0x236848(nodes, list) -> u32: walks the two parallel chains starting at nodes+0x60 and
// list+0x60 for lw(nodes+0xC) iterations. Per iteration, with cnt = lw(node): store list+0x10
// at node+4, set node = lw(node+8), list' = lw(list) and p = lw(list+8), then advance node cnt
// times by (lw(node+4) << 4) + 0x30 and p by (lw(p+4) << 4) + 0x30 list' times; the next
// iteration runs with list = p. Returns the last stride added (list+0x10 when neither walk
// ran; the caller's v0 when the count is not positive) — callers chain it into the next call.
// Meaning unknown.
u32 flow_walk_link_236848(std::span<u8> ram, u32 nodes, u32 list);
// fn @ 0x20E100(dst, src): copies a count-prefixed record list — u32@dst = u32@src (the count)
// and then count * 0x50 bytes from src+0x10 to dst+0x10, five 16-byte lq/sq pairs per record.
// A count of 0 copies nothing (the first beq sees src+0x10 == the end pointer). The caller
// 0x20A228 uses it for the 0x50-byte wall segment records of juggle_walls.md §5.
void obj_list_copy_50(std::span<u8> ram, u32 dst, u32 src);
// fn @ 0x20AAC0(a): for each 8-byte entry {u32 obj, s16 v} from a+4 while the entry address is
// not u32@a: writes 3 to u8@(obj+0x5D) and writes (v == 1) to the u8 at
// (u32@(u32@(obj+0x58)+0x6C))+0x1D. Meaning unknown (a record/ghost list, fighter_setup.md).
void obj_list_set_5d_1d(std::span<u8> ram, u32 a);
// fn @ 0x20AEC8(): rebuilds a record list. With s1 = u32@0x2C6E88 (the first jal's delay slot runs
// on the lui's v0, not on fn 0x20CAB8's result) and s0 = s2 = flow_get_1b33b08(2) — fn 0x2062E0's
// call happens but its address is captured too early to be used — and nothing at all when any of
// the three is 0: it empties the list (u32@s0 = s0 + 4), collects the stride-0x60 items of
// the two tables s1+0x34/0x38 and s1+0x3C/0x40 into it (the jals 0x20ACD0 and 0x20AE10, whose
// results are dropped), sorts it with sort_records_by_48 and finishes with obj_list_set_5d_1d.
void obj_list_collect_sort_apply(std::span<u8> ram);
// fn @ 0x20E7D8(o, on): sets (on ≠ 0) or clears (on = 0) bit 0x80 of u32@(o+0x50) (meaning
// unknown).
void obj_50_bit7_set(std::span<u8> ram, u32 o, u32 on);
// fn @ 0x20E808(o, on): sets (on ≠ 0) or clears (on = 0) bit 0x800 of u32@(o+0x50) (meaning
// unknown).
void obj_50_bit11_set(std::span<u8> ram, u32 o, u32 on);
// fn @ 0x20E838(o, on): sets (on ≠ 0) or clears (on = 0) bit 0x2 of u32@(o+0x50) (meaning
// unknown).
void obj_50_bit1_set(std::span<u8> ram, u32 o, u32 on);
// fn @ 0x20E868(o, on, f12, f13): sets (on ≠ 0) or clears (on = 0) bit 0x100 of u32@(o+0x50)
// and stores the float bits f12 at o+0x54 and f13 at o+0x58 (meaning unknown).
void obj_50_bit8_set_f2(std::span<u8> ram, u32 o, u32 on, u32 f12, u32 f13);
// fn @ 0x20E8A0(o, on, f12, f13): sets (on ≠ 0) or clears (on = 0) bit 0x200 of u32@(o+0x50)
// and stores the float bits f12 at o+0x5C and f13 at o+0x60 (meaning unknown).
void obj_50_bit9_set_f2(std::span<u8> ram, u32 o, u32 on, u32 f12, u32 f13);
// fn @ 0x20E918(o, on, f12, f13): sets (on ≠ 0) or clears (on = 0) bit 0x20 of u32@(o+0x50)
// and stores the float bits f12 at o+0x74 and f13 at o+0x78 (meaning unknown).
void obj_50_bit5_set_f2(std::span<u8> ram, u32 o, u32 on, u32 f12, u32 f13);
// fn @ 0x20E8D8(o, on, f12..f15): sets (on ≠ 0) or clears (on = 0) bit 0x10 of u32@(o+0x50)
// and stores the float bits f12..f15 at o+0x64..o+0x70 (meaning unknown).
void obj_50_bit4_set_f4(std::span<u8> ram, u32 o, u32 on, u32 f12, u32 f13, u32 f14, u32 f15);
// fn @ 0x23A2A8(o): zeroes the 32 bytes at u32@(u32@(o+0x34)+0x14) + 0x840 .. +0x85F
// (meaning unknown).
void obj_clear_32_at_840(std::span<u8> ram, u32 o);
// fn @ 0x23A2E0(sp): the main-loop handler 0 walk (main_loop.md). With s3 = block_645240_ptr()
// and n = u32@s3: sum a2 = Σ i < n of (u32@(u32@(s3 + 8i + 4)) - 1); when a2 >= 0xCF (unsigned)
// return 0. Else the obj_clear_32_at_840(s3) clear, and for s1 = 0..n-1 (re-reading u32@s3 each
// step): the obj_record_list_build at out = 0x1CDAFA0 + 0x10·s1, list = u32@(s3 + 8·s1 + 4)
// (read in the jal 0x2142D0's delay slot), records = the previous return (0x1CDB210 first) and
// start = managed_buffer_base(9); a zero return stops it. Returns 0x1CE0000 when n = 0 (the
// beqz skips the loop with the lui residue in v0) and 0 otherwise. Meaning unknown.
u32 block_645240_list_build(std::span<u8> ram, u32 sp);
// fn @ 0x23A3E0(list, sp): relocates the record list at list (its 8-byte entries hold offsets
// from their own block) and then runs block_645240_list_build. With n = u32@list (signed test):
// for i = 0..n-1 u32@(list + 8i + 4) += list; then for a2 = 0..n-1 (n re-read, unsigned test)
// with p = u32@(list + 8a2 + 4) and m = u32@p (signed test) for j = 0..m-1 u32@(p + 8j + 4) += p.
// Then zeroes words +4..+C of the 33 16-byte blocks at 0x1CDAFA0 (0x1CDAFA4..0x1CDB1AC) and
// returns block_645240_list_build(sp).
u32 block_list_relocate_build(std::span<u8> ram, u32 list, u32 sp);
// fn @ 0x19B030(x, y): i = u32@0x3577B8, u32@0x3577B8 = i + 1, then stores x at
// 0x357DC0 + 4·(i rem 31) + 0x1CC and y at the same slot + 0x248 (round_flow.md helper;
// the remainder is the signed div's, so a negative i indexes below the table).
void flow_ring_357dc0_pair(std::span<u8> ram, u32 x, u32 y);
// fn @ 0x1EEF98(a): the number of doublings of 1 needed to reach a — 0 for a ≤ 1, else the
// smallest k with 2^k ≥ a (ceil log2). The original's sll sign-extends, so a > 2^31 gives
// 31; callers pass zero-extended values (lhu, small constants).
u32 ceil_log2_u32(u32 a);
// fn @ 0x2142D0(n): the managed-buffer table (chrtk4.md) — with e = u32@(0x1B3D7A8 + 4n),
// returns e << 5 (the buffer's vaddr), or -1 when the entry is -1 (unallocated).
s32 managed_buffer_base(ByteSpan ram, u32 n);
// fn @ 0x214290(): fills the 16 managed-buffer table entries at 0x1B3D7A8..0x1B3D7E4 with
// 0xFFFFFFFF — marks them all unallocated (chrtk4.md).
void managed_buffer_table_clear(std::span<u8> ram);
// fn @ 0x221580(p): the pad record 0x1CC9C80 + 0x14·p (input.md) — its u32 at +4 when its first
// word is 0x30, else -1 (and -1 for p < 0). The second argument is dead (mult rd form).
s32 pad_record_word_if_30(ByteSpan ram, s32 p);
// fn @ 0x23A4C0(i): zeroes the nine u32s at +4..+0xC, +0x14..+0x1C and +0x24..+0x2C of the
// 48-byte record at 0x1CDB1B0 + 48·i (meaning unknown; the +0, +0x10 and +0x20 words stay).
void rec48_1cdb1b0_clear9(std::span<u8> ram, s32 i);
// fn @ 0x214320(charIdx): the CLUT base (chrtk4.md) — the managed buffer at charIdx + 7.
s32 clut_base(ByteSpan ram, u32 charIdx);
// fn @ 0x2164F0(a, b): sets a+0x19E = a+0x19F = the flag the AI's "closer" test uses
// (ai.md): when the camera block 0x2CA540 is active, u16@(a+0x3C) ≠ 0; else NOT
// (s32@(a+0xDA8) < s32@(b+0xDA8)) — the side words (round_flow.md: ±100). Returns the flag.
u32 fighter_set_19e_19f_flags(std::span<u8> ram, u32 a, u32 b);
// fn @ 0x226338(): zeroes the two records at 0x1CCA948 (stride 0xC: two u32s and a u16)
// (frame_spine.md step 6; meaning unknown).
void flow_clear_1cca948_pair(std::span<u8> ram);
// fn @ 0x233510(): min(9·(90 − u32@0x356000) − (u32@0x35726C − u32@0x357270),
// u32@0x357268 − u32@0x35726C), all signed (a countdown-style calculation; meaning unknown).
s32 flow_calc_356000_gaps(ByteSpan ram);
// fn @ 0x233620(payload): takes the head node off the free list (sentinel 0x1CD7C20, head link
// u32@0x1CD7C24) and appends it to the list whose tail is u32@0x1CD7B60, setting node+8 = payload
// and zeroing node+0x10..0x18 and the halfword node+0x1C; u32@0x35726C (the count) gains 1;
// returns the node, or 0 with nothing done when the free list is empty. The pop's bnel runs its
// store only when the popped node had a successor (the new head's prev link), and when the active
// list was empty (tail 0) the old tail's next link is written at address 4. Node: +0 prev,
// +4 next, +8 payload.
u32 flow_node_alloc_1cd7b60(std::span<u8> ram, u32 payload);
// fn @ 0x233690(payload, bit): request an entry — if bit is already set in the mask u32@0x357A68
// return 0; otherwise allocate a node (0x233620, payload) and, on success, set the bit in the
// mask. Returns the node or 0.
u32 flow_request_357a68(std::span<u8> ram, u32 payload, u32 bit);
// fn @ 0x2433C0(): the frame-spine closing step — flow_request_357a68(0x2409F0, 1), i.e. queue
// the record handler at 0x2409F0 unless bit 1 of the mask is already set.
u32 flow_request_2409f0(std::span<u8> ram);
// fn @ 0x237090(p): initialises a 0x70-byte request record at p — the hardwired vf0 quad
// {0, 0, 0, 1.0} at +0, zeros at +0x10..0x2F, +0x38 = 0, +0x3C = −1, zeros at +0x40/+0x48/
// +0x4C/+0x50/+0x5C/+0x60/+0x64 and 1.0 at +0x44/+0x54/+0x58/+0x68/+0x6C. +0x30/+0x34 are
// left for the caller (0x237020 and 0x237058 fill them). Returns −1 (the addiu before the
// +0x3C store survives into v0).
s32 flow_init_record_237090(std::span<u8> ram, u32 p);
// fn @ 0x237058(buf, entry): sets buf+0x30 = u32 entry+0x28 and buf+0x34 = entry+0x30, then
// initialises the rest of the record (0x237090). Returns buf.
u32 flow_init_record_237058(std::span<u8> ram, u32 buf, u32 entry);
// fn @ 0x24E268(idx, src0, src1, val): when idx < 5, takes a record node off the free list
// (0x233620 with payload = the handler 0x24DE80) and fills node+0x20: the 16 parameter bytes
// src0/src1 at +0, the table entry 0x1CE60D0 + 60·idx at +0x30/+0x34 (0x237058), 0x3C at
// +0x3C, val at +0x70, 1.0 at +0x44/+0x54/+0x58/+0x68/+0x6C and zero elsewhere. The original
// builds the record on its stack and copies 0xA0 bytes, so +0x74..0x9F are undefined; T4R
// zeroes them (frame_spine.md §4.1). Returns the low half of the parameters (v0 = the lq's
// low half), or 0 when idx ≥ 5 or the free list is empty.
u64 flow_request_24de80(std::span<u8> ram, u32 idx, u64 src0, u64 src1, u32 val);
// fn @ 0x1AC100(rec): when u32@0x2A8BF8 == 7 and u32@0x2AF20C ≠ 0, maps the u16 id at
// (u32 rec+0)+0x154 to a request category — 0x10F → 3, 0x31F → 2, 0x412 → 0, 0x607/0x706 → 4,
// everything else → 1 — and queues a 0x24DE80 request (flow_request_24de80)
// with parameters {cvt.s.w(s32 rec+4), cvt.s.w(s32 rec+8), cvt.s.w(s32 rec+0xC), 1.0} and
// the flag lbu rec+0x29 ≠ 0. Returns the request's answer; a failed gate answers
// (u32@0x2A8BF8 ^ 7) or 0x2B0000 (the values left in v0).
u64 flow_move_request(std::span<u8> ram, u32 rec);
// fn @ 0x23A708(): for each of the 39 group headers at 0x1CDAFA0 (stride 0x10: +0 record count,
// +4 record array pointer, +C flag) whose flag is 1, zeroes u32@+0x38 of each of its records
// (stride 0x40). A per-frame clear of the flagged groups; record and field meanings unknown.
void flow_clear_flagged_records_1cdafa0(std::span<u8> ram);
// fn @ 0x234130(a0): a0 is a header {u32 count, u32 pointers at +4, stride 8}; for entries
// 1..count−1 (the first is skipped) it sets bit 0x8000 of u32@(p+0x50) of each pointed record —
// the original's and/or pair is exactly that, and it writes only when the bit was clear. A
// count ≤ 1 does nothing. The leftover v0 is modelled: the count when nothing was scanned,
// else 0 (the loop's final slt). Meaning unknown.
u32 obj_set_50_8000_tail(std::span<u8> ram, u32 a0);
// fn @ 0x233DA8(a0, q) as u32: with rec = lw(lw(a0+4)+0x3C), returns 0 only when all three
// query fields match the record and its ready flag is set: bits 56..61 of u64@(rec+0x10)
// == u16@(q+0xE), u64@(rec+0x30) & 0xFFF == u16@(q+8), (u64@(rec+0x30) >> 32) & 0xFFF
// == u16@(q+0xA), and u32@(rec+0x50) & 0x8000; any mismatch or a clear flag gives 1.
// The original's retry loop (t0 = 1, a3 += 0x40) never repeats: the only path reaching
// its bgtz has already dropped t0 to 0.
u32 flow_match_233da8(ByteSpan ram, u32 a0, u32 q);
// fn @ 0x1B4090(f): the demo-mode health reset of the next round's health step (round_flow.md,
// 0x1988C8). Does nothing unless the demo is active (0x25C028), u32@(f+0x4C) = 0 and u8@(f+0x19D)
// = 1. Then s16@(f+0x40) = 0xE writes the 16.16 f32 50.0 (0x00C80000) to f+0x6BC, f+0x6C4 and
// f+0x6C0; the original's second compare (0x00C80000 against the s16) can never match, so the
// 0x00E60000 store is unreachable — kept for fidelity.
void flow_demo_health_reset(std::span<u8> ram, u32 f);
// fn @ 0x19B2A0(f): the replay-mode health of round_flow.md — with character index
// u16@(f+0x3E) < 2, entry = u32@0x3577C0 + 4·idx, then f+0x6C0 = u32@(entry+0x14) (max) and
// f+0x6BC = u32@(entry+0xC). Nothing for other indices (entry meanings unknown).
void round_replay_health(std::span<u8> ram, u32 f);
// fn @ 0x1988C8(f), the next round's health (round_flow.md): in replay mode
// round_replay_health; else f+0x6BC = the max f+0x6C0, or, when u8@0x2A8C01 ≠ 0 and the
// carried health c = f+0x6C4 is non-zero and (signed) ≤ max, c. Then flow_demo_health_reset
// and f+0x6C8 = 0.
void round_next_health(std::span<u8> ram, u32 f);
// fn @ 0x2346B0(p): fills the 0x20-byte block at p with {0x20, 0x20, 0x240, 0x180, 1, 0, 0, 0}
// (an initializer of the caller's 0x20-stride records; meaning unknown).
void block20_init(std::span<u8> ram, u32 p);
// fn @ 0x234928(s0, n): resize the 0x20-stride record array whose count is u32@(s0+0x10)
// and whose records start at s0+0x20. The block20_init template (the jal 0x2346B0) lands
// in the caller's stack slot and is copied (ldl/ldr pairs) into every slot from the old
// count up to n − 1 when the count grows; growing or not, the count then becomes n. The
// return is 0 after a grow and the leftover (old count << 5) + 0x20 otherwise. Meaning
// unknown.
u32 block20_array_resize_234928(std::span<u8> ram, u32 s0, u32 n);
// fn @ 0x2A2314(dst, src, n) -> dst: the game's memcpy (the SDK lq/sq variant): 32-byte
// lq/sq loop when n ≥ 0x20 and dst|src is 16-aligned, then an 8-byte ld/sd loop, then a
// byte loop; unaligned sources take the byte loop directly. Copies exactly n bytes
// forward (overlapping copies behave like memmove-forward).
u32 mem_copy(std::span<u8> ram, u32 dst, u32 src, u32 n);
// fn @ 0x2A23C4(dst, byte, n) -> dst: the game's memset (the SDK lq/sq variant): 32-byte
// sq chunks when dst is 16-aligned and n ≥ 0x20, then 8-byte sd chunks, then a byte loop;
// the byte is a1 & 0xFF. Returns dst.
u32 mem_set(std::span<u8> ram, u32 dst, u32 byte, u32 n);
// fn @ 0x2A7004(dst, src, n) -> dst: the game's memmove (the SDK lq/sq variant): a backward byte
// loop when src < dst < src+n, else the same forward copy as mem_copy (32-byte lq/sq loop when
// n ≥ 0x20 and dst|src is 16-aligned, then 8-byte ld/sd, then bytes). Copies exactly n bytes.
u32 mem_move(std::span<u8> ram, u32 dst, u32 src, u32 n);
// fn @ 0x235810(p, f12): writes the 0x40-byte matrix rows (1,0,0,0), (0,-1,0,0), (0,0,-1,0),
// (0,0,f12,1) at p — the +0x08..0F, +0x18..1F and +0x2C bytes are left as they were (the
// original's sq stores are 8 bytes). A flip about x with a z offset (camera setup; meaning
// otherwise unknown).
void mat_init_flip_yz(std::span<u8> ram, u32 p, u32 f12);
// fn @ 0x2358F8(o, key): scans the u32 list of s32@(o+0x28) entries at o+0x30 and returns the
// first entry whose u32@(entry+0x54) equals key, or 0 (meaning unknown).
u32 obj_find_by_54(ByteSpan ram, u32 o, u32 key);
// fn @ 0x26B648(tag): when slot_1c_eq3(0x6C) (the jal 0x201A88) fails the return is
// 0x1E30000 (the beqz delay slot's lui). Else for each of the six keys in the u32 table at
// 0x310938 (stride 8, two per row, three rows) it finds, in the list at u32@(0x1E3410C), the
// object whose u32@(obj+0x54) is the key (obj_find_by_54, the jal 0x2358F8) and stores the
// u16 tag at found+0x52 (the store rides the callee's return). Returns 0. Meaning unknown.
u32 obj_tag_52_six_keys(std::span<u8> ram, u32 tag);
// fn @ 0x183AD0(F): reset. The speed-mode fields go first: u32@(F+0xEB4) = u16@(F+0xEB8) =
// u16@(F+0xEBA) = 0 (move_setup.md). Then each of the 38 stride-0x10 entries at
// u32@(u32@(F+0xF08)+0x1B0) is set to {0, 0, 0, 1.0f} (the loop counts 0x25 down to 0; the
// 1.0 rides the bgez delay slot). With side = s16@(F+0x3C): f32@(0x357BB8 + 4·side) = −2.0f,
// u32@(0x357BC0 + 4·side) = u32@(0x357BC8 + 4·side) = −1. The return is 0x357BC8. Meaning
// beyond that unknown.
u32 fighter_reset_1b0_quats(std::span<u8> ram, u32 F);
// fn @ 0x20AE10(n, items, list, out): stage the resolved items. total =
// obj_list_items_collect_type3(n, items, list) (the jal 0x20AD70); heap_alloc(2, total << 6,
// 0x40058, 0x10) (the jal 0x213E70) lands at u32@0x2C6EA0 (the matrix pool base; the blez
// delay slot). n ≤ 0 returns the allocation. Else each stride-0x80 item with u32@(item+0x58)
// ≠ 0 and s16@(item+0x48) ≠ −1 gets the record {u32 item, u16 1} written at the cursor
// u32@(out), which advances by 8 (the sw in the jal 0x20AC28 delay slot), and then
// obj_list_collect_mats_20ac28(item) runs. The return is the last v0: the allocation, 0, the
// sign-extended −1 or the advanced cursor. Meaning beyond that unknown.
u64 obj_list_stage_items_20ae10(std::span<u8> ram, u32 n, u32 items, u32 list, u32 out);
// fn @ 0x20E720(o, out, p): with M = the 64-byte matrix at o+0x10 (copied to the frame by
// vec::copy_m, the jal 0x1D5990) whose row 3 the sqc2 overwrites with the stale VU0 vf0
// (copy_m touches no VU0 register, so in a fresh interpreter that is zero), rigid_inverse it
// (the jal 0x1D58F0) and write the 4x4 at out: rows 0..2 are the identity (three sq zero
// then the diagonal swc1 of 1.0f), row 3 = ((o+0x40 quad) − p) · inverse (the jal 0x1D5750
// vec_mat_to) with its w set to 1.0f. Then o+0x40 takes the 16 bytes at p (the lq/sq pair)
// and the return is p's low 8 bytes. Meaning unknown. `sp` is the port's frame scratch.
u64 obj_xform_inverse_20e720(std::span<u8> ram, u32 o, u32 out, u32 p, u32 sp);
// fn @ 0x1A6B90(): a frame step (frame_spine.md 5) — fighter_reset_hit_slots on the two tracked
// fighters u32@0x2A9420/0x2A9424, then on each of the fighter_count() fighters at
// fighter_at(0) + k·0xF20 (skipped when the count is <= 0).
void flow_reset_hit_slots_all(std::span<u8> ram);
// fn @ 0x1A6C18(): the same walk as flow_reset_hit_slots_all (frame_spine.md 5) but calling
// fighter_clear_hit_bytes on each of the same fighters.
void flow_clear_hit_bytes_all(std::span<u8> ram);
// fn @ 0x1B0D68(): the same walk as flow_reset_hit_slots_all (frame_spine.md 3) but calling
// fighter_pos_delta_640 on each of the same fighters.
void flow_pos_delta_all(std::span<u8> ram);
// fn @ 0x1B0DF0(): the same walk as flow_reset_hit_slots_all (frame_spine.md 5) but calling
// obj_diff_33c_348_to_680 on each of the same fighters.
void flow_diff_33c_348_all(std::span<u8> ram);
// fn @ 0x1B4B40(): the same walk as flow_reset_hit_slots_all (frame_spine.md) but calling
// hitbox_build on each of the same fighters (builds the attacker hitboxes, frame_data.md).
void flow_hitbox_build_all(std::span<u8> ram);
// fn @ 0x1B4BC8(): the same walk as flow_reset_hit_slots_all (frame_spine.md 3) but calling
// hurtbox_build on each of the same fighters (builds defender hurtboxes, frame_data.md).
void flow_hurtbox_build_all(std::span<u8> ram);
// fn @ 0x1BFB28(): the same walk as flow_reset_hit_slots_all (frame_spine.md) but calling
// copy_e00_to_538 on each of the same fighters.
void flow_copy_e00_538_all(std::span<u8> ram);
// fn @ 0x266908(o): for each of the 97 u16 keys at 0x32CA80, stores obj_find_by_54(o, key) to
// u32@(0x1D83E90 + 4i) — a fixed map from that key table to found entries (meaning unknown).
void flow_fill_1d83e90(std::span<u8> ram, u32 o);
// fn @ 0x235930(o, key): as obj_find_by_54 but returns the address of the matching list slot
// (o + 0x30 + 4i) instead of the entry value.
u32 obj_find_slot_by_54(ByteSpan ram, u32 o, u32 key);
// fn @ 0x26C8B8(o): stores o at u32@0x1E3410C, finds the entry with key 0xBBD (obj_find_by_54)
// and adds 10.0 to the float at entry+0x48 (0 when no entry matches). Returns the entry.
u32 obj_bbd_add10_48(std::span<u8> ram, u32 o);
// fn @ 0x1A4C90(o, v): 1 when v equals any of the three u32s at o+0x104..0x10C (the attacker's
// three-entry list, frame_data.md), else 0.
u32 fighter_in_list_104(ByteSpan ram, u32 o, u32 v);
// fn @ 0x1AC0C0(f): the character table index of fighter+0x40 — 7 for char 0x12, 8 for char
// 0x13, else char_clamp (min with 0x13); selects the 0x300-byte record at 0x35B240 (fighter_setup.md).
s32 char_model_index(ByteSpan ram, u32 f);
// fn @ 0x1B2348(f): the character's 0x300-byte model record, 0x35B240 + 0x300·char_model_index(f)
// (fighter_setup.md: h+0x19C).
u32 char_model_record(ByteSpan ram, u32 f);
// fn @ 0x22B4F8(v): the number of significant hex nibbles of v (0 for v = 0) — the digit count
// of the formatted printer's hex conversion (text.md §3).
u32 text_hex_digit_count(u32 v);
// fn @ 0x22AFD0(v): the decimal digits of v packed into nibbles — the printer's %d conversion
// (text.md §3). Walks the divisor table u32@0x31F030 = {10⁷, 10⁶, …, 10, 0}; each divisor takes
// a shift stepping down from bit 28 (if v ≥ div: q = v/div, v %= div, acc |= q << shift), and
// the final remainder is added as the ones digit. v ≥ 10⁸ returns 0x99999999 instead.
u32 text_dec_bcd(ByteSpan ram, u32 v);
// fn @ 0x1EE550(o, a1, a2, a3): when u8@(o+0x11) ≥ 2, stores the 64-bit a1 at o+0x30 if bit 0
// of a3 is set and the 64-bit a2 at o+0x38 if bit 1 is (the bnel at 0x1EE570 is a likely branch:
// its delay-slot sd is nullified when not taken). The table entry sign-extends the u32 args the
// known callers pass via daddu; callers that pack full 64-bit words pass them unchanged.
void obj_pair_set_if_11_ge2(std::span<u8> ram, u32 o, u64 a1, u64 a2, u32 a3);
// fn @ 0x2065B0(base, key): 1 if the first word of any 8-byte entry of the array
// [base, u32@(base+0x7F8)) equals key, else 0 (empty array when base = u32@(base+0x7F8)).
u32 table_7f8_contains_key(ByteSpan ram, u32 base, u32 key);
// fn @ 0x206618(obj, val): add val to obj's circle list (8-byte entries from obj, count u32@(obj+0x814),
// end pointer u32@(obj+0x7F8)): 1 and nothing when the list already holds val (the jal 0x2065B0), 0 and
// nothing when the count is already ≥ 255 (signed; the slti leaves the 0); else the link 0x2065A0 at
// the end pointer, count += 1, end = obj + 8·count, and the new count is returned (§5.5).
u32 circle_list_add(std::span<u8> ram, u32 obj, u32 val);
// fn @ 0x206688(obj, val, word): circle_list_add's sibling for {value, word} entries — same
// checks and bookkeeping, but after the link it also stores word at entry+4 (§5.5's "type 6 ...
// also stores the context's word in the entry's second word").
u32 circle_list_add_word(std::span<u8> ram, u32 obj, u32 val, u32 word);
// fn @ 0x194FD8(obj): the scene query's per-object add — when bit 0 of u8@(obj+0x5C) is set, add obj
// to the circle list at 0x2C5600 (the jal 0x206618) and return its result; else 0 (juggle_walls.md §5.5).
u32 scene_add_if_5c_bit(std::span<u8> ram, u32 obj);
// fn @ 0x1950F8(obj, ctx): scene_add_if_5c_bit's type-6 sibling (§4): when bit 0 of
// u8@(obj+0x5C) is set, add obj to the 0x2C5600 list with the context word u32@(ctx+0x48) as
// the entry's second word (the jal 0x206688); else 0.
u32 scene_add_if_5c_bit_word(std::span<u8> ram, u32 obj, u32 ctx);
// fn @ 0x2184E8(o, f1, f2): stores the s16s at f1+0x14C and f2+0x14C (the fighters'
// queued-move counters, ai.md) as words at o+0x38 and o+0x3C, swapped when s16@(f1+0x3C)
// is not 0; returns the value stored at o+0x38 (the caller stores it at o+0x34).
s32 copy_38_3c_from_14c_swap(std::span<u8> ram, u32 o, u32 f1, u32 f2);
// fn @ 0x22C280(desc, code): the per-character y offset (text.md §7). With T = u32@desc the
// font's width table, the result is 0 when code has a high byte or T = 0, else the s8 at
// T + code + 0x100 (the table following the widths).
s32 text_glyph_y_offset(ByteSpan ram, u32 desc, u32 code);
// fn @ 0x1DC5A0(code): the width of the pad-button icon whose low byte is code (text.md §6) —
// the s16 at the group's size table: 0x30CEB0 for 0x54–0x63, 0x30CEC0 for 0x40–0x4F and 0x74–0x75,
// 0x30CED0 for 0x64–0x67, 0x30CEE0 for 0x76, 0x30CEF0 for 0x77, and 0x30CF00 for anything else.
s32 text_icon_width(ByteSpan ram, u32 code);
// fn @ 0x22C228(desc, code): the advance of one character (text.md §4). A code 0xF0xx takes the
// icon width of its low byte; any other two-byte code takes the u8 advance at desc+4; a single
// byte takes the s8 at the font's width table (u32@desc) + code when there is one, and the
// advance >> 1 when there is not.
s32 text_char_advance(ByteSpan ram, u32 desc, u32 code);
// fn @ 0x22C2B0(font, text): the width of a text run (text.md §4). With the font descriptor
// at 0x31F1D8 + 8·font (the jal 0x22C210) it walks the Shift-JIS string at text and sums
// text_char_advance (the jal 0x22C228) over its codes: a byte the lead test (the jal
// 0x1EC678) marks a lead takes its trail byte into a 16-bit code — a trail zero is consumed
// with the pair and does not end the walk (the same trap as text_byte_len).
u32 text_run_width(std::span<u8> ram, u32 font, u32 text);
// fn @ 0x235488(r, total): split the slack of a text layout (meaning inferred from the
// code). With width = text_run_width(u32@(r+0x14), r+0x18) (the jal 0x22C2B0) and
// n = s32@r+0x10, it returns total − width when n ≤ 0; otherwise it stores the R5900
// quotient (total − width) / n at r+8 and the remainder at r+0xC and returns the
// remainder.
s32 flow_text_spacing_div(std::span<u8> ram, u32 r, u32 total);
// fn @ 0x235218(o3, o5, o4, str): scans the string at str and writes u32 counts to *o3, *o5
// and *o4, returning 12·s3 + 8·s5 + 152·s4. A lead byte (text_lead_table_byte ≠ 0) is never
// classified and makes the next byte skipped too; every other byte is classified. With
// s1 = the previous class (initial 4): class 0 (byte_class_31faa0) does nothing; class 1/2
// bumps s4; class 3 bumps s5 and s4 when s1 < 2; class 4 (byte 0 or 5) bumps s3, s5 when
// s1 < 3 and s4 when s1 < 2, and ends the scan. Skipped and lead bytes set s1 = 0.
u32 flow_text_count_stats(std::span<u8> ram, u32 o3, u32 o5, u32 o4, u32 str);

// fn @ 0x225530(f, bone): a small code for fighter f's bone slot bone, from the flag word at
// 0x1CE6DA0 + 0x54·(s16 f+0x3C & 1) + 12·bone. Gates first: 1 when the collision-off flag
// u32@0x356C08 = 1; 7 when s32 f+0x44 ≥ 0x17, or u32 f+0x4C is neither 0 nor 6, or f+0x4C = 0
// and the u32 at u32 f+0xF08 + 0x170 = 0x63. Then the first set bit of the word answers:
// 0x4 → 1, 0x8 → 2, 0x10 → 0, 0x20 → 2, 0x40 → 0, 0x80 → 0,
// 0x100 → 1, 0x200 → 1, 0x400 → 4, 0x800 → 3, else 5 when bit 0x20000 is set and 7 otherwise.
u32 fighter_bone_code(std::span<u8> ram, u32 f, u32 bone);

// fn @ 0x193F50(p, grid, centre, rho): the grid cell test (juggle_walls.md §3). With
// dx = |f32@centre − f32@p|, dz = |f32@(centre+8) − f32@(p+8)|, h = f32@(grid+0x20)·0.5 and
// ρ = f32@rho: 1 when dx ≤ h and dz ≤ h + ρ; else when dz ≤ h, 1 when dx ≤ h + ρ; else 1
// when √(dx² + dz²) ≤ ρ + √(2h²) — the SDK sqrtf wrapper calls (the original's two sqrt.s
// are dead: their NaN tests never branch; √(2h²) is the cell's half-diagonal). 0 otherwise.
u32 grid_cell_test(ByteSpan ram, u32 p, u32 grid, u32 centre, u32 rho_addr);

// fn @ 0x2349D8(o): classifies the s8 at o through the jump table at 0x31FAA0:
// 0 → 4, 3 → 1, 5 → 4, 0xA → 2, 0x17 → 3, and every other byte (including the
// negative and the ≥ 0x18 ones) → 0 (meaning unknown).
s32 byte_class_31faa0(ByteSpan ram, u32 o);
// fn @ 0x248098(o): 1 when s16@(o+0x42) = 4 or u32@(o+0x40) = 0x120004 (an action-record
// test, round_flow.md; field meanings unknown).
u32 rec_is_42eq4_or_40eq120004(ByteSpan ram, u32 o);
// fn @ 0x1B0D10(o): for i = 0, 1, 2: u32@(o+0x680+4i) = u32@(o+0x348+4i) − u32@(o+0x33C+4i)
// (called on both fighters and a third object; field meanings unknown).
void obj_diff_33c_348_to_680(std::span<u8> ram, u32 o);
// fn @ 0x1EE290(p): with w = u32@p, returns w when w is "TIM2" (0x324D4954) or "CLT2"
// (0x32544C43), and -1 otherwise (the picture magic check of the resource loader).
s32 magic_tim2_clt2(ByteSpan ram, u32 p);
// fn @ 0x1EFCE8(): zeroes the first u32 of each of the 16 records at 0x392730 (stride 0x74)
// (a state-0x1D handler of round_flow.md; meaning unknown).
void flow_clear_392730_heads(std::span<u8> ram);
// fn @ 0x2075F8(): when s16@0x357978 > 0 and the P2 pad is active (0x197A48, u32@0x357D8C),
// decrement u16@0x357978 (a countdown gated on P2 pad presence; meaning unknown).
void flow_dec_357978_if_p2_pad(std::span<u8> ram);

// fn @ 0x207550(a0, a1): copy the 16 bytes at a0 to 0x1B21920 (lq/sq), then store the
// 16-byte block {cvt.s.w(lbu a1+0), cvt.s.w(lbu a1+1), cvt.s.w(lbu a1+2), stack garbage}
// at 0x1B217D0 and again at 0x1B217D0+0x50 (the port writes 0 for the dead 4th word).
// Finally u16@0x357978 = 0x36.
void flow_set_357978_36_207550(std::span<u8> ram, u32 a0, u32 a1);
// fn @ 0x20CBB0(rec): with base = u32@rec and n = s32@(rec+4), zeroes u32@(base+0x10+0x20·i)
// for i = 0..n−1 (clears one field of each entry of a 0x20-stride array; meaning unknown).
void arr20_clear_10(std::span<u8> ram, u32 rec);
// fn @ 0x201EF0(o): o+0x1C = 3, o+0x30 = o+0x34, o+0x10 = o+0x14, o+0x18 = 0, o+0x20 = 3;
// returns the old o+0x34 (a loader record state transition; meaning unknown).
u32 copy_14_10_34_30_set_1c_20_3(std::span<u8> ram, u32 o);
// fn @ 0x20D3F8(): sets u32@0x1B348C8 = 1 and returns 1; when u32@0x1B348C8 was non-zero it
// also sets u32@0x1B348C4 = 1 (round_flow.md step 3; meaning unknown).
u32 flow_set_1b348c8_1(std::span<u8> ram);
// fn @ 0x23F580(i): the address 0x320180 + 0x40·i for i < 0x43, else 0 (meaning unknown).
u32 flow_addr_320180(u32 i);
// fn @ 0x246E90(f): sets u32@(0x2D5530 + 0x54·(s16 f+0x3C) + 0x1C) = 1 and returns 0x2D5530,
// the base of that table (meaning unknown).
u32 flow_set_2d5530_1c_1(std::span<u8> ram, u32 f);
// fn @ 0x248030(f): sets u32@(0x1CE3220 + 0xF20·(s16 f+0x3C) + 0xC) = 1 and returns 0x1CE3220,
// the base of that per-fighter (stride 0xF20) table (meaning unknown).
u32 flow_set_1ce3220_c_1(std::span<u8> ram, u32 f);
// fn @ 0x247020(rec, f): per-frame update of the per-fighter record at 0x1CE3220 + 0xF20·(s16
// f+0x3C) (flow_set_1ce3220_c_1), called for both fighters every hit frame (0x247ED8). Nothing
// when u32@rec == 0 or u8@f+0x19B == 0. With s = (u16@f+0x2DE ≠ 0): rec+0x18 = s, and on a
// change from the old value rec+0x1C = old and rec+0x20 = 0x1E, else rec+0x20 decrements with
// floor 0. With c = u32@f+0xC0 (the core record) and t = any of the four bytes c+0x2C..0x2F
// equal to 0x70 or 0x71: rec+0x08 = (u32@c+0x28 & 0x8000 ≠ 0) or (u8@c+0x30 ≠ 0 and
// !(u32@c+0x28 & 0x4000) and t), rec+0x04 = 1, then 0 when s16@f+0x48 == 0x11, s == 0 and
// rec+0x20 is 0; and rec+0x0C = 1 when its old value was nonzero or (rec+0x08 ≠ 0 and the old
// rec+0x08 was 0), else 0. Meaning unknown.
void flow_track_rec_state(std::span<u8> ram, u32 rec, u32 f);
// fn @ 0x247F48(f): flow_track_rec_state on the record of f's slot,
// 0x1CE3220 + 0xF20·(s16 f+0x3C).
void flow_track_fighter_rec(std::span<u8> ram, u32 f);
// fn @ 0x246ED8(rec, f): (re)initialise the per-fighter record from the fighter. When
// rec_is_42eq4_or_40eq120004(f) is 0 (f+0x42 = 4 or f+0x40 = 0x120004) only rec+0 = 0. Else,
// with mode = s16@f+0x48: mode 0x10 → rec+0x14 = 0, rec+0x04 = rec+0x08 = 1; 0x11 → rec+0x04
// = 0, rec+0x08 = rec+0x14 = 1; 0x48 → rec+0x14 = 2, rec+0x04 = rec+0x08 = 1; 0x49 → rec+0x14
// = 3, rec+0x04 = rec+0x08 = 1; else rec+0x14 = 0. Then the three words at 0x2DB2E8 + 0x30·
// (s16 f+0x3C) copy to rec+0xF00..0xF08, flow_catmull_rom_weights(0x357368, 0x1CE31D0, 5)
// rebuilds the 5-step weight table, rec+0x20 = 0, rec+0x18 = (u16@f+0x2DE ≠ 0) and rec+0 =
// rec+0xC = 1. Meaning unknown.
void flow_init_rec(std::span<u8> ram, u32 rec, u32 f);
// fn @ 0x247E70(f): flow_init_rec on f's slot record 0x1CE3220 + 0xF20·(s16 f+0x3C), then
// rec+0x10 = 1.
void flow_init_fighter_rec(std::span<u8> ram, u32 f);
// fn @ 0x247DE8(a, b): flow_init_rec on the records 0x1CE3220 and 0x1CE3220 + 0xF20 with
// fighters a and b, each followed by rec+0x10 = 1 (round_flow.md: called before 0x247ED8).
void flow_init_rec_pair(std::span<u8> ram, u32 a, u32 b);
// fn @ 0x2163A8(xo, yo, zo, ax, ay, facing, h) (sp = the port's frame base): the rotated height
// offset. Builds the Z matrix flow_angle16_rot_matrix(−facing) at sp+0x20, composes onto it
// sdk::rot_x_compose with angle ax scaled like flow_angle16_rot_matrix (u16 ax ≤ 0x7FFF →
// float(ax) · f32@0x355520, else float(ax − 0x10000) · f32@0x355524) and sdk::rot_y_compose
// with the negation of ay scaled by f32@0x355528 / 0x35552C, then transforms the vector
// (0, 0, h, 1.0) (the jal 0x1D5750, vec::vec_mat_to) and writes the result's x, y, z to *xo,
// *yo, *zo. Meaning unknown.
void flow_rot_offset_xyz(std::span<u8> ram, u32 xo, u32 yo, u32 zo, u32 ax, u32 ay, u32 facing,
                         u32 h, u32 sp);
// fn @ 0x247ED8(p0, p1): flow_track_rec_state on the two records 0x1CE3220 + 0xF20·k with
// fighters p0 and p1 (the hit-phase spine, frame_spine.md §5.5).
void flow_track_rec_pair(std::span<u8> ram, u32 p0, u32 p1);
// fn @ 0x2532C8(f) and 0x255DE0(f) (identical): copies the float triple f+0x30/0x34/0x38 to
// f+0xE60/0xE64/0xE68 and the word f+0xC0 to f+0xE78; returns the old f+0xC0 (meaning unknown).
u32 copy_30f_e60_c0_e78(std::span<u8> ram, u32 f);
// fn @ 0x255E08(f): clears the root-motion push block (juggle_walls.md §1.4). f+0x30 = 0, then
// f+0x38 = 0 (the jal's delay slot) and the copy 0x255DE0 (copy_30f_e60_c0_e78) runs, then byte
// f+0x26E and the words f+0xE74 and f+0xE7C..0xE98 are zeroed.
void fighter_clear_root_push(std::span<u8> ram, u32 f);
// fn @ 0x2532F0(f): stages the motion's bone array into the sample buffer (juggle_walls.md):
// after the root-push field copy (the jal 0x2532C8, copy_30f_e60_c0_e78) zeroes byte f+0x26E
// and the words f+0xE74 and f+0xE7C..0xE98 (the same set as fighter_clear_root_push), each
// of the 22 bone nodes at bones + 0x90·i, bones = u32@(u32@(f+0xF08)+0x18C) (the motion
// struct's bone array, re-read per iteration), has its 64 bytes copied to the sample array
// at 0x1D40EA0 + 0x90·i (the jal 0x1D5990, vec::copy_m). Returns 0.
void fighter_stage_motion_bones(std::span<u8> ram, u32 f);
// fn @ 0x253400(f): stores 20 into u32@0x356088 (the sw rides the jal delay slot, so it runs
// before the call) and stages the motion bones (the jal 0x2532F0,
// fighter_stage_motion_bones). Returns 0. Meaning of 0x356088 unknown (round_flow.md caller).
void fighter_stage_bones_20_356088(std::span<u8> ram, u32 f);
// fn @ 0x2533A8(): sets u32@0x356088 to 20 and stages the motion bones of BOTH fighters,
// u32@0x2A9420 and u32@0x2A9424 (frame_spine.md), each through the jal 0x2532F0
// (fighter_stage_motion_bones). Returns 0.
void fighters_stage_bones_20_356088(std::span<u8> ram);
// fn @ 0x2694B0(a, b): records both fighters' end-of-round state (round_flow.md §5.7) into the
// two 0xC-byte entries at 0x1D84080: entry i (a then b) takes u16 ← obj+0x2DE, f32 ← obj+0xEDC,
// u16 ← obj+0xEE0 and u16 ← obj+0xEE2 (field meanings unknown).
void flow_set_1d84080_pair(std::span<u8> ram, u32 a, u32 b);
// fn @ 0x269520(a, b): the inverse — at the next round's start (round_flow.md state 9) write
// entry i (a then b) of the 2 × 0xC-byte array at 0x1D84080 back: obj+0x2DE ← u16@e,
// obj+0xEDC ← f32@e+4, obj+0xEE0 ← u16@e+8, obj+0xEE2 ← u16@e+0xA.
void flow_restore_1d84080_pair(std::span<u8> ram, u32 a, u32 b);
// fn @ 0x239508(i): returns u32@(0x31FB88 + 4·i) — one entry of the table there
// (meaning unknown).
u32 flow_get_31fb88(ByteSpan ram, u32 i);
// fn @ 0x253F38(i): the address of the i-th motion sample's bones, 0x1D40EA0 + 0x90·i
// (juggle_walls.md: the sampled bones).
u32 motion_sample_ptr(u32 i);
// fn @ 0x254F30(p, q): u32@(q+0) |= 0xF0, then u32@(p+0) = 1; returns the new word at q+0
// (callers ignore the result; meaning unknown).
u32 or_f0_and_set_one(std::span<u8> ram, u32 p, u32 q);
// fn @ 0x257140(i): the address 0x2DAFE4 + 0x48·i — one entry of the 72-byte table there
// (meaning unknown).
u32 flow_addr_2dafe4(u32 i);
// fn @ 0x257158(): flow init (called once by 0x214548): with w = u32@(0x1B3D7A8 + 44) it stores the
// 64-bit (w | 0x3A000000) + 2^32 at 0x2DAE40 and the 64-bit (w | 0x02040000) at 0x2DAE50 — the low
// words are the two ORs, the high words 1 and 0 (meaning of the tagged pair unknown).
void flow_init_2dae30_pair(std::span<u8> ram);
// fn @ 0x186BE8(side): the near-floor mask word, u32@(0x1CE6D60 + 16·(side & 1)) — one bit per
// bone (juggle_walls.md §4).
u32 near_floor_mask(ByteSpan ram, u32 side);
// fn @ 0x186BC8(side): the near-floor "gained" word, u32@(0x1CE6D68 + 16·(side & 1)) — one bit
// per bone (juggle_walls.md §4: now, last frame, gained, lost).
u32 near_floor_gained(ByteSpan ram, u32 side);
// fn @ 0x186C28(side): the near-ceiling mask word, u32@(0x1CE6D80 + 16·(side & 1)) — one bit
// per bone (juggle_walls.md §4).
u32 near_ceiling_mask(ByteSpan ram, u32 side);
// fn @ 0x186C08(side): the near-ceiling "gained" word, u32@(0x1CE6D88 + 16·(side & 1)) — one
// bit per bone (juggle_walls.md §4).
u32 near_ceiling_gained(ByteSpan ram, u32 side);
// fn @ 0x186C48(side): the near-ceiling "lost" word, u32@(0x1CE6D8C + 16·(side & 1)) — one bit
// per bone (juggle_walls.md §4).
u32 near_ceiling_lost(ByteSpan ram, u32 side);
// fn @ 0x18DE48(i, v): u32@(0x357AC8 + 4·i) = 0 and u32@(0x357AD0 + 4·i) = v — two per-port
// words (requirements.md: the 0x8b/0x8c condition pair).
void flow_clear_357ac8_set_357ad0(std::span<u8> ram, u32 i, u32 v);
// fn @ 0x1A71E0(f, n): zeroes u32@(f+0xEC4/0xEC8) and u16@(f+0xECC/0xECE), then sets
// u16@(f+0xED0) = u16@(f+0xED2) = n & 0xFFFF (movement.md call sites; meaning unknown).
void fighter_clear_ec4_set_ed0_ed2(std::span<u8> ram, u32 f, u32 n);
// fn @ 0x1A7180(f, v): when flow_state() (u32@0x357830, the jal 0x1BB590) is not 3, sets
// f32@(f+0xEC4) = 2.0, f32@(f+0xEC8) = 1.0, u16@(f+0xECC) = u16@(f+0xECE) = 0 and
// u16@(f+0xED0) = u16@(f+0xED2) = v & 0xFFFF (the ec4 family of movement.md call sites; the
// round flow calls it with 1, 0xA and 10; meaning unknown).
void fighter_set_ec4_ed2_if_not_state3(std::span<u8> ram, u32 f, u32 v);
// fn @ 0x1A7060(f): the per-frame tick of the two EC4 timers, no-op when u32 f+0x4C ≠ 0 (that
// value is the answer). For each slot i: when u16 f+0xECC+2i ≠ 0, add move_speed_scale_f() to
// the float at f+0xEC4+4i; then take bank = u32 f+0xEC0 and idx = gate & 0x3FFF when the gate
// has bit 0x4000, else bank = u32 f+0xEBC and idx = the whole gate, and zero the timer when
// float(bank_entry_u16(bank, idx)) < it (c.lt.s); finally decrement u16 f+0xED0+2i when ≠ 0.
u32 fighter_ec4_timer_tick(std::span<u8> ram, u32 f);
// fn @ 0x253840 / 0x2562B8 (byte-identical originals): with rec = u32@(f+0xC0) and
// d = u8@(rec+0x1C) − s16@(f+0x94) (the u8 read is the branch delay slot, so it happens even
// when u32@(f+0x334) ≠ 0): when u32@(f+0x334) == 0 and d < 16 signed, takes a = d + 1, or
// a = s16@(f+0x94) when s16@(f+0x14A) <= 0 (the movz), and for
// a >= 2 writes u32@(f+0xE74) = 3, u8@(f+0x26E) = 1, u32@(f+0xE70) = a << 12 and u32@(f+0xE6C) = a.
// Always returns u8@(f+0x26E) (the last delay slot). Meaning of the E6C group unknown; the caller
// 0x253440 reads +0x26E and +0xE74 around the call.
u32 fighter_set_e6c_e70_e74(std::span<u8> ram, u32 f);
// fn @ 0x253728 / 0x2561A0 (byte-identical originals): the sibling of fighter_set_e6c_e70_e74
// driven by the reaction window.
// When u32@(f+0x334) ≠ 0, u8@(f+0x178) ≠ 3 and s16@(f+0x94) < s16@(f+0x322): with
// rec = moveset_record(f, u16@(f+0x328)) and c = u32@(f+0xC0) it writes
// u32@(f+0xE6C) = s16@(f+0x322) − s16@(f+0x94) + 1 and u32@(f+0xE70) = that << 12; both go
// back to 0 when u8@(c+0x31) ≥ s16@(f+0x94) (signed), or when u8@(rec+0x30) ≠ 0 with
// flow_reaction_start_frame_thunk(f) + 1 ≥ u8@(rec+0x30) and u8@(rec+0x31) ≥ that + 1.
// Always u32@(f+0xE74) = 2, u8@(f+0x26E) = 1 and the answer 1 on that path. Otherwise, when
// u32@(f+0xC4) ≠ 0 it writes u32@(f+0xE6C) = u8@(f+0x17B), u32@(f+0xE70) = that << 12,
// u32@(f+0xE74) = 2, u8@(f+0x26E) = 1 and returns 1; else it returns u8@(f+0x26E) unchanged.
u32 fighter_set_e6c_e70_e74_window(std::span<u8> ram, u32 f);
// fn @ 0x1A7200(f, n): the sibling of the above — same writes, but f+0xEC4 and f+0xEC8 get 3.0f
// (0x40400000) instead of 0.
void fighter_set3_ec4_set_ed0_ed2(std::span<u8> ram, u32 f, u32 n);
// fn @ 0x186C68(side): the per-side object block address, 0x1CE6DA0 + 0x54·(side & 1) — R in
// juggle_walls.md §4 ({flags, floor height, ceiling height} per bone).
u32 flow_addr_1ce6da0(u32 side);
// fn @ 0x186C88(side, bone): the bone step state S + 0x30 with S = 0x1CE6630 + 0x310·(side & 1)
// + 0x70·bone (juggle_walls.md §3).
u32 flow_addr_1ce6630_step(u32 side, u32 bone);
// fn @ 0x1866B0(side, bone): the address of the "offset" word at S+0x50 of the body-collision
// state S = 0x1CE6630 + 0x310·side + 0x70·bone (juggle_walls.md §3; the move-record pass of
// frame_data.md shifts x,z by the vector there).
u32 body_state_50_addr(u32 side, u32 bone);
// fn @ 0x199D08(v): sets u32@(P0+0x6D0) = u32@(P1+0x6D0) = v, where P0/P1 are the pointers at
// 0x2A9420/0x2A9424 (input.md: the +0x6D0 setter for the two main fighters).
void fighters_set_6d0(std::span<u8> ram, u32 v);
// fn @ 0x1A61D8(f): clears the fighter bytes 0x256, 0x257, 0x25A, 0x25B, 0x264 and the u16 at
// 0x286 (hit-area flags; the transition area calls it on every phase change).
void fighter_clear_hit_bytes(std::span<u8> ram, u32 f);
// fn @ 0x1B0D48(dst, src): copies the three words src+0x680/684/688 to dst+0x68C/690/694
// (meaning unknown).
void copy_680_to_68c(std::span<u8> ram, u32 dst, u32 src);
// fn @ 0x1D61A8(p): zeroes the 64 bytes at p & ~15 (four sq $zero, which ignore the low 4
// address bits) — a 4x4 float matrix clear (meaning inferred).
void zero_64(std::span<u8> ram, u32 p);
// fn @ 0x1BD948(): a wrapper for fn 0x233328 — sets u32@0x357278 to 1 and returns 1
// (round_flow.md §5).
u32 flow_set_357278_1_thunk(std::span<u8> ram);
// fn @ 0x1BD900(): the first half of round state 0x1D (round_flow.md §5) — flow_set_357278_1,
// round_clear_19b_pair_set_357780, flow_clear_392730_heads,
// flow_set_1cc9060_58_clear_357afc_3568fc, flow_set_pending_state(0x1E) (the a0 rides the jal
// delay slot) and sound_channels_free_batch. The caller 0x1BD948 thunk follows it.
void flow_state_1d_body(std::span<u8> ram);
// fn @ 0x1D5DF0(dst, p, dir, up): the VU0 basis matrix. With f = dir·(1/|dir|),
// c = (up × dir) normalized, and g = c × (0 − f) (unit, since c ⊥ f), it stores the basis at dst
// as rows {c, g, f, 0} three times and then the row (−p·c, −p·g, −p·f, 1.0). Every product, sum,
// rsqrt (1.0/√x) and cross lane rides the original's VU0/FPU order (mula/madda/madd for the two
// squared lengths, vopmula+vopmsub for the crosses, the three vmsub lanes for the dots). The
// callers pass the eye point, the eye−target vector and an up vector with w = 1.0.
void flow_lookat_matrix(std::span<u8> ram, u32 dst, u32 p, u32 dir, u32 up);

// fn @ 0x200D58(dst, f12, f13, f14): the four quads at 0x310AB0, each with its z lane replaced —
// quads 0 and 1 by (f12 × 0.5) ÷ f14, quads 2 and 3 by ((f13 × 0.5) ÷ f14) ÷ f32@0x3553C0 —
// normalized and stored to dst + 0x10·i. The squared length is the FPU mula/madda/madd chain
// x² + y² + z², the scale rsqrt(1.0, ·) (f3 = 1.0), and vmulx.xyz scales xyz only: w is copied.
void table_310ab0_normalize(std::span<u8> ram, u32 dst, u32 f12, u32 f13, u32 f14);

// fn @ 0x2569C0(h, sp): rebuilds the 12-byte-entry table at 0x1D42AF0 (count u32@0x357BD0) from
// the record-block header h and stores the list base 0x1D42C70 to u32@0x1D43670 (the sw in the
// blez delay slot). With n = u32@h entries, entry i (signed i < n): word +4 = record_block_checked
// (i, h) and word +8 = the running s3 when block size record_block_size(i, h) is positive — s3
// starts at flow_get_35796c and, when flow_test_1cc9420(1) is zero, s3 = obj_chain_build(buf,
// block, s3, sp) with buf starting 0x1D42C70 and stepping 0x50 (the addiu in the jal delay slot);
// the +4 store runs on both branches (the shared b target). A non-positive size zeroes both words.
// At i = 0x20 the loop instead runs flow_set_1cc9420(3, 5) and returns 0x1CC9420 (the v0 that
// callee leaves). Else after the loop u32@0x357BD0 = the count and the return is flow_get_3579b4
// when non-zero, else flow_mode when 9, else flow_set_357434_1()'s 1. obj_chain_build takes the
// original's stack scratch at sp.
u32 flow_build_1d42af0_table(std::span<u8> ram, u32 h, u32 sp);

// fn @ 0x200ED8(): rebuilds the two quad blocks at 0x2C67F0 and 0x2C6830 from the 0x310AB0 table
// with table_310ab0_normalize: the first with f12 = 640.0 and f13 = 448.0, the second with both
// 4096.0 (the mov.s f13, f12 in the second jal's delay slot), both divided by f32@0x2C6870.
void block_2c67f0_normalize(std::span<u8> ram);
// fn @ 0x19BEB8(p, v, w): writes the 4-byte record {u16 v, u8 1, u8 w} at p+0/p+2/p+3 and
// returns 1 (callers fill a 4-byte table entry this way; meaning unknown).
u32 store_u16_flag_u8(std::span<u8> ram, u32 p, u32 v, u32 w);
// fn @ 0x1B4108(): clears u32@0x3577FC/0x357800/0x357804/0x357808, the recorder counters
// (frame_data.md; round_flow.md §7).
void flow_clear_3577fc_quad(std::span<u8> ram);
// fn @ 0x1AC738(): when u32@0x2A8BF8 == 7, calls 0x1AC228(u32@0x2A9420, u32@0x2AF250) and then
// 0x1AC228(u32@0x2A9424, u32@0x2AF250) — the two fighter pointers with the kind word, each read
// after the previous call returns; returns the second call's v0, or the gate value when it is
// not 7 (round_flow.md: the last call of the round end; 0x1AC228 dispatches on the kind to
// 0x1D36B8, which reads u16@(a0+0x3E) — the fighter's model index — so this looks like a
// per-fighter resource release; meaning unverified).
u32 flow_call_1ac228_pair(std::span<u8> ram,
                          u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x1D5EE0(a0, stack float s, f12..f19): fills the 0x40-byte block at a0 from the global
// float registers — with acc = f17·s and d = s − f19 (single-rounded fused ops, ee_float):
// +0x00 f13·f12, +0x14 f14·f12, +0x20 f15, +0x24 f16, +0x28 (acc − f18·f19)/d, +0x2C 1.0,
// +0x38 s·f19·(f18 − f17)/d, the quads at +0x00/+0x10/+0x30 zeroed first. Returns f0 = d; the
// original also leaves the FPU accumulator f17·s, which the port cannot model (callers
// re-initialise it: the R5900 ABI keeps no value in the accumulator across calls). The callers
// (0x216BB8, 0x2480C8) store the returned f0 as the next call's stack argument; meaning unknown.
u32 obj_init_floats_40(std::span<u8> ram, u32 a, u32 s, const u32* f);
// fn @ 0x206A78(dst, pa, pb, f12 = t): per lane (VU0 vmulx/vadd through the stack) writes
// *pa·t + *pb·(1 − t) to the 16-byte quad at dst & ~15 (the 1 − t is an FPU sub.s) and then
// clears u32@(dst + 0xC) — the w lane reads 0 even when dst is unaligned. The quad reads mask
// like the interpreter's lqc2. Meaning unknown (a pose blend).
void obj_lerp_quad_w0(std::span<u8> ram, u32 dst, u32 pa, u32 pb, u32 t);
// fn @ 0x21CB58(a1, a2, call) -> f0: the XZ-plane distance between the quads at pa and pb —
// (pa − pb)² through the vec macros 0x1D4D38/0x1D4D78, then f0 = sqrt(x² + z²) (the hardware
// sqrt.s). When f0 is NaN (only from NaN inputs) it calls the SDK sqrtf error wrapper 0x298110
// (sdk_libm.md) through call with f12/f0 set — the integer hook cannot carry those, and with
// the shipped u32@0x353D2C == −1 the wrapper only saves/restores and returns v0 = −1. The
// camera director 0x21D8D0 stores the returned f0 at its struct +0x3C (camera.md).
u32 flow_dist_xz(std::span<u8> ram, u32 pa, u32 pb,
                 u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x21CA58(a1, a2, call) -> f0: the same shape as 0x21CB58 over all three lanes — the 3D
// distance sqrt(x² + y² + z²) between the quads at pa and pb (the difference and the squares
// through the vec macros 0x1D4D38/0x1D4D78 into the stack, summed by two add.s, then the
// hardware sqrt.s), with the same SDK sqrtf error wrapper 0x298110 on the NaN path.
u32 flow_dist_3d(std::span<u8> ram, u32 pa, u32 pb,
                 u32 (*call)(std::span<u8>, u32, const u32*, u32));
// The outside calls of flow_fighter_distance: hook_call_f (the SDK sqrtf wrapper takes f12).
struct FlowDistanceHooks {
    u32 (*call)(std::span<u8>, u32 addr, const u32* args, u32 n, const u32* fargs, u32 nf);
};
// fn @ 0x1A4CE8() -> v0: the distance between the two fighters P0 = u32@0x2A9420 and
// P1 = u32@0x2A9424 (frame_spine.md). With dx = f(P0+0xE00) − f(P1+0xE00) and dy likewise at
// +0x8, the distance is the hardware sqrt.s of dx² + dy²; only when that is NaN does the SDK
// sqrtf error wrapper 0x298110 (sdk_libm.md) run, on the same value through h.call, and its f0
// become the distance. Then, with k the number of the two fighters whose character id +0x42 is
// 0xB, the distance always goes to f@0x356060 (the AI distance scratch, ai.md) — that store is
// the branch's delay slot — and to both fighters' +0x20C, while the excess distance − 40.0·k,
// clamped at 0, goes to both +0x1C4 and +0x1C8. v0 is P1.
u32 flow_fighter_distance(std::span<u8> ram, const FlowDistanceHooks& h);
// fn @ 0x1B1C78(s0, dst, pt): the perpendicular distance from the point (f@pt, f@(pt+8)) to the
// line through (f@(s0+0x20), f@(s0+0x28)) with slope f@(s0+0x38) — |num| / sqrt(slope² + 1.0)
// with num = (slope·x0 − z0) + (z − slope·x), the SDK sqrtf wrapper 0x298110 standing in for the
// hardware sqrt.s on the NaN path exactly as in flow_fighter_distance. That distance, times
// f@(s0+0x3C) and truncated to an int plus u32@(s0+0x44), indexes the 1024-float table at
// s0+0x5C: the index is the distance's remainder modulo 1024 (rounded up to the next multiple of
// 1024 before the subtraction when the index is negative, so it runs from −1 to 1023), and
// f@(s0+0x30) times the table entry scales the quad at s0+0x10 into dst (the jal 0x1D4DD8,
// sdk::quad_scale3; its a2 is the "index not negative" flag, which it ignores). The caller
// 0x1B2118 runs this over the three stage records at 0x3580F0 (stride 0x1060) to place a fighter
// (juggle_walls.md §13).
void flow_line_dist_quad(std::span<u8> ram, u32 s0, u32 dst, u32 pt, const FlowDistanceHooks& h);
// fn @ 0x1B2118(out, f12 = x, f13 = y, f14 = z): the sum of the three stage line quads at
// 0x3580F0 (stride 0x1060) at the point (x, y, z). The result starts as the quad (0, 0, 0, 1.0)
// (the jal 0x2A23C4 zeroes the 16 bytes and w is then set to 1.0), and every slot whose first word is
// not 0 contributes flow_line_dist_quad's quad for that slot, added lane by lane (the jal
// 0x1D4CF8, vec::add4_to). The 16 bytes go to out (the lq/sq pair). The fighter movement calls it
// with out = f+0x660 and the fighter's position, then scales that quad by f+0x670
// (juggle_walls.md §13). `sp` is the port's frame: the original keeps the result, the per-record
// quad and the point there.
void flow_stage_lines_quad(std::span<u8> ram, u32 out, u32 x, u32 y, u32 z, u32 sp,
                           const FlowDistanceHooks& h);
// fn @ 0x21D868(table, x, y, call): the same distance over the two table rows of x and y — each row
// is the 16 bytes at table + 16·s16(obj+0x3C) + 0x10 (the jal 0x21D770, flow_copy16_by_3c), and the
// f0 of the jal 0x21CA58 is stored at u32@(table + 0x38). Same NaN path as flow_dist_3d; the
// camera director family (camera.md §6), meaning of the stored distance unknown.
u32 flow_set_38_dist_3d(std::span<u8> ram, u32 table, u32 x, u32 y,
                        u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x21D8D0(table, x, y, call): the same with the XZ-plane distance (the jal 0x21CB58) stored at
// u32@(table + 0x3C).
u32 flow_set_3c_dist_xz(std::span<u8> ram, u32 table, u32 x, u32 y,
                        u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x21CB00(_, pa, pb, call): the y-lane distance of two quads — the two vec macros square the
// difference of every lane into the frame, but only the y lane's square (lwc1 0x4($sp)) reaches the
// hardware sqrt.s, so f0 = |pa.y − pb.y| up to the two roundings. Same NaN path as flow_dist_3d;
// a0 is unused.
u32 flow_dist_dy(std::span<u8> ram, u32 pa, u32 pb,
                 u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x21D938(table, x, y, call): the third of the family, with the y-lane distance (the jal
// 0x21CB00) stored at u32@(table + 0x40) — the two rows' height difference.
u32 flow_set_40_abs_dy(std::span<u8> ram, u32 table, u32 x, u32 y,
                       u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x21D788(cam, f): the camera block's per-side floor height (camera.md §6). With
// side = s16@(f+0x3C): u16@(f+0x168) == 0x73 copies the bone-0 world position to the frame
// scratch (the jal 0x21D528) and takes the stage floor height under it (the jal 0x189D18,
// f0 through the hook); else the round state record lw 0x2DFBBC == 0x2DFC44 or 0x2DFC84 takes
// the f32 at f+0x4; else the f32 at R+0x4C of the per-side object block R = the jal 0x186C68
// (0x1CE6DA0 + 0x54·(side & 1)). A value equal to the f32 at 0x356C58 becomes 0.0; the value
// is stored at cam + 0x30 + 4·side and the return is cam + 4·side (the residue v0).
u32 flow_cam_floor_by_side(std::span<u8> ram, u32 cam, u32 f, u32 sp,
                           u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x21D548(cam, f): the camera block's per-side record write (camera.md §6). With
// idx = s16@(f+0x3C) and rec = cam + 0x10·idx: the bone-0 world position goes to rec+0x10
// (the jal 0x21D528), then with mode = s16@(f+0x40) a mode of 8, 0x10 or 0x11 overwrites
// rec+0x10/rec+0x18 with the f32s at f+0x14/f+0x1C. When u32@(f+0xC0) equals the move-0x8001
// record (the jal 0x1A0250) the record is finished: mode 8 stops here; mode 0x10/0x11 or any
// other mode (which first rewrites rec+0x10/rec+0x18 from f+0x0/f+0x8) sets rec+0x14 to
// flow_f32_by_3c(0x2CA540, f) + the f32 at table + 4·mode, the table being 0x317CD8 when
// s16@(f+0x42) == 0x12 and 0x317C88 otherwise. Always rec+0x1C = 1.0 and the return is rec.
u32 flow_cam_record_write(std::span<u8> ram, u32 cam, u32 f);
// fn @ 0x21D6C8(cam, f): flow_cam_record_write plus a mode-4 clamp. When s16@(f+0x40) != 4 the
// return is the residue 4 of the compare. Otherwise, with v = flow_f32_by_3c(cam, f) + 1008.0:
// when v is below the f32 at rec+0x14 (c.lt.s, so NaN never writes) v is stored there and the
// return is rec; when it is not, the return is the residue s16@(f+0x3C) << 2 of the jal 0x21D850.
// The bc1f is not a likely branch, so the second 0x21D850 call re-reads the same word.
u32 flow_cam_record_min_1008(std::span<u8> ram, u32 cam, u32 f);
// fn @ 0x1D3F10(): clears u32@0x2B61EC and u32@0x2B61F4 (round_flow.md §7; meaning unknown).
void flow_clear_2b61ec_pair(std::span<u8> ram);
// fn @ 0x1E5070(n): the per-player character file, u32@(0x3578A0 + 4·n) (modes.md).
u32 flow_player_file(ByteSpan ram, u32 n);
// fn @ 0x1E2FA0(i): the character id of per-file table entry i — the s16 at 0x30E100 + 0x1C·i
// (modes.md §4.2: the file table's +0 field).
s32 file_char_id(ByteSpan ram, u32 i);
// fn @ 0x1E2E60(f): the +0x10 s32 of the file entry for the fighter's char id —
// u32@(0x30E100 + 0x1C·(s16 f+0x48) + 0x10) (modes.md §4.2; meaning unknown).
u32 file_id_10(ByteSpan ram, u32 f);
// fn @ 0x23F530(i): the 64-byte record at 0x31FC40 + 64·n, where n = file_id_10 of the fighter at
// u32@(0x2A9420 + 4i); 0 when n ≥ 21 (unsigned). Meaning unknown.
u32 fighter_record_31fc40(ByteSpan ram, u32 i);
// fn @ 0x249E28(x, f): with b = u32@(x+0x68) and k = u32@(b+4), adds the float f to the f32 at
// b+0x14 and to the one at b+0x30+16k+0x14; returns b+0x30+16k+0x10. Meaning unknown.
u32 obj_add_f32_14_pair(std::span<u8> ram, u32 x, u32 f);
// fn @ 0x1AA008(): 0 unless u32@0x3577F0 = 1 and the s32 at 0x3577F4 is ≤ 0; then it calls
// 0x250CD8(8, 0, 0, 0) through call, sets u32@0x3577F0 = 2 and returns 1. Meaning unknown.
u32 flow_3577f0_gate_call_250cd8(std::span<u8> ram,
                                 u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x1EC490(): byte 0x75 of the options block (options_block_ptr() + 0x75) — set when the
// THEATER mode is unlocked (menus.md §mode table).
u32 options_theater_flag(ByteSpan ram);
// fn @ 0x20D680(): u32@0x3579A8 when u32@0x2A8BF8 == 7, else 0 (meaning unknown).
u32 flow_get_3579a8_if7(ByteSpan ram);
// fn @ 0x1E8930(v): s16@0x3578B4 when u8@0x2A8C26 == v, else 0 (meaning unknown).
s32 flow_get_3578b4_if(ByteSpan ram, u32 v);
// fn @ 0x1E8870(): stores 0 into the u16 at 0x3578B4 (meaning unknown; flow_enable_port calls
// it on every enable).
void flow_clear_3578b4(std::span<u8> ram);
// fn @ 0x1DE1D0(i): stores 0 into u32@(0x357870 + 4·i) and returns 0x357870 (the addiu result;
// the array is indexed by port in the 0x1DE450 family; meaning unknown).
u32 flow_clear_357870_slot(std::span<u8> ram, u32 i);
// fn @ 0x1DE450(i, force): returns 0 when the pending word u32@(0x357870 + 4·i) is 0, or when
// the resource slots are not all ready (slots_all_48_zero_1c_in_3_4) and force == 0. Else
// clears 0x3578B4, pad_active_set(i, 1), clears the pending word and returns 1 (inferred:
// enable port i once its resources are loaded, or forced).
u32 flow_enable_port(std::span<u8> ram, u32 i, u32 force);
// fn @ 0x213F40(i, v): stores u32@(0x1B3D6C0 + 12·i + 4) = v and returns the base 0x1B3D6C0
// (callers add a record offset to it; meaning unknown).
u32 flow_set_1b3d6c0_4(std::span<u8> ram, u32 i, u32 v);
// fn @ 0x213E08(i): with m = flow_mode() (u32@0x357D38, the jal 0x1978A0) and k = m − 4 unsigned,
// copies u32@(0x1B3D6C0 + 12·i) to u32@(0x1B3D6C0 + 12·i + 8) — but only for the cases the
// original's jump table at 0x313150 routes to that body: k < 10 and k in {0, 2, 3, 5, 7, 9}
// (modes 4, 6, 7, 9, 11, 13). Every other mode, including k >= 10, returns without writing.
void flow_copy_1b3d6c0_0_8(std::span<u8> ram, u32 i);
// fn @ 0x202208(rec): applies a static-setup record once per type (the static setup tree
// 0x202D78 feeds it). With s1 = s8@(rec+8) and flag = 0x39B230 + 4·s1: s1 == −1 returns −1; a
// set flag returns the flag's address; s1 outside 0..5 (the sltiu test — negatives included)
// sets the flag and returns its address. Else the jump table at 0x311270 routes on s1: the
// record's u16@(rec+2) must be 0x13 (types 0, 1, 4), 4 (type 2), 0x3D (type 3) or 0x44 (type
// 5); on the match, buffer_table_get(s16@(rec+4)) (the jal 0x205CE8) plus u32@(rec+0x3C) goes
// into flow_set_1b3d6c0_4(s1, ·) (the jal 0x213F40). flow_copy_1b3d6c0_0_8(s1) (the jal
// 0x213E08) then always runs; types 0/1 add rec48_1cdb1b0_clear9(s16@(rec+6)) (the jal
// 0x23A4C0) and type 2 adds flow_clear_357338_pair and flow_clear_node_pool (the jals
// 0x23F660, 0x2332E8). Sets the flag and returns its address.
u32 flow_setup_once_39b230(std::span<u8> ram, u32 rec);
// fn @ 0x217020(p): copies the 16 bytes at 0x1CC98C0 (camera block, camera.md §2) to p.
void flow_copy_1cc98c0(std::span<u8> ram, u32 p);
// fn @ 0x217038(p): copies the 16 bytes at 0x1CC98D0 (camera block, camera.md §2) to p.
void flow_copy_1cc98d0(std::span<u8> ram, u32 p);
// fn @ 0x21D850(table, obj): the f32 (raw bits) at table + 4·s16(obj+0x3C) + 0x30 — a float
// table indexed by the s16 at obj+0x3C (callers in the display area; meaning unknown).
u32 flow_f32_by_3c(ByteSpan ram, u32 table, u32 obj);
// fn @ 0x21D770(table, dst, obj): copies the 16 bytes at table + 16·s16(obj+0x3C) + 0x10 to
// dst — a 16-byte-entry table indexed by the s16 at obj+0x3C (display-area callers; meaning
// unknown).
void flow_copy16_by_3c(std::span<u8> ram, u32 dst, u32 table, u32 obj);
// fn @ 0x21CF30(_, p, a, b, c, d in f12..f15): whether the point (f32@p, f32@p+8) lies in the
// box whose x range is the min/max of (a, c) and whose z range is the min/max of (b, d) — the
// min/max come from c.lt.s, so a NaN operand takes the high side and every NaN compare fails.
// 1 inside, 0 outside.
u32 flow_box_test_xz(ByteSpan ram, u32 p, u32 a, u32 b, u32 c, u32 d);
// fn @ 0x21CFD8(table, objA, objB) (camera.md §6 family): 0 when the collision-off flag
// u32@0x356C08 == 1 or the ground state u32@0x357D5C != 5. Else copy the table rows of objA
// and objB (flow_copy16_by_3c) to the frame and, when neither row's (x, z) lies in the box at
// f32[4]@0x355744 (flow_box_test_xz), 0. Then 0 when the layer-1 max height under the first
// row equals f32@0x356C50; else 1 when the second row's differs from it, 0 when it equals.
u32 flow_box_floor_test(std::span<u8> ram, u32 table, u32 objA, u32 objB, u32 sp);
// fn @ 0x207630(i, a1) (sp = the port's frame base): blend a direction into state record i.
// Nothing when s16@0x357978 <= 0. With s0 = 0x1B21790 + 0x50·i and t = cvt.s.w(s16@0x357978):
// when the round state record u32@0x2DFBBC is 0x2DFC44 or 0x2DFC84 (the flow_cam_floor_by_side
// gate) f20 = (t − f32@(u32@0x2DFBBC + 0x18)) · f32@0x3553D4, else f20 = t · f32@0x3553D8.
// With d = quad@0x1B21920 − *a1 (lqc2/sqc2 mask & ~15) and len = √(d.x²+d.y²+d.z²) (sqrt.s),
// f20 ·= progress_ratio(len, 1008.0, f32@0x3553DC). Then d is normalised (0x1D4E90) onto the
// frame and obj_lerp_quad_w0 blends: u32@(s0+4)+0x70 = d·f20 + itself·(1 − f20), and
// u32@(s0+4)+0x60 = (s0+0x40)·f20 + itself·(1 − f20). Meaning unknown.
void flow_blend_dir_to_state(std::span<u8> ram, u32 i, u32 a1, u32 sp);
// fn @ 0x222408(): clears u32@0x1CC9CB4 and u32@0x1CC9CB8 (round_flow.md §7; meaning unknown).
void flow_clear_1cc9cb4_pair(std::span<u8> ram);
// fn @ 0x197DB8(): the u32 at 0x357784, cleared at the end of the hit phase (frame_spine.md).
u32 flow_get_357784(ByteSpan ram);
// fn @ 0x19A330(): the u32 at 0x357788, an argument of the round-end presentation call 0x222FE8
// (round_flow.md).
u32 flow_get_357788(ByteSpan ram);
// fn @ 0x1A7270(): the u32 at 0x3577E0, tested by requirement ids 0xd0/0xd1 (requirements.md).
u32 flow_get_3577e0(ByteSpan ram);
// fn @ 0x1DE760(): the u32 at 0x357864, a snapshot of the meter counter 0x357860 (round_flow.md).
u32 flow_get_357864(ByteSpan ram);
// fn @ 0x1DFFD0(): the s8 at 0x3564B8, the pending save-prompt choice (round_flow.md); lb
// sign-extends, so the result is the byte as a signed int.
s32 flow_get_3564b8(ByteSpan ram);
// fn @ 0x1E9E20(): the u32 at 0x356710, a free-running counter incremented by 0x1E9E10; callers
// mask its low bits for a frame phase (inferred).
u32 flow_get_356710(ByteSpan ram);
// fn @ 0x1B9E48(v): u32@0x3560F0 = v, the view probe's gate word (view_probe.md §2).
void flow_set_3560f0(std::span<u8> ram, u32 v);
// fn @ 0x1BAE50(): the f32 at 0x357814, from the stage table row of the sub-mode
// (fighter_setup.md); the result is the float's bits.
u32 flow_get_357814(ByteSpan ram);
// fn @ 0x1BAE58(): the f32 at 0x357818, the other stage table float of the sub-mode row
// (fighter_setup.md); the result is the float's bits.
u32 flow_get_357818(ByteSpan ram);
// fn @ 0x27D830(a, b) / 0x27DF50(a, b): stores u32@0x1E375E0+0x10 = a and u32@0x1E375E0+0x14 = b;
// when either is 0 it sets word `word` of the 0x1CC9420 table to 1 (flow_set_1cc9420; 0x63 in
// 0x27D830, 0x6C in 0x27DF50), otherwise it clears u32@0x1E375E0+8 (fighter_setup.md; meaning
// unknown).
void flow_set_1e375e0_pair(std::span<u8> ram, u32 a, u32 b, u32 word);
// fn @ 0x1BB590(): the game-flow state, the u32 at 0x357830 (move_setup.md).
u32 flow_state(ByteSpan ram);
// fn @ 0x1BB4A8(): an always-true gate. The original calls flow_state() up to five times,
// comparing against 5, 6, 0x12 and 0xE, but every path — the matches and the fall-through —
// returns 1, and flow_state is a pure read, so the gate is simply 1 (juggle_walls.md §6.13).
u32 flow_gate_one(ByteSpan ram);
// 0x19AA48(): one fight frame. Returns the game-flow state (0x1BB590) as s16.
s32 fight_frame(std::span<u8> ram, const FrameHooks& h);
// 0x19A3E8(): the frame head (pads, round bookkeeping). Returns 1 when 0x1A8F70 says the round
// object is idle (the "play" flag the two phases take).
u32 frame_head(std::span<u8> ram, const FrameHooks& h);
// 0x19A460(play): the movement phase.
void frame_movement(std::span<u8> ram, u32 play, const FrameHooks& h);
// 0x19A7B0(play): the hit phase.
void frame_hits(std::span<u8> ram, u32 play, const FrameHooks& h);
// fn @ 0x2259D0(f, other, flag): the animation command processor of the hit-phase tail
// (frame_spine.md §5.3 steps 7-8, anim_cmd.md §2). It walks the u16 command stream at
// u32@(u32 f+0xC0 + 0x20) (at most three commands, 0xFFFF-terminated) through the jump table at
// 0x31CB10, plays the reaction/impact sounds and queues the reaction moves, and ends with the
// idle-sound and bone-count tail. v0 is a residue no caller reads. The unported callees 0x2256B0
// and 0x2254F8 run through `call`; every other callee is dispatched.
void anim_cmd_step(std::span<u8> ram, u32 f, u32 other, u32 flag,
                   u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x226370(a0, a1): the reaction processor (frame_spine.md §5.3 step 9, anim_cmd.md §4).
// Only in mode 9: it drains the reaction queues at 0x1CCA948..0x1CCA95C (the records
// 0x2259D0 wrote), plays the queued sounds over the impact-sound block, runs 0x2259D0(f, other, 1)
// on every fighter in state 6, and clears the queues (0x226338). v0 is always 0.
u32 reaction_step(std::span<u8> ram, u32 a0, u32 a1,
                  u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x207B80(id, quad): the render-side end-pose apply (anim_cmd.md §5, frame_spine.md §4.2).
// Returns immediately in mode 6. It weights the bone records of the block 0x1B21790 + 0x50·id by
// the inverse distance to `quad` (the rsqrt/div passes), blends the per-`fp` bone quads into the
// two output quads, applies the 0x1B21870/0x1B21890 and 0x1B21850 overrides, and ends with
// 0x207630(id, quad, 2). v0 is 0x207630's, unread by the callers.
void end_pose_apply(std::span<u8> ram, u32 id, u32 quad,
                    u32 (*call)(std::span<u8>, u32, const u32*, u32));
// fn @ 0x1B11E0(f): the per-frame tick of the secondary animation layer (secondary_anim.md):
// the motion bank at u32 f+0xED4 with time f32 f+0xEDC, index u16 f+0xEE0 and phase counter
// u16 f+0xEE2. Runs only with u32 f+0x4C == 0 and flow_mode() ≠ 6; the phase machine keys on
// s16 f+0x42 (4 and 9) and on the move record's frame window u8 rec+0x1D/+0x1E, the flag bit
// 0x400 of u32 f+0xC8 and (for 9) the bits 0x204 of the same word. v0 is a residue no caller
// reads.
void secondary_anim_step(std::span<u8> ram, u32 f);

} // namespace t4r::fight
