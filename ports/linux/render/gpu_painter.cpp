#include "linux/render/gpu_painter.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "gs_spv.h" // generated from ports/linux/shaders/*.glsl
#include "scene/canvas.h"

namespace t4r {

namespace {

constexpr int kAtlas = 2048, kLayers = 6;
constexpr u32 kNone = ~0u, kCopy = 0x40000000;
constexpr auto kColour = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
constexpr auto kDepth = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;

// The GS's (A - B) * C + D as what the shader multiplies the source by, and the pipeline's factors. C is up to two, which
// no factor is: the shader does the source's part, and the destination's part over one goes through the source too.
struct Blend {
    s32 constant = 1, times = 0; // the source's factor: constant + times * C
    bool over = false;           // the destination times C
    SDL_GPUBlendFactor src = SDL_GPU_BLENDFACTOR_ONE, dst = SDL_GPU_BLENDFACTOR_ZERO;
    SDL_GPUBlendOp op = SDL_GPU_BLENDOP_ADD;
};
Blend blend_of(u32 a, u32 b, u32 c, u32 d) {
    Blend r;
    r.times = (a == 0) - (b == 0), r.constant = d == 0;
    const int times = (a == 1) - (b == 1), constant = d == 1; // the destination's
    if (r.times < 0 && r.constant == 0)
        r.op = SDL_GPU_BLENDOP_REVERSE_SUBTRACT;
    const auto k = c == 0 ? SDL_GPU_BLENDFACTOR_SRC_ALPHA : c == 1 ? SDL_GPU_BLENDFACTOR_DST_ALPHA : SDL_GPU_BLENDFACTOR_CONSTANT_COLOR;
    const auto rest = c == 0 ? SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA : c == 1 ? SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_ALPHA : SDL_GPU_BLENDFACTOR_ONE_MINUS_CONSTANT_COLOR;
    r.dst = times == 0 ? (constant ? SDL_GPU_BLENDFACTOR_ONE : SDL_GPU_BLENDFACTOR_ZERO) : times < 0 ? (constant ? rest : SDL_GPU_BLENDFACTOR_ZERO) : constant ? SDL_GPU_BLENDFACTOR_ONE : k;
    if (times > 0 && constant == 0 && r.times == 0 && r.constant == 0 && c != 1)
        r.over = true, r.src = SDL_GPU_BLENDFACTOR_DST_COLOR;
    if (c == 1 && r.times != 0) { // the destination's alpha: the pipeline's alone
        if (r.constant == 0)
            r.constant = 1, r.src = k;
        r.times = 0;
    }
    return r;
}

u64 sum(const void* data, size_t bytes) {
    const u8* p = static_cast<const u8*>(data);
    u64 h[4] = {0x9E3779B97F4A7C15ull ^ bytes, 1, 2, 3}, v[4];
    for (; bytes >= 32; bytes -= 32, p += 32) {
        std::memcpy(v, p, 32);
        for (int k = 0; k < 4; k++)
            h[k] = (h[k] ^ v[k]) * 0xC2B2AE3D27D4EB4Full, h[k] ^= h[k] >> 29;
    }
    std::memset(v, 0, 32), std::memcpy(v, p, bytes);
    u64 all = 0;
    for (int k = 0; k < 4; k++)
        all = (all ^ h[k] ^ v[k] * 0x165667B19E3779F9ull) * 0x9E3779B97F4A7C15ull, all ^= all >> 32;
    return all;
}

SDL_GPUTexture* texture(SDL_GPUDevice* dev, SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage, int w, int h, int layers = 0) {
    SDL_GPUTextureCreateInfo ci = {};
    ci.type = layers ? SDL_GPU_TEXTURETYPE_2D_ARRAY : SDL_GPU_TEXTURETYPE_2D;
    ci.format = format, ci.usage = usage;
    ci.width = Uint32(w), ci.height = Uint32(h), ci.layer_count_or_depth = Uint32(std::max(1, layers)), ci.num_levels = 1;
    ci.sample_count = SDL_GPU_SAMPLECOUNT_1;
    return SDL_CreateGPUTexture(dev, &ci);
}

SDL_GPUShader* shader(SDL_GPUDevice* dev, const std::uint32_t* code, size_t words, SDL_GPUShaderStage stage, u32 samplers, u32 storage, u32 uniforms) {
    SDL_GPUShaderCreateInfo ci = {};
    ci.entrypoint = "main", ci.format = SDL_GPU_SHADERFORMAT_SPIRV, ci.stage = stage;
    ci.code = reinterpret_cast<const Uint8*>(code), ci.code_size = words * 4;
    ci.num_samplers = samplers, ci.num_storage_buffers = storage, ci.num_uniform_buffers = uniforms;
    return SDL_CreateGPUShader(dev, &ci);
}

} // namespace

bool GpuPainter::open(SDL_Window* window, std::string& err) {
    const auto fail = [&](const char* what) {
        err = std::string(what) + ": " + SDL_GetError();
        return false;
    };
    dev_ = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
    if (!dev_)
        return fail("GPU");
    if (window) {
        if (!SDL_ClaimWindowForGPUDevice(dev_, window))
            return fail("GPU window");
        window_ = window;
        if (SDL_WindowSupportsGPUPresentMode(dev_, window, SDL_GPU_PRESENTMODE_MAILBOX)) // the engine keeps the time
            SDL_SetGPUSwapchainParameters(dev_, window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_MAILBOX);
    }
    vs_ = shader(dev_, kGsVertSpv, kGsVertSpvWords, SDL_GPU_SHADERSTAGE_VERTEX, 0, 0, 1);
    fs_ = shader(dev_, kGsFragSpv, kGsFragSpvWords, SDL_GPU_SHADERSTAGE_FRAGMENT, 2, 1, 1);
    show_vs_ = shader(dev_, kShowVertSpv, kShowVertSpvWords, SDL_GPU_SHADERSTAGE_VERTEX, 0, 0, 0);
    show_fs_ = shader(dev_, kShowFragSpv, kShowFragSpvWords, SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 0, 1);
    if (!vs_ || !fs_ || !show_vs_ || !show_fs_)
        return fail("GPU shaders");
    SDL_GPUSamplerCreateInfo sci = {};
    sci.address_mode_u = sci.address_mode_v = sci.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    nearest_ = SDL_CreateGPUSampler(dev_, &sci);
    sci.min_filter = sci.mag_filter = SDL_GPU_FILTER_LINEAR;
    linear_ = SDL_CreateGPUSampler(dev_, &sci);
    atlas_ = texture(dev_, kColour, SDL_GPU_TEXTUREUSAGE_SAMPLER, kAtlas, kAtlas, kLayers);
    none_ = texture(dev_, kColour, SDL_GPU_TEXTUREUSAGE_SAMPLER, 1, 1);
    if (!nearest_ || !linear_ || !atlas_ || !none_)
        return fail("GPU textures");
    SDL_GPUColorTargetDescription ctd = {};
    ctd.format = kColour;
    SDL_GPUGraphicsPipelineCreateInfo pi = {};
    pi.vertex_shader = show_vs_, pi.fragment_shader = show_fs_;
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.target_info.color_target_descriptions = &ctd, pi.target_info.num_color_targets = 1;
    show_pipe_ = SDL_CreateGPUGraphicsPipeline(dev_, &pi);
    return show_pipe_ || fail("GPU pipeline");
}

GpuPainter::~GpuPainter() {
    if (!dev_)
        return;
    if (cmd_)
        SDL_SubmitGPUCommandBuffer(cmd_);
    SDL_WaitForGPUIdle(dev_);
    drop_targets();
    for (auto& [k, p] : pipes_)
        SDL_ReleaseGPUGraphicsPipeline(dev_, p);
    if (show_pipe_)
        SDL_ReleaseGPUGraphicsPipeline(dev_, show_pipe_);
    for (SDL_GPUShader* s : {vs_, fs_, show_vs_, show_fs_})
        if (s)
            SDL_ReleaseGPUShader(dev_, s);
    for (SDL_GPUTexture* t : {atlas_, none_, shown_, plain_})
        if (t)
            SDL_ReleaseGPUTexture(dev_, t);
    for (SDL_GPUSampler* s : {nearest_, linear_})
        if (s)
            SDL_ReleaseGPUSampler(dev_, s);
    for (Buffer* b : {&vbuf_, &sbuf_}) {
        if (b->on)
            SDL_ReleaseGPUBuffer(dev_, b->on);
        if (b->from)
            SDL_ReleaseGPUTransferBuffer(dev_, b->from);
    }
    if (tbuf_)
        SDL_ReleaseGPUTransferBuffer(dev_, tbuf_);
    if (window_)
        SDL_ReleaseWindowFromGPUDevice(dev_, window_);
    SDL_DestroyGPUDevice(dev_);
}

const char* GpuPainter::driver() const { return SDL_GetGPUDeviceDriver(dev_); }

void GpuPainter::drop_targets() {
    for (auto& [k, t] : targets_)
        SDL_ReleaseGPUTexture(dev_, t.tex);
    targets_.clear();
}

GpuPainter::Target& GpuPainter::target(u32 key, int w, int h, bool depth) {
    Target& t = targets_[key];
    if (t.tex && t.w >= w && t.h >= h)
        return t;
    if (t.tex) { // the buffer grows: what it held is drawn first, and lost
        flush();
        SDL_ReleaseGPUTexture(dev_, t.tex);
    }
    t.w = std::max(t.w, w), t.h = std::max(t.h, h), t.fresh = true;
    t.tex = texture(dev_, depth ? kDepth : kColour, depth ? SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET : SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER,
                    std::max(1, across(t.w)), std::max(1, down(t.h)));
    if (!t.tex)
        std::fprintf(stderr, "gpu: no buffer of %dx%d: %s\n", across(t.w), down(t.h), SDL_GetError());
    return t;
}

SDL_GPUGraphicsPipeline* GpuPainter::pipeline(u64 key) {
    SDL_GPUGraphicsPipeline*& p = pipes_[key];
    if (p)
        return p;
    // key: ALPHA's A B C D (0-7), blends 8, colour 9, alpha 10, depth written 11, depth's test 12-13, has a depth buffer 14
    SDL_GPUColorTargetDescription ctd = {};
    ctd.format = kColour;
    SDL_GPUColorTargetBlendState& bs = ctd.blend_state;
    const Blend b = blend_of(u32(key & 3), u32(key >> 2 & 3), u32(key >> 4 & 3), u32(key >> 6 & 3));
    bs.enable_blend = key >> 8 & 1;
    bs.src_color_blendfactor = b.src, bs.dst_color_blendfactor = b.dst, bs.color_blend_op = b.op;
    bs.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE, bs.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO, bs.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    bs.enable_color_write_mask = true;
    bs.color_write_mask = Uint8((key >> 9 & 1 ? SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B : 0) | (key >> 10 & 1 ? SDL_GPU_COLORCOMPONENT_A : 0));

    SDL_GPUVertexBufferDescription vbd = {};
    vbd.pitch = sizeof(Vertex);
    const SDL_GPUVertexAttribute attrs[4] = {
        {.location = 0, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, .offset = 0},
        {.location = 1, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, .offset = offsetof(Vertex, rgba)},
        {.location = 2, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, .offset = offsetof(Vertex, s)},
        {.location = 3, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_UINT, .offset = offsetof(Vertex, state)}};
    SDL_GPUGraphicsPipelineCreateInfo pi = {};
    pi.vertex_shader = vs_, pi.fragment_shader = fs_;
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.vertex_input_state = {.vertex_buffer_descriptions = &vbd, .num_vertex_buffers = 1, .vertex_attributes = attrs, .num_vertex_attributes = 4};
    pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    const bool depth = key >> 14 & 1;
    if (depth) { // the GS's nearer is greater
        const u32 test = key >> 12 & 3;
        pi.depth_stencil_state.enable_depth_test = true;
        pi.depth_stencil_state.enable_depth_write = key >> 11 & 1;
        pi.depth_stencil_state.compare_op = test == 2 ? SDL_GPU_COMPAREOP_GREATER_OR_EQUAL : test == 3 ? SDL_GPU_COMPAREOP_GREATER : test == 0 ? SDL_GPU_COMPAREOP_NEVER : SDL_GPU_COMPAREOP_ALWAYS;
        pi.target_info.has_depth_stencil_target = true, pi.target_info.depth_stencil_format = kDepth;
    }
    pi.target_info.color_target_descriptions = &ctd, pi.target_info.num_color_targets = 1;
    p = SDL_CreateGPUGraphicsPipeline(dev_, &pi);
    if (!p)
        std::fprintf(stderr, "gpu: pipeline %llX: %s\n", (unsigned long long)key, SDL_GetError());
    return p;
}

// The texture's place in the atlas, with its palette's colours; sent the first time.
const GpuPainter::Spot* GpuPainter::spot(const gs::DrawState& d) {
    const gs::Texture& t = *d.tex;
    const auto [known, first] = sums_.try_emplace(t.id);
    if (first)
        known->second = (t.idx.empty() ? sum(t.rgba.data(), t.rgba.size() * 4) : sum(t.idx.data(), t.idx.size())) ^ (u64(t.w) << 32 | u64(t.h)) * 0x9E3779B97F4A7C15ull;
    u64 key = known->second;
    if (d.pal) {
        if (d.pal.get() != pal_seen_)
            pal_sum_ = sum(d.pal->data(), 1024), pal_kept_ = d.pal, pal_seen_ = d.pal.get();
        key ^= pal_sum_ * 3;
    }
    if (const auto it = spots_.find(key); it != spots_.end())
        return &it->second;
    if (t.w <= 0 || t.h <= 0 || t.w > kAtlas || t.h > kAtlas)
        return nullptr;
    if (shelf_x_ + t.w > kAtlas)
        shelf_x_ = 0, shelf_y_ += shelf_h_, shelf_h_ = 0;
    if (shelf_y_ + t.h > kAtlas)
        shelf_x_ = shelf_y_ = shelf_h_ = 0, layer_++;
    if (layer_ >= kLayers) { // full: what is recorded is drawn, and the atlas begins again
        flush();
        spots_.clear();
        shelf_x_ = shelf_y_ = shelf_h_ = layer_ = 0;
        stats.resets++;
    }
    Spot s{shelf_x_, shelf_y_, layer_, 255, 0};
    shelf_x_ += t.w, shelf_h_ = std::max(shelf_h_, t.h);
    const size_t n = size_t(t.w) * size_t(t.h), at = texels_.size();
    texels_.resize(at + n);
    for (size_t i = 0; i < n; i++) {
        const u32 c = d.pal && !t.idx.empty() ? (*d.pal)[t.idx[i]] : t.rgba[i];
        texels_[at + i] = c;
        s.low = std::min(s.low, u8(c >> 24)), s.high = std::max(s.high, u8(c >> 24));
    }
    uploads_.push_back({u32(at * 4), s.x, s.y, s.layer, t.w, t.h});
    stats.uploads++, stats.texels += n;
    return &(spots_[key] = s);
}

void GpuPainter::paint(const gs::DrawState& d, std::span<const gs::Prim> prims) {
    if (prims.empty() || !d.fb)
        return;
    stats.prims += prims.size();
    const auto key_of = [&](u32 page) { return page == Canvas::kScreen ? page + 2 * u32(turn_) : page; };
    const u32 colour = key_of(d.fb->page), depth = d.zb ? d.zb->page | 0x80000000u : kNone;
    const int w = int(d.fb->width) * 64, h = d.fb->rows;
    u32 source = kNone;
    State st{};
    st.texa[3] = d.zmax == 0xFFFF ? 16 : 24;
    // The picture times its own alpha, which is one at 128 of 255: no factor of the pipeline is that. The shader does the whole sum
    // on a copy of the buffer (the beach's wet sand under its mask).
    const bool whole = d.abe && d.bc == 1 && (d.ba == 1) != (d.bb == 1) && !d.fb24 && !(d.tme && d.tex->drawn);
    const bool abe = d.abe && !whole;
    const Blend b = abe ? blend_of(d.ba, d.bb, d.bc, d.bd) : Blend{};
    int low = 255, high = 0; // the alphas there can be
    for (const gs::Prim& p : prims) {
        const int n = p.kind == 0 ? 3 : p.kind == 3 ? 1 : 2;
        for (int k = p.flat ? n - 1 : 0; k < n; k++)
            low = std::min(low, int(p.v[k].rgba[3])), high = std::max(high, int(p.v[k].rgba[3]));
    }
    // These may draw what is recorded: before anything of this call is kept.
    Target* const to = &target(colour, w, h, false);
    if (!to->tex)
        return;
    if (d.zb && !target(depth, to->w, to->h, true).tex)
        return;
    if (d.tme) {
        const gs::Texture& t = *d.tex;
        st.flags = 1 | (d.linear && (look.filter != Look::kSharp || t.drawn) ? 2 : 0) | (d.tcc ? 4 : 0) | (d.smooth && look.filter == Look::kSmooth ? 128 : 0);
        st.tfx = d.tfx;
        if (t.drawn) {
            source = t.page;
            if (!targets_.count(source))
                return;
            if (source == colour) { // the picture on itself: a copy as it is now
                source |= kCopy;
                target(source, to->w, to->h, false);
            }
            const bool half = t.psm == 0x02 || t.psm == 0x0A;
            st.flags |= 16 | (half ? 32 : 0) | (d.copy ? 64 : 0);
            st.texa[0] = s32(t.ta0), st.texa[1] = s32(t.ta1), st.texa[2] = t.aem;
            low = 0, high = 255;
        } else {
            const Spot* s = spot(d);
            if (!s)
                return;
            st.place[0] = s->x, st.place[1] = s->y, st.place[2] = s->layer;
            if (d.tcc) {
                const int tl = s->low, th = s->high;
                low = d.tfx == 0 ? std::min(255, tl * low >> 7) : d.tfx == 2 ? std::min(255, tl + low) : tl;
                high = d.tfx == 0 ? std::min(255, th * high >> 7) : d.tfx == 2 ? std::min(255, th + high) : th;
            }
        }
        st.rect[0] = t.x0, st.rect[1] = t.y0, st.rect[2] = t.w, st.rect[3] = t.h;
        const auto axis = [](const gs::Axis& a, s32* o) { o[0] = s32(a.mode), o[1] = a.size, o[2] = a.lo, o[3] = a.hi; };
        axis(d.u, st.u), axis(d.v, st.v);
    }
    if (whole) {
        source = colour | kCopy;
        target(source, to->w, to->h, false);
        st.flags |= 256 | d.ba << 9 | d.bb << 11 | d.bd << 13;
    }
    if (d.fge)
        st.flags |= 8, st.fog = d.fog[0] | d.fog[1] << 8 | d.fog[2] << 16;
    // Cs * Ad + Cd: the buffer's alpha is over 255 where the GS has it over 128, so the picture gets it twice.
    const bool twice = abe && b.src == SDL_GPU_BLENDFACTOR_DST_ALPHA && b.dst == SDL_GPU_BLENDFACTOR_ONE;
    st.scale[0] = d.tw * 16, st.scale[1] = d.th * 16, st.scale[2] = scale_x_, st.scale[3] = float(d.fix) / 128;
    st.blend[0] = b.constant, st.blend[1] = b.times, st.blend[2] = (d.bc == 2 ? 1 : 0) | (b.over ? 2 : 0) | (twice ? 4 : 0) | (abe && !twice && b.dst == SDL_GPU_BLENDFACTOR_ONE ? 8 : 0) | (abe && (b.dst == SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA || b.dst == SDL_GPU_BLENDFACTOR_ONE_MINUS_CONSTANT_COLOR) ? 16 : 0), st.blend[3] = d.fb16;
    st.limit[0] = st.limit[1] = -1e9f, st.limit[2] = st.limit[3] = 1e9f;

    // The alpha test: what passes and what fails are written differently, in two passes when there can be both.
    bool passes = true, fails = false;
    if (d.ate) {
        const int ref = int(d.aref);
        const auto range = [&](bool all, bool none) { passes = !none, fails = !all; };
        switch (d.atst) {
        case 0: range(false, true); break;
        case 1: break;
        case 2: range(high < ref, low >= ref); break;
        case 3: range(high <= ref, low > ref); break;
        case 4: range(low == ref && high == ref, low > ref || high < ref); break;
        case 5: range(low >= ref, high < ref); break;
        case 6: range(low > ref, high <= ref); break;
        default: range(low > ref || high < ref, low == ref && high == ref); break;
        }
        st.test = d.atst | d.aref << 8;
    }
    if (d.ztst == 0)
        return;
    const bool rgb = (d.fbmsk & 0xF8F8F8) != 0xF8F8F8, alpha = (d.fbmsk >> 31) == 0 && !d.fb24;
    const u64 base = (abe ? u64(d.ba | d.bb << 2 | d.bc << 4 | d.bd << 6 | 0x100) : 0) | u64(d.zb ? 1 : 0) << 14 | u64(d.ztst) << 12;
    const auto pipe = [&](bool c, bool a, bool z) { return base | u64(c && rgb) << 9 | u64(a && alpha) << 10 | u64(z && d.zwrite && d.zb) << 11; };

    // The corners.
    const u32 first = u32(verts_.size());
    if (states_.empty() || !(states_.back() == st))
        states_.push_back(st);
    const double zmax = d.zmax == 0xFFFF ? 65536.0 : d.zmax == 0xFFFFFF ? 16777216.0 : 4294967296.0;
    const auto corner = [&](const gs::Vertex& v, const u8* rgba, float x, float y, float s, float t, float q) {
        Vertex o;
        o.x = x, o.y = y, o.z = float(std::min(double(v.z), double(d.zmax)) / zmax);
        std::memcpy(&o.rgba, rgba, 4);
        o.s = s, o.t = t, o.q = q, o.fog = float(v.fog);
        o.state = u32(states_.size()) - 1;
        verts_.push_back(o);
    };
    const bool own = scale_x_ == 1.0f && scale_y_ == 1.0f;
    for (const gs::Prim& p : prims) {
        if (p.kind == 0) {
            for (int k = 0; k < 3; k++) {
                const gs::Vertex& v = p.v[k];
                corner(v, p.flat ? p.v[2].rgba : v.rgba, (float(v.x) / 16 * d.narrow + d.aside) * scale_x_ + 0.5f, float(v.y) / 16 * scale_y_ + 0.5f, v.s, v.t, v.q);
            }
            continue;
        }
        gs::Vertex a = p.v[0], c = p.kind == 3 ? p.v[0] : p.v[1];
        if (p.kind >= 2) { // lines and points, a GS pixel wide
            const double dx = c.x - a.x, dy = c.y - a.y, len = std::max(1.0, std::hypot(dx, dy)), nx = -dy / len * 8, ny = dx / len * 8;
            const double ex = p.kind == 3 ? 8 : 0;
            const auto put = [&](const gs::Vertex& v, double ox, double oy) {
                corner(v, p.flat ? c.rgba : v.rgba, float(((v.x + ox) / 16 * d.narrow + d.aside) * scale_x_ + 0.5), float((v.y + oy) / 16 * scale_y_ + 0.5), v.s, v.t, v.q);
            };
            if (p.kind == 3) {
                for (const auto& [x, y] : {std::pair{-ex, -ex}, {ex, -ex}, {-ex, ex}, {-ex, ex}, {ex, -ex}, {ex, ex}})
                    put(a, x, y);
            } else {
                put(a, nx, ny), put(c, nx, ny), put(a, -nx, -ny), put(a, -nx, -ny), put(c, nx, ny), put(c, -nx, -ny);
            }
            continue;
        }
        if (a.x == c.x || a.y == c.y)
            continue;
        // A sprite covers whole GS pixels, and its texture's coordinates stay within those the GS would reach.
        const float qa = a.q == 0 ? 1 : a.q, qb = c.q == 0 ? 1 : c.q;
        const auto side = [&](float scale, float shift, int from, int to_, float sa, float sb, float times, float& p0, float& p1, float& t0, float& t1, float& lo, float& hi) {
            const int n0 = (std::min(from, to_) + 15) >> 4, n1 = (std::max(from, to_) + 15) >> 4;
            const auto at = [&](double n) { return float(sa + (sb - sa) * (n * 16 - from) / (to_ - from)); };
            p0 = float(std::floor(n0 * double(scale) + shift + 0.5)), p1 = float(std::floor(n1 * double(scale) + shift + 0.5));
            t0 = at((p0 - shift) / scale - 0.5), t1 = at((p1 - shift) / scale - 0.5);
            lo = std::min(at(n0), at(n1 - 1)) * times, hi = std::max(at(n0), at(n1 - 1)) * times;
            return n1 > n0;
        };
        float x0, x1, y0, y1, s0, s1, t0, t1;
        State own_state = st;
        if (!side(scale_x_ * d.narrow, d.aside * scale_x_, a.x, c.x, a.s / qa, c.s / qb, st.scale[0], x0, x1, s0, s1, own_state.limit[0], own_state.limit[2]) ||
            !side(scale_y_, 0, a.y, c.y, a.t / qa, c.t / qb, st.scale[1], y0, y1, t0, t1, own_state.limit[1], own_state.limit[3]))
            continue;
        if (d.tme && !d.copy && !(states_.back() == own_state))
            states_.push_back(own_state);
        a.z = c.z, a.fog = c.fog;
        for (const auto& [x, y] : {std::pair{0, 0}, {1, 0}, {0, 1}, {0, 1}, {1, 0}, {1, 1}})
            corner(c, c.rgba, x ? x1 : x0, y ? y1 : y0, x ? s1 : s0, y ? t1 : t0, 1);
    }
    const u32 count = u32(verts_.size()) - first;
    if (count == 0)
        return;
    const bool all_across = d.x0 <= 0 && d.x1 >= 639;
    const int sx0 = all_across ? 0 : across(d.x0 * d.narrow + d.aside), sy0 = down(d.y0), sx1 = all_across ? across(to->w) : std::min(across((d.x1 + 1) * d.narrow + d.aside), across(to->w)), sy1 = std::min(down(d.y1 + 1), down(to->h));
    if (sx1 <= sx0 || sy1 <= sy0)
        return;
    // One paint is up to four draws over the same corners; a run of paints alike keeps them together when their order
    // among the corners doesn't matter.
    Draw now[4];
    size_t n = 0;
    const auto add = [&](u64 pipe_key, int pass) { now[n++] = {pipe_key, first, count, colour, depth, source, pass, d.abe && d.bc == 2 ? s32(d.fix) : 0, {sx0, sy0, sx1 - sx0, sy1 - sy0}}; };
    const bool factor = abe && (b.dst == SDL_GPU_BLENDFACTOR_SRC_ALPHA || b.dst == SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA);
    const auto write = [&](bool c, bool a, bool z, int pass) {
        if (c && twice)
            add(pipe(true, false, false), pass);
        if (factor) { // the output's alpha is the factor: what is kept is written apart
            add(pipe(c, false, z), pass | 4);
            if (a && alpha)
                add((pipe(false, true, false) & ~0x1FFull), pass);
        } else {
            add(pipe(c, a, z), pass);
        }
    };
    const bool both = passes && fails;
    if (passes)
        write(true, true, true, both ? 1 : 0);
    if (fails && d.afail != 0)
        write(d.afail != 2, d.afail == 1, d.afail == 2, both ? 2 : 0);
    bool goes_on = draws_.size() >= n && (n == 1 || !both);
    for (size_t k = 0; goes_on && k < n; k++) {
        const Draw& o = draws_[draws_.size() - n + k];
        goes_on = o.same(now[k]) && o.first + o.count == first;
    }
    for (size_t k = 0; k < n; k++)
        if (goes_on)
            draws_[draws_.size() - n + k].count += count;
        else
            draws_.push_back(now[k]);
}

bool GpuPainter::fill(Buffer& b, SDL_GPUBufferUsageFlags usage, const void* data, u32 bytes, SDL_GPUCopyPass* copy) {
    if (b.size < bytes) {
        if (b.on)
            SDL_ReleaseGPUBuffer(dev_, b.on), SDL_ReleaseGPUTransferBuffer(dev_, b.from);
        b.size = std::max(bytes * 2, 1u << 20);
        const SDL_GPUBufferCreateInfo ci = {.usage = usage, .size = b.size, .props = 0};
        const SDL_GPUTransferBufferCreateInfo ti = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = b.size, .props = 0};
        b.on = SDL_CreateGPUBuffer(dev_, &ci), b.from = SDL_CreateGPUTransferBuffer(dev_, &ti);
        if (!b.on || !b.from)
            return false;
    }
    void* to = SDL_MapGPUTransferBuffer(dev_, b.from, true);
    if (!to)
        return false;
    std::memcpy(to, data, bytes);
    SDL_UnmapGPUTransferBuffer(dev_, b.from);
    const SDL_GPUTransferBufferLocation from = {b.from, 0};
    const SDL_GPUBufferRegion region = {b.on, 0, bytes};
    SDL_UploadToGPUBuffer(copy, &from, &region, true);
    return true;
}

