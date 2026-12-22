#pragma once

// The stage's moving objects (J8.5): doors, lifts, what a wall does when it breaks. Facts in docs/specs/stage_scene.md.

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

void stage_scene(std::span<u8> ram, StepCall call, u32 which);                                  // 0x201908, each pass of the loop
void scene_object(std::span<u8> ram, StepCall call, u32 object, u32 motion, u32 sp); // 0x201500
void scene_motion_next(std::span<u8> ram, StepCall call, u32 motion);                // 0x2013E0
u32 scene_motion_allowed(std::span<u8> ram, u32 motion);                             // 0x2012F8
void turn_matrix_zyx(std::span<u8> ram, u32 to, u32 angles);                         // 0x1D6740

} // namespace t4r::fight
