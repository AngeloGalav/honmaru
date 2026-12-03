#pragma once

// CHRTK4 character mesh (docs/formats/chrtk4.md §Batch VIF stream, §Texture binding): a batch
// region is a VIF1 stream — four UNPACKs fill the vertex arrays (position, normal, skinning
// weights, bone indices), then k segments follow. Each segment has a 5-qword GS state header
// (CLAMP + TEX0 pointing into the record's block-0 texture window) and one or more triangle
// strips of {s, t, idx, 2} records; the strip is drawn with no index buffer.

#include <array>
#include <vector>

#include "base/bytes.h"

namespace t4r {

// A segment's TEX0 + CLAMP_1 qwords decoded (disc values: window-relative DBP space).
struct ChrTexRef {
    u32 tbp0 = 0, tbw = 0, psm = 0, cbp = 0; // texture + CLUT location in the window
    u32 tw = 1, th = 1;                      // wrap size (log2 fields expanded)
    u32 wms = 0, wmt = 0;                    // wrap modes: 0 repeat, 1 clamp, 2 clamp region, 3 mask
    u32 minu = 0, maxu = 0, minv = 0, maxv = 0;
};

struct ChrTriangle {
    std::array<float, 3> pos[3]; // bind pose, model space (y up)
    std::array<float, 3> nrm[3];
    std::array<float, 2> uv[3]; // normalised; ×(tw, th) then wrapped by the CLAMP modes
    ChrTexRef tex;
    u32 prim = 0; // GIFtag PRIM: 0x1c textured, 0x5c alpha-blended
};

// Decode a segment's TEX0 and CLAMP_1 qwords (chrtk4.md §Texture binding).
ChrTexRef chr_tex_decode(u64 tex0, u64 clamp);

// Walk the VIF stream of every batch of a CHRTK4 container (batch targets from the node list)
// and expand each strip to consecutive triples. Returns the number of batches walked; triangles
// with an out-of-range vertex index are skipped and counted in bad_index if given.
size_t chrmesh_parse(ByteSpan container, std::vector<ChrTriangle>& out, size_t* bad_index = nullptr);

} // namespace t4r
