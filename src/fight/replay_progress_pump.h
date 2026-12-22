#pragma once

// The replay progress pump (J8.1): the hit phase's closing-path call that drives the replay
// progress float and the replay UI driver. The facts are in docs/specs/replay_progress_pump.md
// (the original 0x1A9ED0).

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x1A9ED0 (the caller passes P0 in a0; the routine ignores it). `call` runs the
// side-effecting callees through the dispatcher, as the original jal'd them.
void replay_progress_pump(std::span<u8> ram, u32 (*call)(std::span<u8>, u32, const u32*, u32));

} // namespace t4r::fight
