#include "render/fight_renderer.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "fight_spv.h"  // generated from tools/shaders/*.glsl (tools/shaders/gen.sh)

namespace t4r {

bool FightRenderer::create(SDL_GPUDevice* device, int w, int h, const std::vector<FightVertex>& verts,
                           std::size_t opaque_n, std::size_t shadow_n, std::string& err) {
    w_ = w;
    h_ = h;
    total_n_ = verts.size();
    opaque_n_ = opaque_n;
    shadow_n_ = shadow_n;
    if (opaque_n + shadow_n > total_n_) {
        err = "opaque_n + shadow_n exceeds the vertex count";
        return false;
    }

    SDL_GPUTextureCreateInfo tex_ci = {};
    tex_ci.type = SDL_GPU_TEXTURETYPE_2D;
    tex_ci.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    tex_ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    tex_ci.width = Uint32(w);
    tex_ci.height = Uint32(h);
    tex_ci.layer_count_or_depth = 1;
    tex_ci.num_levels = 1;
    tex_ci.sample_count = SDL_GPU_SAMPLECOUNT_1;
    color_tex_ = SDL_CreateGPUTexture(device, &tex_ci);

    tex_ci.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT;
    tex_ci.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    depth_tex_ = SDL_CreateGPUTexture(device, &tex_ci);
    if (!color_tex_ || !depth_tex_) {
        err = std::string("textures: ") + SDL_GetError();
        return false;
    }

    SDL_GPUShaderCreateInfo sh_ci = {};
    sh_ci.entrypoint = "main";
    sh_ci.format = SDL_GPU_SHADERFORMAT_SPIRV;
    sh_ci.code_size = kFightVertSpvWords * 4;
    sh_ci.code = reinterpret_cast<const Uint8*>(kFightVertSpv);
    sh_ci.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    vs_ = SDL_CreateGPUShader(device, &sh_ci);
    sh_ci.code_size = kFightFragSpvWords * 4;
    sh_ci.code = reinterpret_cast<const Uint8*>(kFightFragSpv);
    sh_ci.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    sh_ci.num_samplers = 2;
    sh_ci.num_uniform_buffers = 1;
    fs_ = SDL_CreateGPUShader(device, &sh_ci);
    if (!vs_ || !fs_) {
        err = std::string("shaders: ") + SDL_GetError();
        return false;
    }

    {
        SDL_GPUTransferBufferCreateInfo tb_ci = {};
        tb_ci.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
        tb_ci.size = Uint32(w) * Uint32(h) * 4;
        readback_ = SDL_CreateGPUTransferBuffer(device, &tb_ci);
        if (!readback_) {
            err = std::string("readback: ") + SDL_GetError();
            return false;
        }
    }
    {
        SDL_GPUSamplerCreateInfo sci = {};
        sci.min_filter = SDL_GPU_FILTER_NEAREST;
        sci.mag_filter = SDL_GPU_FILTER_NEAREST;
        sci.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        sci.address_mode_u = sci.address_mode_v = sci.address_mode_w =
            SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler_ = SDL_CreateGPUSampler(device, &sci);
        const std::uint8_t zero[16] = {};
        std::vector<std::uint32_t> white(256, 0xFFFFFFFFu);
        if (!sampler_ || !set_atlas(device, 4, 4, zero, 1, white.data(), err))
            return false;
    }
    if (!set_vertices(device, verts, opaque_n, shadow_n, err))
        return false;

    SDL_GPUDepthStencilState ds = {};
    // LESS: nearer wins; coplanar ties go to the first drawn. The game uses ZTST GEQUAL (later
    // coplanar layers win, water.md §4.1) but its top floor layers are dynamic-texture water
    // we cannot reproduce; with the water layers skipped the sand grid (drawn first) winning
    // the tie is the closest static match. (LEQUAL was tried: it lets the fighters' own inner
    // surfaces win.)
    ds.compare_op = SDL_GPU_COMPAREOP_LESS;
    ds.enable_depth_test = true;
    ds.enable_depth_write = true;
    for (SDL_GPUStencilOpState* so : {&ds.front_stencil_state, &ds.back_stencil_state}) {
        so->fail_op = so->pass_op = so->depth_fail_op = SDL_GPU_STENCILOP_KEEP;
        so->compare_op = SDL_GPU_COMPAREOP_ALWAYS;
    }
    ds.compare_mask = ds.write_mask = 0xFF;

    SDL_GPUColorTargetBlendState blend = {};
    blend.color_write_mask = SDL_GPUColorComponentFlags(SDL_GPU_COLORCOMPONENT_R |
                                                       SDL_GPU_COLORCOMPONENT_G |
                                                       SDL_GPU_COLORCOMPONENT_B |
                                                       SDL_GPU_COLORCOMPONENT_A);

    SDL_GPUVertexBufferDescription vbd = {};
    vbd.slot = 0;
    vbd.pitch = sizeof(FightVertex);
    vbd.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    SDL_GPUVertexAttribute attrs[8] = {};
    for (int j = 0; j < 8; j++)
        attrs[j].buffer_slot = 0;
    attrs[0].location = 0;
    attrs[0].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
    attrs[0].offset = 0;
    attrs[1].location = 1;
    attrs[1].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT;
    attrs[1].offset = 8;
    attrs[2].location = 2;
    attrs[2].format = SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM;
    attrs[2].offset = 12;
    attrs[3].location = 3;
    attrs[3].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT;
    attrs[3].offset = offsetof(FightVertex, w);
    attrs[4].location = 4;
    attrs[4].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
    attrs[4].offset = offsetof(FightVertex, u);
    attrs[5].location = 5;
    attrs[5].format = SDL_GPU_VERTEXELEMENTFORMAT_USHORT4;
    attrs[5].offset = offsetof(FightVertex, rx);
    attrs[6].location = 6;
    attrs[6].format = SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM;
    attrs[6].offset = offsetof(FightVertex, fog);
    attrs[7].location = 7;
    attrs[7].format = SDL_GPU_VERTEXELEMENTFORMAT_USHORT2;
    attrs[7].offset = offsetof(FightVertex, fog); // .y = clut row
    static_assert(sizeof(FightVertex) == 40, "FightVertex layout is part of the shader interface");
    vbd_ = vbd;
    for (int j = 0; j < 8; j++)
        attrs_[j] = attrs[j];
    SDL_GPUVertexInputState vis = {};
    vis.vertex_buffer_descriptions = &vbd;
    vis.num_vertex_buffers = 1;
    vis.vertex_attributes = attrs;
    vis.num_vertex_attributes = 8;

    SDL_GPUColorTargetDescription ctd = {};
    ctd.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ctd.blend_state = blend;

    SDL_GPUGraphicsPipelineCreateInfo pi = {};
    pi.vertex_shader = vs_;
    pi.fragment_shader = fs_;
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.vertex_input_state = vis;
    pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pi.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    pi.depth_stencil_state = ds;
    pi.target_info.color_target_descriptions = &ctd;
    pi.target_info.num_color_targets = 1;
    pi.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT;
    pi.target_info.has_depth_stencil_target = true;
    pipeline_ = SDL_CreateGPUGraphicsPipeline(device, &pi);
    if (!pipeline_) {
        err = std::string("pipeline: ") + SDL_GetError();
        return false;
    }
    // Transparent pipeline: ALPHA_1 0x44 blend ((Cs-Cd)·As+Cd), depth-tested but no depth write,
    // drawn after the opaque pass (glass, reflections).
    {
        SDL_GPUColorTargetBlendState tb = {};
        tb.color_write_mask = blend.color_write_mask;
        tb.enable_blend = true;
        tb.color_blend_op = SDL_GPU_BLENDOP_ADD;
        tb.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        tb.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        tb.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        tb.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        tb.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        SDL_GPUColorTargetDescription ctd2 = ctd;
        ctd2.blend_state = tb;
        SDL_GPUGraphicsPipelineCreateInfo pi2 = pi;
        pi2.depth_stencil_state.enable_depth_write = false;
        pi2.target_info.color_target_descriptions = &ctd2;
        pipeline_t_ = SDL_CreateGPUGraphicsPipeline(device, &pi2);
        if (!pipeline_t_) {
            err = std::string("pipeline_t: ") + SDL_GetError();
            return false;
        }
    }
    // Shadow prepass: 0*Cs + 1*Cd keeps the colour and writes depth, so the shadow plane owns the
    // depth wherever it is in front; the blend pass then tests EQUAL (header comment, point 3).
    {
        SDL_GPUColorTargetDescription ctd3 = ctd;
        SDL_GPUColorTargetBlendState zb = {};
        zb.color_write_mask = blend.color_write_mask;
        zb.enable_blend = true;
        zb.color_blend_op = SDL_GPU_BLENDOP_ADD;
        zb.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        zb.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        zb.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        zb.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        zb.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        ctd3.blend_state = zb;
        SDL_GPUGraphicsPipelineCreateInfo pi3 = pi;
        pi3.target_info.color_target_descriptions = &ctd3;
        pipeline_s_ = SDL_CreateGPUGraphicsPipeline(device, &pi3);
        if (!pipeline_s_) {
            err = std::string("pipeline_s: ") + SDL_GetError();
            return false;
        }
        SDL_GPUColorTargetBlendState sb = {};
        sb.color_write_mask = blend.color_write_mask;
        sb.enable_blend = true;
        sb.color_blend_op = SDL_GPU_BLENDOP_ADD;
        sb.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        sb.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        sb.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        sb.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        sb.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        SDL_GPUColorTargetDescription ctd4 = ctd;
        ctd4.blend_state = sb;
        SDL_GPUGraphicsPipelineCreateInfo pi4 = pi;
        pi4.depth_stencil_state.enable_depth_write = false;
        pi4.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_EQUAL;
        pi4.target_info.color_target_descriptions = &ctd4;
        pipeline_s2_ = SDL_CreateGPUGraphicsPipeline(device, &pi4);
        if (!pipeline_s2_) {
            err = std::string("pipeline_s2: ") + SDL_GetError();
            return false;
        }
    }
    return true;
}

namespace {

// The GS blend (A-B)*C+D (ALPHA_1: A bits 0-1, B 2-3, C 4-5, D 6-7; 0 = Cs/As, 1 = Cd/Ad, 2 = 0/FIX) as
// blend factors. The colour target's alpha holds the GS alpha / 128 (clamped at 1), so SRC_ALPHA and
// DST_ALPHA are As and Ad on the GS scale. Returns false for the forms with no factor equivalent
// (a factor of 1 + C), which fall back to (Cs-Cd)*As+Cd.
bool gs_blend(std::uint64_t alpha, SDL_GPUBlendFactor& src, SDL_GPUBlendFactor& dst, SDL_GPUBlendOp& op) {
    const int a = int(alpha & 3), b = int((alpha >> 2) & 3), c = int((alpha >> 4) & 3), d = int((alpha >> 6) & 3);
    const SDL_GPUBlendFactor k = c == 0 ? SDL_GPU_BLENDFACTOR_SRC_ALPHA
                                 : c == 1 ? SDL_GPU_BLENDFACTOR_DST_ALPHA
                                          : SDL_GPU_BLENDFACTOR_CONSTANT_COLOR;
    const SDL_GPUBlendFactor omk = c == 0 ? SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA
                                   : c == 1 ? SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_ALPHA
                                            : SDL_GPU_BLENDFACTOR_ONE_MINUS_CONSTANT_COLOR;
    constexpr SDL_GPUBlendFactor kOne = SDL_GPU_BLENDFACTOR_ONE, kZero = SDL_GPU_BLENDFACTOR_ZERO;
    op = SDL_GPU_BLENDOP_ADD;
    auto set = [&](SDL_GPUBlendFactor s, SDL_GPUBlendFactor t, SDL_GPUBlendOp o = SDL_GPU_BLENDOP_ADD) {
        src = s, dst = t, op = o;
        return true;
    };
    if (a == 3 || b == 3 || c == 3 || d == 3) // reserved values
        return set(SDL_GPU_BLENDFACTOR_SRC_ALPHA, SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA), false;
    if (a == b) // (X - X)*C + D = D
        return d == 0 ? set(kOne, kZero) : d == 1 ? set(kZero, kOne) : set(kZero, kZero);
    switch (a * 9 + b * 3 + d) {
    case 0 * 9 + 1 * 3 + 1: return set(k, omk);                                 // (Cs-Cd)C+Cd
    case 0 * 9 + 2 * 3 + 1: return set(k, kOne);                                // Cs*C+Cd
    case 0 * 9 + 2 * 3 + 2: return set(k, kZero);                               // Cs*C
    case 0 * 9 + 1 * 3 + 2: return set(k, k, SDL_GPU_BLENDOP_SUBTRACT);         // (Cs-Cd)C
    case 1 * 9 + 2 * 3 + 2: return set(kZero, k);                               // Cd*C
    case 1 * 9 + 2 * 3 + 0: return set(kOne, k);                                // Cd*C+Cs
    case 1 * 9 + 0 * 3 + 0: return set(omk, k);                                 // (Cd-Cs)C+Cs
    case 1 * 9 + 0 * 3 + 2: return set(k, k, SDL_GPU_BLENDOP_REVERSE_SUBTRACT); // (Cd-Cs)C
    case 2 * 9 + 1 * 3 + 1: return set(kZero, omk);                             // Cd-Cd*C
    case 2 * 9 + 1 * 3 + 0: return set(kOne, k, SDL_GPU_BLENDOP_SUBTRACT);      // Cs-Cd*C
    case 2 * 9 + 1 * 3 + 2: return set(kZero, kZero);                           // -Cd*C, clamped to 0
    case 2 * 9 + 0 * 3 + 1: return set(k, kOne, SDL_GPU_BLENDOP_REVERSE_SUBTRACT); // Cd-Cs*C
    case 2 * 9 + 0 * 3 + 0: return set(omk, kZero);                             // Cs-Cs*C
    case 2 * 9 + 0 * 3 + 2: return set(kZero, kZero);                           // -Cs*C, clamped to 0
    default: break; // (Cs-Cd)C+Cs, (Cs-0)C+Cs, (Cd-Cs)C+Cd, (Cd-0)C+Cd: a factor of 1 + C
    }
    return set(SDL_GPU_BLENDFACTOR_SRC_ALPHA, SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA), false;
}

// One draw of a batch: which pixels it keeps (shader mode) and what it writes.
struct GsPass {
    int mode;      // 1 all, 2 those passing the alpha test, 3 those failing it
    bool rgb, a, z; // writes
};

// The fragment uniforms: the fog colour and the alpha test (mode, ATST, AREF).
struct FragParams {
    float fog[4];
    std::int32_t test[4];
};

}  // namespace

SDL_GPUGraphicsPipeline* FightRenderer::gs_pipeline(SDL_GPUDevice* device, std::uint64_t key) {
    auto it = gs_pipes_.find(key);
    if (it != gs_pipes_.end())
        return it->second;
    // key: alpha reg bits 0-7, rgb write 8, alpha write 9, z write 10, depth op 11-13, no blend 14
    SDL_GPUBlendFactor src, dst;
    SDL_GPUBlendOp op;
    gs_blend(key & 0xFF, src, dst, op);
    SDL_GPUColorTargetBlendState bs = {};
    bs.enable_blend = !((key >> 14) & 1); // PRIM.ABE off: the colour is written as is
    bs.src_color_blendfactor = src;
    bs.dst_color_blendfactor = dst;
    bs.color_blend_op = op;
    bs.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE; // the GS writes As
    bs.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
    bs.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    int mask = 0;
    if (key & (1u << 8))
        mask |= SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
    if (key & (1u << 9))
        mask |= SDL_GPU_COLORCOMPONENT_A;
    bs.color_write_mask = SDL_GPUColorComponentFlags(mask);
    bs.enable_color_write_mask = true;
    SDL_GPUColorTargetDescription ctd = {};
    ctd.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ctd.blend_state = bs;
    SDL_GPUDepthStencilState ds = {};
    ds.enable_depth_test = true;
    ds.enable_depth_write = (key >> 10) & 1;
    ds.compare_op = SDL_GPUCompareOp((key >> 11) & 7);
    for (SDL_GPUStencilOpState* so : {&ds.front_stencil_state, &ds.back_stencil_state}) {
        so->fail_op = so->pass_op = so->depth_fail_op = SDL_GPU_STENCILOP_KEEP;
        so->compare_op = SDL_GPU_COMPAREOP_ALWAYS;
    }
    SDL_GPUVertexInputState vis = {};
    vis.vertex_buffer_descriptions = &vbd_;
    vis.num_vertex_buffers = 1;
    vis.vertex_attributes = attrs_;
    vis.num_vertex_attributes = 8;
    SDL_GPUGraphicsPipelineCreateInfo pi = {};
    pi.vertex_shader = vs_;
    pi.fragment_shader = fs_;
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.vertex_input_state = vis;
    pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pi.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    pi.depth_stencil_state = ds;
    pi.target_info.color_target_descriptions = &ctd;
    pi.target_info.num_color_targets = 1;
    pi.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT;
    pi.target_info.has_depth_stencil_target = true;
    SDL_GPUGraphicsPipeline* p = SDL_CreateGPUGraphicsPipeline(device, &pi);
    gs_pipes_[key] = p;
    return p;
}

bool FightRenderer::render(SDL_GPUDevice* device, std::vector<std::uint8_t>& out_rgba, std::string& err) {
    SDL_GPUCommandBuffer* cmdbuf = SDL_AcquireGPUCommandBuffer(device);

    SDL_GPUDepthStencilTargetInfo di = {};
    di.texture = depth_tex_;
    di.load_op = SDL_GPU_LOADOP_CLEAR;
    di.store_op = SDL_GPU_STOREOP_DONT_CARE;
    di.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    di.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    di.clear_depth = 1;

    SDL_GPUColorTargetInfo ct = {};
    ct.texture = color_tex_;
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    ct.clear_color = {0, 0, 0, 0}; // the GS frame's alpha starts at 0 (destination-alpha masks build on it)

    FragParams fp = {{fog_[0], fog_[1], fog_[2], fog_[3]}, {0, 0, 0, 0}};
    SDL_PushGPUFragmentUniformData(cmdbuf, 0, &fp, sizeof fp);
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmdbuf, &ct, 1, &di);
    SDL_BindGPUGraphicsPipeline(pass, pipeline_);
    SDL_GPUTextureSamplerBinding tsb[2] = {};
    tsb[0].texture = atlas_;
    tsb[0].sampler = sampler_;
    tsb[1].texture = clut_tex_;
    tsb[1].sampler = sampler_;
    SDL_BindGPUFragmentSamplers(pass, 0, tsb, 2);
    SDL_GPUBufferBinding binding = {};
    binding.buffer = vbo_;
    SDL_BindGPUVertexBuffers(pass, 0, &binding, 1);
    if (draws_.empty()) {
        SDL_DrawGPUPrimitives(pass, Uint32(opaque_n_), 1, 0, 0);
    } else {
        inexact_ = 0;
        for (const GsDraw& d : draws_) {
            if (d.count == 0 || d.first + d.count > opaque_n_)
                continue;
            if (d.legacy) {
                fp.test[0] = 0;
                SDL_PushGPUFragmentUniformData(cmdbuf, 0, &fp, sizeof fp);
                SDL_BindGPUGraphicsPipeline(pass, pipeline_);
                SDL_DrawGPUPrimitives(pass, Uint32(d.count), 1, Uint32(d.first), 0);
                continue;
            }
            // TEST_1: ATE bit 0, ATST 1-3, AREF 4-11, AFAIL 12-13, ZTE 16, ZTST 17-18.
            const int ate = int(d.test & 1), atst = int((d.test >> 1) & 7), aref = int((d.test >> 4) & 0xFF);
            const int afail = int((d.test >> 12) & 3), zte = int((d.test >> 16) & 1), ztst = int((d.test >> 17) & 3);
            // Depth: ours grows with distance, the GS's with nearness. GEQUAL -> LESS_OR_EQUAL, GREATER -> LESS.
            static const SDL_GPUCompareOp kZ[4] = {SDL_GPU_COMPAREOP_NEVER, SDL_GPU_COMPAREOP_ALWAYS,
                                                  SDL_GPU_COMPAREOP_LESS_OR_EQUAL, SDL_GPU_COMPAREOP_LESS};
            const SDL_GPUCompareOp zop = zte ? kZ[ztst] : SDL_GPU_COMPAREOP_ALWAYS;
            if (zop == SDL_GPU_COMPAREOP_NEVER)
                continue;
            const GsPass fail = afail == 0   ? GsPass{3, false, false, false}
                                : afail == 1 ? GsPass{3, true, true, false}
                                : afail == 2 ? GsPass{3, false, false, true}
                                             : GsPass{3, true, false, false};
            GsPass passes[2];
            int np = 0;
            if (!ate || atst == 1) {
                passes[np++] = {1, true, true, true};
            } else if (atst == 0) {
                passes[np++] = {1, fail.rgb, fail.a, fail.z};
            } else {
                passes[np++] = {2, true, true, true};
                passes[np++] = fail;
            }
            SDL_GPUBlendFactor bs, bd;
            SDL_GPUBlendOp bo;
            if (!gs_blend(d.alpha, bs, bd, bo) && d.abe)
                inexact_++;
            if (((d.alpha >> 4) & 3) == 2) { // C = FIX
                const float f = float((d.alpha >> 32) & 0xFF) / 128.0f;
                const SDL_FColor k = {f, f, f, f};
                SDL_SetGPUBlendConstants(pass, k);
            }
            for (int i = 0; i < np; i++) {
                const GsPass& g = passes[i];
                if (!g.rgb && !g.a && !g.z)
                    continue;
                const std::uint64_t key = (d.alpha & 0xFF) | (std::uint64_t(g.rgb) << 8) |
                                          (std::uint64_t(g.a) << 9) | (std::uint64_t(g.z) << 10) |
                                          (std::uint64_t(zop) << 11) | (std::uint64_t(!d.abe) << 14);
                SDL_GPUGraphicsPipeline* gp = gs_pipeline(device, key);
                if (!gp) {
                    err = std::string("gs pipeline: ") + SDL_GetError();
                    SDL_EndGPURenderPass(pass);
                    SDL_CancelGPUCommandBuffer(cmdbuf);
                    return false;
                }
                fp.test[0] = g.mode, fp.test[1] = atst, fp.test[2] = aref;
                SDL_PushGPUFragmentUniformData(cmdbuf, 0, &fp, sizeof fp);
                SDL_BindGPUGraphicsPipeline(pass, gp);
                SDL_DrawGPUPrimitives(pass, Uint32(d.count), 1, Uint32(d.first), 0);
            }
        }
        fp.test[0] = 0;
        SDL_PushGPUFragmentUniformData(cmdbuf, 0, &fp, sizeof fp);
    }
    if (shadow_n_) {
        SDL_BindGPUGraphicsPipeline(pass, pipeline_s_);
        SDL_DrawGPUPrimitives(pass, Uint32(shadow_n_), 1, Uint32(opaque_n_), 0);
        SDL_BindGPUGraphicsPipeline(pass, pipeline_s2_);
        SDL_DrawGPUPrimitives(pass, Uint32(shadow_n_), 1, Uint32(opaque_n_), 0);
    }
    if (total_n_ > opaque_n_ + shadow_n_) {
        SDL_BindGPUGraphicsPipeline(pass, pipeline_t_);
        SDL_DrawGPUPrimitives(pass, Uint32(total_n_ - opaque_n_ - shadow_n_), 1,
                               Uint32(opaque_n_ + shadow_n_), 0);
    }
    SDL_EndGPURenderPass(pass);

