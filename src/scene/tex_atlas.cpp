#include "scene/tex_atlas.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace t4r {

namespace {
// One axis of the bounded decode: the taps a bilinear sample at texel coordinate u reaches are
// floor(u - 0.5) and the next; one more texel each side covers rounding. Returns false (keep the
// whole axis) when the range wraps or touches a repeating edge.
// Mode 2 clamps into [rmin, rmax] (when that region lies inside the texture), so the rectangle is the
// taps clamped the same way.
bool bound_axis(float lo, float hi, int n, u32 mode, u32 rmin, u32 rmax, int& a, int& b, float& d) {
    if (lo > hi || n <= 0 || mode > 2)
        return false;
    int t0 = int(std::floor(lo - 0.5f)) - 1, t1 = int(std::floor(hi - 0.5f)) + 2;
    if (mode == 2) {
        if (rmax < rmin || int(rmax) >= n) {
            mode = 1;
        } else {
            a = std::clamp(t0, int(rmin), int(rmax)), b = std::clamp(t1, int(rmin), int(rmax)), d = float(a);
            return true;
        }
    }
    if (mode == 1) { // clamp to [0, n): taps outside land on the edges, which the clamp keeps
        a = std::clamp(t0, 0, n - 1), b = std::clamp(t1, 0, n - 1), d = float(a);
        return b - a + 1 < n;
    }
    const int tile = int(std::floor(float(t0) / float(n)));
    if (t1 >= (tile + 1) * n) // the taps cross a repeat
        return false;
    a = t0 - tile * n, b = t1 - tile * n, d = float(tile * n + a);
    return b - a + 1 < n;
}
} // namespace

void TexAtlas::plan(const GsVram& vram, const GsTex& t, float s, float tt) {
    Extent& e = plan_[pix_key(vram, t)];
    const float u = s * float(t.tw), v = tt * float(t.th);
    e.lo[0] = std::min(e.lo[0], u), e.hi[0] = std::max(e.hi[0], u);
    e.lo[1] = std::min(e.lo[1], v), e.hi[1] = std::max(e.hi[1], v);
}

TexAtlas::Stats TexAtlas::stats() const {
    Stats st;
    for (const auto& [k, r] : pix_)
        st.textures += r.ok;
    st.decoded = decoded_, st.declared = declared_, st.overflowed = overflowed_;
    st.bytes = idx_.size() + clut_.size() * sizeof(u32);
    return st;
}

