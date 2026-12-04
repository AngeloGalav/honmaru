#pragma once

// Fighter view test (J4): is a fighter inside the camera's view? The facts are in
// docs/specs/view_probe.md. Like the other ports these work on a byte image of EE RAM indexed by
// EE address.

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x200F40(point, radius): a sphere in view space against the view volume held at
// 0x2C66A0 (near limit +0x1D0, side planes +0x150 and +0x180, mirrored in x and y). Returns 1 when
// the sphere is fully inside, 2 when it crosses a side plane, 0 when it is outside.
u32 view_sphere_test(ByteSpan ram, u32 point, u32 radius);

// The original's 0x201130(point, matrix): transform {x, y, z, 1} by the 4x4 matrix (rows of 4
// floats, VU0 multiply-accumulate) and test it with radius point+0x0C. frame is 16 bytes of
// scratch for the transformed point (the original's stack).
u32 view_point_test(std::span<u8> ram, u32 point, u32 matrix, u32 frame);

// The original's 0x1B9E50(fighter): the per-fighter view probe of the move-setup step. Updates the
// state word at *(fighter+0xF0C) (0 in view, 2 out of view, |1 when it counts, 3 = a mode-6
// fighter with +0x19B clear) and returns its low bit (1 = skip the fighter). frame is 16 bytes of
// scratch for the probe point (the original's stack) followed by 16 for view_point_test.
u32 fighter_view_probe(std::span<u8> ram, u32 fighter, u32 frame);

} // namespace t4r::fight
