#pragma once

// Moveset record addressing (J4). The facts are in docs/formats/skeleton.md §5.3: a move id maps
// to a stride-0x34 record through the fighter's moveset headers; the record's +0x00 is the motion
// pointer and +0x1c the frame count byte. These routines read a byte image of EE RAM indexed by
// EE address.

#include "base/bytes.h"

namespace t4r::fight {

// The move-record indirection table (the original's 0x1A0360): header + 0x14 + i * 4.
u32 moveset_indirect(ByteSpan ram, u32 header, u32 i);

// The move record for a move id (the original's 0x1A0250). The fighter's current-context header is
// at fighter+0xb8, its own-character header at fighter+0x54, the opponent fighter at fighter+0x60.
// Ids with bit 0x8000 look up the own header's indirection table first (only bit 0x8000 is
// cleared, upper bits survive); in-range ids use the context header; out-of-range ids fall back to
// own or opponent by the counts at header+0x120.
u32 moveset_record(ByteSpan ram, u32 fighter, u32 id);

} // namespace t4r::fight
