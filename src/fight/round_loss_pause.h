#pragma once

// The round-loss pause driver (J8.1): when the human lost the round, per player it runs the
// loss helpers, requests sub-mode 0x10 and sets the pause master word. The facts are in
// docs/specs/round_loss_pause.md (the original 0x1BC090).

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x1BC090 (no arguments, no used return). `call` runs the side-effecting
// callees through the dispatcher, as the original jal'd them; the pure accessors are inlined.
void round_loss_pause(std::span<u8> ram, u32 (*call)(std::span<u8>, u32, const u32*, u32));

} // namespace t4r::fight
