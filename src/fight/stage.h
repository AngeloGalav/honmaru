#pragma once

// Stage collision queries (J4). The facts are in docs/specs/stage_floor.md. Like the other ports these
// work on a byte image of EE RAM indexed by EE address.

#include "base/bytes.h"

namespace t4r::fight {

// A query point: x and z as the gates read them (the 16-byte aligned quad) and as the plane step
// reads them (through the pointer as given). For an aligned point both pairs are equal.
struct StagePoint {
    u32 x, z, raw_x, raw_z;
};

// The point at an EE address, as the originals read it.
StagePoint stage_point(ByteSpan ram, u32 point);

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

// The original's 0x218670(point): the lower of the layer-5 and layer-6 minimum heights (0x18A750)
// — layer 6's value wins only when strictly less (c.lt.s: NaN keeps layer 5). When
// u32@0x356C08 = 1 it returns the +max float at f32@0x356C44 without querying (stage_floor.md).
// Returns PS2 float bits.
u32 stage_min_height_56(ByteSpan ram, u32 point);

// The original's 0x18A228(point, layer): the same walk over a layer, keeping the highest height,
// starting from f32@0x356BEC (-max float); 0.0 while the collision is switched off.
u32 stage_layer_max_height(ByteSpan ram, u32 point, u32 layer);

// The original's 0x2185D0(point): the highest of the floor height (0x189D18) and the layer-1 and
// layer-4 maximum heights (0x18A228) — a c.lt.s chain keeps the running maximum (NaN compares as
// not less). Returns 0.0 without querying when u32@0x356C08 = 1. Returns PS2 float bits.
u32 stage_max_height_floor_1_4(ByteSpan ram, u32 point);

// The original's 0x18AC68(out, point, mask): over the collision objects of the list at *0x3579D8
// (+0x30 count, +0x34 first; each object {circle, +0x10 flags, +0x14 polygon count, +0x18 byte
// size, +0x20 polygons}) whose flags share a bit with the mask, the highest (mask & 0x1B001) or
// else the lowest plane height containing the point; the winner's flags go to u32@out (out != 0).
// Starts from f32@0x356BF8 (-max) / f32@0x356BF4 (+max). Collision off: out = 0 and 0.0 for the
// high masks, the low start for masks with 0x4002, else the walk runs anyway.
u32 stage_object_height(std::span<u8> ram, u32 out, u32 point, u32 mask);

// The same queries on a point given by value (for callers whose point is a local vector).
u32 stage_floor_height_at(ByteSpan ram, const StagePoint& pt);
u32 stage_layer_min_height_at(ByteSpan ram, const StagePoint& pt, u32 layer);
u32 stage_layer_max_height_at(ByteSpan ram, const StagePoint& pt, u32 layer);
u32 stage_object_height_at(std::span<u8> ram, u32 out, const StagePoint& pt, u32 mask);

} // namespace t4r::fight
