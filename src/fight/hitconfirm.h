#pragma once

// Hit confirmation (J4): turns a pending attacker/defender pair into a recorded hit. The facts
// are in docs/specs/frame_data.md "Hit and hurt boxes".

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x1A5A48. When the gates pass and the hit test (hittest.h) accepts a box/sphere
// pair, the defender's free hit slot (+0x544 or +0x574, free when the flag byte at +0x56c /
// +0x59c is 0) gets the contact data, the attacker pointer and a 1 at slot+0x28, both fighters'
// flags are set, and the demo recorder may see the event. The tail then lets the defender record
// its own side when it already holds a hit from another attacker.
void hit_confirm(std::span<u8> ram, u32 attacker, u32 defender);

} // namespace t4r::fight