    SDL_GPUTextureRegion region = {};
    region.texture = color_tex_;
    region.w = Uint32(w_);
    region.h = Uint32(h_);
    region.d = 1;
    SDL_GPUTextureTransferInfo dst = {};
    dst.transfer_buffer = readback_;
    dst.pixels_per_row = Uint32(w_);
    dst.rows_per_layer = Uint32(h_);
    SDL_GPUCopyPass* copypass = SDL_BeginGPUCopyPass(cmdbuf);
    SDL_DownloadFromGPUTexture(copypass, &region, &dst);
    SDL_EndGPUCopyPass(copypass);

    SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmdbuf);
    if (!fence || !SDL_WaitForGPUFences(device, true, &fence, 1)) {
        err = std::string("submit: ") + SDL_GetError();
        if (fence)
            SDL_ReleaseGPUFence(device, fence);
        return false;
    }
    SDL_ReleaseGPUFence(device, fence);

    size_t pbytes = size_t(w_) * h_ * 4;
    out_rgba.resize(pbytes);
    void* px = SDL_MapGPUTransferBuffer(device, readback_, false);
    std::memcpy(out_rgba.data(), px, pbytes);
    SDL_UnmapGPUTransferBuffer(device, readback_);
    return true;
}

bool FightRenderer::set_vertices(SDL_GPUDevice* device, const std::vector<FightVertex>& verts,
                                 std::size_t opaque_n, std::size_t shadow_n, std::string& err) {
    if (opaque_n + shadow_n > verts.size()) {
        err = "opaque_n + shadow_n exceeds the vertex count";
        return false;
    }
    total_n_ = verts.size();
    opaque_n_ = opaque_n;
    shadow_n_ = shadow_n;
    size_t vbytes = std::max<size_t>(total_n_, 3) * sizeof(FightVertex);
    if (vbytes > vbo_cap_) {
        if (upload_) SDL_ReleaseGPUTransferBuffer(device, upload_);
        if (vbo_) SDL_ReleaseGPUBuffer(device, vbo_);
        vbo_cap_ = vbytes + vbytes / 4;
        SDL_GPUTransferBufferCreateInfo tb_ci = {};
        tb_ci.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        tb_ci.size = Uint32(vbo_cap_);
        upload_ = SDL_CreateGPUTransferBuffer(device, &tb_ci);
        SDL_GPUBufferCreateInfo buf_ci = {};
        buf_ci.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
        buf_ci.size = Uint32(vbo_cap_);
        vbo_ = SDL_CreateGPUBuffer(device, &buf_ci);
        if (!upload_ || !vbo_) {
            err = std::string("buffers: ") + SDL_GetError();
            return false;
        }
    }
    if (verts.empty())
        return true;
    size_t bytes = verts.size() * sizeof(FightVertex);
    void* up = SDL_MapGPUTransferBuffer(device, upload_, true);
    std::memcpy(up, verts.data(), bytes);
    SDL_UnmapGPUTransferBuffer(device, upload_);
    SDL_GPUCommandBuffer* cmdbuf = SDL_AcquireGPUCommandBuffer(device);
    SDL_GPUBufferRegion dst_region = {};
    dst_region.buffer = vbo_;
    dst_region.size = Uint32(bytes);
    SDL_GPUTransferBufferLocation src_loc = {};
    src_loc.transfer_buffer = upload_;
    SDL_GPUCopyPass* upload_pass = SDL_BeginGPUCopyPass(cmdbuf);
    SDL_UploadToGPUBuffer(upload_pass, &src_loc, &dst_region, true);
    SDL_EndGPUCopyPass(upload_pass);
    SDL_SubmitGPUCommandBuffer(cmdbuf);
    return true;
}

