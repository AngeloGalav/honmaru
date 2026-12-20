#pragma once

// Demo recorder (J4 support): the globals the fight code consults to tell whether a demo is
// playing, its per-slot enable bits, and the recorder the hit event feeds. Facts in
// docs/specs/frame_data.md "Hit and hurt boxes".

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x25C028: a demo is playing (mode 9, sub-state 4).
bool demo_active(ByteSpan ram);

// The original's 0x215E60: is any bit of mask shifted by idx set in the enable mask?
bool demo_bit(ByteSpan ram, u32 mask, s32 idx);

// The original's 0x25CAA0: append a recorder event (count, value) unless recording is off.
void demo_record(std::span<u8> ram, s64 count, u16 value);

// The original's 0x1B4040: record a hit event (the % 50 cycle counter, the total, 0x80).
void demo_hit_event(std::span<u8> ram);

// The original's 0x25C0F0: is ptr the demo fighter's struct (recorder base + 0x7E0)?
bool demo_fighter(ByteSpan ram, u32 ptr);

// The original's 0x1B2B40: when `fighter+0x4c == 0` and `fighter+0x19d == 0`, clears the globals
// at 0x3577FC/0x357800 and, if the fighter's current link (+0x68) points at the demo fighter,
// replaces it with other. Called when a throw-type reaction is picked.
void demo_throw_link(std::span<u8> ram, u32 fighter, u32 other);

// The original's 0x25C5A0: is a demo replay being gated? 0 while the 0x1D83E28 switch is set;
// else with the recorder block b = *(u32)0x357468: 0 unless [b+0x1758] and the byte
// lbu([b+0x1754]+0x19B) are set, and then while [b+0x1DB0] is still 0.
u32 demo_replay_gate(ByteSpan ram);

// The original's 0x25C068: pick the pad fighter into the recorder block — with a = u32@0x2B9420,
// b = u32@0x2B9424 and g = *(u32)0x357468, [g+0x7A8] = a and [g+0x1754] = b when lbu(a+0x19D)
// is 0, the other way round otherwise; returns the [g+0x7A8] just written.
u32 demo_pad_fighters(std::span<u8> ram);

} // namespace t4r::fight
