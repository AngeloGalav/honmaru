#pragma once

// The main menu's per-frame handler (mode 2): its sub-states from entering the menu to the launch of
// a mode, the cursor and the idle return to attract (docs/specs/menus.md §2.1).

#include <span>

#include "base/bytes.h"
#include "fight/skeleton_steps.h" // StepCall

namespace t4r::fight {

// 0x1E0AA0. Reads the pads' edge and pulse words that input_frame wrote this frame; calls out through
// `call` (ported callees run as their ports).
void main_menu_frame(std::span<u8> ram, StepCall call);

} // namespace t4r::fight
