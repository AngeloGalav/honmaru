#pragma once

// CHRTK4 character mesh (docs/formats/chrtk4.md §Batch VIF stream, §Texture binding): a batch
// region is a VIF1 stream — four UNPACKs fill the vertex arrays (position, normal, skinning
// weights, bone indices), then k segments follow. Each segment has a 5-qword GS state header
// (CLAMP + TEX0 pointing into the record's block-0 texture window) and one or more triangle
// strips of {s, t, idx, 2} records; the strip is drawn with no index buffer.

#include <array>
#include <vector>

#include "base/bytes.h"
#include "disc/gs_vram.h"

namespace t4r {

// A segment's TEX0 + CLAMP_1 qwords decoded (disc values: window-relative DBP space).
using ChrTexRef = GsTex;

struct ChrTriangle {
    std::array<float, 3> pos[3]; // bind pose, model space (y up)
    std::array<float, 3> nrm[3];
    std::array<float, 2> uv[3]; // normalised; ×(tw, th) then wrapped by the CLAMP modes
    std::array<float, 4> w[3];     // skinning weights (sum 1)
    std::array<u32, 4> bone[3];    // skeleton bone ids (local slot mapped through the group list)
    ChrTexRef tex;
    u32 prim = 0; // GIFtag PRIM: 0x1c textured, 0x5c alpha-blended
    // Material colour per corner: the batch's V4-8 colour block at VU1 0x29E, indexed by the strip
    // record's fourth word (chrtk4.md §MSCAL 0x654). 128 grey when the batch has none.
    std::array<u8, 4> mat[3] = {{128, 128, 128, 128}, {128, 128, 128, 128}, {128, 128, 128, 128}};
};

// Walk the VIF stream of every batch of a CHRTK4 container (batch targets from the node list)
// and expand each strip to consecutive triples. Returns the number of batches walked; triangles
// with an out-of-range vertex index are skipped and counted in bad_index if given.
size_t chrmesh_parse(ByteSpan container, std::vector<ChrTriangle>& out, size_t* bad_index = nullptr);

} // namespace t4r
