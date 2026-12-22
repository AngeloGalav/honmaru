// Tekken Force: what a stage starts with (J8.7). docs/specs/tekken_force.md §5.
#pragma once

#include <span>

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

void force_open(std::span<u8> ram, StepCall call);           // 0x25DB70, with the stage's files in
void force_script_check(std::span<u8> ram, StepCall call);   // 0x25DBE8
void force_script_links(std::span<u8> ram, StepCall call, u32 zones); // 0x25D6E0
void force_start(std::span<u8> ram, StepCall call);          // 0x25DCA0, at each start of the stage
void force_panel_open(std::span<u8> ram, StepCall call);     // 0x262118, its health bars and counts
void force_marker_open(std::span<u8> ram, u32 marker, u32 move); // 0x1B4120

} // namespace t4r::fight
