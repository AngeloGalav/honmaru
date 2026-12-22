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

// fn @ 0x258DB0(f12..f18): the projection setup — two normalized column matrices (0x2DB4F0,
// 0x2DB4B0) and two projection matrices (0x2DB610, 0x2DB5D0). `sp` is the port's frame base
// (the original uses sp+0..0xC as the normalize scratch). Raw float bits, f12..f18 order.
void camera_projection(std::span<u8> ram, u32 sp, u32 focal, u32 w320, u32 w240, u32 w2040,
                       u32 wide, u32 near, u32 far);

} // namespace t4r::fight
