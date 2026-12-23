#pragma once

// The work of the options' pages under the first (docs/specs/menus.md §3.5).

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

void options_game_page(std::span<u8> ram, StepCall call, const u32* values, u32 sp);                 // 0x273FC8
void options_sound_page(std::span<u8> ram, StepCall call, u32 stereo, u32 music, u32 effects, u32 sp); // 0x274E00
void options_pads_page(std::span<u8> ram, StepCall call, u32 block, u32 sp);                         // 0x276708
void options_screen_page(std::span<u8> ram, StepCall call, u32 sp);                                  // 0x2759B0
void options_card_page(std::span<u8> ram, StepCall call, u32 autosave, u32 sp);                      // 0x2776A0
void options_screen_keys(std::span<u8> ram, StepCall call, u32 page, u32 pressed, u32 repeats);      // 0x1E22B8
void options_pads_help(std::span<u8> ram);                                                           // 0x275F30
void options_pads_show(std::span<u8> ram, StepCall call, u32 port, u32 on, u32 list);                // 0x275FF8

// The entrances: the layout's objects come in one after the other while `step` goes from `from` to `to`.
void options_game_enter(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 step);   // 0x273E40
void options_sound_enter(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 step);  // 0x274C10
void options_pads_enter(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 step);   // 0x276080
void options_screen_enter(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 step); // 0x275760
void options_card_enter(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 step);   // 0x277488
void records_enter(std::span<u8> ram, StepCall call, s32 from, s32 to, s32 step);        // 0x279048
void options_pads_row(std::span<u8> ram, StepCall call, u32 row);                        // 0x276560: the port's row, kept off the vibration

} // namespace t4r::fight
