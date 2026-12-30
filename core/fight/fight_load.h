#pragma once
// Mode 4's loading states: the VS screen's files, the fighters' and the stage's, the fight's 2D
// (docs/specs/fight_states.md §3).

#include <span>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

u32 fight_state_vs_request(std::span<u8> ram, StepCall call);              // 0x1DF248, state 4
u32 fight_state_vs_setup(std::span<u8> ram, StepCall call);                // 0x1DF2B0, state 5
u32 fight_state_files(std::span<u8> ram, StepCall call);                   // 0x1DF540, state 6
// The port's: the fight's picture is still being made, so the VS screen stays, as if a file were not in yet. False on the console and in every test.
inline bool vs_held = false;
u32 fight_state_vs(std::span<u8> ram, StepCall call, u32 game);            // 0x1DF620, state 7
u32 fight_state_vs_end(std::span<u8> ram, StepCall call, u32 game);        // 0x1DF720, state 8
u32 fight_state_hud(std::span<u8> ram, StepCall call);                     // 0x1DF7B8, state 9
u32 fight_state_wait(std::span<u8> ram, StepCall call, u32 game);          // 0x1DF920, state 11

u32 vs_frame(std::span<u8> ram, StepCall call, u32 game);                  // 0x1DF300
void vs_request(std::span<u8> ram, StepCall call);                         // 0x1FA028
u32 vs_loaded(std::span<u8> ram, StepCall call);                           // 0x1FA1D0
void vs_sound(std::span<u8> ram, StepCall call, u32 side);                  // one of 0x225068's two
void vs_pictures(std::span<u8> ram, StepCall call);                        // 0x1FA280
void vs_draw_init(std::span<u8> ram, StepCall call, u32 sp);               // 0x1F8048
void picture_single(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 sp); // 0x24F190

u32 fighter_buffer(std::span<u8> ram, StepCall call, s32 which);           // 0x205E58
u32 fighter_buffer_offset(std::span<u8> ram, StepCall call, u32 a, u32 b); // 0x205D00
void motion_files_request(std::span<u8> ram, StepCall call, u32 p0, u32 p1); // 0x20B238
void voice_files_request(std::span<u8> ram, StepCall call, u32 p0, u32 p1);  // 0x20B740

void stage_files_pump(std::span<u8> ram, StepCall call);                   // 0x202948, every frame
void stage_water_build(std::span<u8> ram, StepCall call);                  // 0x240168
void stage_specks_build(std::span<u8> ram, StepCall call, u32 to, u32 shape); // 0x23F980
void stage_effects_build(std::span<u8> ram, StepCall call, u32 sp);        // 0x233338
void stage_effect_flags(std::span<u8> ram, StepCall call);                 // 0x23F5A8

void hud_request(std::span<u8> ram, StepCall call);                        // 0x1F1C10
u32 hud_loaded(std::span<u8> ram, StepCall call);                          // 0x1F1D28
void hud_pictures(std::span<u8> ram, StepCall call);                       // 0x1F1DF8
u32 challenger_check(std::span<u8> ram, StepCall call);                    // 0x1BC198
u32 countdown_step(std::span<u8> ram, StepCall call, u32 port, u32 sound); // 0x1E8878
u32 digits(u32 n);                                                         // 0x27FC40

} // namespace t4r::fight
