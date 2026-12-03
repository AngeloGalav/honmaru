#pragma once

// The fighter roster (J4 support): the count and pointer list the per-frame loops walk.
// Facts in docs/specs/frame_data.md.

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x1B9DF8: how many fighters are in play.
u32 fighter_count(ByteSpan ram);

// The original's 0x1B9E08: the i-th fighter's struct pointer — entry 2 + i of the list at
// 0x2A9420 (other code reads entries 1 + id there too).
u32 fighter_at(ByteSpan ram, u32 i);

} // namespace t4r::fight
