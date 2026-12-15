#pragma once

// Applied damage per hit slot (J4). The facts are in docs/specs/frame_data.md "Damage": the raw
// damage is the attacker's +0x152 (set by the hit-condition walk), the hit slot at defender+0x544
// (stride 0x30) carries the flags that shape it, and the result accumulates into slot+0x26. These
// routines read and write a byte image of EE RAM indexed by EE address; the game's mode globals
// (0x2a8bf8 current, 0x357d38 previous) are read from the image like everything else.

#include "base/bytes.h"

namespace t4r::fight {

// The applied-damage formula (the original's 0x1A4858). param order matches the original:
// defender, attacker, hit slot. Writes slot+0x24 (raw copy) and slot+0x26 (accumulated applied
// damage); with the 0x2e flag set and mode 7, also stores one of the two gp combo floats
// (0x354cdc / 0x354ce0) to the global at 0x2af288, as the original does through its 0x1AC4E0.
void hit_apply_damage(std::span<u8> ram, u32 defender, u32 attacker, u32 slot);

// fn @ 0x1A46C0(f): the per-frame term the health subtractor adds to the slot damages
// (frame_data.md "Health"). With g(x) = (s16@x+0x28A == 0 ? s16@x+0x152 : s16@x+0x28A) and
// s = u8@f+0x26C (a state, meaning unknown): the result is g(f) for s == 2, −g(f) for s == 3,
// 0 otherwise; and when s16@f+0x14C < 0 with u8@(u32@f+0x60)+0x26C == 1 the opponent's g adds
// in. Field meanings beyond +0x152 (raw damage) are unknown.
s32 damage_health_adjust(ByteSpan ram, u32 f);

} // namespace t4r::fight
