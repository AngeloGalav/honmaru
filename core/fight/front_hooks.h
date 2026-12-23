#pragma once
// The post-load hooks of the front end's resources (docs/specs/layout2d.md §7): the help texts and the menus'
// common frame.

#include <span>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

void help_texts_loaded(std::span<u8> ram, StepCall call, u32 kind, u32 record);         // 0x2484D8
void layout_object_bounds(std::span<u8> ram, StepCall call, u32 obj, u32 lo, u32 hi, u32 sp); // 0x236AE8
void menu_frame_loaded(std::span<u8> ram, StepCall call, u32 layout, u32 sp);           // 0x249E78

u32 pad_icons_build(std::span<u8> ram, StepCall call, u32 data); // 0x1DC3A8: the pad-button icons' pictures (text.md §6)

} // namespace t4r::fight
