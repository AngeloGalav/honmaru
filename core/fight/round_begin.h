// The start of a fight (J8.5): mode 4's state 10 and the routines that reset the stage, the sounds, the score
// and the fighters. Ported from docs/specs/fight_states.md §6.

#pragma once

#include <functional>
#include <span>
#include <vector>

#include "base/bytes.h"
#include "base/ee_float.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

u32 fight_state_begin(std::span<u8> ram, StepCall call, u32 g);                  // 0x1DF830, state 10
void fight_begin(std::span<u8> ram, StepCall call, bool cpu0, bool cpu1);        // 0x198B48
void fighter_health_set(std::span<u8> ram, u32 fighter);                         // 0x1971D8
void fight_music(std::span<u8> ram, StepCall call, u32 side);                    // 0x19A338
u32 stage_music(std::span<u8> ram, StepCall call, s32 stage, u32 side);          // 0x2226F0
void stage_reverb(std::span<u8> ram, StepCall call, u32 stage);                  // 0x223C28
void sound_reverb_queue(std::span<u8> ram, u32 a, u32 b, u32 c, u32 d);          // 0x222C98
void replay_match_info(std::span<u8> ram, StepCall call);                        // 0x19AD98
void stage_waves_begin(std::span<u8> ram, StepCall call, u32 stage);             // 0x1B1FE0
void wave_clear(std::span<u8> ram, u32 wave);                                    // 0x1B1FB0
// The slow part of every stage's waves, to be run once on a thread to spare: a fight that finds it done begins at once.
std::function<void()> waves_beforehand(std::span<const u8> ram);
// Where the flow is after so many steps, for a port that keeps them in a file: all that is known by now, and more to know.
struct FlowPlace {
    u64 steps;
    u32 dt, beta, x, y, z, spare;
};
std::vector<FlowPlace> flow_known();
void flow_know(std::span<const FlowPlace> places);
u32 wave_begin(std::span<u8> ram, StepCall call, u32 at, u32 kind, ee::F f12, ee::F f13); // 0x1B1D70
void first_taunt_pick(std::span<u8> ram, StepCall call);                         // 0x1D3E78
void rows_1b217c0_clear(std::span<u8> ram);                                      // 0x2074F0
void vec_divide(std::span<u8> ram, u32 to, u32 from, ee::F by);                  // 0x1D4E20
void hud_counters_clear(std::span<u8> ram);                                      // 0x1FA7E0
void film_begin(std::span<u8> ram, StepCall call);                               // 0x268FF8
void stage_sounds_begin(std::span<u8> ram, StepCall call, u32 stage);            // 0x221E08
void stage_sound_waver(std::span<u8> ram, StepCall call, u32 sound);             // 0x221CF0, stage 13's each frame
void stage_sound_play(std::span<u8> ram, StepCall call, u32 volume, u32 id, s32 owner); // 0x221650
void stage_sound_place(std::span<u8> ram, StepCall call, u32 to, u32 id);        // 0x1A8918

u32 fight_state_entrance(std::span<u8> ram, StepCall call, u32 g);               // 0x1DF968, state 12
void ladder_replace_stage(std::span<u8> ram, s32 count);                      // 0x1E7BA8
void score_begin(std::span<u8> ram, StepCall call);                              // 0x1F1530
void score_rounds_count(std::span<u8> ram);                                      // 0x1F0E30
void score_marks_clear(std::span<u8> ram);                                       // 0x1F1228

} // namespace t4r::fight
