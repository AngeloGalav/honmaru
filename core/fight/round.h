#pragma once

// Round flow and the round timer (J4 job 7): the per-frame round state machine and the round-end
// bookkeeping. Facts in docs/specs/round_flow.md. Like the other ports it works on a byte image of EE
// RAM indexed by EE address.

#include "base/bytes.h"

namespace t4r::fight {

// A call the round logic makes outside itself: sound, announcer, HUD text, camera, the sub-mode
// handlers, and the routines not ported yet (the game-flow actions 0x198DD0, the other state handlers).
// addr is the original's entry point, args its integer arguments in order; the result is its v0.
struct RoundHooks {
    u32 (*call)(std::span<u8> ram, u32 addr, const u32* args, u32 n);
    bool game = false; // the calls are the game's: they go where the table says
};

// Every outside call does nothing and returns 0.
const RoundHooks& round_default_hooks();

// Stands for a buffer on the original's stack in an outside call's arguments (the intro's text).
inline constexpr u32 kRoundStackBuffer = 0x5EC;

inline constexpr u32 kRoundState = 0x357830, kRoundPending = 0x357834, kRoundTimer = 0x356064;

// 0x1BB5A8: each fighter's health percentage (+0x6C8).
void round_health_percent(std::span<u8> ram);
// 0x1BB5E8: the result code of the round flags (0 KO, 1 time-out, 2 double KO, 3 perfect, 4 close win).
u32 round_result_code(ByteSpan ram);
// 0x1BBC08: the tie-break winner index.
u32 round_tie_break(ByteSpan ram);
// 0x1BB628: the winner-voice countdown.
void round_voice_countdown(std::span<u8> ram, const RoundHooks& h = round_default_hooks());
// 0x1BB6D0: the round start, picking game-flow action 2 or 3.
void round_start(std::span<u8> ram, const RoundHooks& h = round_default_hooks());
// 0x1BBC70: the round result flags (0x357838).
void round_result(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h = round_default_hooks());
// 0x1BBE70: the score (rounds won, result marks), then the match result when it is decided.
void round_score(std::span<u8> ram, u32 a, u32 b);
// 0x1BBB28: the match result bytes.
void round_match_result(std::span<u8> ram, u32 a, u32 b);
// 0x1973E8: the health each fighter carries to the next round (+0x6C4).
void round_carry_health(std::span<u8> ram, u32 a, u32 b);
// 0x26ACA8: the fight-time totals of mode 6.
void round_time_totals(std::span<u8> ram);
// 0x1BE540: 1 when the match is over (the round limit reached, or a fighter has the rounds to win).
u32 round_match_over(ByteSpan ram, u32 a, u32 b);
// 0x1989C0: 1 when fighter f's current move is on its last frame or f+0x272 is set.
u32 round_move_done(ByteSpan ram, u32 f);
// fn @ 0x198A00(a, b): 1 when either fighter's move is done. The original tests b (its a1) first,
// then a (its a0), then b's +0x272 and finally a's, which — all reads being pure — is exactly
// round_move_done(a) || round_move_done(b).
u32 round_move_done_any(ByteSpan ram, u32 a, u32 b);
// fn @ 0x198950(a, b): round_move_done of **one** fighter — b when the round-flow flag
// u8@0x2A8C25 (G+0x2D) is set, a when it is clear.
u32 round_move_done_pick(ByteSpan ram, u32 a, u32 b);
// fn @ 0x1BC2A8: states 0, 0x16, 0x17, 0x19, 0x1A (waiting for a button or a finished move).
void round_state0(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h = round_default_hooks());
// fn @ 0x1BC4A0 / fn @ 0x1BC660: states 1 and 2 (the two fighters' entrances).
void round_state1(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h = round_default_hooks());
void round_state2(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h = round_default_hooks());
// fn @ 0x1BC888: state 4, the round intro.
void round_intro(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h = round_default_hooks());
// fn @ 0x1BCC38: state 8, the wait after the round end.
void round_end_wait(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h = round_default_hooks());
// 0x1BB840: the result text after a round (draw / win / lose / winner name) and the winner voice.
void round_result_text(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h = round_default_hooks());
// 0x1988C8: a fighter's health for the next round.
void round_reset_health(std::span<u8> ram, u32 f, const RoundHooks& h = round_default_hooks());
// fn @ 0x1BCEA8(a, b): the match-end tail of state 9 (round_flow.md §2), called by round_state9
// after pending 0xA. round_set_6d0(0) and return while the match is not over; else the select sound,
// then pending 0x18 with action 0x1D when phase G+0x30 is 7, the main mode is 2, a pad-driven fighter
// has animation 0xE and the fighter with animation 0xE has more rounds than the other; else pending
// 0xA with action 7. No table entry: its only caller, round_state9, calls it directly.
void round_state9_match_end(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h);
// fn @ 0x1BA508(): the extra-fighter reset of the replay start and of the round actions that end
// with it (round_flow.md). Returns 1.
u32 round_extra_fighters_reset(std::span<u8> ram, const RoundHooks& h = round_default_hooks());
// fn @ 0x1BD038: state 9, the replay or the next-round decision.
void round_state9(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h = round_default_hooks());
// fn @ 0x1BD3F0: states 0xA, 0x18, 0x1B, the match end.
void round_match_end(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h = round_default_hooks());
// fn @ 0x1BD7B0: state 0xB, between rounds.
void round_between(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h = round_default_hooks());
// fn @ 0x1BD968: state 0x1C, the fade before the save screen.
void round_fade(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h = round_default_hooks());
// fn @ 0x1BDAD8 / fn @ 0x1BDB80: states 0xD and 0xE/0xF.
void round_state_d(std::span<u8> ram, const RoundHooks& h = round_default_hooks());
void round_state_e(std::span<u8> ram, const RoundHooks& h = round_default_hooks());
// 0x1BDDB0: state 0x11.
void round_state_11(std::span<u8> ram, const RoundHooks& h = round_default_hooks());
// 0x1BDE40: state 0x12, the live round of the mode with the 0x357468 block.
void round_state_12(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h = round_default_hooks());
// 0x1BE060 / 0x1BE100: states 0x14 and 0x15.
void round_state_14(std::span<u8> ram, const RoundHooks& h = round_default_hooks());
void round_state_15(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h = round_default_hooks());
// 0x1BC808: state 3.
void round_state3(std::span<u8> ram, u32 a, u32 b);
// 0x1BCB08: state 5, the live round and its timer.
void round_live(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h = round_default_hooks());
// fn @ 0x1BE1D0: one tick of the round state machine.
void round_tick(std::span<u8> ram, const RoundHooks& h = round_default_hooks());

// The original's 0x199C78: +0x6D0 = v on both fighters and on every fighter in the roster; v == 0
// also clears +0x6D4 on both.
void round_set_6d0(std::span<u8> ram, u32 v);

// The original's 0x197DA8(v): u32@0x357780 = v.
void round_set_357780(std::span<u8> ram, u32 v);

// fn @ 0x1DDDE8(): u8+0x19B = 0 on both fighters (u32@0x2A9420 + 4·side, side 1 then 0), then
// round_set_357780(0). State 0x1D of the round flow (round_flow.md).
void round_clear_19b_pair_set_357780(std::span<u8> ram);

// fn @ 0x19BE08(which, n): 0x2AC860 = 0 and 0x3577C8 = which, then 0x19B2E0(n) when which = 1 or
// 0x19BCA8() when which = 2 (the round-phase setter of round_flow.md's step 2).
void flow_set_3577c8_call_pair(std::span<u8> ram, u32 which, u32 n,
                               u32 (*call)(std::span<u8>, u32, const u32*, u32));

// fn @ 0x1AC478(a0): in the mode block (0x2AF2xx, frame_data.md) sets u32@0x2AF21C = 1 and
// u16@0x2AF228 = 0 (the store rides the beqz delay slot, so it runs even when a0 = 0), and
// sets u16@0x2AF22A = 0xC8 only when a0 ≠ 0. Meaning unknown.
void flow_set_2af21c_1_1ac478(std::span<u8> ram, u32 a0);

// fn @ 0x19BED0(ctl, v, w) -> counter: pushes the 4-byte record {u16 v, u8 1, u8 w}
// (store_u16_flag_u8, the jal 0x19BEB8) onto the record list u32@(ctl+0xC) at index
// counter − 1, with counter = u32@(ctl+8) + 1 when that is < 0x1734 (5940 records). At
// the cap the counter stays 0x1734 (later pushes rewrite the last record) and the
// overflow path runs: 0x19BE08(0, u32@0x356078) (the jal; which 0 only clears 0x2AC860
// and sets 0x3577C8 = 0), 0x357794 = 0 (the jal delay slot) and, when the game mode
// u32@0x2A8BF8 is 7 (bnel), 0x1AC478(1). The caller 0x19BF80 merges runs of equal keys
// into the +2 byte. Meaning unknown.
u32 flow_record_push_19bed0(std::span<u8> ram, u32 ctl, u32 v, u32 w);

// fn @ 0x19BF80(f, sub, raw) -> counter: run-length push onto the record list of the
// control block u32@(f+0xD80). With key = raw & 0xF0FC: with an empty list (counter 0)
// store_u16_flag_u8 writes the first record {u16 key, u8 1, u8 sub} and the counter
// becomes 1 (the jal delay slot). Otherwise the last record at table + 4·counter − 4 is
// compared: a different u16 key pushes a new record (0x19BED0, ctl). Same key and the
// same +3 byte increments the +2 run count; when that would reach 0xFF the byte is put
// back to 0xFE (the sb rides the bnez delay slot, so 0xFF was already stored) and a new
// record is pushed through ctl again — the jal delay slot reloads ctl into a0 before the
// callee runs. Same key, different +3 byte: new record through ctl. Meaning unknown.
u32 flow_record_run_push_19bf80(std::span<u8> ram, u32 f, u32 sub, u32 raw);

// fn @ 0x19C8F8(): the u32 at 0x357798, set while the save prompt is up (round_flow.md).
u32 round_prompt_shown(ByteSpan ram);

// fn @ 0x1BB6C8(): the u32 at 0x357828, set when the human loses a match (round_flow.md §5.3).
u32 round_human_lost(ByteSpan ram);

// fn @ 0x1BE4A8(): the s32 at 0x356100, frames since the round state machine started counting
// (round_flow.md §2).
u32 round_frames(ByteSpan ram);

// The original's 0x199E08(f, o, action): resets fighter f (o is the opponent) for a new round phase.
void round_fighter_reset(std::span<u8> ram, u32 f, u32 o, u32 action, const RoundHooks& h);

// The original's 0x198DD0(action): sets up a round phase (counters, timer, both fighters, camera,
// sound). Actions 0..0x21.
void round_action(std::span<u8> ram, u32 action, const RoundHooks& h);

// The original's 0x1BD008(): round_set_6d0(0), pending state 0xB, then action 6 (the match-not-
// over reset of round_flow.md §"match not over").
void round_reset_action6(std::span<u8> ram, const RoundHooks& h);

} // namespace t4r::fight