void GpuPainter::flush() {
    if (!cmd_ || draws_.empty()) {
        if (uploads_.empty() || !cmd_)
            return;
    }
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd_);
    bool ok = copy != nullptr;
    if (ok && !uploads_.empty()) {
        const u32 bytes = u32(texels_.size() * 4);
        if (tbuf_size_ < bytes) {
            if (tbuf_)
                SDL_ReleaseGPUTransferBuffer(dev_, tbuf_);
            tbuf_size_ = std::max(bytes, 4u << 20);
            const SDL_GPUTransferBufferCreateInfo ti = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = tbuf_size_, .props = 0};
            tbuf_ = SDL_CreateGPUTransferBuffer(dev_, &ti);
        }
        if (void* to = tbuf_ ? SDL_MapGPUTransferBuffer(dev_, tbuf_, true) : nullptr) {
            std::memcpy(to, texels_.data(), bytes);
            SDL_UnmapGPUTransferBuffer(dev_, tbuf_);
            for (const Upload& u : uploads_) {
                const SDL_GPUTextureTransferInfo from = {.transfer_buffer = tbuf_, .offset = u.offset, .pixels_per_row = Uint32(u.w), .rows_per_layer = Uint32(u.h)};
                const SDL_GPUTextureRegion to_ = {.texture = atlas_, .mip_level = 0, .layer = Uint32(u.layer), .x = Uint32(u.x), .y = Uint32(u.y), .z = 0, .w = Uint32(u.w), .h = Uint32(u.h), .d = 1};
                SDL_UploadToGPUTexture(copy, &from, &to_, false);
            }
        }
    }
    if (ok && !draws_.empty())
        ok = fill(vbuf_, SDL_GPU_BUFFERUSAGE_VERTEX, verts_.data(), u32(verts_.size() * sizeof(Vertex)), copy) &&
             fill(sbuf_, SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, states_.data(), u32(states_.size() * sizeof(State)), copy);
    if (copy)
        SDL_EndGPUCopyPass(copy);
    stats.draws += draws_.size(), stats.states += states_.size();
    SDL_GPURenderPass* pass = nullptr;
    const Draw* before = nullptr;
    for (const Draw& d : draws_) {
        if (!ok)
            break;
        if (d.source != kNone && d.source & kCopy && (!before || before->source != d.source || before->colour != d.colour)) {
            if (pass)
                SDL_EndGPURenderPass(pass);
            pass = nullptr;
            SDL_GPUCopyPass* const again = SDL_BeginGPUCopyPass(cmd_);
            const Target &from = targets_[d.source & ~kCopy], &to = targets_[d.source];
            const SDL_GPUTextureLocation a = {.texture = from.tex}, b = {.texture = to.tex};
            SDL_CopyGPUTextureToTexture(again, &a, &b, Uint32(across(to.w)), Uint32(down(to.h)), 1, false);
            SDL_EndGPUCopyPass(again);
        }
        if (!pass || d.colour != before->colour || d.depth != before->depth) {
            if (pass)
                SDL_EndGPURenderPass(pass);
            Target &c = targets_[d.colour], *z = d.depth == kNone ? nullptr : &targets_[d.depth];
            SDL_GPUColorTargetInfo ct = {};
            ct.texture = c.tex, ct.load_op = c.fresh ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD, ct.store_op = SDL_GPU_STOREOP_STORE;
            ct.clear_color = {0, 0, 0, d.colour >= Canvas::kScreen ? 1.0f : 0.0f};
            SDL_GPUDepthStencilTargetInfo zt = {};
            if (z) {
                zt.texture = z->tex, zt.load_op = z->fresh ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD, zt.store_op = SDL_GPU_STOREOP_STORE;
                zt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE, zt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
                z->fresh = false;
            }
            c.fresh = false;
            pass = SDL_BeginGPURenderPass(cmd_, &ct, 1, z ? &zt : nullptr);
            if (!pass)
                break;
            const float size[4] = {2.0f / float(across(c.w)), 2.0f / float(down(c.h)), 0, 0};
            SDL_PushGPUVertexUniformData(cmd_, 0, size, sizeof size);
            const SDL_GPUBufferBinding vb = {vbuf_.on, 0};
            SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
            SDL_BindGPUFragmentStorageBuffers(pass, 0, &sbuf_.on, 1);
            before = nullptr;
        }
        if (!before || before->pipe != d.pipe) {
            SDL_GPUGraphicsPipeline* p = pipeline(d.pipe);
            if (!p)
                continue;
            SDL_BindGPUGraphicsPipeline(pass, p);
        }
        if (!before || before->source != d.source) {
            const SDL_GPUTextureSamplerBinding b[2] = {{atlas_, nearest_}, {d.source == kNone ? none_ : targets_[d.source].tex, nearest_}};
            SDL_BindGPUFragmentSamplers(pass, 0, b, 2);
        }
        if (!before || before->pass != d.pass) {
            const struct {
                s32 pass[4];
                float scale[4];
            } u = {{d.pass & 3, scale_x_ == 1.0f && scale_y_ == 1.0f, d.pass >> 2, 0}, {scale_x_, scale_y_, 0, 0}};
            SDL_PushGPUFragmentUniformData(cmd_, 0, &u, sizeof u);
        }
        if (!before || before->fix != d.fix) {
            const float f = std::min(1.0f, float(d.fix) / 128);
            SDL_SetGPUBlendConstants(pass, SDL_FColor{f, f, f, f});
        }
        SDL_SetGPUScissor(pass, &d.scissor);
        SDL_DrawGPUPrimitives(pass, d.count, 1, d.first, 0);
        before = &d;
    }
    if (pass)
        SDL_EndGPURenderPass(pass);
    draws_.clear(), verts_.clear(), states_.clear(), texels_.clear(), uploads_.clear();
}

