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
#include <string>
#include <vector>

namespace t4r {

// One rasterisable vertex: NDC position (SDL_GPU convention: x right, y up (+1 = top), depth in
// [0, 1]) and colour. 16 bytes; the vertex shader is a pass-through (tools/shaders/fight.vert.glsl).
struct FightVertex {
    float x, y, depth;
    std::uint8_t r, g, b, a;
};

class FightRenderer {
public:
    // Targets, shaders and pipelines for a w x h render target and this vertex list: [0, opaque_n)
    // opaque, [opaque_n, opaque_n + shadow_n) shadow, the rest transparent. shadow_n may be 0.
    bool create(SDL_GPUDevice* device, int w, int h, const std::vector<FightVertex>& verts,
                std::size_t opaque_n, std::size_t shadow_n, std::string& err);
    // One render pass (the four passes above), then read back w*h*4 RGBA bytes, top row first.
    bool render(SDL_GPUDevice* device, std::vector<std::uint8_t>& out_rgba, std::string& err);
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
};

}  // namespace t4r
