#pragma once

// The per-frame camera focus assignment (J8.1): which view-state objects the camera focuses.
// The facts are in docs/specs/camera_focus.md (the originals' 0x1BA7A0 and 0x1BA670).

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x1BA7A0(): the focus pass for the fighters in play. `sp` is the port's stack
// frame (the original's $sp: the probe quad lives at sp+0x00, the projected point at sp+0x10,
// exactly as on the original's stack). Returns false to decline — a fighter or view-state
// pointer resolves outside main RAM, so the caller must run the original.
bool camera_focus_update(std::span<u8> ram, u32 sp);

} // namespace t4r::fight
