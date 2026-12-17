#pragma once

// Texture atlas for the fight renderer, kept the way the GS keeps textures: indexed pixel data and
// CLUTs apart. Every texture a stage strip or character triangle references (TEX0 decoded into GsTex,
// read from that record's packet window in a GsVram) has its CLUT indices packed once into an 8-bit
// index image, and every CLUT it is drawn with becomes one 256-entry row of a palette image. The
// fragment shader looks the four bilinear taps up through the vertex's CLUT row, so one page drawn
// with many CLUTs (common on the stages) costs its pixels once.
//
// Bounded decode (decision D21): run the scene once in planning mode (or call plan() per corner); each
// texture then decodes only the texel rectangle its UVs reach, plus a border for the bilinear taps,
// instead of its declared wrap. An axis whose UVs wrap, reach a repeating edge or use the region modes
// (CLAMP 2/3) keeps its full extent. Without a plan, a texture decodes whole, as before.

#include <algorithm>
#include <cstddef>
#include <map>
#include <tuple>
#include <vector>

#include "base/bytes.h"
#include "disc/gs_vram.h"
#include "render/fight_renderer.h"

namespace t4r {

class TexAtlas {
public:
    static constexpr int kWidth = 8192;
    static constexpr int kMaxHeight = 8192; // the default budget: kWidth x kMaxHeight index texels
    static constexpr int kClutRows = 4096;

    // Planning: while on, apply() only records the texel extent of each texture and returns false.
    void set_planning(bool on) { planning_ = on; }
    void plan(const GsVram& vram, const GsTex& t, float s, float tt);
    // The budget in index texels (one byte each); a texture that does not fit is logged and drawn
    // untextured. Rounded down to whole rows of kWidth.
    void set_budget(size_t texels) { max_height_ = int(std::min<size_t>(texels / kWidth, kMaxHeight)); }
    // Decoded against declared texels and the bytes held (indices + CLUT rows), for the memory report.
    struct Stats {
        size_t textures = 0, decoded = 0, declared = 0, overflowed = 0, bytes = 0;
    };
    Stats stats() const;

    // Fill a vertex's texture fields (index rect, CLUT row, wrap flags, texel-space UV) for the
    // normalised (s, t) of texture `t` in `vram`. False (vertex left untextured) when the texture is
    // not in the window (every texel black) or the atlas is full.
    bool apply(const GsVram& vram, const GsTex& t, float s, float tt, FightVertex& v);

    int width() const { return kWidth; }
    int height() const { return height_; }
    const std::vector<u8>& indices() const { return idx_; } // width x height, one byte per texel
    int clut_rows() const { return int(clut_.size() / 256); }
    const std::vector<u32>& cluts() const { return clut_; } // 256 x clut_rows RGBA8888

private:
    struct Rect {
        u16 x = 0, y = 0, w = 0, h = 0;
        bool ok = false;
        float du = 0, dv = 0;       // texel offset of the decoded rectangle in the texture's UV space
        bool bu = false, bv = false; // that axis is bounded (sampled clamped inside the rectangle)
        bool wu = false, wv = false; // that axis is a region-repeat window: sampled modulo the rectangle
    };
    struct Extent {
        float lo[2] = {1e30f, 1e30f}, hi[2] = {-1e30f, -1e30f};
    };
    // vram, tbp0, tbw, psm, tw, th, and the CLAMP_1 state packed (a bounded rectangle depends on it;
    // users with the same pixels and the same clamp share one decode).
    using PixKey = std::tuple<const GsVram*, u32, u32, u32, u32, u32, u64>;
    static PixKey pix_key(const GsVram& vram, const GsTex& t) {
        const u64 cl = u64(t.wms) | u64(t.wmt) << 2 | u64(t.minu) << 4 | u64(t.maxu) << 14 | u64(t.minv) << 24 |
                       u64(t.maxv) << 34;
        return {&vram, t.tbp0, t.tbw, t.psm, t.tw, t.th, cl};
    }
    using ClutKey = std::tuple<const GsVram*, u32, u32>;                // vram, cbp, psm
    using UseKey = std::tuple<PixKey, ClutKey>;
    Rect pixels(const GsVram&, const GsTex&);
    int clut(const GsVram&, const GsTex&);

    std::map<PixKey, Rect> pix_;
    std::map<PixKey, Extent> plan_;
    bool planning_ = false;
    int max_height_ = kMaxHeight;
    size_t declared_ = 0, decoded_ = 0, overflowed_ = 0;
    std::map<ClutKey, int> clut_row_;
    std::map<UseKey, bool> visible_; // the pair decodes to something other than all black
    std::vector<u8> idx_;
    std::vector<u32> clut_;
    int height_ = 0;
    int shelf_x_ = 0, shelf_y_ = 0, shelf_h_ = 0;
};

} // namespace t4r
