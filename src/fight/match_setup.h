#pragma once
// Mode 4's first states: which fight comes next, who is in it and where (docs/specs/fight_states.md).

#include <span>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

void fight_mode(std::span<u8> ram, StepCall call);                                   // 0x1DEB40
u32 fight_state_match(std::span<u8> ram, StepCall call, u32 game);                   // 0x1DED90, state 1
u32 step_script_next(std::span<u8> ram);                                              // 0x1DEA00
u32 fight_state_step(std::span<u8> ram, StepCall call);                              // 0x1DF1E8, state 3
void match_characters(std::span<u8> ram, StepCall call, u32 game);                   // 0x1DF0B0
void match_character_set(std::span<u8> ram, StepCall call, u32 fighter, u32 file);   // 0x1DF020

void match_attract(std::span<u8> ram, StepCall call, u32 sp);                        // 0x1E6FE0
void match_arcade(std::span<u8> ram, StepCall call, u32 game);                       // 0x1E89C8
void match_story(std::span<u8> ram, StepCall call, u32 game);                        // 0x1E9510
void match_force(std::span<u8> ram, StepCall call, u32 game);                        // 0x1E9798
void match_team(std::span<u8> ram, StepCall call, u32 game);                         // 0x1E9090
void match_survival(std::span<u8> ram, StepCall call, u32 game);                     // 0x1E98F0

u32 story_costume(std::span<u8> ram, StepCall call, u32 file, u32 fight);            // 0x1E7C98
void team_start(std::span<u8> ram, StepCall call, u32 game);                         // 0x1E8F80
void team_fill(std::span<u8> ram, StepCall call, u32 human, u32 side, u32 other, u32 sp); // 0x1E7E80
u32 least_used_stage(std::span<u8> ram, StepCall call, u32 game, u32 fight, u32 history, u32 spread,
                     u32 sp);                                                        // 0x1E86D8, 0x1E8558
u32 survival_rank(std::span<u8> ram, StepCall call, u32 file, u32 wins);             // 0x1EA418
u32 survival_opponent(std::span<u8> ram, StepCall call, u32 game, u32 own, u32 fight, u32 sp); // 0x1E8368
u32 slots_by_use(std::span<u8> ram, StepCall call, u32 game, u32 to, u32 mask, s32 by); // 0x1E7D70
u32 slot_use(std::span<u8> ram, StepCall call, u32 slot);                            // 0x1EAC90

} // namespace t4r::fight
