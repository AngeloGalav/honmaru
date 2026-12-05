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

// The original's 0x18A228(point, layer): the same walk over a layer, keeping the highest height,
// starting from f32@0x356BEC (-max float); 0.0 while the collision is switched off.
u32 stage_layer_max_height(ByteSpan ram, u32 point, u32 layer);

// The original's 0x18AC68(out, point, mask): over the collision objects of the list at *0x3579D8
// (+0x30 count, +0x34 first; each object {circle, +0x10 flags, +0x14 polygon count, +0x18 byte
// size, +0x20 polygons}) whose flags share a bit with the mask, the highest (mask & 0x1B001) or
// else the lowest plane height containing the point; the winner's flags go to u32@out (out != 0).
// Starts from f32@0x356BF8 (-max) / f32@0x356BF4 (+max). Collision off: out = 0 and 0.0 for the
// high masks, the low start for masks with 0x4002, else the walk runs anyway.
u32 stage_object_height(std::span<u8> ram, u32 out, u32 point, u32 mask);

} // namespace t4r::fight
