#include "scene/hud_lists.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>

#include "base/ee_float.h"

namespace t4r {

namespace {

constexpr u32 kTable = 0x1B213C0; // the buffer-pointer table (hud.md §2)
constexpr u32 kSpriteCount = 0x3568A4, kPlateCount = 0x3568A8, kQuadCount = 0x3568AC,
              kFillGuard = 0x3568B0;
constexpr int kOffX = 0x6C00, kOffY = 0x7200; // the GS drawing offset, 1/16 px (text.md §5)

u32 table(std::span<const u8> ram, u32 i) { return rd32(ram, kTable + 4 * i); }

int clamp8(int v) { return std::clamp(v, 0, 255); }

const u8* texel(const RamPicture& p, int u16, int v16) {
    const int x = std::clamp(u16 >> 4, 0, p.w - 1), y = std::clamp(v16 >> 4, 0, p.h - 1);
    return p.rgba.data() + (size_t(y) * size_t(p.w) + size_t(x)) * 4;
}

// An axis-aligned GS sprite from (x0, y0, u0, v0) to (x1, y1, u1, v1), all in 1/16 units, screen
// coordinates without the drawing offset. Pixels whose integer position lies in [x0, x1) are drawn.
void sprite(const Canvas& cv, const RamPicture& p, int x0, int y0, int x1, int y1, int u0, int v0,
            int u1, int v1, const HudBlend& bl) {
    if (p.w == 0 || x1 == x0 || y1 == y0)
        return;
    if (cv.painter())
        return cv.sprite(cv.state(p.texture(), bl.rule()), bl.corner(x0, y0, u0, v0), bl.corner(x1, y1, u1, v1));
    u32* const px = cv.px;
    const int w = cv.w, h = cv.h;
    const int ax = std::max(0, (std::min(x0, x1) + 15) >> 4), bx = std::min(w, (std::max(x0, x1) + 15) >> 4);
    const int ay = std::max(0, (std::min(y0, y1) + 15) >> 4), by = std::min(h, (std::max(y0, y1) + 15) >> 4);
    for (int y = ay; y < by; y++) {
        const int v = v0 + int((long long)(v1 - v0) * (y * 16 - y0) / (y1 - y0));
        for (int x = ax; x < bx; x++) {
            const int u = u0 + int((long long)(u1 - u0) * (x * 16 - x0) / (x1 - x0));
            bl.apply(px[size_t(y) * size_t(w) + size_t(x)], texel(p, u, v));
        }
    }
}

// The columns from a to b, in pixels, of a sprite that lies across: its texels stay where they were.
void sprite_part(const Canvas& cv, const RamPicture& p, int x0, int y0, int x1, int y1, int u0, int v0, int u1, int v1, const HudBlend& bl, int a, int b) {
    a = std::max(a * 16, x0), b = std::min(b * 16, x1);
    if (a >= b || p.w == 0)
        return;
    const auto at = [&](int x) { return u0 + double(u1 - u0) * (x - x0) / (x1 - x0); };
    cv.sprite(cv.state(p.texture(), bl.rule()), bl.corner(a, y0, at(a), v0), bl.corner(b, y1, at(b), v1));
}

// One triangle with affine UVs, vertices in 1/16 units (screen, no offset).
void triangle(const Canvas& cv, const RamPicture& p, const int* X, const int* Y, const int* U,
              const int* V, const HudBlend& bl) {
    const double area = double(X[1] - X[0]) * (Y[2] - Y[0]) - double(X[2] - X[0]) * (Y[1] - Y[0]);
    if (area == 0 || p.w == 0)
        return;
    if (cv.painter()) {
        const auto at = [&](int k) { return bl.corner(X[k], Y[k], U[k], V[k]); };
        return cv.triangle(cv.state(p.texture(), bl.rule()), at(0), at(1), at(2));
    }
    u32* const px = cv.px;
    const int w = cv.w, h = cv.h;
    const int ax = std::max(0, (*std::min_element(X, X + 3) + 15) >> 4);
    const int bx = std::min(w - 1, *std::max_element(X, X + 3) >> 4);
    const int ay = std::max(0, (*std::min_element(Y, Y + 3) + 15) >> 4);
    const int by = std::min(h - 1, *std::max_element(Y, Y + 3) >> 4);
    for (int y = ay; y <= by; y++)
        for (int x = ax; x <= bx; x++) {
            const double sx = x * 16.0, sy = y * 16.0;
            const double w0 = (double(X[1] - sx) * (Y[2] - sy) - double(X[2] - sx) * (Y[1] - sy)) / area;
            const double w1 = (double(X[2] - sx) * (Y[0] - sy) - double(X[0] - sx) * (Y[2] - sy)) / area;
            const double w2 = 1.0 - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0)
                continue;
            const int u = int(w0 * U[0] + w1 * U[1] + w2 * U[2]);
            const int v = int(w0 * V[0] + w1 * V[1] + w2 * V[2]);
            bl.apply(px[size_t(y) * size_t(w) + size_t(x)], texel(p, u, v));
        }
}

// Bilinear sample at (u, v) in texels (GS: the texel centre at +0.5), clamped to the picture.
void bilinear(const RamPicture& p, double u, double v, u8* out) {
    u -= 0.5, v -= 0.5;
    const int x0 = int(std::floor(u)), y0 = int(std::floor(v));
    const double fx = u - x0, fy = v - y0;
    auto at = [&](int x, int y) {
        x = std::clamp(x, 0, p.w - 1), y = std::clamp(y, 0, p.h - 1);
        return p.rgba.data() + (size_t(y) * size_t(p.w) + size_t(x)) * 4;
    };
    const u8 *a = at(x0, y0), *b = at(x0 + 1, y0), *c = at(x0, y0 + 1), *d = at(x0 + 1, y0 + 1);
    for (int k = 0; k < 4; k++)
        out[k] = u8(std::lround((a[k] * (1 - fx) + b[k] * fx) * (1 - fy) + (c[k] * (1 - fx) + d[k] * fx) * fy));
}

// One triangle of a front-end quad: screen positions in pixels, (s, t, q) per vertex with s/q and t/q in
// texels (perspective-correct, as the GS interpolates STQ).
void triangle_stq(const Canvas& cv, const RamPicture& p, const double* X, const double* Y,
                  const double* S, const double* T, const double* Q, bool smooth, const HudBlend& bl) {
    const double area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]);
    if (area == 0 || p.w == 0)
        return;
    if (cv.painter()) {
        Canvas::Rule rule = bl.rule();
        rule.linear = smooth;
        const auto at = [&](int k) { return bl.corner(X[k] * 16, Y[k] * 16, S[k] * 16, T[k] * 16, Q[k]); };
        return cv.triangle(cv.state(p.texture(), rule), at(0), at(1), at(2));
    }
    u32* const px = cv.px;
    const int w = cv.w, h = cv.h;
    const int ax = std::max(0, int(std::ceil(*std::min_element(X, X + 3))));
    const int bx = std::min(w - 1, int(std::floor(*std::max_element(X, X + 3))));
    const int ay = std::max(0, int(std::ceil(*std::min_element(Y, Y + 3))));
    const int by = std::min(h - 1, int(std::floor(*std::max_element(Y, Y + 3))));
    for (int y = ay; y <= by; y++)
        for (int x = ax; x <= bx; x++) {
            const double w0 = ((X[1] - x) * (Y[2] - y) - (X[2] - x) * (Y[1] - y)) / area;
            const double w1 = ((X[2] - x) * (Y[0] - y) - (X[0] - x) * (Y[2] - y)) / area;
            const double w2 = 1.0 - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0)
                continue;
            const double q = w0 * Q[0] + w1 * Q[1] + w2 * Q[2];
            if (q == 0)
                continue;
            const double u = (w0 * S[0] + w1 * S[1] + w2 * S[2]) / q;
            const double v = (w0 * T[0] + w1 * T[1] + w2 * T[2]) / q;
            u8 t[4];
            if (smooth)
                bilinear(p, u, v, t);
            else
                std::memcpy(t, texel(p, int(u * 16), int(v * 16)), 4);
            bl.apply(px[size_t(y) * size_t(w) + size_t(x)], t);
        }
}

