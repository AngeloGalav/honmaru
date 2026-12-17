#pragma once

// The SDL_GPU side of the calibrated fight renderer (docs/ARCHITECTURE.md render/, calibration in
// docs/specs/j5_fight_frame.md). The caller projects and shades on the CPU - the point is the
// game's own maths (camera.md, stage_vertex_pipeline.md) - and hands over one vertex list laid out
// as [opaque | shadow | transparent]; this draws it in the matching passes and reads back RGBA.
//
// All passes share one depth buffer (compare LESS, see the note in the .cpp). The passes:
//  1. opaque: no blend, depth write.
//  2. shadow prepass: colour untouched (0*Cs + 1*Cd), depth write - the shadow plane claims depth.
//  3. shadow blend: SRC_ALPHA blend, depth compare EQUAL, no depth write. The projected shadow mesh
//     is coplanar and self-overlapping, and coplanar depth ties are an epsilon coin flip, so only
//     the exact depth winner passes EQUAL and every shadow pixel darkens exactly once (and shadow
//     behind opaque geometry fails EQUAL and is dropped, as the real 0x37D pass would).
//  4. transparent: SRC_ALPHA blend, no depth write - ALPHA_1 0x44 glass/reflections, drawn last.

#include <SDL3/SDL_gpu.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace t4r {

// One rasterisable vertex: NDC position (SDL_GPU convention: x right, y up (+1 = top), depth in
// [0, 1]) and colour, then the optional per-pixel texture fields (defaults = untextured, no fog,
// affine w = 1, so {x, y, depth, r, g, b, a} still describes a plain coloured vertex):
//  - w: the view-space depth, so the GPU interpolates UVs perspective-correctly as the GS does (STQ);
//  - u, v: texel coordinates inside the texture (not normalised), wrapped in the shader;
//  - rx, ry, rw, rh: the texture's rectangle in the index atlas, clut: its CLUT row
//    (FightRenderer::set_atlas; textures stay indexed as on the GS);
//  - fog: GS FOG (255 = no fog, 0 = fog colour), applied after the texture MODULATE as the GS does;
//  - flags: bit 0 textured, bits 1-2 wrap mode in s, bits 3-4 in t (0 repeat, 1 clamp), bit 5 TEX0.TCC = 0
//    (alpha from the vertex only).
// The vertex colour is on the GS scale for textured vertices: MODULATE = colour * texel / 128.
struct FightVertex {
    float x, y, depth;
    std::uint8_t r, g, b, a;
    float w = 1.0f;
    float u = 0.0f, v = 0.0f;
    std::uint16_t rx = 0, ry = 0, rw = 0, rh = 0;
    std::uint8_t fog = 255;
    std::uint8_t flags = 0;
    std::uint16_t clut = 0; // the texture's CLUT row in the palette image
};

// A run of vertices drawn with one batch's GS state (docs/specs/gs_blend.md): ALPHA_1 (the blend
// (A-B)*C+D), TEST_1 (alpha test with its AFAIL, depth test) and FIX. legacy = the calibrated opaque
// path instead (no blend, texel alpha < 0.5 discarded, depth LESS): the characters keep it for now.
struct GsDraw {
    std::size_t first = 0, count = 0;
    std::uint64_t alpha = 0, test = 0;
    bool legacy = false;
    bool abe = true; // PRIM.ABE: false draws without blending (gs_blend.md §2)
};

class FightRenderer {
public:
    // Targets, shaders and pipelines for a w x h render target and this vertex list: [0, opaque_n)
    // opaque, [opaque_n, opaque_n + shadow_n) shadow, the rest transparent. shadow_n may be 0.
    bool create(SDL_GPUDevice* device, int w, int h, const std::vector<FightVertex>& verts,
                std::size_t opaque_n, std::size_t shadow_n, std::string& err);
    // One render pass (the four passes above), then read back w*h*4 RGBA bytes, top row first.
    bool render(SDL_GPUDevice* device, std::vector<std::uint8_t>& out_rgba, std::string& err);
    // The texture atlas the vertices point into: a w x h image of 8-bit CLUT indices and a 256-wide
    // palette image of clut_rows RGBA8888 rows. Call before render(); without one a 1x1 white
    // texture is bound. Replaces any earlier atlas.
    bool set_atlas(SDL_GPUDevice* device, int w, int h, const std::uint8_t* indices, int clut_rows,
                   const std::uint32_t* cluts, std::string& err);
    // Fog colour (0..255) for the vertices' fog factor.
    void set_fog_colour(float r, float g, float b) { fog_[0] = r / 255.f; fog_[1] = g / 255.f; fog_[2] = b / 255.f; }
    // Replace the vertex list (same split rules as create); the pipelines are kept.
    bool set_vertices(SDL_GPUDevice* device, const std::vector<FightVertex>& verts, std::size_t opaque_n,
                      std::size_t shadow_n, std::string& err);
    // Draw [0, opaque_n) as these runs, in order, instead of one opaque draw (empty: the old way).
    void set_draws(std::vector<GsDraw> draws) { draws_ = std::move(draws); }
    // Batches whose ALPHA_1 equation has no blend-factor form and fell back to (Cs-Cd)*As+Cd.
    std::size_t inexact_blends() const { return inexact_; }
    void destroy(SDL_GPUDevice* device);
    ~FightRenderer() = default;

private:
    int w_ = 0, h_ = 0;
    std::size_t opaque_n_ = 0, shadow_n_ = 0, total_n_ = 0;
    SDL_GPUShader* vs_ = nullptr;
    SDL_GPUShader* fs_ = nullptr;
    SDL_GPUTexture* color_tex_ = nullptr;
    SDL_GPUTexture* depth_tex_ = nullptr;
    SDL_GPUBuffer* vbo_ = nullptr;
    SDL_GPUTransferBuffer* upload_ = nullptr;
    SDL_GPUTransferBuffer* readback_ = nullptr;
    SDL_GPUGraphicsPipeline* pipeline_ = nullptr;   // opaque
    SDL_GPUGraphicsPipeline* pipeline_s_ = nullptr; // shadow depth prepass
    SDL_GPUGraphicsPipeline* pipeline_s2_ = nullptr; // shadow blend, depth EQUAL
    SDL_GPUGraphicsPipeline* pipeline_t_ = nullptr; // transparent
    SDL_GPUTexture* atlas_ = nullptr; // R8_UINT indices
    SDL_GPUTexture* clut_tex_ = nullptr;
    SDL_GPUSampler* sampler_ = nullptr;
    std::size_t vbo_cap_ = 0;
    float fog_[4] = {0, 0, 0, 0};
    // What a pipeline needs beyond its blend and depth state, kept from create() for the GS pipelines.
    SDL_GPUVertexBufferDescription vbd_{};
    SDL_GPUVertexAttribute attrs_[8]{};
    std::vector<GsDraw> draws_;
    std::map<std::uint64_t, SDL_GPUGraphicsPipeline*> gs_pipes_;
    std::size_t inexact_ = 0;
    SDL_GPUGraphicsPipeline* gs_pipeline(SDL_GPUDevice* device, std::uint64_t key);
};

}  // namespace t4r
