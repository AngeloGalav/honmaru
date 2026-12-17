#pragma once

// MAPTK4 stage render mesh (docs/formats/stage_geometry.md, verified 2026-12-03 on rec 998). A
// container holds an instance array (position + row-vector matrix + parent link), an instance→model
// table, and 743-ish models whose VIF streams carry one triangle strip per batch: per-vertex RGBA8
// colour, (s,t) UV, normal and position in the model's local frame. MHO (collision) is not here.

#include <array>
#include <vector>

#include "base/bytes.h"
#include "disc/gs_vram.h"

namespace t4r {

struct StageVertex {
    std::array<float, 3> pos{}; // model-local
    std::array<float, 3> nrm{};
    std::array<float, 2> uv{};
    std::array<u8, 4> rgba{};
};

struct StageStrip { // one batch = one triangle strip (consecutive triples)
    std::vector<StageVertex> verts;
    GsTex tex;          // the batch's TEX0/CLAMP (stage_geometry.md §1.5): sample in the record's
                        // packet window at the disc DBPs (no +0x2360 on the disc)
    bool textured = false; // false if the batch carried no TEX0 header
    // Batch header q0..q5 (stage_vertex_pipeline.md §2): the VU1 programs pick the colour path from
    // these. grey128 = header q3.w == 0 (ignore vertex colour); lit = q2.w != 0; colmode = q5.w
    // (1: colour += ambient, 2: ambient + diff·colour); background = q0.w != 0 (sky dome: Z=0, no
    // fog in practice). mscal = the MSCAL immediate that ends the batch (0x295/0x65/0x456/0x3ED/0x37D).
    u32 mscal = 0;
    bool grey128 = false;
    bool lit = false;
    int colmode = 0;
    bool background = false;
    // GS registers carried in the header: q1 = ALPHA_1 (0x42: 0x44 = (Cs-Cd)·As+Cd, stage_geometry.md
    // §1.5), q4 = TEST_1 (0x47: bit 3 ATE, bits 0-2 method, 2 = alpha GEQUAL ref). Vertex alpha uses
    // the GS convention 0x80 = 1.0.
    u64 alpha1 = 0;
    u64 test1 = 0;
    // q5's GIFtag PRIM (stage_geometry.md §1.4): 0x5C / 0x1C on the disc. Bit 5 (FGE) gates the fog the
    // VU program computes: with it clear the GS ignores F (gs_blend.md §4).
    u32 prim = 0;
};

struct StageModel {
    std::vector<StageStrip> strips;
};

struct StageInstance {
    std::array<float, 16> world{}; // row-major, row-vector convention (p' = p · M)
    int model;                     // index into Stage::models, -1 for none
};

struct Stage {
    std::vector<StageModel> models;
    std::vector<StageInstance> instances; // world matrices resolved (parent chain applied)
};

// True if the buffer starts with a "MAPTK4 \0" stamp.
bool maptk4_is(ByteSpan d);

// Parse instances (world matrices resolved) and the distinct models they reference. False if the
// container is inconsistent (bad stamp, table or model offsets).
bool maptk4_parse(ByteSpan container, Stage& out);

// Parse the loader-patched copy sitting in an EE RAM image at `container_addr` (span = whole RAM).
// The loader turns the model table and each model's tag-list offset into absolute EE addresses
// (stage_geometry.md §1.1), which is the only difference from the on-disc layout.
bool maptk4_parse_ee(ByteSpan ram, u32 container_addr, Stage& out);

// Transform a point by a resolved world matrix (row-vector convention).
void stage_xform(const float* m, const float* p, float* out3);

} // namespace t4r