float f32(std::span<const u8> ram, u32 a) {
    float f;
    const u32 b = rd32(ram, a);
    std::memcpy(&f, &b, 4);
    return f;
}

// The whole-picture sprites of 0x24F450 (hud.md §4).
void sprites28(std::span<const u8> ram, u32 base, s32 n, u32 tab, const Canvas& cv,
               const std::function<const RamPicture&(u32)>& pic_of, bool cells) {
    for (s32 i = 0; i < n; i++) {
        const u32 r = base + 0x28 * u32(i);
        const u32 pic = rd32(ram, r);
        const RamPicture& p = pic_of(rd32(ram, tab + 0x20 * pic + 0x18));
        const u32 flags = rd32(ram, r + 4);
        const HudBlend bl(flags, rd32(ram, r + 0x1C));
        const int x = s32(rd32(ram, r + 8)), y = s32(rd32(ram, r + 0xC));
        if (cells && (pic == 0 || pic == 12)) { // 0x24FA88: one cell, unscaled
            const u32 cs = rd32(ram, r + 0x24);
            const int cw = int(cs & 0xFFFF), ch = int(s32(cs) >> 16);
            const int u0 = int(rd32(ram, r + 0x20)) * cw * 16;
            const int hx = (cw * 16) >> 1, hy = (ch * 16) >> 1;
            // The timer's sign for no limit is two cells, 28 pixels apart, whose loops don't meet: the first is empty from its 27th
            // column on, and ends at another height than the second begins. A painter draws the first as the second's mirror image.
            if (constexpr int kStep = 28 * 16; cv.painter() && pic == 0 && rd32(ram, r + 0x20) == 10) {
                const int seam = x - hx + kStep, u = u0 + cw * 16;
                sprite(cv, p, seam - cw * 16, y - hy, seam, y + hy, u + cw * 16 - 16, 0, u - 16, ch * 16, bl);
                continue;
            }
            sprite(cv, p, x - hx, y - hy, x + hx, y + hy, u0, 0, u0 + cw * 16, ch * 16, bl);
            continue;
        }
        // 0x24F450: the whole picture, half extents (size * 16 * scale) >> 9.
        const int W16 = p.w * 16, H16 = p.h * 16;
        const int hx = int(u32(W16) * rd32(ram, r + 0x14) >> 9);
        const int hy = int(u32(H16) * rd32(ram, r + 0x18) >> 9);
        int u0 = 0, u1 = W16 - 8, v0 = 0, v1 = H16 - 8;
        if (flags & 8)
            std::swap(u0, u1);
        if (flags & 0x10)
            std::swap(v0, v1);
        // The bars' frame is one half and its mirror, which end inside the timer's: past the seam both are empty, and drawn finer than
        // the console's pixels a line shows there. Each stops at the seam instead,
        // and its last column is one of the frame's, away from the edge.
        if (constexpr int kSeam = 319; cells && cv.painter() && (pic == 1 || (cv.bars && pic >= 1 && pic <= 4))) {
            const int from = pic == 1 && (flags & 8) ? kSeam + 1 : 0, to = pic == 1 && !(flags & 8) ? kSeam - 1 : 640;
            if (pic == 1) {
                Canvas middle = cv;
                middle.way = cv.bars ? cv.way_at(kSeam) : cv.way;
                const int column = flags & 8 ? kSeam : kSeam - 1;
                sprite(middle, p, column * 16, y - hy, column * 16 + 16, y + hy, 296 * 16, v0, 296 * 16, v1, bl);
            }
            const int cuts[4] = {0, Canvas::kBarsLeft, Canvas::kBarsRight, 640};
            for (int k = 0; k < 3; k++) {
                Canvas part = cv;
                if (cv.bars)
                    part.way = cv.way_at(cuts[k]);
                sprite_part(part, p, x - hx, y - hy, x + hx, y + hy, u0, v0, u1, v1, bl, std::max(cv.bars ? cuts[k] : from, from), std::min(cv.bars ? cuts[k + 1] : to, to));
                if (!cv.bars)
                    break;
            }
            continue;
        }
        sprite(cv.bars && y < Canvas::kBarsLow * 16 ? cv.moved(x / 16.0) : cv, p, x - hx, y - hy, x + hx, y + hy, u0, v0, u1, v1, bl);
    }
}

} // namespace

