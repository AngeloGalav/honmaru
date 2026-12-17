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

// The texel at texel-space (fu, fv), bilinear over the CLUT colours, RGBA with the GS alpha scale.
void sample(const TextPrinter& text, int clut, float fu, float fv, int out[4]) {
    fu -= 0.5f;
    fv -= 0.5f;
    const int u0 = int(std::floor(fu)), v0 = int(std::floor(fv));
    const float au = fu - float(u0), av = fv - float(v0);
    float acc[4] = {0, 0, 0, 0};
    for (int k = 0; k < 4; k++) {
        const u8* t = text.atlas25_texel(clut, u0 + (k & 1), v0 + (k >> 1));
        const float wgt = ((k & 1) ? au : 1 - au) * ((k >> 1) ? av : 1 - av);
        for (int c = 0; c < 4; c++)
            acc[c] += wgt * float(t[c]);
    }
    for (int c = 0; c < 4; c++)
        out[c] = int(acc[c] + 0.5f);
}

void draw_sprite(const TextPrinter& text, int clut, Vertex a, Vertex b, u64 rgbaq, u64 alpha_reg, u32* px, int w,
                 int h) {
    if (a.x > b.x)
        std::swap(a.x, b.x), std::swap(a.u, b.u);
    if (a.y > b.y)
        std::swap(a.y, b.y), std::swap(a.v, b.v);
    if (a.x == b.x || a.y == b.y)
        return;
    const int vr = int(rgbaq & 0xFF), vg = int(rgbaq >> 8 & 0xFF), vb = int(rgbaq >> 16 & 0xFF),
              va = int(rgbaq >> 24 & 0xFF);
    const int sa = int(alpha_reg & 3), sb = int(alpha_reg >> 2 & 3), sc = int(alpha_reg >> 4 & 3),
              sd = int(alpha_reg >> 6 & 3), fix = int(alpha_reg >> 32 & 0xFF);
    // Pixels whose top-left corner lies in [start, end) of the sprite, in screen space.
    const int x0 = (a.x - kOffX + 15) >> 4, x1 = (b.x - kOffX + 15) >> 4;
    const int y0 = (a.y - kOffY + 15) >> 4, y1 = (b.y - kOffY + 15) >> 4;
    for (int y = std::max(0, y0); y < std::min(h, y1); y++) {
        const float fv = (float(a.v) + float(b.v - a.v) * float(y * 16 + kOffY - a.y) / float(b.y - a.y)) / 16.0f;
        for (int x = std::max(0, x0); x < std::min(w, x1); x++) {
            const float fu = (float(a.u) + float(b.u - a.u) * float(x * 16 + kOffX - a.x) / float(b.x - a.x)) / 16.0f;
            int t[4];
            sample(text, clut, fu, fv, t);
            // MODULATE: colour and alpha times the vertex's, 0x80 = 1.0.
            const int cs[3] = {std::min(255, t[0] * vr >> 7), std::min(255, t[1] * vg >> 7),
                               std::min(255, t[2] * vb >> 7)};
            const int as = std::min(255, t[3] * va >> 7);
            u32& d = px[size_t(y) * w + x];
            const int cd[3] = {int(d & 0xFF), int(d >> 8 & 0xFF), int(d >> 16 & 0xFF)};
            const int c = sc == 0 ? as : sc == 1 ? 0x80 : fix; // the frame's alpha reads as 1.0
            u32 o = d & 0xFF000000u;
            for (int k = 0; k < 3; k++) {
                const int v = ((pick(sa, cs[k], cd[k]) - pick(sb, cs[k], cd[k])) * c >> 7) + pick(sd, cs[k], cd[k]);
                o |= u32(std::clamp(v, 0, 255)) << (8 * k);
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
                    draw_sprite(text, clut, pend[0], pend[1], (prim >> 6 & 1) ? rgbaq : (rgbaq | 0xFF000000ull),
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
