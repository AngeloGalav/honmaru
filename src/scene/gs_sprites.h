#pragma once

// A small GS packet reader for the front end's direct packets: the glyph sprites `0x1EF7F0` writes to
// packet buffer 1 (menus.md §9.11), such as the select timer's digits. It reads PACKED GIF tags with
// A+D registers, keeps the registers the glyphs set (TEX0, ALPHA, RGBAQ, UV) and draws every textured
// sprite whose TEX0 is one of the 25 font descriptors at 0x392600, from the fonts 2-5 atlas through
// that descriptor's CLUT. Bilinear texels, GS MODULATE and the packet's alpha blend, with the GS's
// integer rules (sprite coverage, 10.4 texel coordinates, 4-bit filter weights, the region clamp), as
// CoreGS documents them (external-tools/coregs, Apache-2.0: facts only, no code taken).

#include <span>

#include "base/bytes.h"
#include "scene/canvas.h"

namespace t4r {

class TextPrinter;

// Buffer 1 of the packet buffers: its write pointer, its start and its end (uncached-mirror addresses).
constexpr u32 kPacketPtr1 = 0x1D40E84, kPacketStart1 = 0x21CF6E80, kPacketEnd1 = 0x21D00E80;

// Draws the packets in [begin, end) (mirror or plain addresses) over the canvas (0xAABBGGRR, 640x448
// screen space). Returns the number of sprites drawn.
int draw_glyph_packets(std::span<const u8> ram, u32 begin, u32 end, const TextPrinter& text, const Canvas& cv);

// One textured GS sprite from an RGBA texture (R in the low byte, alpha on the GS scale) with the same rules:
// corners in the GS's window coordinates (12.4, the 0x6C00 / 0x7200 offset included), UV in 10.4 texels,
// bilinear or nearest, the texture clamped to its size (CLAMP's clamp mode), MODULATE with rgbaq, then
// the ALPHA register's blend or none (PRIM.ABE clear).
struct GsSprite {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0, u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    u64 rgbaq = 0x80808080;
    bool bilinear = false, blend = false;
    u64 alpha_reg = 0x44;
};
// `kept` is the texture for a painter: made from tex when there is none, and kept there.
void gs_draw_rgba_sprite(const u32* tex, int tw, int th, std::shared_ptr<const gs::Texture>& kept, const GsSprite& sprite, const Canvas& cv);

} // namespace t4r