bool GpuPainter::vsync(bool on) {
    return !window_ || SDL_SetGPUSwapchainParameters(dev_, window_, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, on ? SDL_GPU_PRESENTMODE_VSYNC : SDL_WindowSupportsGPUPresentMode(dev_, window_, SDL_GPU_PRESENTMODE_MAILBOX) ? SDL_GPU_PRESENTMODE_MAILBOX : SDL_GPU_PRESENTMODE_IMMEDIATE);
}

void GpuPainter::begin(int room_w, int room_h) {
    room_w_ = room_w, room_h_ = room_h;
    const float high = std::max(112.0f, std::min(float(room_w) / look.shape, float(room_h)));
    const int w = std::max(1, int(high * look.shape + 0.5f)), h = std::max(1, int(high + 0.5f));
    const float x = look.over == 0 ? 1 : float(w * look.over) / 640, y = look.over == 0 ? 1 : float(h * look.over) / 448;
    if (x != scale_x_ || y != scale_y_) {
        SDL_WaitForGPUIdle(dev_);
        drop_targets();
        scale_x_ = x, scale_y_ = y;
    }
    shown_texture(w, h);
    if (sums_.size() > 20000)
        sums_.clear();
    if (!cmd_)
        cmd_ = SDL_AcquireGPUCommandBuffer(dev_);
    for (u32 key : {Canvas::kScreen + 2 * u32(turn_), Canvas::kScreenDepth | 0x80000000u})
        if (const auto it = targets_.find(key); it != targets_.end())
            it->second.fresh = true;
    target(Canvas::kScreen + 2 * u32(turn_), 640, 448, false);
}

