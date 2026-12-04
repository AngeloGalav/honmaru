#pragma once

// Speed-mode scheduling (J4): the per-frame speed-mode gate of the move-setup step
// fn @ 0x1A25A8. The facts are in docs/specs/move_setup.md "fn @ 0x1B1048".

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x1B1048(fighter): player fighters only (mode fighter+0x4C == 0). With the
// move record (fighter+0xC0) flag word (+0x28) bit 0x20, the speed mode fighter+0xEB4 becomes
// 3.0; with move-record word +0x4 bit 0x4 and flag bit 0x20000000 clear it becomes 4.0 — each
// only when the current state differs, and each also zeroing the gate +0xEB8 and storing 4 to
// +0xEBA. Otherwise a settled mode of 1.0 or 2.0 (gate 0) is left alone; anything else resets to
// 1.0 and draws fighter+0x2D2 = rand % 60 from the LCG at 0x2A2538.
void speed_mode_schedule(std::span<u8> ram, u32 fighter);

} // namespace t4r::fight
