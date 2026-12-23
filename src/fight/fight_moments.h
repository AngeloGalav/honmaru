#pragma once

// What a KO, a wall throw, the other fighters of Tekken Force and the continue scene ask for (J8.5): the routines the round
// actions 0x198DD0 and the replay reach outside the plain fight. Facts in docs/specs/fight_moments.md.

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

void ko_place(std::span<u8> ram, StepCall call, u32 a, u32 b, u32 action); // 0x1A8A78
void mark_place(std::span<u8> ram, StepCall call, u32 fighter, u32 mark, u32 list, u32 sp); // 0x1A8110
void crowd_stand(std::span<u8> ram, StepCall call);                       // 0x1A8710
void crowd_hide(std::span<u8> ram, StepCall call);                         // 0x1BAEB0
void crowd_clear_near(std::span<u8> ram, StepCall call);                   // 0x1BAF18
void film_roots(std::span<u8> ram, StepCall call, u32 a, u32 b, u32 sp);   // 0x2695B0
void throw_meet(std::span<u8> ram, StepCall call, u32 a, u32 b, bool stay, u32 sp); // 0x1A1188
void turn_matrix_y(std::span<u8> ram, StepCall call, u32 turn, u32 to);             // 0x2161A8
void history_side(std::span<u8> ram, u32 list, u32 a, u32 b, s32 k);                // 0x21F3E0
void wall_sparks(std::span<u8> ram, StepCall call, u32 who, u32 place, s32 turn, u32 sp); // 0x241CA8
void jump_aim(std::span<u8> ram, StepCall call, u32 f);                                   // 0x1B1550
u32 continue_start(std::span<u8> ram, StepCall call, u32 fight);                          // 0x1E0220, state 18

} // namespace t4r::fight
