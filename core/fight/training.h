#pragma once

// Training: the commands of the character's list done one after the other against the clock (docs/specs/practice.md §6).

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

u32 training_frame(std::span<u8> ram, StepCall call, u32 sp);                              // 0x1D3F90: 1 once every command is done
void training_results_open(std::span<u8> ram, StepCall call, u32 who, u32 time, u32 code, u32 sp); // 0x24E618
u32 training_results_frame(std::span<u8> ram, StepCall call, u32 sp);                      // 0x24EC90: 1 once the name is in
s32 name_entry(std::span<u8> ram, StepCall call, u32 side, u32 character, u32 left, u32 name); // 0x1FBE98: which letter, or -1
void mark_frame(std::span<u8> ram, StepCall call, u32 o);                                  // 0x24DE80: a mark that grows, turns and fades
void training_results_draw(std::span<u8> ram, StepCall call, u32 sp);                      // 0x24EF20
u32 training_record_enter(std::span<u8> ram, StepCall call, u32 character, u32 frames);    // 0x1EA4C0: its place, or -1
void training_code(std::span<u8> ram, StepCall call, u32 to, u32 character, u32 time);     // 0x20C198

} // namespace t4r::fight