void GpuPainter::shown_texture(int w, int h) {
    if (shown_ && w == shown_w_ && h == shown_h_)
        return;
    if (shown_)
        SDL_ReleaseGPUTexture(dev_, shown_);
    shown_ = texture(dev_, kColour, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, w, h);
    shown_w_ = w, shown_h_ = h;
}

void GpuPainter::show(SDL_GPUTexture* from, const Fade& fade, float shape, bool cut) {
    SDL_GPUColorTargetInfo ct = {};
    ct.texture = shown_, ct.load_op = SDL_GPU_LOADOP_CLEAR, ct.store_op = SDL_GPU_STOREOP_STORE, ct.clear_color = {0, 0, 0, 1};
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd_, &ct, 1, nullptr);
    if (!pass)
        return;
    if (from) {
        SDL_BindGPUGraphicsPipeline(pass, show_pipe_);
        const SDL_GPUTextureSamplerBinding b = {from, linear_};
        SDL_BindGPUFragmentSamplers(pass, 0, &b, 1);
        SDL_PushGPUFragmentUniformData(cmd_, 0, &fade, sizeof fade);
        if (cut) { // as wide as there is, and higher
            const float high = float(shown_w_) / shape;
            const SDL_GPUViewport place = {0, (float(shown_h_) - high) / 2, float(shown_w_), high, 0, 1};
            SDL_SetGPUViewport(pass, &place);
        } else if (const float wide = float(shown_h_) * shape; shape > 0 && wide < float(shown_w_)) { // black at its sides
            const SDL_GPUViewport place = {(float(shown_w_) - wide) / 2, 0, wide, float(shown_h_), 0, 1};
            SDL_SetGPUViewport(pass, &place);
        }
        SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    }
    SDL_EndGPURenderPass(pass);
}

