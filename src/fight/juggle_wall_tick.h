#pragma once

// The juggle-wall per-frame processor (J8.1): the tick over the two juggle-wall record blocks
// — bone near-floor/ceiling counters, the state-driven arms, the ceiling-gained/lost record
// paths, the big per-bone interpolation/record loop with its rand gate and distance timers.
// The facts are in docs/specs/juggle_wall_tick.md (the original 0x242040).

#include <span>

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x242040 (no arguments). `call` runs the unported callees (0x23C178, 0x226D98,
// 0x2407E0) through the dispatcher; the record structs are built at the original's sp+0x00/sp+0x30
// so the callee reads the same bytes. Returns $v0: the new 0x35734C counter (the frame reads it).
u32 juggle_wall_tick(std::span<u8> ram, u32 sp,
                     u32 (*call)(std::span<u8>, u32, const u32*, u32));

} // namespace t4r::fight
