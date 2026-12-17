#include "scene/gs_sprites.h"

#include <algorithm>
#include <cmath>

#include "scene/text.h"

namespace t4r {

namespace {

constexpr u32 kFontDescriptors = 0x392600; // 25 TEX0 words, one per CLUT (menus.md §9.11)
constexpr int kOffX = 0x6C00, kOffY = 0x7200;

u64 rd64(std::span<const u8> ram, u32 a) { return u64(rd32(ram, a)) | u64(rd32(ram, a + 4)) << 32; }

struct Vertex {
    int x = 0, y = 0, u = 0, v = 0; // 12.4 fixed point
};

// One blend input of the GS ALPHA register: 0 = Cs, 1 = Cd, 2 = 0.
int pick(int sel, int cs, int cd) { return sel == 0 ? cs : sel == 1 ? cd : 0; }

// CLAMP's region clamp (WMS/WMT = 2), else no clamp (the atlas clamps at its edges).
struct Clamp {
    int minu = 0, maxu = 1 << 14, minv = 0, maxv = 1 << 14;
};

// The texel at 10.4 texel coordinates (us, vt): bilinear with 4-bit weights, the sum shifted by 8, each
// corner clamped to the region first; RGBA with the GS alpha scale.
void sample(const TextPrinter& text, int clut, const Clamp& cl, int us, int vt, int out[4]) {
    const int su = us - 8, sv = vt - 8; // the texel centres: u − 0.5
    const int bu = su >> 4, bv = sv >> 4, fu = su & 15, fv = sv & 15;
    const int x0 = std::clamp(bu, cl.minu, cl.maxu), x1 = std::clamp(bu + 1, cl.minu, cl.maxu);
    const int y0 = std::clamp(bv, cl.minv, cl.maxv), y1 = std::clamp(bv + 1, cl.minv, cl.maxv);
    const u8* c00 = text.atlas25_texel(clut, x0, y0);
    const u8* c10 = text.atlas25_texel(clut, x1, y0);
    const u8* c01 = text.atlas25_texel(clut, x0, y1);
    const u8* c11 = text.atlas25_texel(clut, x1, y1);
    const int w00 = (16 - fu) * (16 - fv), w10 = fu * (16 - fv), w01 = (16 - fu) * fv, w11 = fu * fv;
    for (int c = 0; c < 4; c++)
        out[c] = (c00[c] * w00 + c10[c] * w10 + c01[c] * w01 + c11[c] * w11) >> 8;
}

void draw_sprite(const TextPrinter& text, int clut, const Clamp& cl, Vertex a, Vertex b, u64 rgbaq, u64 alpha_reg,
                 u32* px, int w, int h) {
    // Colour comes from the second vertex (the one that kicks the sprite); UV interpolates from the first.
    const int vr = int(rgbaq & 0xFF), vg = int(rgbaq >> 8 & 0xFF), vb = int(rgbaq >> 16 & 0xFF),
              va = int(rgbaq >> 24 & 0xFF);
    const int sa = int(alpha_reg & 3), sb = int(alpha_reg >> 2 & 3), sc = int(alpha_reg >> 4 & 3),
              sd = int(alpha_reg >> 6 & 3), fix = int(alpha_reg >> 32 & 0xFF);
    // Pixel n is covered when n·16 lies in [min, max) on each axis (screen space, after the offset).
    const int ax = a.x - kOffX, bx = b.x - kOffX, ay = a.y - kOffY, by = b.y - kOffY;
    const int x0 = (std::min(ax, bx) + 15) >> 4, x1 = (std::max(ax, bx) + 15) >> 4;
    const int y0 = (std::min(ay, by) + 15) >> 4, y1 = (std::max(ay, by) + 15) >> 4;
    if (ax == bx || ay == by)
        return;
    for (int y = std::max(0, y0); y < std::min(h, y1); y++) {
        const double fy = double(y * 16 - ay) / double(by - ay);
        const int vt = int(std::floor(double(a.v) + double(b.v - a.v) * fy)); // 10.4, rounded down
        for (int x = std::max(0, x0); x < std::min(w, x1); x++) {
            const double fx = double(x * 16 - ax) / double(bx - ax);
            const int us = int(std::floor(double(a.u) + double(b.u - a.u) * fx));
            int t[4];
            sample(text, clut, cl, us, vt, t);
            // MODULATE: (texel · vertex) >> 7 per channel, alpha too (TCC), clamped to 255.
            const int cs[3] = {std::min(255, t[0] * vr >> 7), std::min(255, t[1] * vg >> 7),
                               std::min(255, t[2] * vb >> 7)};
            const int as = std::min(255, t[3] * va >> 7);
            u32& d = px[size_t(y) * w + x];
            const int cd[3] = {int(d & 0xFF), int(d >> 8 & 0xFF), int(d >> 16 & 0xFF)};
            const int c = sc == 0 ? as : sc == 1 ? 0x80 : fix; // the frame's alpha reads as 1.0
            u32 o = d & 0xFF000000u;
            for (int k = 0; k < 3; k++) {
                const int v = ((pick(sa, cs[k], cd[k]) - pick(sb, cs[k], cd[k])) * c >> 7) + pick(sd, cs[k], cd[k]);
                o |= u32(std::clamp(v, 0, 255)) << (8 * k); // COLCLAMP
            }
            d = o;
        }
    }
}

} // namespace

int draw_glyph_packets(std::span<const u8> ram, u32 begin, u32 end, const TextPrinter& text, u32* px, int w,
                       int h) {
    begin &= 0x01FFFFFF;
    end &= 0x01FFFFFF;
    if (end > ram.size() || begin >= end)
        return 0;
    int drawn = 0;
    u64 prim = 0, tex0 = 0, alpha_reg = 0x44, rgbaq = 0x80808080;
    Vertex pend[2];
    int npend = 0;
    int uu = 0, vv = 0;
    Clamp clamp;
    for (u32 p = begin; p + 16 <= end;) {
        const u64 tag = rd64(ram, p), regs = rd64(ram, p + 8);
        const u32 nloop = u32(tag & 0x7FFF), flg = u32(tag >> 58 & 3), nreg = u32(tag >> 60) ? u32(tag >> 60) : 16;
        p += 16;
        if (tag >> 46 & 1) {
            prim = tag >> 47 & 0x7FF;
            npend = 0;
        }
        if (flg != 0) { // REGLIST / IMAGE: not written by the glyph routine; skip the data
            const u32 qw = flg == 1 ? (nloop * nreg + 1) / 2 : nloop;
            p += 16 * qw;
            continue;
        }
        for (u32 i = 0; i < nloop * nreg && p + 16 <= end; i++, p += 16) {
            const u32 r = u32(regs >> (4 * (i % nreg)) & 0xF);
            if (r != 0xE)
                continue; // the glyphs use A+D only
            const u64 data = rd64(ram, p);
            switch (u32(rd64(ram, p + 8) & 0xFF)) {
            case 0x00: prim = data & 0x7FF; npend = 0; break;
            case 0x01: rgbaq = data; break;
            case 0x03: uu = int(data & 0x3FFF); vv = int(data >> 16 & 0x3FFF); break;
            case 0x06: case 0x07: tex0 = data; break;
            case 0x42: case 0x43: alpha_reg = data; break;
            case 0x08: case 0x09: // CLAMP: only the region clamp (mode 2) is modelled
                clamp = Clamp{};
                if ((data & 3) == 2)
                    clamp.minu = int(data >> 4 & 0x3FF), clamp.maxu = int(data >> 14 & 0x3FF);
                if ((data >> 2 & 3) == 2)
                    clamp.minv = int(data >> 24 & 0x3FF), clamp.maxv = int(data >> 34 & 0x3FF);
                break;
            case 0x05: {
                pend[npend++] = Vertex{int(data & 0xFFFF), int(data >> 16 & 0xFFFF), uu, vv};
                if (npend == 2) {
                    npend = 0;
                    if ((prim & 7) != 6 || !(prim >> 4 & 1))
                        break; // textured sprites only
                    int clut = -1;
                    for (int k = 0; k < 25 && clut < 0; k++)
                        if (rd64(ram, kFontDescriptors + 8 * k) == tex0)
                            clut = k;
                    if (clut < 0)
                        break;
                    draw_sprite(text, clut, clamp, pend[0], pend[1], (prim >> 6 & 1) ? rgbaq : (rgbaq | 0xFF000000ull),
                                (prim >> 6 & 1) ? alpha_reg : (0x80ull << 32 | 0xA8) /* (Cs − 0)·FIX 1.0 + 0 */, px, w, h);
                    ++drawn;
                }
                break;
            }
            default: break;
            }
        }
    }
    return drawn;
}

} // namespace t4r
