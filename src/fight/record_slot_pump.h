#pragma once

// The record slot pump (J8.1): stores the fighter pair into the record block, sets the
// collision float, ticks the eight record slots (indirect call + countdown) and runs the
// six-record pass. The facts are in docs/specs/record_slot_pump.md (the original 0x222420).

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x222420 (a0 = P0 record, a1 = P1 record, no used return). `call` runs the
// side-effecting callees — the eight slot fn pointers and 0x221700 — through the dispatcher,
// as the original jal/jalr'd them; the pure getters and setters are inlined.
void record_slot_pump(std::span<u8> ram, u32 a0, u32 a1,
                      u32 (*call)(std::span<u8>, u32, const u32*, u32));

} // namespace t4r::fight
