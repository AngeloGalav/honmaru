#pragma once

// Texture atlas for the fight renderer, kept the way the GS keeps textures: indexed pixel data and
// CLUTs apart. Every texture a stage strip or character triangle references (TEX0 decoded into GsTex,
// read from that record's packet window in a GsVram) has its CLUT indices packed once into an 8-bit
// index image, and every CLUT it is drawn with becomes one 256-entry row of a palette image. The
// fragment shader looks the four bilinear taps up through the vertex's CLUT row, so one page drawn
// with many CLUTs (common on the stages) costs its pixels once.

#include <map>
#include <tuple>
#include <vector>

#include "base/bytes.h"
#include "disc/gs_vram.h"
#include "render/fight_renderer.h"

namespace t4r {

class TexAtlas {
public:
    static constexpr int kWidth = 8192; // stage textures declare large wraps (1024x1024): ~37 M texels a stage
    static constexpr int kMaxHeight = 8192;
    static constexpr int kClutRows = 4096;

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
    };
    using PixKey = std::tuple<const GsVram*, u32, u32, u32, u32, u32>; // vram, tbp0, tbw, psm, tw, th
    using ClutKey = std::tuple<const GsVram*, u32, u32>;                // vram, cbp, psm
    using UseKey = std::tuple<PixKey, ClutKey>;
    Rect pixels(const GsVram&, const GsTex&);
    int clut(const GsVram&, const GsTex&);

    std::map<PixKey, Rect> pix_;
    std::map<ClutKey, int> clut_row_;
    std::map<UseKey, bool> visible_; // the pair decodes to something other than all black
    std::vector<u8> idx_;
    std::vector<u32> clut_;
    int height_ = 0;
    int shelf_x_ = 0, shelf_y_ = 0, shelf_h_ = 0;
};

} // namespace t4r
