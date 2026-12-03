#pragma once

// Hurtbox sphere builder (J4). The facts are in docs/specs/frame_data.md "Hit and hurt boxes":
// the routine fills the fighter's hitbox segments (both points) and its 14 hurtbox sphere
// centres from the skeleton or node array. It reads and writes a byte image of EE RAM indexed
// by EE address, exactly like the original at 0x1B4538.

#include "base/bytes.h"

namespace t4r::fight {

// Build the fighter's box points and hurtbox sphere centres (the original's 0x1B4538).
void hurtbox_build(std::span<u8> ram, u32 fighter);

} // namespace t4r::fight
