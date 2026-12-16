#pragma once

// The formatted text printer (J8.5): fn 0x22BAF8 and its number formatters (docs/specs/text.md §3).
// It builds text-queue records through the record builder in its own stack frame and ends by drawing
// the queue (0x22B6A0). Callees go through the hook by address.

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// fn @ 0x22C180(f12): the float as signed 32.32 fixed point (64-bit result).
u64 float_to_fixed(u32 f);
// fn @ 0x22B528(v): the number of BCD nibbles from the top until the rest is zero.
u32 text_frac_digits(u32 v);
// fn @ 0x22B8D0(b, n): appends the number spec n (BCD or binary value, width, sign) to builder b.
void text_put_number(std::span<u8> ram, u32 b, u32 n, StepCall call);
// fn @ 0x22BA58(b, n): appends n's leading BCD digits (the fraction).
void text_put_fraction(std::span<u8> ram, u32 b, u32 n, StepCall call);
// fn @ 0x22BAF8(fmt, ...): the printer. a[1..7] are a1..a3, t0..t3; later arguments are on the caller's
// stack above the 0x260-byte frame at sp.
void text_printf(std::span<u8> ram, u32 fmt, const u32* a, u32 sp, StepCall call);

} // namespace t4r::fight
