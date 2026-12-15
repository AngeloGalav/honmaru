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

// fn @ 0x1A59E0(f): the round reset of f's two hit slots — bytes f+0x254/0x255/0x258/0x259 = 0
// and, for each of the two 0x30-byte slots at f+0x544 and f+0x574, u32@slot = f, u16@slot+0x24
// and u16@slot+0x26 = 0 and bytes slot+0x28..0x2F = 0 (round_flow.md §7 step 9). The caller then
// points f+0x5A4 at f+0x544; that write is not part of this routine.
void fighter_reset_hit_slots(std::span<u8> ram, u32 f);

} // namespace t4r::fight
