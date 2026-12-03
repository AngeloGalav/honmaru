#pragma once

// Hitbox A-point builder (J4). The facts are in docs/specs/frame_data.md "Hit and hurt boxes":
// the routine fills each hitbox entry's first point (the segment start) from the fighter's
// skeleton or node array, in world units. It reads and writes a byte image of EE RAM indexed by
// EE address, exactly like the original at 0x1B4340.

#include "base/bytes.h"

namespace t4r::fight {

// Build the attacker's hitbox A points (the original's 0x1B4340).
void hitbox_build(std::span<u8> ram, u32 fighter);

} // namespace t4r::fight