bool decode_ram_picture(std::span<const u8> ram, u32 hdr, RamPicture& out) {
    if (hdr == 0 || u64(hdr) + 0x30 > ram.size())
        return false;
    const u32 isz = rd32(ram, hdr + 8);
    const u32 hs = rd16(ram, hdr + 0xC), colours = rd16(ram, hdr + 0xE);
    const u8 clut_type = ram[hdr + 0x12], type = ram[hdr + 0x13];
    const int w = rd16(ram, hdr + 0x14), h = rd16(ram, hdr + 0x16);
    const u32 pix = hdr + hs, clut = pix + isz;
    if (w <= 0 || h <= 0 || u64(clut) + 4ull * colours > ram.size())
        return false;
    out.w = w, out.h = h;
    out.rgba.assign(size_t(w) * size_t(h) * 4, 0);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const size_t i = size_t(y) * size_t(w) + size_t(x);
            u8* d = out.rgba.data() + i * 4;
            if (type == 3) { // 32-bit direct
                for (int k = 0; k < 4; k++)
                    d[k] = ram[pix + i * 4 + k];
                continue;
            }
            u32 idx = type == 5 ? ram[pix + i] : (ram[pix + i / 2] >> ((i & 1) * 4)) & 0xF;
            if (colours == 256 && !(clut_type & 0x80)) // CSM1 order (tim2.md)
                idx = (idx & ~0x18u) | ((idx & 0x08u) << 1) | ((idx & 0x10u) >> 1);
            if (idx < colours)
                for (int k = 0; k < 4; k++)
                    d[k] = ram[clut + idx * 4 + k];
        }
    return true;
}

