#pragma once

// The pause control driver (J8.1): the frame-spine head's step 1, the per-frame manager of the
// pause control block at 0x3580A0. The facts are in docs/specs/pause_control.md (the original
// 0x1A9100).

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x1A9100 (no arguments; the caller ignores v0). `call` runs the side-effecting
// callees (the two sound routines) through the dispatcher, as the original jal'd them; the pure
// accessor callees are inlined (spec "Callees").
void pause_control(std::span<u8> ram, u32 (*call)(std::span<u8>, u32, const u32*, u32));

} // namespace t4r::fight
