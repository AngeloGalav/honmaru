#pragma once

// The flat things the game draws, effects and the 2D, as triangles with a material in place of packets (docs/specs/native_scene.md).
// The game sets a texture, a blend and a test, then draws corners that are already on the screen: the pen remembers the first and
// gives both to the scene's sink. False from a drawing call: there is no sink, or the texture is not one it knows; then it goes by packets.

#include <span>

#include "base/bytes.h"
#include "gs/scene.h"

namespace t4r::fight {

void pen_reset(); // a new picture: nothing is known
void pen_register(u32 reg, u64 value);                        // as the packets' way sets it: 7 the texture, 9 its edges, 0x15 the filter, 0x43 the blend, 0x48 the test
void pen_registers(ByteSpan ram, u32 at, u32 n);              // so many of them, 16 bytes each: value, number
// `prim`: the GS's (type, 8 smooth, 0x10 textured, 0x40 blended, 0x100 texels for coordinates). `hidden`: a bit for every corner that ends no triangle.
bool pen_draw(std::span<u8> ram, u32 prim, std::span<const gs::FlatCorner> corners, u32 hidden = 0);

// The same for as many triangles as there are, three corners each, that a strip or a list of this `prim` comes to.
bool pen_triangles(std::span<u8> ram, u32 prim, std::span<const gs::FlatCorner> corners);

// More of what pen_draw drew last, with the pen as it was then, sprites or triangles; false: they have to be drawn by themselves.
bool pen_more(std::span<const gs::FlatCorner> corners);

// The same with a look of its own, triangles (three corners each) or sprites (two); the pen stays as it was.
bool pen_draw_as(std::span<u8> ram, const gs::FlatLook& look, std::span<const gs::FlatCorner> corners);

} // namespace t4r::fight
