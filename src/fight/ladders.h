#pragma once
// The ladders: who is fought, in which costume and on which stage (docs/specs/modes.md §5).

#include <span>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

void ladder_arcade(std::span<u8> ram, StepCall call, u32 game, u32 file);             // 0x1E8950
void ladder_story(std::span<u8> ram, StepCall call, u32 game, u32 file);              // 0x1E9438
void ladder_force(std::span<u8> ram, StepCall call, u32 game, u32 file);              // 0x1E9728
// The opponents: `fixed` = {count, u8 {place, slot, costume mask}*}, `barred` = {count, u8 slot*}.
void ladder_opponents(std::span<u8> ram, StepCall call, u32 file, s32 fights, u32 fixed, u32 barred,
                      u32 sp);                                                        // 0x1E76B8
// The stages, with `fixed` = {count, u8 {place, stage, _}*}.
void ladder_stages(std::span<u8> ram, StepCall call, s32 fights, u32 fixed, u32 sp);  // 0x1E73E8
void ladder_third_list(std::span<u8> ram, s32 fights, u32 list);                      // 0x1E7C10
u32 slots_open(std::span<u8> ram, StepCall call, s32 count, u32 left, u32 to, u32 rule); // 0x1E6E68
u32 costume_not_barred(std::span<const u8> ram, u32 list, s32 count, u32 slot, u32 costume); // 0x1E7670

} // namespace t4r::fight
