#include "game/texts.h"

#include <algorithm>
#include <string>

#include "fight/move_list.h"
#include "scene/gs_sprites.h"
#include "scene/hud_lists.h"

namespace t4r {

// The message boxes' panels, in packet list 2 (saves.md §7.2): plain rectangles, under the texts.
void draw_panels(std::span<const u8> ram, const Canvas& cv) {
    u32* const px = cv.px;
    const int w = cv.w, h = cv.h;
    constexpr u32 kStart = 0x1D00E80, kPointer = 0x1D40E88;
    const u32 end = rd32(ram, kPointer) & 0x1FFFFFF;
    for (u32 p = kStart; p + 0x60 <= end; p += 0x10) {
        if (rd64(ram, p) != 0x51A3400000008001 || rd64(ram, p + 8) != 0xEEEEE)
            continue;
        const auto at = [&](u32 k, int origin) { return int(rd16(ram, p + k)) / 16 - origin; };
        const u32 colour = rd32(ram, p + 0x30);
        const int a = int(colour >> 24);
        if (cv.painter()) {
            cv.rect(at(0x40, 0x6C0), at(0x42, 0x720), at(0x50, 0x6C0), at(0x52, 0x720), colour, Canvas::Rule::blended(0x44));
            continue;
        }
        for (int y = std::max(at(0x42, 0x720), 0); y < std::min(at(0x52, 0x720), h); y++)
            for (int x = std::max(at(0x40, 0x6C0), 0); x < std::min(at(0x50, 0x6C0), w); x++) {
                u32& d = px[y * w + x];
                u32 v = 0xFF000000;
                for (int k = 0; k < 24; k += 8) {
                    const int to = int(d >> k & 0xFF);
                    v |= u32(std::clamp(((int(colour >> k & 0xFF) - to) * a >> 7) + to, 0, 255)) << k;
                }
                d = v;
            }
    }
}

// The text queue (text.md §3.1): records from 0x1CD07A8 until a size of 0. The frame rewinds only the write
// pointer, so a capture still holds the last frame's records.
// The records from 0x1CD07A8 up to `end` (0x1CD07A0's pointer); with end = 0, up to a zero size (what a
// capture's drained queue still holds).
// One pad-button icon (0x1DC7E8, text.md §6): cells of the five pictures the kind-0x26 file brings. Returns its
// advance.
static int draw_icon(std::span<const u8> ram, const Canvas& cv, int x, int y, u32 code, int alpha) {
    u32* const px = cv.px;
    const int w = cv.w, h = cv.h;
    const u32 group = code - 0x54 < 16 ? 0 : code - 0x40 < 16 || code - 0x74 < 2 ? 1 : code - 0x64 < 4 ? 2
                    : code == 0x76 ? 3 : code == 0x77 ? 4 : 5;
    const auto size = [&](u32 k) { return int(s16(rd16(ram, 0x30CEB0 + 16 * group + 2 * k))); };
    const int adv = size(0), cw = size(2), ch = size(3);
    const int x0 = x + 1 - ((cw - adv) >> 1), y0 = y - 2 + ((ch - size(1)) >> 1);
    const auto cell = [&](u32 set, u32 i, u32 tint) {
        const u32 pic = rd32(ram, 0x36B75C + 0x230 * set), style = rd32(ram, 0x356260) + 0x10 * tint;
        if (pic == 0 || pic >= ram.size() || style >= ram.size() - 16)
            return;
        static PictureCache pictures;
        const RamPicture& p = pictures.get(ram, pic);
        if (p.w == 0)
            return;
        const int u0 = size(4) ? size(4) >> 4 : int(i & 3) * cw, v0 = size(5) ? size(5) >> 4 : int(i >> 2 & 3) * ch;
        if (cv.painter()) {
            const auto tone = [&](u32 k) { return int(std::min(rd32(ram, style + 4 * k), 255u)); };
            cv.sprite(cv.state(p.texture(), Canvas::Rule::blended(0x44)), {.x = x0 * 16, .y = y0 * 16, .u = u0 * 16.0, .v = v0 * 16.0},
                      {.x = (x0 + cw) * 16, .y = (y0 + ch) * 16, .u = (u0 + cw) * 16.0, .v = (v0 + ch) * 16.0, .rgba = {tone(0), tone(1), tone(2), alpha}});
            return;
        }
        for (int r = 0; r < ch; r++)
            for (int c = 0; c < cw; c++) {
                const int dx = x0 + c, dy = y0 + r, u = u0 + c, v = v0 + r;
                if (dx < 0 || dy < cv.top || dx >= w || dy >= h || u >= p.w || v >= p.h)
                    continue;
                const u8* t = p.rgba.data() + 4 * (size_t(v) * p.w + u);
                const int as = t[3] * alpha >> 7;
                u32& d = px[size_t(dy) * w + dx];
                u32 o = 0xFF000000;
                for (int k = 0; k < 3; k++) {
                    const int s = std::min(int(t[k]) * int(rd32(ram, style + 4 * u32(k))) >> 7, 255);
                    const int dc = int(d >> (8 * k) & 0xFF);
                    o |= u32(std::clamp(((s - dc) * as >> 7) + dc, 0, 255)) << (8 * k);
                }
                d = o;
            }
    };
    if (group == 0) { // a base, then the button on it
        cell(1, 0, 1);
        if (code != 0x54)
            cell(2, code - 0x55, 2);
    } else if (code - 0x40 < 16)
        cell(0, code - 0x40, 0);
    else if (group == 2)
        cell(3, code - 0x64, 3);
    else if (code - 0x74 < 4)
        cell(4, code - 0x74, 4);
    return adv;
}

void draw_text_queue(std::span<const u8> ram, const TextPrinter& text, const Canvas& cv, u32 end, bool drawn_out) {
    for (u32 r = 0x1CD07A8; r + 12 <= ram.size() && (end == 0 || r < end);) {
        const u32 size = rd16(ram, r);
        if (size == 0)
            break;
        std::string s;
        for (u32 i = r + 11; i < r + 2 * size && ram[i]; i++)
            s += char(ram[i]);
        // The list of moves scrolls inside a window: a clip holds for what was queued after it.
        Canvas inside = cv;
        for (const fight::TextClip& c : fight::text_clips)
            if (end != 0 && c.from <= r)
                inside.top = std::clamp(c.y0, 0, cv.h), inside.h = std::clamp(c.y1, inside.top, cv.h);
        const int x = s16(rd16(ram, r + 2)), y = s16(rd16(ram, r + 4));
        if ((inside.bars && y < Canvas::kBarsLow) || (drawn_out && u8(s[0]) == 0xF0))
            inside = inside.moved(x + text.measure(s, ram[r + 8]) / 2.0);
        text.draw(inside, x, y, ram[r + 8], ram[r + 9], ram[r + 10], s,
                  [&](int x, int y, int code, int alpha) { return draw_icon(ram, inside, x, y, u32(code), alpha); });
        r += 2 * size;
    }
    if (end != 0)
        fight::text_clips.clear();
}

} // namespace t4r