void GpuPainter::end(const Fade& fade, bool last_again) {
    if (!cmd_)
        return;
    // A frame without a draw is black: the screen is cleared all the same.
    flush();
    Target& now = targets_[Canvas::kScreen + 2 * u32(turn_)];
    if (now.fresh && now.tex) {
        SDL_GPUColorTargetInfo ct = {};
        ct.texture = now.tex, ct.load_op = SDL_GPU_LOADOP_CLEAR, ct.store_op = SDL_GPU_STOREOP_STORE, ct.clear_color = {0, 0, 0, 1};
        if (SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd_, &ct, 1, nullptr))
            SDL_EndGPURenderPass(pass);
        now.fresh = false;
    }
    const auto last = targets_.find(Canvas::kScreen + 2 * u32(1 - turn_));
    if (last_again && last != targets_.end() && last->second.tex) {
        show(last->second.tex, fade);
    } else {
        show(now.tex, fade);
        turn_ = 1 - turn_;
    }
}

void GpuPainter::end_pixels(const u32* px, int w, int h) {
    if (!cmd_)
        return;
    if (plain_ && (plain_w_ != w || plain_h_ != h))
        SDL_ReleaseGPUTexture(dev_, plain_), plain_ = nullptr;
    if (!plain_)
        plain_ = texture(dev_, kColour, SDL_GPU_TEXTUREUSAGE_SAMPLER, w, h), plain_w_ = w, plain_h_ = h;
    const SDL_GPUTransferBufferCreateInfo ti = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = Uint32(w * h * 4), .props = 0};
    SDL_GPUTransferBuffer* t = SDL_CreateGPUTransferBuffer(dev_, &ti);
    if (void* to = t ? SDL_MapGPUTransferBuffer(dev_, t, false) : nullptr) {
        std::memcpy(to, px, size_t(w) * size_t(h) * 4);
        SDL_UnmapGPUTransferBuffer(dev_, t);
        SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd_);
        const SDL_GPUTextureTransferInfo from = {.transfer_buffer = t, .offset = 0, .pixels_per_row = Uint32(w), .rows_per_layer = Uint32(h)};
        const SDL_GPUTextureRegion to_ = {.texture = plain_, .mip_level = 0, .layer = 0, .x = 0, .y = 0, .z = 0, .w = Uint32(w), .h = Uint32(h), .d = 1};
        SDL_UploadToGPUTexture(copy, &from, &to_, true);
        SDL_EndGPUCopyPass(copy);
    }
    if (t)
        SDL_ReleaseGPUTransferBuffer(dev_, t);
    if (look.film == Look::kFilm43)
        return show(plain_, {}, 4.0f / 3);
    const float high = std::max(112.0f, std::min(float(room_w_) * 9 / 16, float(room_h_)));
    shown_texture(std::max(1, int(high * 16 / 9 + 0.5f)), std::max(1, int(high + 0.5f)));
    show(plain_, {}, look.film == Look::kFilmCut ? 4.0f / 3 : 0, look.film == Look::kFilmCut);
}