namespace {
SDL_GPUTexture* upload_texture(SDL_GPUDevice* device, SDL_GPUTextureFormat fmt, int w, int h, int bpp,
                               const void* data, std::string& err) {
    SDL_GPUTextureCreateInfo ci = {};
    ci.type = SDL_GPU_TEXTURETYPE_2D;
    ci.format = fmt;
    ci.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ci.width = Uint32(w);
    ci.height = Uint32(h);
    ci.layer_count_or_depth = 1;
    ci.num_levels = 1;
    SDL_GPUTexture* tex = SDL_CreateGPUTexture(device, &ci);
    SDL_GPUTransferBufferCreateInfo tb = {};
    tb.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tb.size = Uint32(w) * Uint32(h) * Uint32(bpp);
    SDL_GPUTransferBuffer* up = SDL_CreateGPUTransferBuffer(device, &tb);
    if (!tex || !up) {
        err = std::string("atlas: ") + SDL_GetError();
        if (up) SDL_ReleaseGPUTransferBuffer(device, up);
        if (tex) SDL_ReleaseGPUTexture(device, tex);
        return nullptr;
    }
    std::memcpy(SDL_MapGPUTransferBuffer(device, up, false), data, tb.size);
    SDL_UnmapGPUTransferBuffer(device, up);
    SDL_GPUCommandBuffer* cb = SDL_AcquireGPUCommandBuffer(device);
    SDL_GPUCopyPass* cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTextureTransferInfo src = {};
    src.transfer_buffer = up;
    src.pixels_per_row = Uint32(w);
    src.rows_per_layer = Uint32(h);
    SDL_GPUTextureRegion dst = {};
    dst.texture = tex;
    dst.w = Uint32(w);
    dst.h = Uint32(h);
    dst.d = 1;
    SDL_UploadToGPUTexture(cp, &src, &dst, false);
    SDL_EndGPUCopyPass(cp);
    SDL_SubmitGPUCommandBuffer(cb);
    SDL_ReleaseGPUTransferBuffer(device, up);
    return tex;
}
} // namespace

