#pragma once
// From the main menu to the character select (docs/specs/menus.md §10): the launch of a mode, what the menu
// lets go of, and the set-up of the select's resources and draw state.

#include <span>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// The launch.
void mode_launch(std::span<u8> ram, StepCall call, u32 kind, u32 pads);               // 0x1DD7F8
void first_port_set(std::span<u8> ram, StepCall call, u32 port);                      // 0x1DE6A8
void select_cell_reset(std::span<u8> ram, StepCall call, u32 port);                   // 0x1E4EE8
void ladder_draw(std::span<u8> ram, StepCall call, u32 fights, u32 sp);               // 0x1E7240
void step_script_load(std::span<u8> ram, u32 script, s32 line);                       // 0x1DE808
void sound_byte(std::span<u8> ram, u32 v);                                            // 0x222DD8
void backdrop_release(std::span<u8> ram, StepCall call);                              // 0x1FE5B8
void players_count(std::span<u8> ram, StepCall call, u32 game);                       // 0x1DECD8

// The select's resources (mode 6, sub-states 0 and 1).
void select_request(std::span<u8> ram, StepCall call);                                // 0x1F7410
u32 select_requested_loaded(std::span<u8> ram, StepCall call);                        // 0x1F74D8
void select_pictures(std::span<u8> ram, StepCall call);                               // 0x1F7538
void select_release(std::span<u8> ram, StepCall call);                                // 0x1F7670
u32 picture_table(std::span<u8> ram, StepCall call, u32 record, u32 to, s32 count, u32 sp); // 0x24F220
void picture_place(std::span<u8> ram, StepCall call, u32 picture, u32 rec, u32 tcc, u32 tfx); // 0x1DD110
void select_sound_request(std::span<u8> ram, StepCall call, u32 kind);                // 0x225348
u32 select_sound_loaded(std::span<u8> ram, StepCall call, u32 kind);                  // 0x2253C8
void select_voice(std::span<u8> ram, StepCall call, u32 kind);                        // 0x225418
void select_music(std::span<u8> ram, StepCall call, u32 track);                       // 0x222EF0
void backdrop_start(std::span<u8> ram, StepCall call);                                // 0x1FE520
u32 fighter_ready(std::span<u8> ram, StepCall call, u32 port);                         // 0x202510
void fighter_files_pump(std::span<u8> ram, StepCall call);                            // 0x202638
void quad_set(std::span<u8> ram, u32 w, u32 h, u32 at);                               // 0x1F22C8 (f32 bits)
void select_draw_init(std::span<u8> ram, StepCall call, u32 sp);                      // 0x1F6B88

} // namespace t4r::fight