void GpuPainter::present() {
    if (!cmd_)
        return;
    SDL_GPUTexture* chain = nullptr;
    Uint32 w = 0, h = 0;
    if (window_ && SDL_WaitAndAcquireGPUSwapchainTexture(cmd_, window_, &chain, &w, &h) && chain) {
        const int x = std::max(0, (int(w) - shown_w_) / 2), y = std::max(0, (int(h) - shown_h_) / 2);
        SDL_GPUBlitInfo bi = {};
        bi.source = {.texture = shown_, .mip_level = 0, .layer_or_depth_plane = 0, .x = 0, .y = 0, .w = Uint32(shown_w_), .h = Uint32(shown_h_)};
        bi.destination = {.texture = chain, .mip_level = 0, .layer_or_depth_plane = 0, .x = Uint32(x), .y = Uint32(y),
                          .w = std::min(Uint32(shown_w_), w - Uint32(x)), .h = std::min(Uint32(shown_h_), h - Uint32(y))};
        bi.load_op = SDL_GPU_LOADOP_CLEAR, bi.clear_color = {0, 0, 0, 1}, bi.filter = SDL_GPU_FILTER_NEAREST;
        SDL_BlitGPUTexture(cmd_, &bi);
    }
    SDL_SubmitGPUCommandBuffer(cmd_);
    cmd_ = nullptr;
    static const bool told = std::getenv("T4R_GPU_STATS") != nullptr;
    if (told && ++frames_ % 60 == 0) {
        std::fprintf(stderr, "gpu f%d: a frame %zu prims %zu draws %zu states; uploads %zu (%zu KB); atlas layer %d, begun again %zu times; %dx%d\n", frames_, stats.prims / 60, stats.draws / 60,
                     stats.states / 60, stats.uploads, stats.texels / 256, layer_, stats.resets, shown_w_, shown_h_);
        stats = {};
    }
}