// A sum of the picture's header, pixels and palette.
static u64 picture_sum(std::span<const u8> ram, u32 hdr) {
    if (hdr == 0 || u64(hdr) + 0x30 > ram.size())
        return 0;
    const u64 n = std::min<u64>(u64(rd16(ram, hdr + 0xC)) + rd32(ram, hdr + 8) + 4ull * rd16(ram, hdr + 0xE), ram.size() - hdr);
    u64 a = n, b = 0x9E3779B97F4A7C15ull;
    const u8* p = ram.data() + hdr;
    u64 i = 0;
    for (; i + 16 <= n; i += 16) {
        u64 v[2];
        std::memcpy(v, p + i, 16);
        a = (a ^ v[0]) * 0xC2B2AE3D27D4EB4Full, b = (b ^ v[1]) * 0x9FB21C651E98DF25ull;
        a ^= a >> 29, b ^= b >> 31;
    }
    for (; i < n; i++)
        a = (a ^ p[i]) * 0xC2B2AE3D27D4EB4Full;
    return a ^ (b << 1 | b >> 63);
}

const RamPicture& PictureCache::get(std::span<const u8> ram, u32 hdr) {
    Entry& e = entries_[hdr];
    if (e.frame == picture_frame)
        return e.picture;
    const u64 sum = picture_sum(ram, hdr);
    if (e.frame == 0 || sum != e.sum) {
        e.picture = {};
        decode_ram_picture(ram, hdr, e.picture);
        e.sum = sum;
    }
    e.frame = picture_frame;
    return e.picture;
}

HudBlend::HudBlend(u32 flags, u32 alpha_bits, int vr, int vg, int vb) : r(vr), g(vg), b(vb) {
    mode = int(flags & 3);
    fixed = (flags & 4) != 0;
    if (mode == 0)
        av = 0x40;
    else // cvt.w.s(alpha * 128.0 or 64.0), as 0x24F378
        av = ee::to_int(ee::mul(alpha_bits, fixed ? 0x43000000u : 0x42800000u));
}

Canvas::Rule HudBlend::rule() const {
    // Cs alone, over, added, taken away; the factor is As or FIX.
    static constexpr u64 kWays[4] = {0x44, 0x44, 0x48, 0x42};
    return {.blend = mode != 0, .alpha = kWays[mode] | (fixed ? 0x20 | u64(std::clamp(av, 0, 255)) << 32 : 0)};
}

Canvas::Corner HudBlend::corner(double x, double y, double u, double v, double q) const {
    return {.x = int(std::lround(x)), .y = int(std::lround(y)), .u = u, .v = v, .q = q, .rgba = {r, g, b, av}};
}

void HudBlend::apply(u32& dst, const u8* t) const {
    const int cs[3] = {clamp8(t[0] * r >> 7), clamp8(t[1] * g >> 7), clamp8(t[2] * b >> 7)};
    int cd[3] = {int(dst & 0xFF), int((dst >> 8) & 0xFF), int((dst >> 16) & 0xFF)};
    const int as = std::clamp(t[3] * av >> 7, 0, 255);
    const int c = fixed ? av : as;
    for (int k = 0; k < 3; k++) {
        int o;
        switch (mode) {
        case 0: o = cs[k]; break;
        case 1: o = ((cs[k] - cd[k]) * c >> 7) + cd[k]; break;
        case 2: o = (cs[k] * c >> 7) + cd[k]; break;
        default: o = ((0 - cs[k]) * c >> 7) + cd[k]; break;
        }
        cd[k] = clamp8(o);
    }
    dst = 0xFF000000u | u32(cd[0]) | (u32(cd[1]) << 8) | (u32(cd[2]) << 16);
}