bool FightRenderer::set_atlas(SDL_GPUDevice* device, int w, int h, const std::uint8_t* indices,
                              int clut_rows, const std::uint32_t* cluts, std::string& err) {
    if (atlas_)
        SDL_ReleaseGPUTexture(device, atlas_);
    if (clut_tex_)
        SDL_ReleaseGPUTexture(device, clut_tex_);
    atlas_ = upload_texture(device, SDL_GPU_TEXTUREFORMAT_R8_UINT, w, h, 1, indices, err);
    clut_tex_ = upload_texture(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 256, clut_rows, 4, cluts,
                               err);
    return atlas_ && clut_tex_;
}

void FightRenderer::destroy(SDL_GPUDevice* device) {
    if (atlas_) SDL_ReleaseGPUTexture(device, atlas_);
    if (clut_tex_) SDL_ReleaseGPUTexture(device, clut_tex_);
    clut_tex_ = nullptr;
    if (sampler_) SDL_ReleaseGPUSampler(device, sampler_);
    atlas_ = nullptr;
    sampler_ = nullptr;
    vbo_cap_ = 0;
    for (auto& kv : gs_pipes_)
        if (kv.second)
            SDL_ReleaseGPUGraphicsPipeline(device, kv.second);
    gs_pipes_.clear();
    if (pipeline_) SDL_ReleaseGPUGraphicsPipeline(device, pipeline_);
    if (pipeline_t_) SDL_ReleaseGPUGraphicsPipeline(device, pipeline_t_);
    if (pipeline_s_) SDL_ReleaseGPUGraphicsPipeline(device, pipeline_s_);
    if (pipeline_s2_) SDL_ReleaseGPUGraphicsPipeline(device, pipeline_s2_);
    if (readback_) SDL_ReleaseGPUTransferBuffer(device, readback_);
    if (upload_) SDL_ReleaseGPUTransferBuffer(device, upload_);
    if (vbo_) SDL_ReleaseGPUBuffer(device, vbo_);
    if (depth_tex_) SDL_ReleaseGPUTexture(device, depth_tex_);
    if (color_tex_) SDL_ReleaseGPUTexture(device, color_tex_);
    if (fs_) SDL_ReleaseGPUShader(device, fs_);
    if (vs_) SDL_ReleaseGPUShader(device, vs_);
    pipeline_ = pipeline_t_ = pipeline_s_ = pipeline_s2_ = nullptr;
    readback_ = upload_ = nullptr;
    vbo_ = nullptr;
    depth_tex_ = color_tex_ = nullptr;
    fs_ = vs_ = nullptr;
}

}  // namespace t4r
