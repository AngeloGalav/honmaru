#pragma once

// The fight HUD's draw lists, drawn from the game's RAM the way the original's drawer 0x1F1EF0 does
// (docs/specs/hud.md §4): the sprite list 0x49, the quad list 0x4B and the name-plate list 0x4A of the
// buffer table, each record's picture decoded from its TIM2 picture header in RAM, blended with the GS
// rules of 0x24F378. Text records the printer drew this frame (text.md §3.1) are kept for the text
// layer. This is presentation, checked against the captures, not a bit-exact GS model.

#include <map>
#include <span>
#include <string>
#include <vector>

#include "base/bytes.h"
#include "scene/canvas.h"

namespace t4r {

// One picture decoded from a TIM2 picture header in RAM; the alpha is the CLUT's raw byte.
struct RamPicture {
    int w = 0, h = 0;
    std::vector<u8> rgba;
    std::shared_ptr<const gs::Texture> texture() const { // for a painter, made once
        if (!kept && w > 0)
            kept = rgba_texture(rgba.data(), w, h);
        return kept;
    }
    mutable std::shared_ptr<const gs::Texture> kept;
};

// Decodes the picture whose TIM2 picture header is at `hdr` (4- and 8-bit indexed, 32-bit direct).
bool decode_ram_picture(std::span<const u8> ram, u32 hdr, RamPicture& out);

// Pictures decoded from RAM, by header. The game loads new pictures over old ones, so once a frame (picture_frame) a used
// picture's bytes are checked and decoded again when they changed.
class PictureCache {
public:
    const RamPicture& get(std::span<const u8> ram, u32 hdr);

private:
    struct Entry {
        RamPicture picture;
        u64 sum = 0;
        u32 frame = 0;
    };
    std::map<u32, Entry> entries_;
};
inline u32 picture_frame = 1; // the app counts its frames here

// A text-queue record as the printer drew it.
struct HudText {
    int x = 0, y = 0, font = 0, colour = 0, alpha = 0;
    std::string text;
};

class HudLists {
public:
    // Draws the three lists over px (640x448 RGBA, 0xAABBGGRR) and resets them as the drawer does:
    // the fill guard 0x3568B0 and the three counts go to 0.
    void draw_and_reset(std::span<u8> ram, const Canvas& cv);
    static void reset(std::span<u8> ram); // the same without the drawing
    static bool has_bars(std::span<const u8> ram); // this frame's lists have the life bars

private:
    const RamPicture& picture(std::span<const u8> ram, u32 hdr);
    PictureCache cache_;
};

// The front end's lists (the select screen and the other menus, menus.md §9), drawn as the original's
// 0x1F76D0 does: sprites 0x7B, quads 0x83, 0x86, 0x7D, 0x80, 0x89, then sprites 0x7C, each with its own
// count and texture table; quads are perspective-textured strips (0x250438). Resets the counts.
// Quads that go beside the picture: the columns from its middle where they are in, and where they are out. Or none do.
struct CardPlaces { double in = 0, out = 0; };

class FrontLists {
public:
    void draw_and_reset(std::span<u8> ram, const Canvas& cv);
    // The title screen's overlay 0x1F03B8 (menus.md §9.16): count u32 0x35689C sprites of 0x28 bytes in
    // file 0x76, pictures from file 0x75, each drawn as 0x24F450 does. Resets the count.
    void draw_title_and_reset(std::span<u8> ram, const Canvas& cv);
    void draw_ending_and_reset(std::span<u8> ram, const Canvas& cv); // 0x1FE308: the champion's screen
    void draw_records_and_reset(std::span<u8> ram, const Canvas& cv); // 0x1FB780: the records' pages

    // The VS screen before a fight (0x1FA4E0, fight_states.md §4): the deep sprites 0x68, the portrait panels 0x6D,
    // the flat sprites 0x67 and the teams' tinted ones 0x86. Lets the next frame be made; resets the counts.
    void draw_vs_and_reset(std::span<u8> ram, const Canvas& cv);

private:
    void faces(std::span<u8> ram, u32 count_at, const Canvas& cv);
    // 0x250438: a list of 0xA0-byte quads, pictures from the table at `tab`.
    void quads(std::span<u8> ram, u32 list, u32 count_at, u32 tab, const Canvas& cv, CardPlaces cards = {});
    void sprites(std::span<u8> ram, u32 list, u32 count_at, u32 tab, const Canvas& cv);
    const RamPicture& picture(std::span<const u8> ram, u32 hdr);
    PictureCache cache_;
};

// The GS blend of one source texel over dst (hud.md §4): flags bits 0-1 the mode, bit 2 fixed alpha.
// `rgb` is the vertex colour (0x80 = unchanged), `alpha` the record's f32 alpha scale bits.
struct HudBlend {
    int mode = 0;
    bool fixed = false;
    int av = 0; // vertex alpha (or FIX)
    int r = 0x80, g = 0x80, b = 0x80;
    HudBlend(u32 flags, u32 alpha_bits, int vr = 0x80, int vg = 0x80, int vb = 0x80);
    void apply(u32& dst, const u8* texel) const;
    Canvas::Rule rule() const; // the same for a painter, with corner()'s colours
    Canvas::Corner corner(double x, double y, double u, double v, double q = 1) const;
};

} // namespace t4r
