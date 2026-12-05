#pragma once

// Stage collision queries (J4). The facts are in docs/specs/stage_floor.md. Like the other ports these
// work on a byte image of EE RAM indexed by EE address.

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x189D18(point): the stage floor height under a world point (x at +0, z at +8 of
// a 16-byte aligned vector). The highest plane height over the floor polygons whose x-z outline
// contains the point, starting from -max float; 0.0 while the collision is switched off
// (u32@0x356C08 != 0). Returns PS2 float bits.
u32 stage_floor_height(ByteSpan ram, u32 point);

// The original's 0x18A750(point, layer): the lowest plane height among the collision polygons of a
// layer whose x-z outline contains the point. The layer is {s32 count, cell-pointer array} at
// 0x1B3D770 + 8·layer (the original's 0x213F98); cells and polygons are those of the floor query.
// Starts from +max float and keeps any lower height; +max while the collision is switched off.
// Returns PS2 float bits.
u32 stage_layer_min_height(ByteSpan ram, u32 point, u32 layer);

} // namespace t4r::fight
