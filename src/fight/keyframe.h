#pragma once

// Reaction keyframe sampling (J4): the shared callees of the position-follow and yaw steps of
// the move-setup step fn @ 0x1A25A8. The facts are in docs/specs/move_setup.md.

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x182CC8(buf, fighter): scales the 6-float parameter vector at buf in place —
// elements 0, 8, 0x10, 0x18 by (float fighter+0xDB4 + float fighter+0x100), elements 4 and 0x14
// by float fighter+0xDB8.
void keyframe_scale(std::span<u8> ram, u32 buf, u32 fighter);

} // namespace t4r::fight
