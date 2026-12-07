#pragma once

// Skinned fighters for the J5 fight-shot renderer (docs/specs/character_render.md, docs/formats/chrtk4.md
// §Skinning). The mesh comes from the fighter's CHRTK4 record on the disc (bind pose, chrmesh_parse); the
// pose comes from an EE RAM capture: each bone's world matrix (rig+0x18C, stride 0x90, at +0x40) and its
// bind matrix (rig+0x194, stride 0x40). A vertex is skinned as v_world = Σ w_k · v · (B_k⁻¹ · W_k), which is
// the palette formula of character_render.md §2.3 without the view matrix. The renderer here is a small
// z-buffered CPU rasteriser, enough to compare silhouettes against a capture's screenshot.

#include <array>
#include <string>
#include <vector>

#include "base/bytes.h"

namespace t4r {

class Disc;

// The fight camera of a capture (camera.md §1, §4): row-vector view matrix, pixel focal lengths, centre.
struct CharCamera {
    float m[16] = {};
    float fx = 0, fy = 0;
    float cx = 320, cy = 224; // verified (stage_vertex_pipeline.md §3)
};

// Camera slot `slot` at 0x1CC96B0 + slot·0x150. Returns false when the capture is too small.
bool chars_camera(ByteSpan ram, int slot, CharCamera& cam);

// One fighter's pose in RAM.
struct CharRig {
    u32 fighter = 0;   // fighter struct (u32@0x2A9420 + 4·player)
    u32 rig = 0;       // fighter+0xF08
    u32 bones = 0;     // rig+0x18C: bone records, stride 0x90, world 4×4 at +0x40
    u32 bind = 0;      // rig+0x194: bind 4×4 per bone, stride 0x40
    u32 count = 0;     // rig+0x178: bone count
    u32 container = 0; // CHRTK4 copy in RAM (rig+0x200; rig+0x2B0 holds a second one)
    s16 char_id = 0;   // fighter+0x42
};

bool chars_rig(ByteSpan ram, int player, CharRig& rig, int model_slot = 0);

// Find the disc records whose CHRTK4 container matches the RAM copy: the header counts (+0x64, +0x68,
// +0x74..+0x7C) must be equal. `score` (if given) receives, per hit, the fraction of identical 32-bit words
// over the whole container (costume variants share the skeleton, not the mesh). Returns the record numbers.
std::vector<int> chars_find_records(const Disc& disc, ByteSpan ram, u32 container, int first = 0, int last = -1,
                                    std::vector<float>* score = nullptr);

// A world-space triangle with a colour per corner.
struct CharTri {
    std::array<float, 3> p[3];
    std::array<float, 3> n[3];
    u32 rgba[3];
};

struct CharSkinStats {
    size_t batches = 0, triangles = 0, bad_index = 0, bad_bone = 0;
    float bind_err = 0; // max |RAM bind − container bind| over all bones and matrix entries
    size_t drawn_bones = 0; // bones posed from the drawn DMA packet (CharPose::Drawn)
};

// Where the pose comes from.
//  - Ram: the bone world matrices of the current update (rig+0x18C).
//  - Drawn: the bone→camera matrices copied inline into the DMA packet the GS was drawing (EE 0x100000..
//    0x1FFFFF, a CNT qwc-4 tag whose ADDR is palette + 64·bone, then the 4×4; character_render.md §2.4). They
//    are one update older than the RAM pose; mapped back through the current inverse view, so projecting with
//    the current camera gives exactly v·P_bone. Bones with no packet copy fall back to the RAM pose.
enum class CharPose { Ram, Drawn };

// Load the character from disc record `rec`, skin it with the rig's RAM pose and append world-space
// triangles. Colours are the segment textures sampled at each corner's UV (as t4tool model does).
bool chars_skin(const Disc& disc, int rec, ByteSpan ram, const CharRig& rig, std::vector<CharTri>& out,
                CharSkinStats* stats = nullptr, std::string* err = nullptr, CharPose pose = CharPose::Ram,
                const CharCamera* cam = nullptr);

// Z-buffered rasteriser into a w×h RGBA image (row-major, 0xAABBGGRR). `shade` multiplies each colour by
// a head-light Lambert term; `flat` (if non-zero) replaces the texture colour; mask (if given) gets
// `mask_value` for every covered pixel.
void chars_raster(const CharCamera& cam, const std::vector<CharTri>& tris, int w, int h, std::vector<u32>& rgba,
                  std::vector<float>& depth, u32 flat = 0, bool shade = true, std::vector<u8>* mask = nullptr,
                  u8 mask_value = 1);

} // namespace t4r