const RamPicture& HudLists::picture(std::span<const u8> ram, u32 hdr) { return cache_.get(ram, hdr); }

bool HudLists::has_bars(std::span<const u8> ram) {
    const u32 list = table(ram, 0x49), n = std::min(rd32(ram, kSpriteCount), 64u);
    for (u32 i = 0; i < n && rd32(ram, 0x357AFC) == 2; i++)
        if (rd32(ram, list + 0x28 * i) == 1)
            return true;
    return false;
}

void HudLists::reset(std::span<u8> ram) {
    for (const u32 at : {kFillGuard, kSpriteCount, kQuadCount, kPlateCount})
        wr32(ram, at, 0);
}

void HudLists::draw_and_reset(std::span<u8> ram, const Canvas& cv) {
    wr32(ram, kFillGuard, 0);
    // 0x24F0B0: the pictures are uploaded (u32 0x357AFC == 2); otherwise the lists are dropped.
    if (rd32(ram, 0x357AFC) == 2) {
        const u32 pics = table(ram, 0x47), plates = table(ram, 0x48);
        auto pic_of = [&](u32 hdr) -> const RamPicture& { return picture(ram, hdr); };
        auto draw28 = [&](u32 list, u32 count_at, u32 tab, bool cells) {
            sprites28(ram, table(ram, list), s32(rd32(ram, count_at)), tab, cv, pic_of, cells);
        };
        draw28(0x49, kSpriteCount, pics, true);
        wr32(ram, kSpriteCount, 0);
        // 0x250048: the quads, a 4-vertex strip with their own corners, UVs and colour.
        const u32 qb = table(ram, 0x4B);
        const s32 nq = s32(rd32(ram, kQuadCount));
        for (s32 i = 0; i < nq; i++) {
            const u32 q = qb + 0xA0 * u32(i);
            const RamPicture& p = picture(ram, rd32(ram, pics + 0x20 * rd32(ram, q) + 0x18));
            const HudBlend bl(rd32(ram, q + 4), rd32(ram, q + 0x94), ram[q + 0x90], ram[q + 0x91], ram[q + 0x92]);
            const u32 flags = rd32(ram, q + 4);
            int X[4], Y[4], U[4], V[4];
            for (int k = 0; k < 4; k++) {
                X[k] = s32(rd32(ram, q + 0x10 + 0x10 * u32(k)));
                Y[k] = s32(rd32(ram, q + 0x14 + 0x10 * u32(k)));
                // Mirror U takes the u of the vertex beside (0<->1, 2<->3), mirror V the one
                // above (0<->2, 1<->3), as 0x250048 loads them.
                const u32 ku = (flags & 8) ? u32(k ^ 1) : u32(k), kv = (flags & 0x10) ? u32(k ^ 2) : u32(k);
                U[k] = s32(rd32(ram, q + 0x50 + 8 * ku));
                V[k] = s32(rd32(ram, q + 0x54 + 8 * kv));
            }
            Canvas to = cv;
            if (cv.bars && Y[0] < Canvas::kBarsLow * 16)
                to.way = cv.way_at((*std::min_element(X, X + 4) + *std::max_element(X, X + 4)) / 32.0);
            triangle(to, p, X, Y, U, V, bl);
            triangle(to, p, X + 1, Y + 1, U + 1, V + 1, bl);
        }
        wr32(ram, kQuadCount, 0);
        draw28(0x4A, kPlateCount, plates, false);
    } else {
        wr32(ram, kSpriteCount, 0);
        wr32(ram, kQuadCount, 0);
    }
    wr32(ram, kPlateCount, 0);
    (void)kOffX, (void)kOffY;
}

} // namespace t4r

