#include "scene/text.h"

#include <algorithm>

#include "disc/data_bin.h"
#include "disc/elf.h"
#include "disc/tim2.h"

namespace t4r {

namespace {
constexpr u32 kFontDesc = 0x0031F1D8;   // 9 x {u32 widths*, u8 advance, u8 line, u8 gw, u8 gh}
constexpr u32 kLeadTable = 0x0030F9D0;  // 128 bytes: glyph row per lead byte 0x80-0xFF
constexpr u32 kColTable = 0x0030FCC8;   // 3-byte RGB per colour index (font 1, text.md §5.1)
constexpr u32 kCol68Table = 0x0030FA50; // u32 RGBA per colour index (fonts 6-8)
constexpr u32 kProgSets[3] = {0x002BD100, 0x002BD130, 0x002BD160}; // fonts 6, 7, 8
constexpr u32 kShortNames = 0x0031A5C8; // 25 pointers (text.md §2.1)
constexpr int kIndexRows = 44, kIndexCols = 0xC0;

// GS MODULATE at 8-bit fixed point (0x80 = 1.0): out = texel * vertex / 0x80, clamped.
int modulate(int texel, int vertex) { return std::min(255, texel * vertex / 0x80); }

// Alpha-blend src RGBA (alpha 0/255) over dst u32 (R,G,B,A memory order) with global alpha/128.
inline void blend(u32* dst, const u8* s, int alpha) {
    if (!s[3] || alpha <= 0)
        return;
    int a = std::min(alpha, 128);
    u32 dv = *dst;
    int dr = dv & 0xFF, dg = (dv >> 8) & 0xFF, db = (dv >> 16) & 0xFF;
    u32 r = dr + (s[0] - dr) * a / 128, g = dg + (s[1] - dg) * a / 128, b = db + (s[2] - db) * a / 128;
    *dst = r | (g << 8) | (b << 16) | (255u << 24);
}
} // namespace

bool TextPrinter::load_program(const ElfImage& elf, std::string& err) {
    for (int i = 0; i < 9; i++) {
        ByteSpan d = elf.at(kFontDesc + 8 * i, 8);
        if (d.size() < 8) {
            err = "font descriptors at 0x31F1D8 are not in the ELF";
            return false;
        }
        desc_[i].widths = rd32(d, 0);
        desc_[i].adv = rd8(d, 4);
        desc_[i].line = rd8(d, 5);
        desc_[i].gw = rd8(d, 6);
        desc_[i].gh = rd8(d, 7);
    }
    ByteSpan lead = elf.at(kLeadTable, 128), c1 = elf.at(kColTable, 96), c68 = elf.at(kCol68Table, 256);
    if (lead.size() != 128 || c1.size() != 96 || c68.size() != 256) {
        err = "text colour/lead tables are not in the ELF";
        return false;
    }
    lead_.assign(lead.begin(), lead.end());
    col1_.assign(c1.begin(), c1.end());
    col68_.assign(c68.begin(), c68.end());
    for (int k = 0; k < 3; k++) {
        ByteSpan s = elf.at(kProgSets[k], 0x30);
        if (s.size() < 0x30) {
            err = "program font sets are not in the ELF";
            return false;
        }
        ProgFont& pf = prog_[k];
        pf.rowq = s32(rd32(s, 0x18));
        pf.gh = s32(rd32(s, 0x1C));
        pf.stride = s32(rd32(s, 0x20));
        u32 base = rd32(s, 0x24), clutp = rd32(s, 0x28), idxp = rd32(s, 0x2C);
        ByteSpan idx = elf.at(idxp, size_t(kIndexRows) * kIndexCols * 2), clut = elf.at(clutp, 64);
        if (idx.size() < size_t(kIndexRows) * kIndexCols * 2 || clut.size() < 64 || pf.rowq <= 0 ||
            pf.gh <= 0 || pf.stride <= 0) {
            err = "program font set " + std::to_string(k) + " is malformed";
            return false;
        }
        pf.index.resize(size_t(kIndexRows) * kIndexCols);
        u32 n = 0;
        for (size_t j = 0; j < pf.index.size(); j++) {
            pf.index[j] = rd16(idx, 2 * j);
            n = std::max(n, u32(pf.index[j]) + 1);
        }
        pf.clut.assign(clut.begin(), clut.end());
        ByteSpan bm = elf.at(base, size_t(n) * pf.stride);
        if (bm.size() < size_t(n) * pf.stride) {
            err = "program font bitmaps are not in the ELF";
            return false;
        }
        pf.bitmap.assign(bm.begin(), bm.end());
        if (desc_[6 + k].widths) {
            ByteSpan w = elf.at(desc_[6 + k].widths, 512);
            pf.widths.assign(w.begin(), w.end());
        }
    }
    have_prog_ = true;
    return true;
}

bool TextPrinter::load_record1(ByteSpan record1, std::string& err) {
    std::vector<BlockDirEntry> blocks = block_dir_parse(record1, record1.size());
    if (blocks.size() < 27) {
        err = "record 1 is not the 27-block font archive";
        return false;
    }
    ByteSpan c0 = record1.subspan(blocks[0].offset, blocks[0].size);
    ByteSpan c1 = record1.subspan(blocks[1].offset, blocks[1].size);
    std::vector<Tim2Image> imgs0 = tim2_parse(c0), imgs1 = tim2_parse(c1);
    if (imgs0.empty() || imgs1.empty() || imgs0[0].psm != 4) {
        err = "record 1 blocks 0/1 are not 4bpp TIM2 atlases";
        return false;
    }
    // Fonts 2-5 atlas: keep the raw cell indices; the CLUT is chosen per colour at draw time.
    aw25_ = imgs0[0].width;
    ah25_ = imgs0[0].height;
    idx25_.resize(size_t(aw25_) * ah25_);
    const u8* px = c0.data() + imgs0[0].offset + imgs0[0].hdr;
    for (size_t i = 0; i < idx25_.size(); i++) {
        u8 byte = px[i / 2];
        idx25_[i] = (i & 1) ? (byte >> 4) : (byte & 0x0F); // tim2.h
    }
    // Font 1 atlas: decoded with its own CLUT (text.md §5.1: its colour comes from the vertex).
    Bytes rgba;
    if (!tim2_decode(c1, imgs1[0], rgba)) {
        err = "the font 1 atlas failed to decode";
        return false;
    }
    aw1_ = imgs1[0].width;
    ah1_ = imgs1[0].height;
    // The CLUT's alpha is a ramp (0x0E .. 0xFF, GS scale: 0x80 = 1.0) that anti-aliases the glyphs;
    // it is kept raw for the queue's additive draw (draw()); the other paths test it as on/off.
    px1_ = std::move(rgba);
    // The 25 CLUTs of fonts 2-5: blocks 2-26, first 16 RGBA32 entries of each section's CLUT.
    pals_.clear();
    for (int i = 2; i < 27; i++) {
        ByteSpan c = record1.subspan(blocks[i].offset, blocks[i].size);
        std::vector<Tim2Image> imgs = tim2_parse(c);
        if (imgs.empty()) {
            err = "record 1 palette block " + std::to_string(i) + " is not TIM2";
            return false;
        }
        size_t clut = imgs[0].offset + imgs[0].hdr + imgs[0].data_size;
        if (clut + 64 > c.size()) {
            err = "record 1 palette block " + std::to_string(i) + " has a short CLUT";
            return false;
        }
        pals_.push_back(Bytes(c.begin() + clut, c.begin() + clut + 64));
    }
    have_atlas_ = true;
    return true;
}

const u8* TextPrinter::atlas25_texel(int clut, int u, int v) const {
    if (!have_atlas_ || clut < 0 || clut >= int(pals_.size()))
        return nullptr;
    u = std::clamp(u, 0, aw25_ - 1);
    v = std::clamp(v, 0, ah25_ - 1);
    return pals_[clut].data() + 4 * idx25_[size_t(v) * aw25_ + u];
}

TextPrinter::Glyph TextPrinter::glyph(int font, const u8* s, size_t n, int colour, int& used) const {
    used = 1;
    Glyph g;
    if (font < 1 || font > 8)
        return g;
    bool two = n >= 2 && s[0] >= 0x80 && lead_[s[0] - 0x80] != 0;
    int row = two ? lead_[s[0] - 0x80] : 0;
    bool icon = two && s[0] == 0xF0; // pad-button art is runtime-built (text.md §6)
    if (two)
        used = 2;
    int code = two ? s[1] : s[0];
    const FontDesc& fd = desc_[font];

    if (font <= 5) {
        g.adv = fd.adv >> 1; // text.md §4: no width table -> advance / 2
        if (!have_atlas_ || two)
            return g; // the atlases hold the ASCII cells only
        int c = (code >= 'a' && code <= 'z') ? code - 0x20 : code; // lower folds to upper
        if (c < 0x20 || c > 0x60)
            return g; // cells 0x20..0x5F plus 0x60 (c)
        int cell = c - 0x20, col = cell % 6, rowi = cell / 6;
        if (font == 1) {
            g.w = 16;
            g.h = 17;
            g.px.resize(size_t(g.w) * g.h * 4);
            const u8* vtx = col1_.data() + 3 * (colour & 31);
            for (int y = 0; y < g.h; y++)
                for (int x = 0; x < g.w; x++) {
                    const u8* t = px1_.data() + (size_t(rowi * 17 + y) * aw1_ + col * 16 + x) * 4;
                    u8* o = g.px.data() + (y * g.w + x) * 4;
                    o[0] = modulate(t[0], vtx[0]);
                    o[1] = modulate(t[1], vtx[1]);
                    o[2] = modulate(t[2], vtx[2]);
                    o[3] = t[3];
                }
        } else {
            g.w = fd.gw;
            g.h = fd.gh;
            if (g.w <= 0 || g.h <= 0)
                return g;
            g.px.resize(size_t(g.w) * g.h * 4);
            const Bytes& pal = pals_[std::min(colour, 24)]; // colour 23's vertex tint: open
            for (int y = 0; y < g.h; y++)
                for (int x = 0; x < g.w; x++) {
                    int sx = x * 60 / g.w, sy = y * 61 / g.h; // nearest-neighbour scale
                    u32 ci = idx25_[size_t(rowi * 61 + sy) * aw25_ + col * 60 + sx];
                    const u8* e = pal.data() + ci * 4;
                    u8* o = g.px.data() + (y * g.w + x) * 4;
                    o[0] = e[0];
                    o[1] = e[1];
                    o[2] = e[2];
                    o[3] = e[3];
                }
        }
        return g;
    }

    // Fonts 6-8: the program glyph sets (text.md §5.3).
    const ProgFont& pf = prog_[font - 6];
    if (pf.bitmap.empty())
        return g;
    const u8* vtx = col68_.data() + 8 * (colour & 31);
    auto draw_prog_glyph = [&](u32 gi) {
        if (!gi)
            return;
        g.w = pf.gw();
        g.h = pf.gh;
        g.px.resize(size_t(g.w) * g.h * 4);
        const u8* src = pf.bitmap.data() + size_t(gi) * pf.stride;
        for (int y = 0; y < g.h; y++)
            for (int x = 0; x < g.w; x++) {
                u8 byte = src[y * pf.rowq * 2 + x / 2];
                u32 v = (x & 1) ? (byte >> 4) : (byte & 0x0F); // low nibble first
                const u8* e = pf.clut.data() + v * 4;
                u8* o = g.px.data() + (y * g.w + x) * 4;
                o[0] = modulate(e[0], vtx[0]);
                o[1] = modulate(e[1], vtx[1]);
                o[2] = modulate(e[2], vtx[2]);
                o[3] = e[3]; // the GS alpha: 0x80 is opaque
            }
    };
    if (two) {
        g.adv = pf.gw(); // full-width for CJK (inferred: the glyphs are square)
        if (icon || row > kIndexRows || code < 0x40)
            return g;
        draw_prog_glyph(pf.index[size_t(row) * kIndexCols + (code - 0x40)]);
    } else {
        g.adv = (!pf.widths.empty() && pf.widths[code] != 0xFE) ? pf.widths[code] : (fd.adv >> 1);
        g.dy = pf.widths.size() == 512 ? pf.widths[256 + code] : 0; // the letters with a tail sit lower
        if (code < 0x20 || code - 0x20 >= kIndexCols)
            return g;
        draw_prog_glyph(pf.index[code - 0x20]); // row 0, base 0x20
    }
    return g;
}

std::shared_ptr<const gs::Texture> TextPrinter::atlas25_texture(int clut) const {
    auto& t = atlas_textures_[clut];
    if (!t && have_atlas_) {
        std::vector<u32> px(size_t(aw25_) * size_t(ah25_));
        for (int y = 0; y < ah25_; y++)
            for (int x = 0; x < aw25_; x++)
                std::memcpy(&px[size_t(y) * size_t(aw25_) + size_t(x)], atlas25_texel(clut, x, y), 4);
        t = rgba_texture(px.data(), aw25_, ah25_);
    }
    return t;
}

const TextPrinter::Glyph& TextPrinter::kept_glyph(int font, const u8* s, size_t n, int colour, int& used) const {
    const u32 key = u32(s[0]) | u32(n > 1 ? s[1] : 0) << 8 | u32(colour & 0xFF) << 16 | u32(font) << 24;
    const auto [it, fresh] = glyphs_.try_emplace(key);
    auto& [g, bytes] = it->second;
    if (fresh) {
        g = glyph(font, s, n, colour, bytes);
        if (g.w > 0 && g.h > 0)
            g.texture = rgba_texture(g.px.data(), g.w, g.h);
    }
    used = bytes;
    return g;
}

void TextPrinter::draw(const Canvas& cv, int x, int y, int font, int colour, int alpha,
                       const std::string& text, const IconDraw& icon) const {
    if (!have_prog_ || font < 0 || font > 8)
        return;
    u32* const px = cv.px;
    const int w = cv.w, h = cv.h;
    const int line_x = x, line_h = desc_[font].line ? desc_[font].line : 16;
    const u8* s = reinterpret_cast<const u8*>(text.data());
    for (size_t i = 0; i < text.size();) {
        u8 b = s[i];
        if (b == '\n') {
            x = line_x;
            y += line_h;
            i++;
            continue;
        }
        if (b < 0x20) {
            i++;
            continue;
        }
        if (b == 0xF0 && font >= 6 && icon && i + 1 < text.size()) {
            x += icon(x, y, s[i + 1], alpha);
            i += 2;
            continue;
        }
        int used = 1;
        if (cv.painter()) {
            const Glyph& g = kept_glyph(font, s + i, text.size() - i, colour, used);
            i += used;
            if (g.texture) { // the blends below, 0x44 over the picture and 0x48 onto it
                const int a = font >= 6 ? std::max(alpha, 0) : std::max(alpha, 0) * 64 / 128, x0 = x * 16, y0 = (y + g.dy) * 16;
                cv.sprite(cv.state(g.texture, Canvas::Rule::blended(font >= 2 ? 0x44 : 0x48)), {.x = x0, .y = y0},
                          {.x = x0 + g.w * 16, .y = y0 + g.h * 16, .u = g.w * 16.0, .v = g.h * 16.0, .rgba = {0x80, 0x80, 0x80, a}});
            }
            x += g.adv;
            continue;
        }
        Glyph g = glyph(font, s + i, text.size() - i, colour, used);
        i += used;
        for (int gy = 0; gy < g.h; gy++) {
            int py = y + g.dy + gy;
            if (py < cv.top || py >= h)
                continue;
            for (int gx = 0; gx < g.w; gx++) {
                int pxx = x + gx;
                if (pxx < 0 || pxx >= w)
                    continue;
                const u8* p = g.px.data() + (gy * g.w + gx) * 4;
                if (!p[3])
                    continue;
                if (font >= 2) { // these set their own blend (0x1EC788, 0x1EF7F0): over the frame, As from the CLUT; nothing holds it at once
                    u32& d = px[size_t(py) * w + pxx];
                    const int as = std::min(p[3] * (font >= 6 ? std::max(alpha, 0) : std::max(alpha, 0) * 64 / 128) >> 7, 255);
                    u32 v = 0xFF000000;
                    for (int k = 0; k < 3; k++) {
                        const int dc = int(d >> (8 * k) & 0xFF);
                        v |= u32(std::clamp(((int(p[k]) - dc) * as >> 7) + dc, 0, 255)) << (8 * k);
                    }
                    d = v;
                    continue;
                }
                // Font 1 adds onto the frame (text.md §5.1): Cd + Cs·As, As = texel alpha ×
                // vertex alpha (alpha/128 · 64) >> 7, so a full texel (0xFF) at alpha 0x80 adds ~1.0.
                const int va = std::max(alpha, 0) * 64 / 128;
                const int as = p[3] * va >> 7;
                u32* d = px + size_t(py) * w + pxx;
                u32 dv = *d;
                auto add = [&](int dc, int sc) { return u32(std::min(255, dc + (sc * as >> 7))); };
                const u32 r = add(int(dv & 0xFF), p[0]), gg = add(int((dv >> 8) & 0xFF), p[1]),
                          bb = add(int((dv >> 16) & 0xFF), p[2]);
                *d = r | (gg << 8) | (bb << 16) | (255u << 24);
            }
        }
        x += g.adv;
    }
}

void TextPrinter::draw_centred(u32* px, int w, int h, int cx, int cy, int font, int colour, int alpha,
                               const std::string& text, float scale) const {
    if (!have_prog_ || font < 0 || font > 8 || scale <= 0.f)
        return;
    const u8* s = reinterpret_cast<const u8*>(text.data());
    std::vector<Glyph> gs;
    int total = 0, maxh = 0;
    for (size_t i = 0; i < text.size();) {
        u8 b = s[i];
        if (b < 0x20) {
            i++;
            continue;
        }
        int used = 1;
        Glyph g = glyph(font, s + i, text.size() - i, colour, used);
        i += used;
        total += g.adv;
        maxh = std::max(maxh, g.h);
        gs.push_back(std::move(g));
    }
    int x = cx - int(total * scale) / 2, y = cy - int(maxh * scale) / 2;
    for (const Glyph& g : gs) {
        int sw = std::max(1, int(g.w * scale)), sh = std::max(1, int(g.h * scale));
        for (int dy = 0; dy < sh; dy++) {
            int py = y + dy;
            if (py < 0 || py >= h)
                continue;
            int sy = g.h ? dy * g.h / sh : 0;
            for (int dx = 0; dx < sw; dx++) {
                int pxx = x + dx;
                if (pxx < 0 || pxx >= w)
                    continue;
                int sx = g.w ? dx * g.w / sw : 0;
                blend(px + size_t(py) * w + pxx, g.px.data() + (size_t(sy) * g.w + sx) * 4, alpha);
            }
        }
        x += int(g.adv * scale);
    }
}

int TextPrinter::measure(const std::string& text, int font) const {
    if (!have_prog_ || font < 0 || font > 8)
        return 0;
    int best = 0, x = 0;
    const u8* s = reinterpret_cast<const u8*>(text.data());
    for (size_t i = 0; i < text.size();) {
        u8 b = s[i];
        if (b == '\n') {
            best = std::max(best, x);
            x = 0;
            i++;
            continue;
        }
        if (b < 0x20) {
            i++;
            continue;
        }
        int used = 1;
        Glyph g = glyph(font, s + i, text.size() - i, 7, used);
        i += used;
        x += g.adv;
    }
    return std::max(best, x);
}

std::vector<std::string> TextPrinter::short_names(const ElfImage& elf) const {
    std::vector<std::string> out;
    for (int i = 0; i < 25; i++) {
        ByteSpan p = elf.at(kShortNames + 4 * i, 4);
        out.push_back(p.size() == 4 ? elf_string(elf, rd32(p, 0)) : std::string());
    }
    return out;
}

std::string elf_string(const ElfImage& elf, u32 vaddr, size_t max_len) {
    std::string s;
    for (size_t i = 0; i < max_len; i++) {
        ByteSpan b = elf.at(vaddr + u32(i), 1);
        if (b.empty() || !b[0])
            break;
        s += char(b[0]);
    }
    return s;
}

void TextPrinter::debug_dump_atlases(int& w25, int& h25, Bytes& pal6, int& w1, int& h1,
                                     Bytes& font1) const {
    w25 = aw25_;
    h25 = ah25_;
    pal6.assign(size_t(aw25_) * ah25_ * 4, 0);
    for (size_t i = 0; i < idx25_.size(); i++) {
        const u8* e = pals_[6].data() + idx25_[i] * 4;
        u8* o = pal6.data() + i * 4;
        o[0] = e[0];
        o[1] = e[1];
        o[2] = e[2];
        o[3] = e[3] ? 255 : 0;
    }
    w1 = aw1_;
    h1 = ah1_;
    font1 = px1_;
}

} // namespace t4r
