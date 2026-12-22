#pragma once

// The fighter sweep driver (J8.1): the hit phase's §5.3.3 call that runs the per-fighter
// routine 0x1AE5F8 over P0, P1 and the extra fighters. The facts are in
// docs/specs/fighter_sweep.md (the original 0x1AEC50).

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x1AEC50 (no arguments, no used return). `call` runs 0x1AE5F8 (not ported:
// it runs as original code) through the dispatcher, as the original jal'd it.
void fighter_sweep(std::span<u8> ram, u32 (*call)(std::span<u8>, u32, const u32*, u32));

} // namespace t4r::fight