TexAtlas::Rect TexAtlas::pixels(const GsVram& vram, const GsTex& t) {
    const PixKey key = pix_key(vram, t);
    if (auto it = pix_.find(key); it != pix_.end())
        return it->second;
    Rect r;
    const int fw = int(std::min<u32>(t.tw, 1024)), fh = int(std::min<u32>(t.th, 1024));
    if (fw <= 0 || fh <= 0 || (t.psm != 0x13 && t.psm != 0x14)) {
        pix_[key] = r;
        return r;
    }
    // CLAMP mode 3 (region repeat) samples (u & MSK) | FIX, MSK = MINU, FIX = MAXU. With MSK = 2^k - 1
    // and FIX clear in those bits, that is a repeat with period 2^k over the window starting at FIX
    // (the form every stage batch uses, gs_blend.md §4b): the axis becomes that window, repeating.
    // Any other mask keeps the old whole-texture repeat.
    auto window = [](u32 mode, u32 msk, u32 fix, int n, int& org, int& size) {
        if (mode != 3 || (msk & (msk + 1)) != 0 || (fix & msk) != 0 || int(fix + msk) >= n)
            return false;
        org = int(fix), size = int(msk) + 1;
        return true;
    };
    int ox = 0, nx = fw, oy = 0, ny = fh;
    const bool win_u = window(t.wms, t.minu, t.maxu, fw, ox, nx), win_v = window(t.wmt, t.minv, t.maxv, fh, oy, ny);
    int x0 = ox, x1 = ox + nx - 1, y0 = oy, y1 = oy + ny - 1;
    r.wu = win_u, r.wv = win_v;
    if (auto pl = plan_.find(key); pl != plan_.end()) {
        int a, b;
        float d;
        if (bound_axis(pl->second.lo[0], pl->second.hi[0], nx, win_u ? 0 : t.wms, t.minu, t.maxu, a, b, d))
            x0 = ox + a, x1 = ox + b, r.du = d, r.bu = true, r.wu = false;
        if (bound_axis(pl->second.lo[1], pl->second.hi[1], ny, win_v ? 0 : t.wmt, t.minv, t.maxv, a, b, d))
            y0 = oy + a, y1 = oy + b, r.dv = d, r.bv = true, r.wv = false;
    }
    if (const char* dbg = getenv("T4R_ATLAS_DEBUG"); dbg && dbg[0] == '2') {
        auto pl = plan_.find(key);
        std::fprintf(stderr, "atlas plan: tbp 0x%X %dx%d wm %u/%u min/max u %u/%u v %u/%u planned %d u %.1f..%.1f v %.1f..%.1f\n", t.tbp0, fw, fh,
                     t.wms, t.wmt, t.minu, t.maxu, t.minv, t.maxv, int(pl != plan_.end()), pl != plan_.end() ? pl->second.lo[0] : 0.f,
                     pl != plan_.end() ? pl->second.hi[0] : 0.f, pl != plan_.end() ? pl->second.lo[1] : 0.f,
                     pl != plan_.end() ? pl->second.hi[1] : 0.f);
    }
    const int w = x1 - x0 + 1, h = y1 - y0 + 1;
    declared_ += size_t(fw) * size_t(fh);
    if (shelf_x_ + w > kWidth) {
        shelf_y_ += shelf_h_;
        shelf_x_ = 0;
        shelf_h_ = 0;
    }
    if (shelf_y_ + h > max_height_) {
        overflowed_++;
        std::fprintf(stderr, "atlas: over budget (%d rows of %d), tbp 0x%X %ux%u psm 0x%X drawn untextured\n",
                     max_height_, kWidth, t.tbp0, t.tw, t.th, t.psm);
        pix_[key] = Rect{};
        return Rect{};
    }
    if (shelf_y_ + h > height_) {
        height_ = std::min((shelf_y_ + h + 255) & ~255, max_height_);
        idx_.resize(size_t(kWidth) * size_t(height_), 0);
    }
    // The bounded rectangle is read with the wrap the GS would apply (repeat: modulo the wrap size).
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const u32 sx = u32((x0 + x) % fw), sy = u32((y0 + y) % fh);
            idx_[size_t(shelf_y_ + y) * kWidth + size_t(shelf_x_ + x)] = u8(vram.index(t.tbp0, t.tbw, t.psm, sx, sy));
        }
    decoded_ += size_t(w) * size_t(h);
    if (getenv("T4R_ATLAS_DEBUG"))
        std::fprintf(stderr, "atlas alloc: vram %p tbp 0x%X tbw %u %dx%d of %dx%d psm 0x%X at %d,%d\n", (const void*)&vram,
                     t.tbp0, t.tbw, w, h, fw, fh, t.psm, shelf_x_, shelf_y_);
    r.x = u16(shelf_x_), r.y = u16(shelf_y_), r.w = u16(w), r.h = u16(h), r.ok = true;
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
    if (planning_) {
        plan(vram, t, s, tt);
        return false;
    }
    Rect r = pixels(vram, t);
    if (!r.ok)
        return false;
    int row = clut(vram, t);
    if (row < 0)
        return false;
    UseKey use{pix_key(vram, t), ClutKey{&vram, t.cbp, t.psm}};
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
    if (r.bu) // a bounded axis: the planned taps all lie inside the rectangle
        u -= r.du, ms = 1;
    if (r.bv)
        vv -= r.dv, mt = 1;
    if (r.wu) // a region-repeat window: the shader's repeat over the rectangle is the GS's u & MSK
        ms = 0;
    if (r.wv)
        mt = 0;
    if (!r.bu && t.wms == 2 && t.maxu >= t.minu && int(t.maxu) < rw) {
        rx += int(t.minu);
        rw = int(t.maxu - t.minu) + 1;
        u -= float(t.minu);
    }
    if (!r.bv && t.wmt == 2 && t.maxv >= t.minv && int(t.maxv) < rh) {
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
