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

} // namespace t4r::fight
