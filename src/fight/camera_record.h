#pragma once

// The camera view record build (J8.1): the original's 0x180498, the view builder's second tail
// callee. It fills record A at 0x2C66A0 (and, on the non-demo path, record B at 0x2C6890) from
// the camera slot matrix and the demo fighters. Facts in docs/specs/camera_record.md.

#include "base/bytes.h"

namespace t4r::fight {

// fn @ 0x180498(a0 = the input record, the 4 quads at camera_slot_ptr(0)). `sp` is the port's
// frame base: the original keeps the McInvM44-style shuffle scratch at sp+0..0x3F and the
// projected quad at sp+0x40..0x4F. Always returns 0x2E0000.
u32 camera_view_record_build(std::span<u8> ram, u32 a0, u32 sp);

} // namespace t4r::fight
