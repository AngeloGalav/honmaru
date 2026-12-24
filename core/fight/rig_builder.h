#pragma once

// The rig builder (J8.1): 0x18FD30 takes the frame the rig floor frame left at u32 block+0x34 and
// re-projects the rig's bone lists into it. Facts: docs/specs/rig_builder.md. It calls nothing:
// every loop is its own, so the port needs no hook.

#include "base/bytes.h"
#include "fight/vec4.h"

namespace t4r::fight {

// fn @ 0x18FD30(block, a1, a2): rig_builder.md §1-7. a1 is the camera (read at §6 head), a2 is
// dead. The builder's own stack scratch is kept in locals: nothing above the compared RAM reads it.
void rig_builder(std::span<u8> ram, u32 block, u32 a1);
void rig_builder(std::span<u8> ram, u32 block, u32 a1, const vec::Mat& frame, const vec::Mat& inverse); // with the frame given, not read at block+0x34

} // namespace t4r::fight
