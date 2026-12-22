#include "scene/layout_raster.h"

#include <algorithm>
#include <cmath>

namespace t4r {

namespace {

constexpr int kOffX = 0x6C00, kOffY = 0x7200; // the GS drawing offset, 1/16 px (text.md §5)

using fight::LayoutGsCmd;

// One blend input of the ALPHA register: 0 = Cs, 1 = Cd, 2 = 0.
int pick(int sel, int cs, int cd) { return sel == 0 ? cs : sel == 1 ? cd : 0; }

bool alpha_pass(u64 test, int a) {
    const int aref = int(test >> 4 & 0xFF);
    switch (test >> 1 & 7) {
    case 0: return false;
    case 1: return true;
    case 2: return a < aref;
    case 3: return a <= aref;
    case 4: return a == aref;
    case 5: return a >= aref;
    case 6: return a > aref;
    default: return a != aref;
    }
}

struct State {
    u64 test = 0, alpha = 0x44, tex0 = 0, tex1 = 0;
    u64 scissor = 639ull << 16 | 447ull << 48; // x0, x1, y0, y1, 16 bits each
    u32 picture = 0;
};

} // namespace

void LayoutRaster::begin_frame(int w, int h) {
    z_.assign(size_t(w) * size_t(h), 0);
    cache_.clear();
}

int LayoutRaster::draw(std::span<const u8> ram, const std::vector<LayoutGsCmd>& cmds, u32* px, int w, int h) {
    if (z_.size() != size_t(w) * size_t(h))
        begin_frame(w, h);
    State st;
    int drawn = 0;
    for (const LayoutGsCmd& c : cmds) {
        if (c.kind == LayoutGsCmd::kPicture) {
            st.picture = u32(c.value);
            continue;
        }
        if (c.kind == LayoutGsCmd::kReg) {
            switch (c.reg) {
            case 0x48: st.test = c.value; break;
            case 0x43: st.alpha = c.value; break;
            case 0x07: st.tex0 = c.value; break;
            case 0x15: st.tex1 = c.value; break;
            case 0x41: st.scissor = c.value; break;
            default: break; // CLAMP_2 = 0: repeat
            }
            continue;
        }
        const bool flat = c.kind == LayoutGsCmd::kFlat;
        Tex& t = cache_[flat ? 0 : st.picture];
        if (!flat && !t.ok && t.pic.w == 0)
            t.ok = decode_ram_picture(ram, st.picture, t.pic);
        if (!flat && !t.ok)
            continue;
        ++drawn;
        const s32* q = c.q;
        const int vr = q[0], vg = q[1], vb = q[2], va = q[3];
        const int ax = q[8] - kOffX, ay = q[9] - kOffY, bx = q[16] - kOffX, by = q[17] - kOffY;
        const int au = q[4], av = q[5], bu = q[12], bv = q[13];
        const u32 z = u32(q[18]) >> 4 & 0xFFFFFF; // XYZF2 (PACKED): Z in bits 4..27 of word 2
        if (ax == bx || ay == by)
            continue;
        const int tw = 1 << int(st.tex0 >> 26 & 0xF), th = 1 << int(st.tex0 >> 30 & 0xF);
        const bool rgba = (st.tex0 >> 34 & 1) != 0;
        const int tfx = int(st.tex0 >> 35 & 3);
        const bool bilinear = (st.tex1 >> 5 & 1) != 0;
        const bool ate = (st.test & 1) != 0, zte = (st.test >> 16 & 1) != 0;
        const int afail = int(st.test >> 12 & 3), ztst = int(st.test >> 17 & 3);
        const int sa = int(st.alpha & 3), sb = int(st.alpha >> 2 & 3), sc = int(st.alpha >> 4 & 3),
                  sd = int(st.alpha >> 6 & 3), fix = int(st.alpha >> 32 & 0xFF);
        const RamPicture& pic = t.pic;
        // REPEAT at TW x TH; texels past the picture inside that square are not in RAM: the nearest edge
        // (inferred, the menus never sample them).
        auto fetch = [&](int u, int v) -> const u8* {
            u &= tw - 1, v &= th - 1;
            u = std::min(u, pic.w - 1), v = std::min(v, pic.h - 1);
            return &pic.rgba[(size_t(v) * size_t(pic.w) + size_t(u)) * 4];
        };
        const int x0 = (std::min(ax, bx) + 15) >> 4, x1 = (std::max(ax, bx) + 15) >> 4;
        const int y0 = (std::min(ay, by) + 15) >> 4, y1 = (std::max(ay, by) + 15) >> 4;
        const auto side = [&](int shift) { return int(st.scissor >> shift & 0x7FF); }; // both ends drawn
        for (int y = std::max(side(32), y0); y < std::min({h, y1, side(48) + 1}); y++) {
            const double fy = double(y * 16 - ay) / double(by - ay);
            const int vt = int(std::floor(double(av) + double(bv - av) * fy));
            for (int x = std::max(side(0), x0); x < std::min({w, x1, side(16) + 1}); x++) {
                const double fx = double(x * 16 - ax) / double(bx - ax);
                const int us = int(std::floor(double(au) + double(bu - au) * fx));
                int tx[4] = {0x80, 0x80, 0x80, 0x80};
                if (flat) {
                } else if (!bilinear) {
                    const u8* p = fetch(us >> 4, vt >> 4);
                    for (int k = 0; k < 4; k++)
                        tx[k] = p[k];
                } else {
                    const int su = us - 8, sv = vt - 8, cu = su >> 4, cv = sv >> 4, fu = su & 15, fv = sv & 15;
                    const u8* c00 = fetch(cu, cv);
                    const u8* c10 = fetch(cu + 1, cv);
                    const u8* c01 = fetch(cu, cv + 1);
                    const u8* c11 = fetch(cu + 1, cv + 1);
                    for (int k = 0; k < 4; k++)
                        tx[k] = (c00[k] * (16 - fu) * (16 - fv) + c10[k] * fu * (16 - fv) + c01[k] * (16 - fu) * fv +
                                 c11[k] * fu * fv) >> 8;
                }
                const int vc[3] = {vr, vg, vb};
                int cs[3], as;
                for (int k = 0; k < 3; k++) {
                    int v = flat ? vc[k] : tfx == 1 ? tx[k] : (tx[k] * vc[k] >> 7) + (tfx >= 2 ? va : 0);
                    cs[k] = std::clamp(v, 0, 255);
                }
                // TCC: the texel's alpha, MODULATE At·Av >> 7, HIGHLIGHT At + Av, DECAL / HIGHLIGHT2 At; else Av.
                as = flat || !rgba ? va : tfx == 0 ? std::min(255, tx[3] * va >> 7) : tfx == 2 ? std::min(255, tx[3] + va) : tx[3];
                const size_t at = size_t(y) * size_t(w) + size_t(x);
                if (zte && (ztst == 0 || (ztst == 2 && z < z_[at]) || (ztst == 3 && z <= z_[at])))
                    continue;
                bool write_fb = true, write_z = zte;
                if (ate && !alpha_pass(st.test, as)) {
                    write_fb = afail == 1 || afail == 3;
                    write_z = write_z && afail == 2;
                }
                if (write_z)
                    z_[at] = z;
                if (!write_fb)
                    continue;
                u32& d = px[at];
                const int cd[3] = {int(d & 0xFF), int(d >> 8 & 0xFF), int(d >> 16 & 0xFF)};
                const int cc = sc == 0 ? as : sc == 1 ? 0x80 : fix; // the frame's alpha reads as 1.0
                u32 o = d & 0xFF000000u;
                for (int k = 0; k < 3; k++) {
                    const int v = ((pick(sa, cs[k], cd[k]) - pick(sb, cs[k], cd[k])) * cc >> 7) + pick(sd, cs[k], cd[k]);
                    o |= u32(std::clamp(v, 0, 255)) << (8 * k);
                }
                d = o;
            }
        }
    }
    return drawn;
}

} // namespace t4r