bool GpuPainter::read(std::vector<u32>& px, int& w, int& h) {
    if (!cmd_ || !shown_)
        return false;
    w = shown_w_, h = shown_h_;
    const u32 bytes = u32(w) * u32(h) * 4;
    const SDL_GPUTransferBufferCreateInfo ti = {.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = bytes, .props = 0};
    SDL_GPUTransferBuffer* t = SDL_CreateGPUTransferBuffer(dev_, &ti);
    if (!t)
        return false;
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd_);
    const SDL_GPUTextureRegion from = {.texture = shown_, .mip_level = 0, .layer = 0, .x = 0, .y = 0, .z = 0, .w = Uint32(w), .h = Uint32(h), .d = 1};
    const SDL_GPUTextureTransferInfo to = {.transfer_buffer = t, .offset = 0, .pixels_per_row = Uint32(w), .rows_per_layer = Uint32(h)};
    SDL_DownloadFromGPUTexture(copy, &from, &to);
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd_);
    cmd_ = SDL_AcquireGPUCommandBuffer(dev_);
    bool ok = false;
    if (fence) {
        SDL_WaitForGPUFences(dev_, true, &fence, 1);
        SDL_ReleaseGPUFence(dev_, fence);
        if (const void* at = SDL_MapGPUTransferBuffer(dev_, t, false)) {
            px.resize(size_t(w) * size_t(h));
            std::memcpy(px.data(), at, bytes);
            SDL_UnmapGPUTransferBuffer(dev_, t);
            ok = true;
        }
    }
    SDL_ReleaseGPUTransferBuffer(dev_, t);
    return ok;
}

} // namespace t4r
