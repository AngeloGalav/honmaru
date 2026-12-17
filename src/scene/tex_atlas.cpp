#include "scene/tex_atlas.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace t4r {

TexAtlas::Rect TexAtlas::pixels(const GsVram& vram, const GsTex& t) {
    PixKey key{&vram, t.tbp0, t.tbw, t.psm, t.tw, t.th};
    if (auto it = pix_.find(key); it != pix_.end())
        return it->second;
    Rect r;
    const int w = int(std::min<u32>(t.tw, 1024)), h = int(std::min<u32>(t.th, 1024));
    if (w <= 0 || h <= 0 || (t.psm != 0x13 && t.psm != 0x14)) {
        pix_[key] = r;
        return r;
    }
    if (shelf_x_ + w > kWidth) {
        shelf_y_ += shelf_h_;
        shelf_x_ = 0;
        shelf_h_ = 0;
    }
    if (shelf_y_ + h > kMaxHeight) {
        if (getenv("T4R_ATLAS_DEBUG"))
            std::fprintf(stderr, "atlas full: tbp 0x%X %ux%u psm 0x%X\n", t.tbp0, t.tw, t.th, t.psm);
        pix_[key] = r;
        return r;
    }
    if (shelf_y_ + h > height_) {
        height_ = (shelf_y_ + h + 255) & ~255;
        idx_.resize(size_t(kWidth) * height_, 0);
    }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            idx_[size_t(shelf_y_ + y) * kWidth + size_t(shelf_x_ + x)] =
                u8(vram.index(t.tbp0, t.tbw, t.psm, u32(x), u32(y)));
    if (getenv("T4R_ATLAS_DEBUG"))
        std::fprintf(stderr, "atlas alloc: vram %p tbp 0x%X tbw %u %dx%d psm 0x%X at %d,%d\n", (const void*)&vram, t.tbp0, t.tbw, w, h, t.psm, shelf_x_, shelf_y_);
    r = {u16(shelf_x_), u16(shelf_y_), u16(w), u16(h), true};
    shelf_x_ += w;
    shelf_h_ = std::max(shelf_h_, h);
    pix_[key] = r;
    return r;
}

int TexAtlas::clut(const GsVram& vram, const GsTex& t) {
    ClutKey key{&vram, t.cbp, t.psm};
    if (auto it = clut_row_.find(key); it != clut_row_.end())
        return it->second;
    if (clut_rows() >= kClutRows)
        return clut_row_[key] = -1;
    int row = clut_rows();
    // Texel alpha (TCC = 1, chrtk4.md / texture_packets.md): the CLUT's own alpha on the GS scale
    // (0x80 = 1.0) - clut_entry forces 0xff, so read the raw byte. A CLUT whose alpha is zero
    // throughout was never meant to cut out (no such texel would ever draw): keep it opaque.
    const u32 n = t.psm == 0x14 ? 16 : 256;
    std::vector<u32> row_px(256, 0xFF000000u);
    bool any_alpha = false;
    for (u32 i = 0; i < n; i++) {
        u32 a = vram.clut_alpha(t.cbp, t.psm, i);
        any_alpha |= a != 0;
        row_px[i] = (vram.clut_entry(t.cbp, t.psm, i) & 0x00FFFFFFu) | (std::min<u32>(255, a * 2) << 24);
    }
    if (!any_alpha)
        for (u32 i = 0; i < n; i++)
            row_px[i] |= 0xFF000000u;
    clut_.insert(clut_.end(), row_px.begin(), row_px.end());
    if (getenv("T4R_ATLAS_DEBUG"))
        std::fprintf(stderr, "clut row %d cbp %u psm %x alpha %s\n", row, t.cbp, t.psm,
                     any_alpha ? "yes" : "none");
    return clut_row_[key] = row;
}

bool TexAtlas::apply(const GsVram& vram, const GsTex& t, float s, float tt, FightVertex& v) {
    Rect r = pixels(vram, t);
    if (!r.ok)
        return false;
    int row = clut(vram, t);
    if (row < 0)
        return false;
    UseKey use{PixKey{&vram, t.tbp0, t.tbw, t.psm, t.tw, t.th}, ClutKey{&vram, t.cbp, t.psm}};
    auto vis = visible_.find(use);
    if (vis == visible_.end()) {
        // A texture whose every texel is black was not uploaded in this window (the disc packets
        // only carry part of what the game streams): keep the vertex colour, as before.
        bool any = false;
        const u32* pal = clut_.data() + size_t(row) * 256;
        for (int y = 0; y < r.h && !any; y++)
            for (int x = 0; x < r.w && !any; x++)
                any = (pal[idx_[size_t(r.y + y) * kWidth + size_t(r.x + x)]] & 0x00FFFFFFu) != 0;
        vis = visible_.emplace(use, any).first;
        if (!any && getenv("T4R_ATLAS_DEBUG"))
            std::fprintf(stderr, "atlas black: tbp 0x%X cbp 0x%X %ux%u psm 0x%X\n", t.tbp0, t.cbp, t.tw, t.th, t.psm);
    }
    if (!vis->second)
        return false;
    float u = s * float(t.tw), vv = tt * float(t.th);
    int rx = r.x, ry = r.y, rw = r.w, rh = r.h;
    // CLAMP_1 (gs_vram.h): 0 repeat, 1 clamp, 2 clamp to [min, max] = clamp inside a sub-rect,
    // 3 region repeat (approximated as repeat over the whole texture).
    int ms = t.wms == 1 || t.wms == 2 ? 1 : 0, mt = t.wmt == 1 || t.wmt == 2 ? 1 : 0;
    if (t.wms == 2 && t.maxu >= t.minu && int(t.maxu) < rw) {
        rx += int(t.minu);
        rw = int(t.maxu - t.minu) + 1;
        u -= float(t.minu);
    }
    if (t.wmt == 2 && t.maxv >= t.minv && int(t.maxv) < rh) {
        ry += int(t.minv);
        rh = int(t.maxv - t.minv) + 1;
        vv -= float(t.minv);
    }
    v.u = u;
    v.v = vv;
    v.rx = u16(rx);
    v.ry = u16(ry);
    v.rw = u16(rw);
    v.rh = u16(rh);
    v.clut = u16(row);
    v.flags = u8(1 | (ms << 1) | (mt << 3) | (t.tcc ? 0 : 0x20));
    return true;
}

} // namespace t4r
