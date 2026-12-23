#pragma once

// The CPU text printer for the 2D overlay (HUD, announcements, menus): the model of
// docs/specs/text.md. Glyphs come from the record-1 atlases (fonts 1-5) or the program glyph sets
// (fonts 6-8); the caller hands over an RGBA8 framebuffer and this blends the glyphs onto it the
// way the GS would: MODULATE (out = texel_rgb * vertex_rgb / 0x80) with alpha = texel_a * alpha/128
// (vertex alpha is alpha/128 * 64, GS 0x40 = opaque, text.md §5.1).

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "base/bytes.h"
#include "scene/canvas.h"

namespace t4r {

class ElfImage;

class TextPrinter {
public:
    // Font descriptors (0x31F1D8), the colour tables (0x30FCC8, 0x30FA50), the lead-byte table
    // (0x30F9D0) and the fonts 6-8 glyph sets (text.md §5.3), all read from the boot ELF.
    bool load_program(const ElfImage& elf, std::string& err);
    // Record 1 decoded: block 0 = the fonts 2-5 atlas (360x671, 6x11 cells of 60x61), block 1 =
    // the font 1 atlas (96x187, cells 16x17), blocks 2-26 = the 25 CLUTs of fonts 2-5.
    bool load_record1(ByteSpan record1, std::string& err);

    bool have_program() const { return have_prog_; }
    bool have_atlas() const { return have_atlas_; }
    bool ready() const { return have_prog_ && have_atlas_; }

    // Debug: the decoded fonts 2-5 atlas (palette 6) and font 1 atlas as RGBA8 images.
    void debug_dump_atlases(int& w25, int& h25, Bytes& pal6, int& w1, int& h1, Bytes& font1) const;

    // The fonts 2-5 atlas as a GS texture: the texel at (u, v), clamped to the atlas, through CLUT `clut`
    // (0-24), as the raw CLUT entry (R, G, B, A with the GS alpha scale, 0x80 = 1.0). Null without the atlas.
    const u8* atlas25_texel(int clut, int u, int v) const;
    std::shared_ptr<const gs::Texture> atlas25_texture(int clut) const; // the whole of it, for a painter

    // Width of the longest line of `text` in pixels (advances per text.md §4).
    int measure(const std::string& text, int font) const;

    // Draw at (x, y) = top-left of the first line onto the canvas (its rows from top on),
    // alpha-blended; alpha 0x80 = opaque (text.md §3). '\n' starts a new line at the line-start x,
    // y += the font's line height. Bytes >= 0x80 pair into Shift-JIS codes via the lead table;
    // icon codes 0xF0xx go to `icon` (their art is in the running game's pictures, text.md §6), which
    // draws one and returns its advance; without it they draw nothing.
    using IconDraw = std::function<int(int x, int y, int code, int alpha)>;
    void draw(const Canvas& cv, int x, int y, int font, int colour, int alpha,
              const std::string& text, const IconDraw& icon = {}) const;

    // Announcement draw (hud.md §6): `text` centred at (cx, cy), every glyph nearest-neighbour
    // scaled by `scale` (glyph size and advance scale together). Used for ROUND / READY? / FIGHT! /
    // K.O., which the game draws one glyph per character from the record-1 atlas at 30/60 px x scale.
    void draw_centred(u32* px, int w, int h, int cx, int cy, int font, int colour, int alpha,
                      const std::string& text, float scale) const;

    // The 25 short upper-case character names (table 0x31A5C8, text.md §2.1), indexed by name index.
    std::vector<std::string> short_names(const ElfImage& elf) const;

private:
    struct FontDesc {
        u32 widths = 0; // 256-byte width table (fonts 6-8), 0 for fonts 0-5
        u8 adv = 0, line = 0, gw = 0, gh = 0;
    };
    struct ProgFont { // fonts 6-8: the 0x30-byte set of text.md §5.3, copied out of the ELF
        int rowq = 0, gh = 0, stride = 0;
        int gw() const { return rowq * 4; }
        Bytes bitmap;
        Bytes clut;               // 16 RGBA
        std::vector<u16> index;   // 44 rows x 0xC0
        Bytes widths;             // 256 advances (0xFE = missing), then 256 y offsets
    };
    struct Glyph { // RGBA8 pixels (alpha 0 or 255), already tinted by the colour table
        int w = 0, h = 0, adv = 0, dy = 0;
        Bytes px;
        std::shared_ptr<const gs::Texture> texture; // the same for a painter
    };

    // Decode the code unit starting at s (n bytes left) for `font`; `used` returns its byte count.
    Glyph glyph(int font, const u8* s, size_t n, int colour, int& used) const;
    const Glyph& kept_glyph(int font, const u8* s, size_t n, int colour, int& used) const; // with its texture
    mutable std::unordered_map<u32, std::pair<Glyph, int>> glyphs_;
    mutable std::shared_ptr<const gs::Texture> atlas_textures_[25];

    bool have_prog_ = false, have_atlas_ = false;
    FontDesc desc_[9]{};
    Bytes lead_;  // 128: glyph row per lead byte 0x80-0xFF (0 = single byte)
    Bytes col1_;  // 0x30FCC8: 3-byte RGB per colour index (font 1, and 2-5 colour 23)
    Bytes col68_; // 0x30FA50: u32 RGBA per colour index (fonts 6-8)
    ProgFont prog_[3]; // fonts 6, 7, 8

    Bytes idx25_; // fonts 2-5 atlas: one cell index per pixel (4bpp nibbles expanded)
    int aw25_ = 0, ah25_ = 0;
    Bytes px1_; // font 1 atlas decoded with its own CLUT (RGBA8)
    int aw1_ = 0, ah1_ = 0;
    std::vector<Bytes> pals_; // 25 x 16 RGBA (record 1 blocks 2-26)
};

// A NUL-terminated string from the program image (empty if out of range).
std::string elf_string(const ElfImage& elf, u32 vaddr, size_t max_len = 64);

} // namespace t4r
