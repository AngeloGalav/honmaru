#pragma once

// The launch / knockback arc (J4): the original's 0x1B1550, run by the move-setup step for class
// type 0x2000. The facts are in docs/specs/move_setup.md "fn @ 0x1B1550". Like the other ports it
// works on a byte image of EE RAM indexed by EE address.

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x1B1550(fighter): compute the arc height (+0x2F0/+0x2F4), the arc speed
// (+0x2F8) and the frame schedule from the launch counters (+0x15A, +0x286, +0x690, +0x644),
// the class tables at 0x30A690/0x30A6A0 (index +0x158, 0..5) and the stage floor under
// +0xE00; set the hold counter +0x148 = 255; then either the default arc block (+0x32C == 0)
// or the reaction block at +0x338 (and turn the fighter by the block's +0x28).
void launch_arc(std::span<u8> ram, u32 fighter);

} // namespace t4r::fight
