// The films' captions and the story's talks, ported from docs/specs/text.md §9.

#include "fight/film_captions.h"

#include <algorithm>
#include <initializer_list>

namespace t4r::fight {

namespace {

constexpr u32 kSlower = 0x1CCAF30, kNext = 0x1CCAF34, kFirstText = 0x1CCAF3C; // the film's: 50 pictures for 60; the caption to come; its file's first text
constexpr u32 kTexts = 0x39B128, kTextCount = 0x39B228, kNoText = 0x356984;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a) const { return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0); }
};

} // namespace

u32 film_text(std::span<const u8> ram, s32 n) {
    return n > s32(rd32(ram, kTextCount)) - 1 ? rd32(ram, kNoText) : rd32(ram, kTexts + 4 * u32(n));
}

u32 caption_light(u32 from, u32 to, u32 flags, u32 now, u32 first) {
    const auto part = [](s32 a, s32 b) { return b == 0 ? (a < 0 ? 1 : -1) : a / b; }; // the EE's own answer to a division by 0
    if (first != 0 && (flags & 0xF) == 4) // the line that is already there while the second comes
        return 0x80;
    const s32 gone = s32(now - from) * 0x80;
    if (flags & 0x100)
        return u32(part(gone, s32(to - from)));
    if (flags & 0x200)
        return u32(std::max(0x80 - part(gone, s32(to - from) - 3), 0));
    return 0x80;
}

void captions_page(std::span<u8> ram, StepCall call, u32 on) {
    const Out out{ram, call};
    u32 to = out(0x251088, {2});
    wr32(ram, 0x357A40, on);
    const auto put = [&](u64 v) { wr64(ram, to & 0x01FFFFFF, v), to += 8; };
    // Context 2 draws into the page the display lays over the film, emptied first; or into the screen again.
    for (const u64 v : {u64(0x1000000000008002), u64(0xE), u64(s64(s32(on * 0x122))) | 0xA0000, u64(0x4D), u64(on) << 32 | 0x3A00008C, u64(0x4F)})
        put(v);
    if (on != 0)
        for (const u64 v : {u64(0x1183400000000003), u64(0xE), u64(0x31002), u64(0x48), u64(0x44), u64(0x43), u64(0), u64(1), u64(0x2400000000008001), u64(0x55),
                            u64(0x72006C00), u64(0x8E009400)})
            put(v);
    out(0x2510A8, {to, 2});
}

void text_box_print_lit(std::span<u8> ram, StepCall call, u32 box, u32 text, u32 font, u32 colour, u32 light, u32 sp) {
    const Out out{ram, call};
    out(0x2320E0, {0, 0x988});
    const u32 page = sp + 0x20, rows = sp; // the original's page is in the scratch pad
    wr32(ram, rows, page + 8);
    out(0x234CA8, {page, text, box, font, rows});
    out(0x22BAF8, {0x357280, font, colour});
    u32 row = rd32(ram, page + 4);
    for (s32 n = s32(rd32(ram, page)); n > 0; n--, row += 0x98)
        out(0x234C78, {row, light});
}

void film_caption(std::span<u8> ram, StepCall call, s32 text, u32 light, u32 place, u32 sp) {
    const Out out{ram, call};
    const u32 at = out(0x1FED98, {u32(text) - rd32(ram, kFirstText)});
    if (at == 0)
        return;
    int lines = 1;
    for (u32 c = at; ram[c] != 0 && ram[c] != 5; c++) {
        if (ram[c] == '\n')
            lines++;
        else if (ram[c] != '\r' && out(0x1EC678, {ram[c]}) != 0) // a letter of two bytes
            c++;
    }
    u32 y = 0x160;
    if (lines == 1)
        y = place == 4 ? 0x160 : place == 3 ? 0xC4 : place == 5 ? 0x17E : 0x16E;
    else if (lines == 2)
        y = place == 1 ? 100 : place == 2 ? 0xFA : place == 3 ? 0xB6 : 0x160;
    else if (lines == 3)
        y = place == 1 ? 0x5A : 0x156;
    out(0x2346E8, {sp, 0, y, 0x280, 0x30, 1, 1, 4});
    out(0x2347A8, {sp, at, 7, 7, light});
}

void film_captions(std::span<u8> ram, StepCall call, s32 picture) {
    const Out out{ram, call};
    out(0x22AAA8, {1});
    u32 r = rd32(ram, kNext);
    const auto time = [&](u32 at) {
        const s32 t = s16(rd16(ram, at));
        return rd32(ram, kSlower) != 0 ? t * 50 / 60 : t;
    };
    while (r != 0 && picture >= time(r + 4)) // those that are over
        r = s16(rd16(ram, r + 8 + 6)) < 0 ? 0 : r + 8;
    if (r != 0 && picture >= time(r + 2)) {
        const u32 flags = rd16(ram, r), from = u32(time(r + 2)), to = u32(time(r + 4)), text = u32(s32(s16(rd16(ram, r + 6))));
        const u32 light = out(0x229330, {from, to, flags, u32(picture), 0}), colour = flags & 0x400 ? 0 : 7;
        const u32 kind = flags & 0xF;
        static constexpr u8 kPlaces[9] = {0, 3, 1, 1, 2, 2, 2, 4, 5};
        out(0x2293B0, {text, light, colour, flags, kind < 9 ? kPlaces[kind] : 0u});
        if (kind >= 4 && kind <= 6) // the second of two: the first stays above it
            out(0x2293B0, {text - 1, out(0x229330, {from, to, flags, u32(picture), 1}), colour, flags, 1});
        if (kind == 8)
            out(0x2293B0, {text - 1, light, colour, flags, 4});
    }
    wr32(ram, kNext, r);
    out(0x22AAA8, {0});
}

void talk_line(std::span<u8> ram, StepCall call, u32 font, u32 colour, u32 y, u64 id, u32 sp) {
    const Out out{ram, call};
    const u32 box = sp, words = sp + 0x20;
    out(0x2346E8, {box, 0, y, 0x280, 0x18, 1, 1, 4});
    if (id >= 0xF1)
        return;
    out(0x248758, {u32(id), words});
    out(0x234710, {box, words, font, colour});
}

} // namespace t4r::fight
