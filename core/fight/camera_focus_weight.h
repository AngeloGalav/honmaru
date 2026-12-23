#pragma once

// The camera focus weight (J8.1): the original's 0x25B330, the per-frame task that refreshes
// every fighter's view state object (f+0xF0C): the focus weight slot+0x4C, the move short
// slot+0x16 (via 0x25ABA0) and the slot+0x48/+0x10 clears. Facts in docs/specs/
// camera_focus_weight.md.

#include "base/bytes.h"

namespace t4r::fight {

// fn @ 0x25B330(a0) — a0 is never read. `sp` is the frame base (the vec temps live at sp+0 and
// sp+0x10 exactly as in the original). `call` runs the unported 0x25ABA0 through the dispatcher.
void camera_focus_weight(std::span<u8> ram, u32 sp,
                         u32 (*call)(std::span<u8>, u32, const u32*, u32));

} // namespace t4r::fight
