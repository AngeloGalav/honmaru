#pragma once

// The camera render record (J8.1): the original's 0x18D3A0, the view builder's tail callee that
// fills the record at 0x2DB530 and hands the focal, the render size and the camera floats to
// 0x258DB0. The facts are in docs/specs/camera_render.md.

#include "base/bytes.h"

namespace t4r::fight {

// fn @ 0x18D3A0(a0 ignored — zeroed at entry). `call` runs 0x258DB0 through the dispatcher; the
// three small callees (0x216688, 0x2167E0, 0x216800) are ported and called directly.
void camera_render_setup(std::span<u8> ram,
                         u32 (*call)(std::span<u8>, u32, const u32*, u32, const u32*, u32));

} // namespace t4r::fight