namespace t4r {

const RamPicture& FrontLists::picture(std::span<const u8> ram, u32 hdr) { return cache_.get(ram, hdr); }

namespace {

// The fighters' cards wait just beside the console's picture (the VS screen), or go no further (the select): a wide one shows them there. In it they are as far
// beside the wide one, and the further in they are the less of that is left.
Canvas card_place(const Canvas& cv, const CardPlaces& cards, double centre) {
    Canvas to = cv;
    if (cards.out && cv.narrow != 1) {
        const double away = centre - 320, t = std::clamp((std::abs(away) - cards.in) / (cards.out - cards.in), 0.0, 1.0);
        const float aside = 320 * (1 - cv.narrow);
        to.way = {cv.narrow, aside + float(std::copysign(aside * t * t, away))};
    }
    return to;
}

} // namespace

// 0x250438: a 4-vertex strip; corner k at +0x10 + 0x10k (x, y u16 in 1/16 px with the 2048
// offset, z, w as an integer, 0 meaning 1); (u, v) floats at +0x70 + 8k in texture units of the
// TEX0 size; colour +0x90..0x92; alpha scale +0x94; flags +4 (blend bits 0-1, bit 5 bilinear).
void FrontLists::quads(std::span<u8> ram, u32 list, u32 count_at, u32 tab, const Canvas& cv, CardPlaces cards) {
    const u32 base = table(ram, list);
    const s32 n = s32(rd32(ram, count_at));
    for (s32 i = 0; i < n; i++) {
        const u32 q = base + 0xA0 * u32(i);
        const u32 hdr = rd32(ram, tab + 0x20 * rd32(ram, q) + 0x18);
        const RamPicture& p = picture(ram, hdr);
        if (p.w == 0)
            continue;
        const u64 tex0 = u64(rd32(ram, hdr + 0x18)) | (u64(rd32(ram, hdr + 0x1C)) << 32);
        const double TW = double(1u << ((tex0 >> 26) & 15)), TH = double(1u << ((tex0 >> 30) & 15));
        const u32 flags = rd32(ram, q + 4);
        const HudBlend bl(flags, rd32(ram, q + 0x94), ram[q + 0x90], ram[q + 0x91], ram[q + 0x92]);
        double X[4], Y[4], S[4], T[4], Q[4];
        for (u32 k = 0; k < 4; k++) {
            const u32 c = q + 0x10 + 0x10 * k;
            X[k] = rd16(ram, c) / 16.0 - 1728.0;
            Y[k] = rd16(ram, c + 4) / 16.0 - 1824.0;
            double wk = double(s32(rd32(ram, c + 0xC)));
            if (wk == 0)
                wk = 1;
            Q[k] = 1.0 / wk;
            S[k] = f32(ram, q + 0x70 + 8 * k) * TW / wk;
            T[k] = f32(ram, q + 0x74 + 8 * k) * TH / wk;
        }
        const bool smooth = (flags & 0x20) != 0;
        const Canvas to = card_place(cv, cards, (*std::min_element(X, X + 4) + *std::max_element(X, X + 4)) / 2);
        triangle_stq(to, p, X, Y, S, T, Q, smooth, bl);
        triangle_stq(to, p, X + 1, Y + 1, S + 1, T + 1, Q + 1, smooth, bl);
    }
    wr32(ram, count_at, 0);
}

void FrontLists::sprites(std::span<u8> ram, u32 list, u32 count_at, u32 tab, const Canvas& cv) {
    auto pic_of = [&](u32 hdr) -> const RamPicture& { return picture(ram, hdr); };
    sprites28(ram, table(ram, list), s32(rd32(ram, count_at)), table(ram, tab), cv, pic_of, false);
    wr32(ram, count_at, 0);
}

void FrontLists::draw_and_reset(std::span<u8> ram, const Canvas& cv) {
    static constexpr u32 kCounts[7] = {0x3568B8, 0x3568C4, 0x3568C8, 0x3568C0, 0x3568CC, 0x3568D0, 0x3568BC};
    if (rd32(ram, 0x357AFC) != 2) { // 0x24F0B0: not uploaded, the lists are dropped
        for (u32 a : kCounts)
            wr32(ram, a, 0);
        return;
    }
    sprites(ram, 0x7B, 0x3568B8, 0x7A, cv);
    quads(ram, 0x83, 0x3568C4, table(ram, 0x82), cv, {200, 487}); // the cards: their places are at 197
    quads(ram, 0x86, 0x3568C8, table(ram, 0x85), cv);
    quads(ram, 0x7D, 0x3568C0, table(ram, 0x7A), cv);
    quads(ram, 0x80, 0x3568CC, table(ram, 0x7F), cv);
    quads(ram, 0x89, 0x3568D0, table(ram, 0x88), cv);
    sprites(ram, 0x7C, 0x3568BC, 0x7A, cv);
}

// List 0x86, the characters' faces.
void FrontLists::faces(std::span<u8> ram, u32 count_at, const Canvas& cv) {
    const u32 base = table(ram, 0x86), pictures = table(ram, 0x85);
    for (s32 i = 0; i < s32(rd32(ram, count_at)); i++) {
        const u32 r = base + 0x28 * u32(i), pic = rd32(ram, r), flags = rd32(ram, r + 4);
        const RamPicture& p = picture(ram, rd32(ram, pictures + 0x20 * pic + 0x18));
        // 0x24FD40: a face, 48 x 50 pixels of its picture in the entry's colour; the frame 0x1A as 0x24F450.
        const bool frame = pic == 0x1A;
        const int tw = frame ? p.w * 16 : 0x300, th = frame ? p.h * 16 : 800;
        const int hx = int(u32(tw) * rd32(ram, r + 0x14) >> 9), hy = int(u32(th) * rd32(ram, r + 0x18) >> 9);
        int u0 = 0, u1 = tw - 8, v0 = 0, v1 = th - 8;
        if (flags & 8)
            std::swap(u0, u1);
        if (flags & 0x10)
            std::swap(v0, v1);
        const HudBlend bl(flags, rd32(ram, r + 0x1C), frame ? 0x80 : ram[r + 0x22], frame ? 0x80 : ram[r + 0x21],
                          frame ? 0x80 : ram[r + 0x20]);
        const int x = s32(rd32(ram, r + 8)), y = s32(rd32(ram, r + 0xC));
        sprite(cv, p, x - hx, y - hy, x + hx, y + hy, u0, v0, u1, v1, bl);
    }
}

void FrontLists::draw_vs_and_reset(std::span<u8> ram, const Canvas& cv) {
    constexpr u32 kFlat = 0x3568E8, kDeep = 0x3568EC, kPanels = 0x3568F0, kTinted = 0x3568F4;
    if (rd32(ram, 0x357AFC) == 2) { // 0x24F0B0: the pictures are uploaded
        wr32(ram, 0x357920, 0);     // the step may make the next frame
        sprites(ram, 0x68, kDeep, 0x66, cv);
        quads(ram, 0x6D, kPanels, table(ram, 0x6C), cv, {200, 457}); // their places are at 185
        // The two bars are as wide as the picture, on their way in too, and their words go along with them.
        constexpr u32 kBar = 0, kWords = 5; // pictures; the lower bar's words are the next one
        const u32 flat = table(ram, 0x67), n = rd32(ram, kFlat);
        const auto x = [&](u32 r) { return s32(rd32(ram, r + 8)) / 16.0f; };
        for (u32 r = flat; r != flat + 0x28 * n; r += 0x28) {
            Canvas to = cv;
            if (const u32 pic = rd32(ram, r); cv.narrow != 1 && pic == kBar)
                to.way = {1, 0};
            else if (cv.narrow != 1 && (pic == kWords || pic == kWords + 1))
                for (u32 bar = flat; bar != r; bar += 0x28)
                    if (rd32(ram, bar) == kBar && rd32(ram, bar + 0xC) == rd32(ram, r + 0xC))
                        to.way = {cv.narrow, 320 * (1 - cv.narrow) + (x(bar) - 320) * (1 - cv.narrow)};
            sprites28(ram, r, 1, table(ram, 0x66), to, [&](u32 hdr) -> const RamPicture& { return picture(ram, hdr); }, false);
        }
        faces(ram, kTinted, cv);
    }
    for (u32 at : {kFlat, kDeep, kPanels, kTinted})
        wr32(ram, at, 0);
}

void FrontLists::draw_title_and_reset(std::span<u8> ram, const Canvas& cv) {
    if (rd32(ram, 0x357AFC) == 2) { // 0x24F0B0: the pictures are uploaded
        auto pic_of = [&](u32 hdr) -> const RamPicture& { return picture(ram, hdr); };
        sprites28(ram, table(ram, 0x76), s32(rd32(ram, 0x35689C)), table(ram, 0x75), cv, pic_of, false);
    } else {
        wr32(ram, 0x3568A0, 0);
    }
    wr32(ram, 0x35689C, 0);
}

void FrontLists::draw_ending_and_reset(std::span<u8> ram, const Canvas& cv) {
    if (const s32 n = s32(rd32(ram, 0x356978)); n > 0 && rd32(ram, 0x357AFC) == 2) {
        auto pic_of = [&](u32 hdr) -> const RamPicture& { return picture(ram, hdr); };
        sprites28(ram, table(ram, 0x94), n, table(ram, 0x93), cv, pic_of, false);
    }
    wr32(ram, 0x356978, 0);
}

namespace {

// 0x1FB478: a strip of four corners in two colours, added to the picture.
void shade_strip(const Canvas& cv, int top, const int (&X)[4], const int (&Y)[4], const u8* color, u32 light, int alpha) {
    if (cv.painter()) {
        const auto at = [&](int n) {
            Canvas::Corner c{.x = X[n], .y = Y[n]};
            for (int k = 0; k < 3; k++)
                c.rgba[k] = light >> n & 1 ? 255 : int(color[k]);
            c.rgba[3] = alpha;
            return c;
        };
        const gs::DrawState s = cv.state(nullptr, {.blend = true, .alpha = 0x48, .y0 = top});
        cv.triangle(s, at(0), at(1), at(2), false), cv.triangle(s, at(1), at(2), at(3), false);
        return;
    }
    u32* const px = cv.px;
    const int w = cv.w, h = cv.h;
    for (int t = 0; t < 2; t++) {
        const int a = t, b = t + 1, c = t + 2;
        const double area = double(X[b] - X[a]) * (Y[c] - Y[a]) - double(X[c] - X[a]) * (Y[b] - Y[a]);
        if (area == 0)
            continue;
        const auto [x0, x1] = std::minmax({X[a], X[b], X[c]});
        const auto [y0, y1] = std::minmax({Y[a], Y[b], Y[c]});
        for (int y = std::max(top, (y0 + 15) >> 4); y < std::min(h, (y1 + 15) >> 4); y++)
            for (int x = std::max(0, (x0 + 15) >> 4); x < std::min(w, (x1 + 15) >> 4); x++) {
                const double px16 = x * 16, py16 = y * 16;
                const double wb = ((px16 - X[a]) * (Y[c] - Y[a]) - (X[c] - X[a]) * (py16 - Y[a])) / area;
                const double wc = ((X[b] - X[a]) * (py16 - Y[a]) - (px16 - X[a]) * (Y[b] - Y[a])) / area;
                const double wa = 1 - wb - wc;
                if (wa < 0 || wb < 0 || wc < 0 || (t == 1 && wa == 0)) // the shared edge once
                    continue;
                u32& d = px[y * w + x];
                u32 v = 0xFF000000;
                for (int k = 0; k < 3; k++) {
                    const auto at = [&](int n) { return light >> n & 1 ? 255 : int(color[k]); };
                    const int s = int(wa * at(a) + wb * at(b) + wc * at(c));
                    v |= u32(std::min(255, int(d >> (8 * k) & 0xFF) + (s * alpha >> 7))) << (8 * k);
                }
                d = v;
            }
    }
}

} // namespace

void FrontLists::draw_records_and_reset(std::span<u8> ram, const Canvas& whole) {
    constexpr u32 kBack = 0x356908, kFront = 0x35690C, kNames = 0x356910, kFaces = 0x356914, kBars = 0x356918;
    constexpr int kHeader = 0x4E; // 0x1FB300 closes the first rows in the Z buffer: the list rolls under the heading
    if (rd32(ram, 0x357AFC) == 2) { // 0x24F0B0: the pictures are uploaded
        wr32(ram, 0x35691C, 0);     // Tekken Force's darkened picture 0x24CCD0 isn't drawn yet
        sprites(ram, 0x8E, kBack, 0x8D, whole);
        const std::vector<u32> heading(whole.px, whole.px + (whole.px ? whole.w * kHeader : 0));
        Canvas cv = whole;
        cv.top = kHeader;
        sprites(ram, 0x8F, kFront, 0x8D, cv);
        faces(ram, kFaces, cv);
        sprites(ram, 0x4A, kNames, 0x48, cv);
        const u32 bars = table(ram, 0x90);
        for (u32 i = 0; i < rd32(ram, kBars); i++) {
            const u32 q = bars + 0xA0 * i;
            int X[4], Y[4];
            for (u32 k = 0; k < 4; k++) {
                X[k] = s32(rd32(ram, q + 0x10 + 0x10 * k));
                Y[k] = s32(rd32(ram, q + 0x14 + 0x10 * k));
            }
            shade_strip(cv, kHeader, X, Y, &ram[q + 0x90], rd32(ram, q + 0x98), int(f32(ram, q + 0x94) * 64));
        }
        std::copy(heading.begin(), heading.end(), whole.px);
    }
    for (u32 at : {kBack, kFront, kNames, kFaces, kBars})
        wr32(ram, at, 0);
}

} // namespace t4r
