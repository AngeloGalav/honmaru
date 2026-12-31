// The 2D layout engine's draw (J8.5), ported from docs/specs/layout2d.md.

#include "fight/layout2d.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <vector>

#include "base/ee_float.h"
#include "fight/draw_list.h"
#include "fight/draw_nodes.h"
#include "fight/draw_pen.h"
#include "fight/frame.h"
#include "fight/vec4.h"

namespace t4r::fight {

namespace {

std::vector<LayoutGsCmd>* g_sink = nullptr;

constexpr u32 kOne = 0x3F800000u, kMinusOne = 0xBF800000u, k256 = 0x43800000u, k255 = 0x437F0000u;
constexpr u32 kFade = 0x357A70, kDivide = 0x357A74;           // §2.3
constexpr u32 kView = 0x1CD7D10, kScale = 0x1CD7D50, kProj = 0x1CD7D60, kProjRows = 0x1CD7DA0;
constexpr u32 kViewProj = 0x1CD7DE0, kViewRows = 0x1CD7E20;
constexpr u32 kM1 = 0x1CD7E60, kM0 = 0x1CD7EA0, kM2 = 0x1CD7EE0;
constexpr u32 kFonts = 0x371000;                            // the fonts' file (text.md §5.2)
constexpr u32 kPalette = 0x3573DC, kSlide = 0x3573D8;         // §3.2

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

bool to_list() { return !g_sink && draw_list_open(); }

void reg(std::span<u8> ram, u8 r, u64 v) {
    if (g_sink)
        g_sink->push_back({.kind = LayoutGsCmd::kReg, .reg = r, .value = v});
    else if (to_list())
        draw_register(ram, r, v);
}

LayoutGsCmd sprite(const s32 rgba[4], const s32 uv0[4], const s32 xyz0[4], const s32 uv1[4], const s32 xyz1[4]) {
    LayoutGsCmd c{.kind = LayoutGsCmd::kSprite};
    for (int k = 0; k < 4; k++)
        c.q[k] = rgba[k], c.q[4 + k] = uv0[k], c.q[8 + k] = xyz0[k], c.q[12 + k] = uv1[k], c.q[16 + k] = xyz1[k];
    return c;
}

// fn @ 0x1D92B0 and 0x1D9410(n, strips): as many a packet as the scratchpad's buffer holds.
void sprites(std::span<u8> ram, std::span<const LayoutGsCmd> all) {
    if (g_sink)
        g_sink->insert(g_sink->end(), all.begin(), all.end());
    if (!to_list())
        return;
    if (draw_models()) {
        std::vector<gs::FlatCorner> c;
        for (const LayoutGsCmd& s : all)
            for (u32 j = 4; j < 20; j += 8)
                c.push_back({s.q[j + 4] & 0xFFFF, s.q[j + 5] & 0xFFFF, u32(s.q[j + 6]) >> 4 & 0xFFFFFF, u32(s.q[0] & 255) | u32(s.q[1] & 255) << 8 | u32(s.q[2] & 255) << 16 | u32(s.q[3] & 255) << 24,
                             float(s.q[j] & 0x3FFF) / 16, float(s.q[j + 1] & 0x3FFF) / 16, 1});
        if (pen_draw(ram, 0x356, c))
            return;
    }
    for (size_t k = 0; k < all.size();) {
        const u32 n = u32(std::min<size_t>(all.size() - k, 101)), qwords = 5 * n + 1;
        Packet p;
        p.w(0x10000000 | qwords, 0, 0x10000000, 0x50000000 | qwords).w(n, 0x51AB4000, 0x43431, 0);
        for (const size_t end = k + n; k < end; k++)
            for (u32 j = 0; j < 20; j += 4)
                p.w(u32(all[k].q[j]), u32(all[k].q[j + 1]), u32(all[k].q[j + 2]), u32(all[k].q[j + 3]));
        p.send(ram);
    }
}

// fn @ 0x1EE850: one rectangle to the GS's memory.
void transfer(Packet& p, u32 data, u32 base, u32 width, u32 format, u32 w, u32 h, u32 x, u32 y, u32 qwords, gs::ModelSink* to = nullptr, ByteSpan ram = {}) {
    if (to)
        to->owner(gs::ModelSink::kFlat), to->image(ram, data, 16 * qwords, base, width, format, w, h, x, y), to->owner(0);
    p.w(0x10000005, 0, 0x10000000, 0x51000005).w(0x8004, 0x10000000, 0xE, 0);
    p.d(u64(base) << 32 | u64(width) << 48 | u64(format) << 56, 0x50).d(u64(x) << 32 | u64(y) << 48, 0x51).d(u64(w) | u64(h) << 32, 0x52).d(0, 0x53);
    for (;; qwords -= 0x7FFF, data += 0x7FFF0) {
        const u32 n = std::min(qwords, 0x7FFFu);
        const bool last = qwords <= 0x7FFF;
        p.w(0x10000001, 0, 0x10000000, 0x51000001).w(n | (last ? 0x8000 : 0), 0x08000000, 0, 0).ref(data, n, 0x10000000, 0x51000000 | n);
        if (last)
            break;
    }
}

// The next primitive: +0x30 plus 16 bytes per UV quad.
u32 next_prim(ByteSpan ram, u32 p) { return p + rd32(ram, p + 4) * 16 + 0x30; }

// The group after g: the first primitive of g walked past its n primitives.
u32 next_group(ByteSpan ram, u32 g) {
    u32 p = rd32(ram, g + 8);
    for (s32 n = s32(rd32(ram, g)); n > 0; n--)
        p = next_prim(ram, p);
    return p;
}

// §2.3: the RAM side of the upload 0x1DCDD0(pic, base). The packets themselves go to the scratchpad and the
// GIF; the picture header gets its VRAM addresses: TBP0, the mip levels' bases in MIPTBP1/2, and the CLUT's
// CBP with CSM cleared and CLD = 1 (0x1EEA78 per level, then 0x1EEC50 when there is a CLUT).
u32 levels_packet(std::span<u8> ram, Packet& p, u32 pic, u32 base, gs::ModelSink* to = nullptr) { // each returns the memory after it
    const u32 levels = ram[pic + 0x11];
    u32 data = pic + rd16(ram, pic + 0xC);
    for (u32 i = 0; i < levels; i++) {
        const u64 tex0 = rd64(ram, pic + 0x18);
        const u32 psm = u32(tex0 >> 20) & 0x3F;
        const u32 w = rd16(ram, pic + 0x14) >> i, h = rd16(ram, pic + 0x16) >> i;
        u32 width = u32(tex0 >> 14) & 0x3F;
        if (i == 0) {
            wr64(ram, pic + 0x18, (tex0 & ~0x3FFFull) | (base & 0x3FFF));
        } else {
            const u32 at = pic + (i < 4 ? 0x30 : 0x38), k = 20 * (i < 4 ? i - 1 : i - 4);
            wr64(ram, at, (rd64(ram, at) & ~(0x3FFFull << k)) | (u64(base) << k));
            width = u32(rd64(ram, at) >> (k + 14)) & 0x3F;
        }
        const u32 bytes = rd32(ram, levels == 1 ? pic + 8 : pic + 0x40 + 4 * i);
        transfer(p, data, base, width, psm, w, h, 0, 0, bytes >> 4, to, ram);
        data += bytes;
        base += obj_swizzle_tail_offset(psm, w, h);
    }
    return base;
}
u32 palette_packet(std::span<u8> ram, Packet& p, u32 pic, u32 base, gs::ModelSink* to = nullptr) {
    if (const u32 size = rd32(ram, pic + 4); size != 0) {
        u64 tex0 = rd64(ram, pic + 0x18);
        tex0 = (tex0 & 0xFFF8001FFFFFFFFFull) | (u64(base & 0x3FFF) << 37);
        wr64(ram, pic + 0x18, (tex0 & 0x1F7FFFFFFFFFFFFFull) | 0x2000000000000000ull);
        const u32 kind = ram[pic + 0x12], bits = ram[pic + 0x13], colours = rd16(ram, pic + 0xE), format = u32(tex0 >> 51) & 0xF;
        const u32 depth = kind & 0x3F, rows = (colours + 15) >> 4;
        u32 from = pic + rd16(ram, pic + 0xC) + rd32(ram, pic + 8);
        if (depth >= 1 && depth <= 3) {
            if (((kind & 0xC0) == 0 && bits == 5) || ((kind & 0xC0) == 0x40 && bits == 4)) {
                transfer(p, from, base, 1, format, 16, rows, 0, 0, size >> 4, to, ram);
            } else if (((kind & 0xC0) == 0 && bits == 4) || ((kind & 0xC0) == 0x80 && (bits == 4 || bits == 5))) {
                static constexpr u32 kBytes[4] = {0, 0x20, 0x30, 0x40}; // sixteen colours
                for (u32 i = 0; i < rows; i++, from += kBytes[depth])
                    transfer(p, from, base, 1, format, 8, 2, 8 * (i & 1), i & ~1u, (size >> 4) / (colours >> 4), to, ram);
            }
        }
        base += obj_swizzle_tail_offset(format, 16, rows);
    }
    return base;
}
u32 picture_packet(std::span<u8> ram, Packet& p, u32 pic, u32 base, gs::ModelSink* to = nullptr) {
    base = palette_packet(ram, p, pic, levels_packet(ram, p, pic, base, to), to);
    p.w(0x10000002, 0, 0x10000000, 0x50000002).w(0x8001, 0x10000000, 0xE, 0).d(0, 0x3F);
    return base;
}
void upload_picture(std::span<u8> ram, u32 pic, u32 base) {
    Packet p;
    picture_packet(ram, p, pic, base, to_list() ? draw_models() : nullptr);
    if (to_list())
        p.send(ram);
}

// §2.4.
void set_registers(std::span<u8> ram, u32 state, u32 pic) {
    const u64 tex1 = rd64(ram, pic + 0x20);
    reg(ram, 0x48, rd32(ram, state + 0x14) ? rd64(ram, state + 0x18) : 0x5180Bull);
    u64 alpha = 0x2A;
    if (rd32(ram, state)) {
        static constexpr u64 kModes[8] = {0x44, 0x48, 0x42, 0x89, 0x54, 0x58, 0x52, 0x98};
        const u32 mode = rd32(ram, state + 4);
        alpha = mode < 8 ? kModes[mode] : mode == 8 ? rd64(ram, state + 8) : 0x44;
    }
    reg(ram, 0x43, alpha);
    reg(ram, 0x09, 0);
    reg(ram, 0x07, rd64(ram, pic + 0x18));
    reg(ram, 0x15, rd32(ram, state + 0x10) ? tex1 | 0x60 : tex1);
}

// §2.5 step 2 (0x235A50): one corner and its UV quad.
u32 corner(ByteSpan ram, const vec::Mat& m, bool divide, u32 prim, u32 t, s32 xyz[4], s32 uv[4]) {
    vec::V4 v = vec::vec_mat(m, vec::load(ram, (prim + 0x10) & ~15u));
    const u32 q = ee::div(kOne, v.v[3]);
    if (divide)
        v.v[0] = ee::mul(v.v[0], q), v.v[1] = ee::mul(v.v[1], q);
    v.v[2] = ee::mul(v.v[2], q);
    for (int k = 0; k < 4; k++)
        xyz[k] = ee::to_fixed(v.v[k], 4);
    xyz[3] = 0;
    if (!divide)
        xyz[0] -= 8, xyz[1] -= 8;
    const u32 at = (prim + 0x30 + 16 * t) & ~15u;
    for (int k = 0; k < 4; k++)
        uv[k] = s32(rd32(ram, at + 4 * k));
    return q;
}

vec::V4 primitive_colour(ByteSpan ram, u32 p) {
    vec::V4 c = vec::scale4(vec::load(ram, (p + 0x20) & ~15u), k256);
    c.v[3] = ee::mul(c.v[3], rd32(ram, kFade));
    for (u32& x : c.v)
        x = u32(ee::to_fixed(ee::max(ee::min(x, k255), 0), 0));
    return c;
}

// §2.6: 0x1D92B0's range test.
bool in_range(const s32 c[4]) {
    return u32(c[2]) <= 0xFFFF0u && c[0] >= 0 && c[0] <= 0xFFFF && c[1] >= 0 && c[1] <= 0xFFFF;
}

// §2.5: the sprite path for texture t of the group whose first primitive is p.
void draw_sprite(std::span<u8> ram, const vec::Mat& m, bool divide, u32 p, u32 t) {
    const ByteSpan r(ram);
    const vec::V4 colour = primitive_colour(r, p);
    s32 rgba[4];
    for (int k = 0; k < 4; k++)
        rgba[k] = s32(colour.v[k]);
    s32 xyz[2][4], uv[2][4];
    corner(r, m, divide, p, t, xyz[0], uv[0]);
    corner(r, m, divide, next_prim(r, p), t, xyz[1], uv[1]);
    const s32 dx = s32(u32(xyz[1][0]) - u32(xyz[0][0]));
    if (std::abs(dx) < 0x400) {
        if (in_range(xyz[0]) && in_range(xyz[1])) {
            const LayoutGsCmd one = sprite(rgba, uv[0], xyz[0], uv[1], xyz[1]);
            sprites(ram, {&one, 1});
        }
        return;
    }
    const int a = dx < 0 ? 1 : 0, b = 1 - a; // a: the left corner
    s32 width = dx < 0 ? -dx : dx;
    const s32 step = s32((u32(uv[b][0]) - u32(uv[a][0])) * 0x400u) / width;
    s32 x = xyz[a][0], u = uv[a][0];
    s32 uv0[4], xyz0[4], uv1[4], xyz1[4];
    for (int k = 0; k < 4; k++)
        uv0[k] = uv[a][k], xyz0[k] = xyz[a][k], uv1[k] = uv[b][k], xyz1[k] = xyz[b][k];
    std::vector<LayoutGsCmd> strips;
    for (; width > 0x400; width -= 0x400) {
        uv0[0] = u, xyz0[0] = x;
        u += step, x += 0x400;
        uv1[0] = u, xyz1[0] = x;
        strips.push_back(sprite(rgba, uv0, xyz0, uv1, xyz1));
    }
    uv0[0] = u, xyz0[0] = x;
    strips.push_back(sprite(rgba, uv0, xyz0, uv[b], xyz[b]));
    sprites(ram, strips);
}

// Types 3 to 10 (0x235B20 to 0x235E80): triangles (3, 4, 7, 8) and four corners, a colour each (the even types), a picture
// from 7 on with float coordinates.
void draw_corners(std::span<u8> ram, const vec::Mat& m, bool divide, u32 type, u32 p, u32 t) {
    const bool four = type == 5 || type == 6 || type >= 9, smooth = type % 2 == 0;
    vec::V4 place[4], colour[4], st[4];
    if (!smooth)
        colour[0] = primitive_colour(ram, p);
    for (u32 k = 0; k < (four ? 4u : 3u); k++, p = next_prim(ram, p)) {
        const u32 to = k < 2 || !four ? k : 5 - k; // around, so the last two swap in the strip
        s32 xyz[4], uv[4];
        const u32 q = corner(ram, m, divide, p, t, xyz, uv);
        for (u32 j = 0; j < 4; j++)
            place[to].v[j] = u32(xyz[j]), st[to].v[j] = ee::mul(u32(uv[j]), q);
        if (smooth)
            colour[to] = primitive_colour(ram, p);
    }
    if (g_sink) {
        LayoutGsCmd c{.kind = LayoutGsCmd::kShape, .corners = u8(four ? 4 : 3), .smooth = smooth, .textured = type >= 7};
        c.shape.resize(c.corners);
        for (u32 k = 0; k < c.corners; k++)
            for (u32 j = 0; j < 4; j++)
                c.shape[k][j] = s32(colour[smooth ? k : 0].v[j]), c.shape[k][4 + j] = s32(st[k].v[j]), c.shape[k][8 + j] = s32(place[k].v[j]);
        g_sink->push_back(std::move(c));
    } else
        draw_polygon(ram, four ? 4 : 3, smooth, place, colour, type >= 7 ? st : nullptr);
}

} // namespace

void layout_set_sink(std::vector<LayoutGsCmd>* sink) { g_sink = sink; }

void layout_register(std::span<u8> ram, u8 r, u64 value) { reg(ram, r, value); }

void draw_picture(std::span<u8> ram, u32 picture, u32 base) { upload_picture(ram, picture, base); }

void picture_describe(std::span<u8> ram, u32 pic, u32 tcc, u32 a2, u32 a3) {
    const u64 tex0 = obj_pack_descriptor(ByteSpan(ram), pic, 0, tcc, 0, 0, 0, 1), tex1 = obj_flag_pack_11(ByteSpan(ram), pic, 1, a2, a3, 0, 0, 0);
    wr64(ram, pic + 0x18, tex0);
    wr64(ram, pic + 0x20, tex1);
    obj_pair_set_if_11_ge2(ram, pic, 0, 0, 3);
}

void picture_to_memory(std::span<u8> ram, u32 pic, u32 pixels, u32 palette, u32 what) {
    Packet p; // not sent: the text printer has the fonts from the disc
    if (what & 1)
        levels_packet(ram, p, pic, pixels);
    if (what & 2)
        palette_packet(ram, p, pic, palette);
}

void fonts_to_memory(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const auto picture = [&](u32 block) {
        const u32 pic = out(0x1EE2D0, {out(0x1EE2C8, {out(0x257D48, {block, kFonts})}), 0});
        out(0x1DCE98, {pic, 1, 1, 1});
        return pic;
    };
    const u32 small = picture(1), pixels = out(0x2142D0, {3}), palette = out(0x2142D0, {4});
    if (pixels >= 0x4000 || palette >= 0x4000)
        return;
    out(0x1DCF38, {small, pixels, palette, 3});
    wr64(ram, 0x3578E0, rd64(ram, small + 0x18));
    wr16(ram, 0x356888, 1);
    const u32 first = out(0x2142D0, {4}) + 1;
    for (u32 i = 0; i < 25; i++) { // the large fonts' palettes, one after the other
        out(0x1DCF38, {picture(i + 2), 0, first + i, 2});
        wr32(ram, 0x3926C8 + 4 * i, first + i);
    }
}

void fonts_step(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (rd16(ram, 0x356888) == 0)
        out(0x1EF140, {});
    const u32 pic = out(0x1EE2D0, {out(0x1EE2C8, {out(0x257D48, {0, kFonts})}), 0});
    out(0x1DCE98, {pic, 1, 1, 1});
    if (const u32 pixels = out(0x2142D0, {10}); pixels < 0x4000)
        out(0x1DCF38, {pic, pixels, 0, 1});
}

void pad_icons_packets(std::span<u8> ram, u32 base) {
    if (rd32(ram, 0x356264) == 0)
        return;
    for (u32 set = 0x36B550; set < 0x36B550 + 5 * 0x230; set += 0x230) {
        Packet p;
        base = picture_packet(ram, p, rd32(ram, set + 0x20C), base);
        for (u32 k = 0; k < 4 * p.qwords(); k++)
            wr32(ram, set + 4 * k, p[k]);
        wr32(ram, set + 0x200, p.qwords());
    }
    wr32(ram, 0x356268, 1);
}

void layout_flat(std::span<u8> ram, u32 a, u32 b, u32 colour) {
    for (u32 p : {a, b})
        if (rd32(ram, p + 8) > 0xFFFF0 || rd32(ram, p) > 0xFFFF || rd32(ram, p + 4) > 0xFFFF)
            return;
    if (to_list()) {
        const auto at = [&](u32 p) {
            const auto part = [&](u32 k) { return rd32(ram, colour + 4 * k) & 255; };
            return gs::FlatCorner{s32(rd32(ram, p)), s32(rd32(ram, p + 4)), rd32(ram, p + 8) >> 4 & 0xFFFFFF, part(0) | part(1) << 8 | part(2) << 16 | part(3) << 24};
        };
        if (const gs::FlatCorner c[2] = {at(a), at(b)}; pen_draw(ram, 0x346, c))
            return;
        Packet p;
        p.w(0x10000004, 0, 0x10000000, 0x50000004).w(1, 0x31A34000, 0x441, 0).ram(ram, colour, 1).ram(ram, a, 1).ram(ram, b, 1).send(ram);
        return;
    }
    if (!g_sink)
        return;
    LayoutGsCmd c{.kind = LayoutGsCmd::kFlat};
    for (u32 k = 0; k < 4; k++) {
        c.q[k] = s32(rd32(ram, colour + 4 * k));
        c.q[8 + k] = s32(rd32(ram, a + 4 * k));
        c.q[16 + k] = s32(rd32(ram, b + 4 * k));
    }
    g_sink->push_back(c);
}

void layout_proj_rows(std::span<u8> ram, u32 dst, u32 proj) {
    dst &= ~15u, proj &= ~15u;
    for (u32 k = 0; k < 8; k++)
        wr32(ram, dst + 4 * k, 0);
    wr32(ram, dst + 0x14, kOne);
    wr32(ram, dst, kOne);
    wr64(ram, dst + 0x20, 0);
    wr64(ram, dst + 0x30, rd64(ram, proj + 0x20));
    wr64(ram, dst + 0x28, rd64(ram, proj + 0x28));
    wr64(ram, dst + 0x38, rd64(ram, proj + 0x38));
}

void mat_row3_through(std::span<u8> ram, u32 dst, u32 m, u32 a) {
    const ByteSpan r(ram);
    const vec::V4 row3 = vec::vec_mat(vec::load_m(r, m & ~15u), vec::load(r, (a + 0x30) & ~15u));
    const vec::Mat src = vec::load_m(r, a & ~15u);
    vec::store(ram, (dst + 0x00) & ~15u, src[0]);
    vec::store(ram, (dst + 0x10) & ~15u, src[1]);
    vec::store(ram, (dst + 0x30) & ~15u, row3);
    vec::store(ram, (dst + 0x20) & ~15u, src[2]);
}

void mat_scale_rows3(std::span<u8> ram, u32 dst, u32 m, u32 s) {
    const ByteSpan r(ram);
    const vec::V4 sv = vec::load(r, s & ~15u);
    vec::Mat a = vec::load_m(r, m & ~15u);
    for (u32 i = 0; i < 3; i++)
        a[i] = vec::scale4(a[i], sv.v[i]);
    vec::store_m(ram, dst & ~15u, a);
}

void layout_camera(std::span<u8> ram, u32 view, u32 proj, StepCall call) {
    for (u32 k = 0; k < 16; k++)
        wr32(ram, kView + 4 * k, rd32(ram, view + 4 * k));
    const u32 s = vec::lt(rd32(ram, kView + 0x14), 0) ? kMinusOne : kOne;
    wr32(ram, kScale + 4, s);
    wr32(ram, kScale + 0xC, kOne);
    wr32(ram, kScale, kOne);
    for (u32 k = 0; k < 16; k++)
        wr32(ram, kProj + 4 * k, rd32(ram, proj + 4 * k));
    wr32(ram, kScale + 8, s);
    layout_proj_rows(ram, kProjRows, kProj);
    const Out c{ram, call};
    c(0x1D57C0, {kViewProj, kProj, kView});
    c(0x1D57C0, {kViewRows, kProjRows, kView});
}

void layout_object_matrices(std::span<u8> ram, u32 world, StepCall call) {
    const Out c{ram, call};
    c(0x1D57C0, {kM1, kViewProj, world});
    c(0x1D57C0, {kM0, kViewRows, world});
    mat_row3_through(ram, kM2, kView, world);
    mat_scale_rows3(ram, kM2, kM2, kScale);
    c(0x1D57C0, {kM2, kProj, kM2});
}

bool layout_draw(std::span<u8> ram, u32 obj, u32 world, u32 fade, StepCall call) {
    const ByteSpan r(ram);
    const u32 type = rd32(r, obj), proj = rd32(r, obj + 0x58);
    const s32 groups = s32(rd32(r, obj + 0xC));
    if (groups > 0 && proj > 2)
        return false;
    layout_object_matrices(ram, world, call);
    wr32(ram, kFade, fade);
    if (proj > 2)
        return true;
    static constexpr u32 kMats[3] = {kM0, kM1, kM2};
    const vec::Mat m = vec::load_m(r, kMats[proj]);
    const bool divide = proj != 0;
    wr32(ram, kDivide, divide ? 1u : 0u);
    u32 g = obj + 0x60;
    for (s32 n = groups; n > 0; n--) {
        const u32 textures = rd32(r, g + 0xC), list = rd32(r, g + 4), first = rd32(r, g + 8);
        for (u32 t = 0; t < textures; t++) {
            const u32 state = rd32(r, list + 16 * t + 8), pic = rd32(r, list + 16 * t + 0xC);
            upload_picture(ram, pic, Out{ram, call}(0x2142D0, {10}));
            if (g_sink)
                g_sink->push_back({.kind = LayoutGsCmd::kPicture, .value = pic});
            set_registers(ram, state, pic);
            if (type >= 3 && type <= 10) {
                if (g_sink || to_list())
                    draw_corners(ram, m, divide, type, first, t);
            }
            else if (type != 1 && type != 2)
                draw_sprite(ram, m, divide, first, t);
            if (to_list())
                draw_flush(ram);
        }
        g = next_group(r, g);
    }
    return true;
}

void layout_draw_visible(std::span<u8> ram, u32 obj, StepCall call) {
    if (rd16(ram, obj + 0x52) != 0)
        Out{ram, call}(0x236018, {obj, obj + 0x10}, {rd32(ram, obj + 0x5C)});
}

void layout_draw_list(std::span<u8> ram, u32 list, StepCall call) {
    for (s32 i = 0, n = s32(rd32(ram, list + 0x28)); i < n; i++)
        layout_draw_visible(ram, rd32(ram, list + 0x30 + 4 * u32(i)), call);
}

void layout_set_fade(std::span<u8> ram, u32 list, u32 fade) {
    for (s32 i = 0, n = s32(rd32(ram, list + 0x28)); i < n; i++)
        wr32(ram, rd32(ram, list + 0x30 + 4 * u32(i)) + 0x5C, fade);
}

void layout_set_rgb(std::span<u8> ram, u32 obj, u32 rgb) {
    u32 g = obj + 0x60;
    for (s32 n = s32(rd32(ram, obj + 0xC)); n > 0; n--) {
        u32 p = rd32(ram, g + 8);
        for (s32 k = s32(rd32(ram, g)); k > 0; k--) {
            wr64(ram, p + 0x20, rd64(ram, rgb));
            wr32(ram, p + 0x28, rd32(ram, rgb + 8));
            p = next_prim(ram, p);
        }
        g = next_group(ram, g);
    }
}

void layout_set_colour(std::span<u8> ram, u32 obj, u32 rgba) {
    const vec::V4 c = vec::load(ByteSpan(ram), rgba & ~15u);
    u32 g = obj + 0x60;
    for (s32 n = s32(rd32(ram, obj + 0xC)); n > 0; n--) {
        u32 p = rd32(ram, g + 8);
        for (s32 k = s32(rd32(ram, g)); k > 0; k--) {
            vec::store(ram, (p + 0x20) & ~15u, c);
            p = next_prim(ram, p);
        }
        g = next_group(ram, g);
    }
}

u32 layout_find(std::span<u8> ram, u32 list, u32 id) {
    for (s32 i = 0, n = s32(rd32(ram, list + 0x28)); i < n; i++) {
        const u32 o = rd32(ram, list + 0x30 + 4 * u32(i));
        if (o != 0 && rd32(ram, o + 0x54) == id)
            return o;
    }
    return rd32(ram, list + 0x30);
}

void layout_draw_id(std::span<u8> ram, u32 list, u32 id, StepCall call) {
    const u32 o = Out{ram, call}(0x27FBC0, {list, id});
    if (o != 0)
        Out{ram, call}(0x236EB8, {o});
}

void menu_palette(std::span<u8> ram, StepCall call) {
    const Out c{ram, call};
    auto by_byte = [&] {
        static constexpr u32 kByByte[10] = {1, 1, 0, 2, 3, 1, 4, 5, 6, 7};
        const u32 b = rd32(ram, 0x2A8BF8);
        return b < 10 ? kByByte[b] : 1u;
    };
    const u32 mode = c(0x1978A0, {});
    u32 i;
    switch (mode) {
    case 2: i = c(0x197A28, {}) == 8 ? 7 : 0; break;
    case 3: i = 8; break;
    case 11: i = 7; break;
    case 13: i = 0; break;
    default: i = by_byte(); break;
    }
    if (i == rd32(ram, kPalette))
        return;
    const u32 entry = 0x329C70 + 0x30 * i;
    for (s32 k = 0, n = s32(rd32(ram, kFrameList + 0x28)); k < n; k++)
        c(0x236980, {rd32(ram, kFrameList + 0x30 + 4 * u32(k)), entry + 0x10});
    c(0x236980, {c(0x2358F8, {kPanelList, 3}), entry});
    wr32(ram, kPalette, i);
}

void menu_frame(std::span<u8> ram, u32 fade, StepCall call) {
    const Out c{ram, call};
    c(0x24CA18, {});
    c(0x235968, {kFrameList}, {fade});
    c(0x235610, {c(0x248160, {}), c(0x248170, {})});
    c(0x2359A0, {kFrameList});
}

u32 menu_panels(std::span<u8> ram, u32 a, u32 b, u32 fade, u32 sp, StepCall call) {
    const Out c{ram, call};
    const u32 k = ee::div(ee::from_int(s32(rd32(ram, kSlide))), 0x40C00000u); // n / 6
    const u32 keep = ee::sub(kOne, k);
    c(0x235610, {c(0x248160, {}), c(0x248170, {})});
    c(0x24CA18, {});
    for (s32 i = 0, n = s32(rd32(ram, kPanelList + 0x28)); i < n; i++) {
        const u32 o = rd32(ram, kPanelList + 0x30 + 4 * u32(i));
        if (rd32(ram, o + 0x54) == 6) {
            if (rd32(ram, kSlide) == 0)
                c(0x236808, {o}, {fade});
            continue;
        }
        c(0x1D5990, {sp, o + 0x10});
        wr32(ram, sp + 0x14, ee::mul(rd32(ram, sp + 0x14), keep));
        c(0x2367C8, {o, sp}, {fade});
    }
    if (b != 0) {
        c(0x1D5990, {sp, b + 0x10});
        wr32(ram, sp + 0x14, ee::mul(rd32(ram, sp + 0x14), keep));
        c(0x2367C8, {b, sp}, {fade});
    }
    if (a != 0) {
        c(0x1D5990, {sp, a + 0x10});
        const u32 x = ee::mul(rd32(ram, sp + 0x30), keep);
        wr32(ram, sp + 0x30, ee::add(ee::mul(k, 0xC34C0000u), x)); // k·(−204) + x·(1 − k)
        c(0x2367C8, {a, sp}, {fade});
    }
    const s32 n = s32(rd32(ram, kSlide));
    if (n > 0) {
        wr32(ram, kSlide, u32(n - 1));
        return 0;
    }
    return 1;
}

s32 help_icon_at(std::span<u8> ram, u32 font, u32 which, u32 sp, StepCall call) {
    const Out c{ram, call};
    c(0x248758, {0xE0, sp});
    u32 count[3] = {}, at[3] = {};
    if (ram[sp + 1] != 0)
        for (u32 p = sp;; p++) {
            if (ram[p] == 0xF0)
                for (u32 k = 0; k < 3; k++)
                    if (ram[p + 1] == "ewf"[k])
                        count[k]++, at[k] = p;
            if (ram[p + 2] == 0)
                break;
        }
    if (count[0] != 1 || count[1] != 1 || count[2] != 1)
        return -1;
    const s32 all = s32(c(0x22C2B0, {font, sp}));
    ram[at[which]] = 0;
    return 0x128 - (all >> 1) + s32(c(0x22C2B0, {font, sp}));
}

void fight_windows(std::span<u8> ram, u32 sp, StepCall call) {
    const Out c{ram, call};
    constexpr u32 kWindows = 0x1CE5D20, kHelp = 0x1CE5C60;
    const bool page = rd32(ram, 0x3573AC) != 0;
    u32 settled = 0;
    if (page) {
        c(0x24CB90, {}, {kOne});
        settled = c(0x24CDE8, {rd32(ram, 0x3573A4), rd32(ram, 0x3573A8)}, {kOne});
        wr32(ram, 0x3573AC, 0);
    }
    if (rd32(ram, 0x3573B0) == 0)
        return;
    c(0x235610, {c(0x248160, {}), c(0x248170, {})});
    for (u32 w = kWindows; w < kWindows + 3 * 0x50; w += 0x50) {
        if (rd32(ram, w + 0x44) == 0)
            continue;
        c(0x248180, {0, 0x280, rd32(ram, w + 0x30), rd32(ram, w + 0x34)});
        const s32 rows = s32(rd32(ram, w + 0x1C));
        u32 place = rd32(ram, w + 0x2C);
        for (s32 left = rows; left > 0; left--, place += 16) {
            const u32 t = ee::div(ee::from_int(s32(rd32(ram, w + 0xC))), ee::from_int(s32(rd32(ram, w + 0x20))));
            c(0x1D4ED8, {sp, place - 16, place}, {t}); // the rows scroll
            const bool picked = rows - left == s32(rd32(ram, w + 0x18));
            const bool moving = rd32(ram, w) != rd32(ram, w + 4) || rd32(ram, w + 0xC) != rd32(ram, w + 0x10);
            const u32 list = rd32(ram, w + 0x24) + (picked && !moving ? 0 : 0x40);
            for (s32 k = 0, n = s32(rd32(ram, list + 0x28)); k < n; k++) {
                const u32 o = rd32(ram, list + 0x30 + 4 * u32(k));
                const s32 id = s32(rd32(ram, o + 0x54));
                if ((left == 1 && id >= 400) || (s32(rd32(ram, w + 0x38)) < 0 && id == 300))
                    continue;
                c(0x1D5990, {sp + 0x10, o + 0x10});
                for (u32 b = 0; b < 16; b += 4)
                    wr32(ram, sp + 0x40 + b, rd32(ram, sp + b));
                c(0x2367E8, {o, sp + 0x10});
            }
        }
        c(0x248180, {0, 0x280, 0, 0x1C0});
        wr32(ram, w + 0x44, 0);
    }
    if (!page)
        return;
    if (const u32 list = rd32(ram, 0x3573A0); rd32(ram, list + 0x28) != 0)
        c(0x2359A0, {list});
    if (settled == 0)
        return;
    const u32 text = sp + 0x50, which = rd32(ram, 0x357AE8);
    c(0x248758, {which, text});
    if (which == 0xE1) {
        if (const s32 x = s32(c(0x248818, {6, 1})); x >= 0) {
            wr32(ram, kHelp, u32(x + 0x18));
            wr32(ram, kHelp + 8, c(0x22C2B0, {6, text}));
            wr32(ram, kHelp + 0x10, 0);
        }
    } else {
        wr32(ram, kHelp, 0x18), wr32(ram, kHelp + 0x10, 1), wr32(ram, kHelp + 8, 0x250);
    }
    c(0x234710, {kHelp, text, 6, 7});
}

u32 menu_counters_done(std::span<u8> ram) {
    for (u32 i = 0; i < 11; i++)
        if (s32(rd32(ram, 0x1E37470 + 4 * i)) > 0)
            return 0;
    return 1;
}

u32 text_box_init(std::span<u8> ram, u32 box, const u32* w7) {
    for (u32 i = 0; i < 7; i++)
        wr32(ram, box + 4 * i, w7[i]);
    return box;
}

u32 pads_present(std::span<u8> ram, StepCall call) {
    const Out c{ram, call};
    u32 n = 0;
    for (s32 i = 1; i >= 0; i--)
        n += s32(c(0x221580, {u32(i)})) != -1 ? 1 : 0;
    return n;
}

u32 menu_pulse(std::span<u8> ram, u32 reset, StepCall call) {
    const Out c{ram, call};
    constexpr u32 kValue = 0x357378, kPhase = 0x35737C, kSeen = 0x357380;
    const u32 frame = c(0x22A020, {});
    if (frame != rd32(ram, kSeen)) {
        if (reset != 0) {
            wr32(ram, kPhase, 0);
        } else {
            const u32 p = ee::add(rd32(ram, kPhase), rd32(ram, 0x355A84));
            wr32(ram, kPhase, p);
            if (vec::lt(rd32(ram, 0x355A88), p))
                wr32(ram, kPhase, ee::sub(p, rd32(ram, 0x355A8C)));
        }
        const u32 s = c(0x1D44E8, {}, {rd32(ram, kPhase)});
        wr32(ram, kSeen, frame);
        wr32(ram, kValue, ee::mul(ee::add(s, kOne), 0x3F000000u));
    }
    return rd32(ram, kValue);
}

u32 text_copy_n(std::span<u8> ram, u32 dst, u32 src, u32 n) {
    if (n == 0)
        return dst;
    u32 d = dst;
    u8 ch = rd8(ram, src++);
    bool pair = false;
    while (ch != 0) {
        if (text_lead_table_byte(ram, ch) != 0)
            pair = true;
        for (;;) {
            wr8(ram, d++, ch);
            if (--n == 0)
                return dst;
            ch = rd8(ram, src++);
            if (!pair)
                break;
            pair = false;
        }
    }
    for (; n != 0; n--)
        wr8(ram, d++, 0);
    return dst;
}

u32 menu_text_reveal(std::span<u8> ram, u32 i, u32 buf) {
    const u32 t = 0x1CE50E0 + 12 * i;
    const u32 str = rd32(ram, t);
    const s32 len = s32(rd32(ram, t + 4));
    s32 pos = s32(rd32(ram, t + 8));
    bool more = pos < len;
    for (int k = 0; k < 2; k++)
        if (more) {
            pos += text_lead_table_byte(ram, u32(s32(s8(rd8(ram, str + u32(pos)))))) != 0 ? 2 : 1;
            more = pos < len;
        }
    wr32(ram, t + 8, u32(pos));
    text_copy_n(ram, buf, str, u32(pos));
    wr8(ram, buf + u32(pos), 0);
    return more ? 0 : 1;
}

namespace {

// 0x2349D8: a byte's class in the box layout: 4 ends the text (0 and 5), 1 separates words (3), 2 ends a
// line ('\n'), 3 ends the box (0x17); everything else is 0.
int text_class(u8 b) {
    switch (b) {
    case 0: case 5: return 4;
    case 3: return 1;
    case 10: return 2;
    case 0x17: return 3;
    default: return 0;
    }
}

// A line record, as the original lays them out in its arena (0x98 bytes each).
struct BoxLine {
    s32 x = 0, y = 0, gap = 0, rem = 0, ngaps = 0;
    u32 font = 0;
    std::array<u8, 0x80> text{};
};

struct BoxText {
    std::span<u8> ram;
    const Out& c;
    u32 tmp; // a RAM buffer for the strings the outside measures and prints

