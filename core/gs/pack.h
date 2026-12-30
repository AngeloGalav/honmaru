#pragma once

// Full colour textures in a chip's own packed form (BC3, also called DXT5): 4 by 4 texels in sixteen bytes, eight of alphas and eight of colours, so a byte a
// texel as with a palette. A little off: a colour by some units, more where many meet in one block. Of the alphas the least and the most of each block are exact.

#include <array>
#include <vector>

#include "gs/draw.h"

namespace t4r::gs {

// Of `w` by `h` texels, both powers of two and 8 at the least, with their smaller levels: in each a texel is that one of four which is nearest their mean, so
// that no alpha comes up which the picture has not. Down to a short side of 8. `rgba` is used up.
std::shared_ptr<const Texture::Packed> pack(std::vector<u32>& rgba, int w, int h);
// Whether little of it would show that it is packed: a smooth picture of many colours does.
bool packs_well(const Texture& t, const std::array<u32, 256>& colours);
void pack_block(const u32 (&texels)[16], u64 (&to)[2]);
void unpack_block(const u64 (&from)[2], u32 (&texels)[16]); // as a chip does, for the tests

} // namespace t4r::gs
