#pragma once

// Disc-side scene assembly for the engine's fight screen (docs/ARCHITECTURE.md scene/): a MAPTK4 stage
// plus camera and lights becomes FightRenderer vertex lists. The projection and shading mirror the
// calibrated paths (camera.md §1, stage_vertex_pipeline.md §2.2) - this is the engine-side reduction of
// what t4r_fightshot proved against the GS screenshots, without the RAM-dump-only options. The per-frame
// water layers are skipped by a data rule (textured + all-dark vertices, water.md §4) because the disc
// carries no MSCAL stamps (stage_geometry.md §1.1).

#include <array>
#include <vector>

#include "base/bytes.h"
#include "disc/gs_vram.h"
#include "disc/maptk4.h"
#include "render/fight_renderer.h"
#include "scene/tex_atlas.h"

namespace t4r {

// A perspective camera in the game's convention (camera.md §1): row-major row-vector view matrix
// (v = p · M, rows 0..2 = right / view-DOWN / forward, row 3 = translation) and the projection scale.
struct SceneCamera {
    std::array<float, 16> view{};
    float fx = 686.2422f, fy = 640.4927f; // ko_match1 slot 0 (camera.md §1)
    float cx = 320.0f, cy = 224.0f;
    float near_clip = 0.001f, far_clip = 2e6f;
    int w = 640, h = 448;
};

// A look-at in the game's world frame (+Y is DOWN, so `up` is usually (0,-1,0)). Builds the matrix the
// game's view builder does (camera.md §2): right = normalize(up x forward), down = forward x right.
void scene_look_at(SceneCamera& cam, const float eye[3], const float target[3], const float up[3]);

// Project one world point to SDL_GPU NDC (x right, y up) + depth = view z / far. False behind near.
// view_z receives the view-space z (the fog's w). View +y is DOWN (row 1), so screen y grows with it.
bool scene_project(const SceneCamera&, const float p[3], float& x, float& y, float& depth,
                   float& view_z);
// The two halves of scene_project: world -> view space, and view space (z > 0) -> NDC + depth.
void scene_view(const SceneCamera&, const float p[3], float v[3]);
void scene_project_view(const SceneCamera&, const float v[3], float& x, float& y, float& depth);

// The stage's light rig (stage.md §LIGHT: rec 1014's LIGHT container carries the dir + colour for the
// beach; fog/ambient are the ko_match1 RAM values, stage_vertex_pipeline.md §1.1). Ambient and fogcol
// are on the 0..255 scale.
struct SceneLights {
    std::array<float, 3> dir{0.8418f, 0.2578f, -0.4743f}; // toward the light
    std::array<float, 3> colour{0.8f, 0.8f, 0.8f};
    std::array<float, 3> ambient{10.9f, 13.3f, 19.2f};
    float fog_base = 289.2857f, fog_slope = -0.00571f;
    std::array<float, 3> fogcol{102, 110, 143};
};

struct StageScene {
    std::vector<FightVertex> opaque, transparent;
    // Every batch in the game's order (instances, then their strips), with one GS-state run per change of
    // ALPHA_1 / TEST_1 (gs_blend.md). Unlike opaque/transparent, the water layers are kept.
    std::vector<FightVertex> ordered;
    std::vector<GsDraw> draws;
    size_t triangles = 0;
};

// Build the vertex lists from a parsed container. vram may be null (no textures: vertex colour only);
// otherwise strips sample the record's packet window at their disc DBPs (stage_geometry.md §1.5) and a
// pure-black texel falls back to the vertex colour (the upload was not in the window).
// With an atlas, textured strips are textured per pixel (texture packed into the atlas, UVs + w for
// perspective) and fog is left to the GPU (after MODULATE); without one, the per-vertex fallback.
// inst_fade, if given, holds one value per instance from the game's cull and fade (stage_fade.md):
// <= 0 leaves the instance out, otherwise its vertex alpha is scaled by it (inferred, stage_fade.md §4).
void build_stage_scene(const Stage&, const SceneCamera&, const SceneLights&, const GsVram* vram,
                       StageScene& out, TexAtlas* atlas = nullptr, const std::vector<float>* inst_fade = nullptr);

// The scene extent from the instance translations (bbox centre and radius) - enough to place a camera.
void stage_bounds(const Stage&, float center[3], float& radius);

}  // namespace t4r