    bool lead(u8 b) const { return text_lead_table_byte(ram, u32(s32(s8(b)))) != 0; }
    // 0x22C2B0 on a host string, through the frame's buffer.
    s32 width(u32 font, const u8* s) const {
        u32 k = 0;
        for (; s[k] != 0 && k < 0xFF; k++)
            wr8(ram, tmp + k, s[k]);
        wr8(ram, tmp + k, 0);
        return s32(c(0x22C2B0, {font, tmp}));
    }
    // 0x234A90: one word into out, a lead byte with the byte after it; skips a separator after it.
    const u8* word(const u8* p, u8* out) const {
        bool pair = false;
        for (;;) {
            if (pair) {
                pair = false;
            } else {
                const int k = text_class(*p);
                if (k != 0) {
                    *out = 0;
                    return k == 1 ? p + 1 : p;
                }
                pair = lead(*p);
            }
            *out++ = *p++;
        }
    }
    // 0x22B078: appends s at dst's end, a lead byte with the byte after it.
    void append(u8* dst, const u8* s) const {
        u8* d = dst;
        while (*d != 0)
            d++;
        bool pair = false;
        u8 ch = *s++;
        while (ch != 0) {
            if (lead(ch))
                pair = true;
            for (;;) {
                *d++ = ch;
                ch = *s++;
                if (!pair)
                    break;
                pair = false;
            }
        }
        *d = 0;
    }
    // 0x235488: spreads what is left of the box width over the line's gaps.
    void justify(BoxLine& l, s32 box_w) const {
        const s32 w = width(l.font, l.text.data());
        if (l.ngaps > 0) {
            l.gap = (box_w - w) / l.ngaps;
            l.rem = (box_w - w) - l.gap * l.ngaps;
        }
    }
    // 0x234B20: fills one line with the words that fit in box_w; returns where the next line starts.
    const u8* fill(BoxLine& l, const u8* p, u32 font, s32 box_w) const {
        static const u8 kSpace[] = {' ', 0}, kSep[] = {3, 0};
        l.text[0] = 0;
        l.font = font;
        l.gap = width(font, kSpace);
        l.ngaps = -1;
        s32 acc = 0;
        int k;
        for (;;) {
            k = text_class(*p);
            if (k > 1)
                break;
            if (l.ngaps >= 0)
                append(l.text.data(), kSep);
            u8 w[0x100];
            const u8* q = word(p, w);
            acc += width(font, w);
            if (acc > box_w) {
                if (l.text[0] == 0) { // a first word wider than the box: the line is one space
                    k = text_class(*q);
                    l.text[0] = ' ', l.text[1] = 0;
                    p = q;
                }
                break;
            }
            append(l.text.data(), w);
            l.ngaps++;
            p = q;
        }
        justify(l, box_w);
        return k == 2 ? p + 1 : p;
    }
};

} // namespace

void text_box_print(std::span<u8> ram, u32 box, u32 text, u32 font, u32 colour, u32 sp, StepCall call) {
    const Out c{ram, call};
    const BoxText bt{ram, c, sp + 0x100};
    // The text, read the way the layout reads it (past its end only after a lead byte).
    std::vector<u8> src;
    for (u32 a = text; a < ram.size() && src.size() < 0x1000; a++) {
        src.push_back(ram[a]);
        if (ram[a] == 0 && (src.size() < 2 || !bt.lead(src[src.size() - 2])))
            break;
    }
    src.resize(src.size() + 4, 0);
    // 0x234CA8: the lines, then their places.
    std::vector<BoxLine> lines;
    const u8* p = src.data();
    while (text_class(*p) < 3) {
        lines.emplace_back();
        p = bt.fill(lines.back(), p, font, s32(rd32(ram, box + 8)));
    }
    const u32 lh = rd8(ram, text_font_desc_addr(font) + 7);
    s32 x = s32(rd32(ram, box)), y = s32(rd32(ram, box + 4));
    const s32 bw = s32(rd32(ram, box + 8)), bh = s32(rd32(ram, box + 0xC));
    const s32 ha = s32(rd32(ram, box + 0x10)), va = s32(rd32(ram, box + 0x14));
    const s32 n = s32(lines.size());
    if (ha == 1) {
        x += bw >> 1;
    } else if (ha == 2) {
        x += bw;
    } else if (ha == 3) { // centred as a block, each line justified to the widest
        s32 widest = 0;
        for (const BoxLine& l : lines)
            widest = std::max(widest, bt.width(font, l.text.data()));
        x += (bw - widest) / 2;
        for (BoxLine& l : lines) {
            const s32 d = widest - bt.width(l.font, l.text.data());
            if (l.ngaps > 0)
                l.gap = d / l.ngaps, l.rem = d - (d / l.ngaps) * l.ngaps;
        }
    }
    s32 shown = 0;
    for (const BoxLine& l : lines)
        shown += l.text[0] != 0;
    const s32 tall = s32(lh) * shown;
    s32 step = 0;
    if (va == 1) {
        step = s32(rd32(ram, box + 0x18));
    } else if (va == 0) {
        const s32 room = bh - tall;
        step = n - 1 == 0 ? 0 : room / (n - 1);
        y += (room - step * (n - 1)) >> 1;
    } else if (va == 2) {
        step = s32(rd32(ram, box + 0x18));
        y += ((bh - tall) - step * (n - 1)) >> 1;
    } else if (va == 3) {
        step = s32(rd32(ram, box + 0x18));
        y += (bh - tall) - step * (n - 1);
    }
    for (BoxLine& l : lines) {
        const s32 w = bt.width(font, l.text.data());
        l.x = ha == 1 ? x - (w >> 1) : ha == 2 ? x - w : x;
        l.y = y;
        if (l.text[0] != 0)
            y += s32(lh);
        y += step;
    }
    c(0x22BAF8, {0x357280, font, colour}); // "%F%C"
    // 0x235398: each word at its place, the line's gaps after it.
    const u32 word_buf = sp + 0x10;
    for (BoxLine& l : lines) {
        s32 i = 0;
        const u8* q = l.text.data();
        while (text_class(*q) < 2) {
            i++;
            u8 w[0x100];
            q = bt.word(q, w);
            u32 k = 0;
            for (; w[k] != 0 && k < 0xEF; k++)
                wr8(ram, word_buf + k, w[k]);
            wr8(ram, word_buf + k, 0);
            c(0x22BAF8, {0x3572A8, u32(l.x), u32(l.y), word_buf}); // "%H%V%s"
            s32 adv = s32(c(0x22C2B0, {l.font, word_buf})) + l.gap;
            if (i == l.ngaps)
                adv += l.rem;
            l.x += adv;
        }
    }
}

void menu_preview(std::span<u8> ram, u32 rec, u32 sp, StepCall call) {
    const Out c{ram, call};
    constexpr u32 kHalf = 0x3F000000u, kZ = 0xC3470000u; // 0.5, −199
    const u32 entries = c(0x1E0A60, {sp + 0x20});
    const u32 cursor = c(0x1E0A90, {});
    const s32 n = s32(rd32(ram, sp + 0x20));
    auto w = [&](u32 off) { return rd32(ram, rec + off); };
    auto set = [&](u32 off, u32 v) { wr32(ram, rec + off, v); };
    const bool shown = rd32(ram, entries + 0x1C * cursor + 0x18) == w(8);
    auto cosine = [&](u32 phase) { return c(0x297988, {}, {phase}); };
    // ((cos φ + 1) · 0.5) · (to − from), truncated, + from (states 4 and 6).
    auto slide = [&](u32 off, u32 step) {
        const u32 h = ee::mul(ee::add(cosine(w(0xAC)), kOne), kHalf);
        const s32 from = s32(w(0xA4)), to = s32(w(0xA8));
        const u32 f = ee::mul(h, ee::from_int(to - from));
        set(0xAC, ee::add(w(0xAC), rd32(ram, step)));
        const s32 t = s32(w(4));
        set(4, u32(t - 1));
        set(off, u32(ee::to_int(f) + from));
        if (t > 0)
            return;
        set(off, u32(to));
        if (to != 0) {
            set(0xA0, 0), set(0, 1), set(0x74, 0), set(0x70, 0);
        } else {
            set(0, 2);
        }
    };
    auto start = [&](u32 off, u32 phase, u32 next) {
        set(off, w(0xA4));
        set(0xA0, 1), set(4, 8), set(0xAC, rd32(ram, phase)), set(0, next);
    };
    switch (w(0)) {
    case 0: {
        set(0x20, 0x43280000u), set(0x24, 0xC1400000u), set(0x28, kZ), set(0x2C, kOne); // (168, −12, −199, 1)
        vec::store(ram, (w(0x10) + 0x40) & ~15u, vec::load(ByteSpan(ram), (rec + 0x20) & ~15u));
        set(0x54, 0x8E0), set(0x60, 0xD80);
        set(0x30, 0xC2D80000u), set(0x34, 0xC28E0000u), set(0x40, 0x42D80000u), set(0x44, 0x428E0000u); // ±108, ±71
        set(0x4C, kOne), set(0x50, 0), set(0x64, 0), set(0x6C, 0), set(0x68, 0), set(0x5C, 0), set(0x58, 0);
        set(0x38, 0), set(0x3C, kOne), set(0x48, 0);
        for (u32 k = 0; k < 2; k++) {
            u32 p = rd32(ram, w(0x10) + 0x68);
            for (u32 j = 0; j < k; j++)
                p = next_prim(ram, p);
            vec::store(ram, (p + 0x30) & ~15u, vec::load(ByteSpan(ram), (rec + 0x50 + 16 * k) & ~15u));
            vec::store(ram, (p + 0x10) & ~15u, vec::load(ByteSpan(ram), (rec + 0x30 + 16 * k) & ~15u));
        }
        set(0x7C, 0), set(0x78, 0), set(0x74, 0), set(0x70, 0), set(0xA4, 0), set(0xA8, 0);
        if (shown) {
            set(0xA0, 1), set(0, 2), set(0x70, 0), set(0x74, 0);
        } else {
            set(0xA0, 0), set(0, 1);
        }
        break;
    }
    case 1: {
        if (!shown)
            break;
        const s32 seen = s32(rd32(ram, 0x357720)), cur = s32(cursor);
        int dir;
        if (seen < cur)
            dir = seen == 0 && cur == n - 2 ? 1 : seen == 1 && cur == n - 1 ? 3 : 0;
        else if (seen == n - 2 && cur == 0)
            dir = 0;
        else if (seen == n - 1 && cur == 1)
            dir = 2;
        else
            dir = seen == n - 1 && cur == 2 ? 0 : 1;
        static constexpr s32 kFrom[4] = {0x8E0, -0x8E0, -0xD80, 0xD80};
        set(0xA4, u32(kFrom[dir]));
        set(0, dir < 2 ? 3 : 5);
        set(0xA8, 0);
        break;
    }
    case 2:
        if (!shown)
            set(0, 7), set(0x28, 0xC3480000u), set(4, 8); // z −200
        break;
    case 3: start(0x74, 0x355F58, 4); break;
    case 4: slide(0x74, 0x355F5C); break;
    case 5: start(0x70, 0x355F60, 6); break;
    case 6: slide(0x70, 0x355F64); break;
    case 7: {
        const s32 t = s32(w(4));
        set(4, u32(t - 1));
        set(0x80, ee::add(ee::mul(ee::mul(ee::from_int(t), 0x3E000000u), kHalf), kHalf)); // t / 8 / 2 + 0.5
        if (t <= 0)
            set(0x28, kZ), set(0x80, kOne), set(0, 1), set(0xA0, 0);
        break;
    }
    case 8:
    case 9: {
        const u32 h = ee::mul(ee::add(cosine(w(0xAC)), kOne), kHalf);
        const s32 t = s32(w(4));
        set(0x80, h);
        set(0xAC, ee::add(w(0xAC), rd32(ram, w(0) == 8 ? 0x355F68 : 0x355F6C)));
        set(4, u32(t - 1));
        if (t <= 0) {
            set(0x28, kZ);
            if (w(0) == 8)
                set(0x80, kOne), set(0, 2);
            else
                set(0x80, kHalf), set(0, 1), set(0xA0, 0);
        }
        break;
    }
    default: break;
    }
    const u32 obj = w(0x10);
    for (u32 k = 0; k < 4; k++)
        wr32(ram, obj + 0x40 + 4 * k, w(0x20 + 4 * k));
    for (u32 k = 0; k < 2; k++) {
        u32 p = rd32(ram, w(0x10) + 0x68);
        for (u32 j = 0; j < k; j++)
            p = next_prim(ram, p);
        const s32 dx = s32(w(0x70)), dy = s32(w(0x74));
        vec::V4 v = vec::load(ByteSpan(ram), (rec + 0x30 + 16 * k) & ~15u);
        if ((dx > 0 && k == 0) || (dx < 0 && k == 1))
            v.v[0] = ee::add(v.v[0], ee::from_int(dx >> 4));
        if ((dy > 0 && k == 1) || (dy < 0 && k == 0))
            v.v[1] = ee::sub(v.v[1], ee::from_int(dy >> 4));
        vec::store(ram, (p + 0x10) & ~15u, vec::mul4(v, vec::load(ByteSpan(ram), (rec + 0x90) & ~15u)));
        s32 u = s32(w(0x50 + 16 * k)), vv = s32(w(0x54 + 16 * k));
        const s32 dx2 = s32(w(0x70));
        if ((dx2 > 0 && k == 1) || (dx2 < 0 && k == 0))
            u -= dx2;
        const s32 dy2 = s32(w(0x74));
        if ((dy2 > 0 && k == 0) || (dy2 < 0 && k == 1))
            vv -= dy2;
        wr32(ram, p + 0x30, u32(u)), wr32(ram, p + 0x34, u32(vv)), wr32(ram, p + 0x38, 0), wr32(ram, p + 0x3C, 0);
    }
    wr32(ram, w(0x10) + 0x5C, w(0x80));
    if (w(0xA0) != 0)
        c(0x236EB8, {w(0x10)});
}

void menu_main(std::span<u8> ram, u32 sp, StepCall call) {
    const Out c{ram, call};
    constexpr u32 kSeenCursor = 0x357720, kCounters = 0x1E37470;
    const u32 block = c(0x27FBB0, {});
    if (rd32(ram, 0x357724) != 2)
        return;
    bool busy = true;
    if (c(0x201A88, {99}) != 0)
        busy = c(0x2154F0, {99}) != 0;
    if (rd32(ram, block + 0xC) != 0 || busy)
        return;
    c(0x235610, {c(0x248160, {}), c(0x248170, {})});
    const u32 picked = sp, other = sp + 0x10; // the two plate colours, from 0x32D8F0 and 0x32D900
    for (u32 k = 0; k < 4; k++)
        wr64(ram, sp + 8 * k, rd64(ram, 0x32D8F0 + 8 * k));
    const u32 entries = c(0x1E0A60, {sp + 0x440});
    wr32(ram, sp + 0x444, entries);
    const u32 cursor = c(0x1E0A90, {});
    const s32 count0 = s32(rd32(ram, sp + 0x440));
    const u32 row = cursor != u32(count0 - 1) ? cursor : 1u;
    if (cursor != rd32(ram, kSeenCursor)) {
        c(0x248750, {rd32(ram, entries + 0x1C * cursor + 8), 0});
        c(0x2481F8, {1});
    }
    const u32 list_of = rd32(ram, block + 0x14);
    c(0x24CC60, {}, {kOne});
    const u32 a = c(0x27FBC0, {list_of, 5});
    const u32 b = c(0x27FBC0, {rd32(ram, block + 0x14), 7});
    c(0x24CDE8, {a, b}, {kOne});
    const u32 bar = c(0x27FBC0, {rd32(ram, block + 0x14), 0x6E});
    if (bar != 0) {
        const u32 y = ee::neg(ee::mul(ee::from_int(s32(row)), 0x41C00000u)); // −(r · 24)
        wr32(ram, bar + 0x5C, c(0x2481F8, {0}));
        wr32(ram, bar + 0x44, ee::add(y, 0x42F80000u)); // + 124
        c(0x236EB8, {bar});
    }
    auto list = [&] { return rd32(ram, block + 0x14); };
    auto counter = [&](s32 k) { return s32(rd32(ram, kCounters + 4 * u32(k))); };
    auto pads_low = [&](u32 e) { return s8(ram[e + 5]) != 0 && s32(c(0x1E05E0, {})) < 2; };
    for (s32 i = 0; i < s32(rd32(ram, sp + 0x440)); i++) {
        const s32 count = s32(rd32(ram, sp + 0x440));
        const u32 e = rd32(ram, sp + 0x444) + 0x1C * u32(i);
        const s32 own = counter(count - (i + 2));
        const s32 label_wait = s32(rd32(ram, e + 0x10)) == 0xD3 ? counter(1) : counter(i);
        const s32 extra_wait = counter(1), plate_wait = counter(count - 2);
        if (s32(rd32(ram, e + 0xC)) >= 0 && own <= 0)
            c(0x27FC10, {list(), rd32(ram, e + 0xC)});
        if (s32(rd32(ram, e + 0x14)) >= 0 && plate_wait <= 0) {
            const u32 o = c(0x27FBC0, {list(), rd32(ram, e + 0x14)});
            wr32(ram, o + 0x5C, pads_low(e) ? rd32(ram, 0x355F70) : u32(i) == row ? kOne : rd32(ram, 0x355F74));
            c(0x236EB8, {o});
        }
        if (s32(rd32(ram, e + 0x10)) >= 0 && label_wait <= 0) {
            const u32 o = c(0x27FBC0, {list(), rd32(ram, e + 0x10)});
            wr32(ram, o + 0x5C, kOne);
            if (u32(i) == cursor) {
                c(0x2368E8, {o, picked});
            } else {
                c(0x2368E8, {o, other});
                if (pads_low(e))
                    wr32(ram, o + 0x5C, rd32(ram, 0x355F78));
            }
            c(0x236EB8, {o});
        }
        if (rd32(ram, e + 0x10) == 0xC9 && extra_wait <= 0) {
            c(0x27FC10, {list(), 0xD2});
            const u32 o = c(0x27FBC0, {list(), 0x19A});
            c(0x2368E8, {o, u32(i) == row ? picked : other});
            c(0x236EB8, {o});
        }
        if (i == 0)
            c(0x27FC10, {list(), 0x200});
        c(0x27C550, {0x1E36CE0 + 0xB0 * u32(i)});
    }
    for (u32 k = 0; k < 11; k++) {
        const s32 v = s32(rd32(ram, kCounters + 4 * k));
        if (v > 0)
            wr32(ram, kCounters + 4 * k, u32(v - 1));
    }
    c(0x27FC10, {list(), 0x1FE});
    if (c(0x27CE50, {}) != 0) {
        const u32 box = sp + 0x20, text = sp + 0x40;
        c(0x2346E8, {box, 0x24, 0x152, 0x238, 0x58, 0, 1, 0});
        c(0x248758, {rd32(ram, rd32(ram, sp + 0x444) + 0x1C * cursor + 8), text});
        c(0x234710, {box, text, 6, 7});
    }
    wr32(ram, kSeenCursor, cursor);
}

} // namespace t4r::fight
