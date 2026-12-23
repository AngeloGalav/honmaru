#pragma once

// Practice's work in each frame of the fight (docs/specs/practice.md §5): the recorder, the moves the dummy plays,
// what the hits did, the dummy's own buttons, and the saved moves on the memory card.

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

void practice_frame(std::span<u8> ram, StepCall call);                               // 0x1AD968
void practice_start(std::span<u8> ram, StepCall call);                               // 0x1AC5B0
void practice_chosen_move(std::span<u8> ram, StepCall call, u32 self, u32 dummy, u32 sp); // 0x1ABBD8
void practice_hits(std::span<u8> ram, StepCall call, u32 self, u32 dummy);           // 0x1AC928
u32 recorder_goes(std::span<u8> ram, u32 keys);                                       // 0x1AC3A8: 1 once a take may count its frames
void dummy_buttons(std::span<u8> ram, StepCall call, u32 who, u32 what, u32 held, u32 pressed); // 0x19E7C8
u32 practice_moves_load(std::span<u8> ram, StepCall call);                           // 0x19D068: 1 once both sides are in
void practice_moves_save(std::span<u8> ram, StepCall call, u32 who, u32 sp);         // 0x19C580
void practice_lines_open(std::span<u8> ram, StepCall call, u32 list);                // 0x24D1E8: sorts the file's objects

void card_work_names(std::span<u8> ram, StepCall call, u32 work, u32 data, u32 size, u32 name, u32 number, u32 port); // 0x2319F8
u32 card_name(std::span<u8> ram, StepCall call, u32 to, u32 name); // 0x231858: the save's title
u32 card_moves_start(std::span<u8> ram, StepCall call, const u32* a, u32 kind, u32 wait); // 0x232018, 0x231FA8

void figure_swap(std::span<u8> ram, StepCall call);                                  // 0x20DE20
void figure_copy(std::span<u8> ram, StepCall call, u32 to, u32 from);                // 0x20D6A0

} // namespace t4r::fight
