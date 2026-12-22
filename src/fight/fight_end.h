#pragma once

// How a fight ends (J8.5): the states of mode 4 after the live fight, what each mode does with a won or lost match, and the
// record tables. Facts in docs/specs/fight_end.md.

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

// The states of mode 4; `fight` is 0x2A8BF8. The result: nonzero runs the next state in the same frame.
u32 state_replay_over(std::span<u8> ram, StepCall call, u32 fight);    // 0x1E0018, state 20: to the ending or the title
u32 state_scene_over(std::span<u8> ram, StepCall call);                // 0x1DEC70, state 21
u32 state_round_ready(std::span<u8> ram, StepCall call, u32 fight);    // 0x1DEBC8, state 22
u32 state_challenger_load(std::span<u8> ram, StepCall call, u32 fight); // 0x1E04C0, state 23
u32 state_story_won(std::span<u8> ram, StepCall call, u32 fight);      // 0x1DFF88, state 24
u32 state_film(std::span<u8> ram, StepCall call);                      // 0x1E0580, state 29
u32 state_game_over(std::span<u8> ram, StepCall call);                 // 0x1E00D8, state 14
u32 state_game_over_wait(std::span<u8> ram, StepCall call, u32 fight); // 0x1E0128, state 15
u32 state_continue(std::span<u8> ram, StepCall call, u32 fight);       // 0x1E02B0, state 19
u32 state_challenger(std::span<u8> ram, StepCall call);                // 0x1E03E8, state 16
u32 state_challenger_wait(std::span<u8> ram, StepCall call);           // 0x1E0430, state 17

// The end of a match by mode: who won, the next fight or the results.
void end_time_attack(std::span<u8> ram, StepCall call, u32 fight); // 0x1E8C38
void end_story(std::span<u8> ram, StepCall call, u32 fight);       // 0x1E95D8
void end_vs(std::span<u8> ram, StepCall call, u32 fight);          // 0x1E8E80
void end_team(std::span<u8> ram, StepCall call, u32 fight, u32 sp); // 0x1E91B0
void end_survival(std::span<u8> ram, StepCall call, u32 fight);    // 0x1E99E8
void end_force_stage(std::span<u8> ram, StepCall call, u32 fight); // 0x1E9808
void end_force(std::span<u8> ram, StepCall call, u32 fight);       // 0x1E8D70
void story_next(std::span<u8> ram, StepCall call, u32 fight);      // 0x1E9668

void round_music_side(std::span<u8> ram, StepCall call);  // 0x1BB6D0: the entrance of a CPU's or a person's fight
void fight_over(std::span<u8> ram, StepCall call);        // 0x1FDAC8: to the name entry or the title
void wins_in_a_row(std::span<u8> ram, StepCall call, u32 port); // 0x1DE6E0

// The save's marks.
void save_story_seen(std::span<u8> ram, StepCall call);              // 0x1EC450
void save_story_won(std::span<u8> ram, StepCall call, u32 slot);     // 0x1EC4B0
void save_story_unlocks(std::span<u8> ram, StepCall call, u32 slot); // 0x1EC248

// The record tables: the place `value` takes (the ones below move down), or -1; then the record itself.
s32 record_place_time(std::span<u8> ram, StepCall call, u32 slot, u32 value);  // 0x1EA190
s32 record_place_wins(std::span<u8> ram, StepCall call, u32 slot, u32 value);  // 0x1EA330
s32 record_place_score(std::span<u8> ram, StepCall call, u32 slot, u32 value); // 0x1EA650
void record_put(std::span<u8> ram, StepCall call, s32 table, u32 slot, u32 value, s32 place); // 0x1EA788
u32 record_name(std::span<u8> ram, StepCall call, u32 character);              // 0x1FBBC0
void name_entry_ask(std::span<u8> ram, s32 table, u32 character, u32 port);    // 0x1FBA10

// What the results pages start from.
s32 times_total(ByteSpan ram);                                     // 0x266CB0
void results_time_attack(std::span<u8> ram, StepCall call);        // 0x266CF0
void results_team(std::span<u8> ram);                              // 0x265660
void results_survival(std::span<u8> ram, StepCall call, u32 sp);   // 0x266F50

bool film_start(std::span<u8> ram, StepCall call, u32 film, s32 kind, u32 from, u32 length, u32 next, u32 next_length);
// The film player's end, in 0x227BD8 (main mode 8): `how` 0 it played to its end, 1 skipped, 2 the caller took it off. Goes on to
// the mode asked for.
void film_over(std::span<u8> ram, StepCall call, u32 how);
// What the pads (`pressed`: both players' new game buttons) do to the film, as film_over's `how` or 0: any face button or Start
// skips kind 1, a playing side's Start kind 3; Start takes kind 0, the opening, off (0x1DE2C8 hears it: the menu follows).
u32 film_skips(ByteSpan ram, u32 pressed1, u32 pressed2);
 // 0x228580
void film_entry(std::span<u8> ram, s32 film);                                                                            // 0x2296B8

} // namespace t4r::fight
