#pragma once

// The replay/record director (J8.1): the per-frame replay stream pump, record counter and
// tail state machine. The facts are in docs/specs/replay_director.md (the original 0x19C1B0).

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x19C1B0 (no arguments; the caller ignores v0). `call` runs the unported
// callees through the dispatcher, as the original jal'd them.
void replay_director(std::span<u8> ram, u32 (*call)(std::span<u8>, u32, const u32*, u32));

} // namespace t4r::fight
