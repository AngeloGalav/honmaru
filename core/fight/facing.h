#pragma once

// Facing / direction index (J4). The facts are in docs/specs/frame_data.md "Facing": the routine
// turns the two fighters' positions into the direction index at fighter+0x88 (the reaction
// picker's key) plus the angle fields +0x7c..+0x8a. It reads and writes a byte image of EE RAM
// indexed by EE address. The SDK atan2 wrapper (the original's 0x297EA8) is ported in
// core/sdk/atan2.cpp.

#include "base/bytes.h"

namespace t4r::fight {

// The facing update (the original's 0x1A54A0).
void facing_update(std::span<u8> ram, u32 fighter, u32 other);

} // namespace t4r::fight
