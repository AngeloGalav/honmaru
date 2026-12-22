// Tekken Force (J8.5): whom the player faces among the enemies, and the line of sight to them. docs/specs/tekken_force.md §2.
#pragma once

#include <span>

#include "base/bytes.h"
#include "base/ee_float.h"
#include "fight/round_start.h"

namespace t4r::fight {

void force_target_frame(std::span<u8> ram, StepCall call);                                       // 0x1B4198
void force_nearest(std::span<u8> ram, StepCall call);                                            // 0x1B3E40
void force_target_step(std::span<u8> ram, StepCall call, u32 self, u32 sp);                      // 0x1B36C0
void force_target_landed(std::span<u8> ram, StepCall call, u32 self);                            // 0x1B3D18
u32 force_pick_turn(std::span<u8> ram, StepCall call, u32 self, bool other_way);                 // 0x1B33C8
u32 force_pick_ahead(std::span<u8> ram, StepCall call, u32 self);                                // 0x1B3108
u32 force_pick_nearest(std::span<u8> ram, StepCall call, u32 self);                              // 0x1B2F60
s32 force_count_near(std::span<u8> ram, StepCall call, u32 self);                                // 0x1B2DE8
void force_face_goal(std::span<u8> ram, StepCall call, u32 self, u32 sp);                        // 0x1B2F20
void force_face_way(std::span<u8> ram, StepCall call, u32 self, u32 to, u32 sp);                 // 0x1B2BA0
s32 force_ways_near(std::span<u8> ram, StepCall call, u32 list, u32 from, u32 sp, ee::F within); // 0x25C390
u32 force_wall_between(std::span<u8> ram, StepCall call, u32 self, u32 to, u32 sp);              // 0x1B9C00
bool force_quad_between(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 quad, u32 sp);   // 0x1B96E8
void scene_collect(std::span<u8> ram, StepCall call, u32 which, u32 probe, u32 sp);              // 0x1952B0
void force_push_apart(std::span<u8> ram, StepCall call, u32 one, u32 two, u32 sp);               // 0x1B90B8
u32 vec_apart(ByteSpan ram, u32 a, u32 b, bool height);                                          // 0x1D47A0, 0x1D4800 (on the floor)

} // namespace t4r::fight
