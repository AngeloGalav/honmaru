#pragma once

// The SDK libm fmodf and the fight's angle wrap (J8.1). The facts are in docs/specs/libm.md.
// Raw IEEE-754 single bits in and out.

#include <optional>

#include "base/bytes.h"

namespace t4r::sdk {

// fn @ 0x298CE0(x, y): the fmodf core (newlib's __ieee754_fmodf). Reads the ±0 table at 0x353890.
u32 fmodf_raw(ByteSpan ram, u32 x, u32 y);
// fn @ 0x297FD0(x, y): the fmodf wrapper. Empty when the original would run its matherr/errno
// path (y == 0 outside _IEEE_ mode), which is not ported.
std::optional<u32> fmodf(ByteSpan ram, u32 x, u32 y);
// fn @ 0x251940(a): a wrapped into the range the constants at 0x355B98..0x355BA0 give (±pi).
// Empty when fmodf declines.
std::optional<u32> angle_wrap_pi(ByteSpan ram, u32 a);

} // namespace t4r::sdk
