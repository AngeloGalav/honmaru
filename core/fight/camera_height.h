#pragma once

// The camera height clamp family (J8.1): the original's 0x21D118 / 0x21D2B8 / 0x21DDA8. The
// director and the shot selector call 0x21DDA8(tbl, quad) to keep the camera quad's y between
// the stage floor + 200 and the ceiling − 200. Facts in docs/specs/camera_height.md.

#include "base/bytes.h"

namespace t4r::fight {

// fn @ 0x21D118(tbl, quad): the floor height for the ground-state code — the stage floor at the
// quad (clamped to >= 400, sometimes + 500 or >= 4100) or a fixed height / curve per state.
// 0.0 while the collision flag u32@0x356C08 == 1 or the state is >= 0x12. PS2 float bits.
u32 camera_floor_height(std::span<u8> ram, u32 tbl, u32 quad);

// fn @ 0x21D2B8(tbl, quad): the ceiling height — the layer-5/6 minimum at the quad, a fixed
// height per state, or the +max sentinel at f32@0x356C54 (also while collision is off or the
// state is >= 0x12). Case 2 asks the floor height first: < 784 gives 4500 instead.
// PS2 float bits.
u32 camera_ceiling_height(std::span<u8> ram, u32 tbl, u32 quad);

// fn @ 0x21DDA8(tbl, quad): clamp f32@[quad+4] into [floor + 200, ceiling − 200]; the +max /
// −max sentinel results (read from 0x356C5C / 0x356C60) skip their side. No return value.
void camera_quad_clamp(std::span<u8> ram, u32 tbl, u32 quad);

} // namespace t4r::fight
