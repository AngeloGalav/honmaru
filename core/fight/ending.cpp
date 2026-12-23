// The end of the game (J8.5), ported from docs/specs/ending.md.

#include "fight/ending.h"

#include <algorithm>
#include <array>
#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kGame = 0x2A8BF8, kFrames = 0x3578BC, kWait = 0x3578C0, kSoundOff = 0x3578C4;
constexpr u32 kLines = 0x2DE0B0, kUsed = kLines + 0x600, kFree = kLines + 0x604, kSpeed = kLines + 0x608, kGap = kLines + 0x60C,
              kLast = kLines + 0x610;
constexpr u32 kCredits = 0x1D83E48; // +0 step, +4 wait, +8 frames, +0xC the next name

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    void state(u32 s) const { (*this)(0x197A18, {s}); }
};

s32 half(ByteSpan ram, u32 a) { return s16(rd16(ram, a)); }
s32 word(ByteSpan ram, u32 a) { return s32(rd32(ram, a)); }
F real(ByteSpan ram, u32 a) { return F::raw(rd32(ram, a)); }
void put(std::span<u8> ram, u32 a, F v) { wr32(ram, a, v.bits); }

} // namespace

void ending_files(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 step : {0x2049B0u, 0x204A00u, 0x204A40u})
        out(step);
    if (const u32 mode = rd32(ram, kGame); mode <= 10)
        out(0x204C18, {mode == 7 ? 0x1970EC0u : mode == 9 ? 0x198EF40u : 0x19E6B00u});
}

void ending_picture(std::span<u8> ram, StepCall call, const u32* v, u32 scale) {
    constexpr u32 kCount = 0x356978;
    if (word(ram, kCount) >= 8 || v[0] >= 3)
        return;
    const u32 to = Out{ram, call}(0x205CE8, {0x94}) + 0x28 * rd32(ram, kCount);
    wr32(ram, kCount, rd32(ram, kCount) + 1);
    for (u32 k = 0; k < 7; k++)
        wr32(ram, to + 4 * k, v[k]);
    wr32(ram, to + 0x1C, scale);
}

void ending_picture_show(std::span<u8> ram, StepCall call) {
    Out{ram, call}(0x1FE0A8, {0, 0, 0x1400, 0xE00, 0xFFFFFF0, 0x100, 0x100}, {0x3F800000});
}

void ending_picture_ready(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x24F0A0) == 0)
        return;
    const u32 a = out(0x205CE8, {0x92}), b = out(0x205CE8, {0x93});
    if (out(0x24F220, {a, b, 3}) == 0) {
        wr32(ram, 0x356978, 0);
        out(0x24F090);
    }
}

void ending_frame(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kText = 0x30F720; // "%A%F%C%H%V%s"
    // The staff's sound goes off a second before the end.
    const auto count_down = [&] {
        if (rd32(ram, kSoundOff) == 0 && word(ram, kWait) < 61) {
            out(0x223C28, {0x1A});
            wr32(ram, kSoundOff, 1);
        }
        const s32 left = word(ram, kWait);
        wr32(ram, kWait, u32(left - 1));
        if (left <= 0)
            out.state(4);
    };
    switch (out(0x197A28)) {
    case 0:
        out(0x1A8F30);
        out(0x197A58, {1});
        out(0x1BB6C0, {0});
        out(0x214548, {1});
        out(0x205898);
        wr32(ram, kSoundOff, 0);
        out(0x265140);
        if (rd32(ram, kGame) == 0) {
            out(0x1FE228);
            out.state(1);
        } else {
            wr32(ram, kWait, 60);
            out.state(3);
        }
        break;
    case 1:
        if (out(0x1FE260) == 0)
            break;
        out(0x1FE280);
        wr32(ram, kFrames, 0);
        wr32(ram, kWait, 420);
        out.state(2);
        break;
    case 2: {
        // Each line flashes in: white over its colour, fading from the frame it starts in.
        const s32 first = word(ram, kFrames);
        const auto flash = [](s32 since) { return since <= 0 ? 0 : std::max(255 - 4 * since, 1); };
        const auto centred = [&](u32 text, u32 width) { return 0x140 - ((out(0x22B330, {text}) * width) >> 1); };
        const auto line = [&](s32 since, u32 text, u32 font, u32 white, u32 color, u32 y, u32 alpha, u32 width) {
            const s32 a = flash(since);
            if (a <= 0)
                return;
            out(0x22BAF8, {kText, u32(a), font, white, centred(text, width), y, text});
            out(0x22BAF8, {kText, alpha, font, color, centred(text, width), y, text});
        };
        wr32(ram, kFrames, u32(first + 1));
        line(first - 19, 0x3567C8, 3, 0x18, 0x12, 0x40, 0xFF, 0x34); // YOU ARE
        line(word(ram, kFrames) - 40, 0x3567D0, 3, 0x18, 0x12, 0x86, 0xFF, 0x34);
        line(word(ram, kFrames) - 60, 0x30F730, 3, 0x18, 0x12, 0xCC, 0xFF, 0x34);
        out(0x1FE178);
        const u32 time = rd32(ram, kGame + 0x40) * 100 / 60;
        const u32 slot = out(0x1E2DE8, {rd32(ram, 0x2A9420 + 4 * ram[kGame + 0x2D])});
        if (const s32 a = flash(word(ram, kFrames) - 80); a > 0)
            for (u32 alpha : {u32(a), 0xC0u}) {
                const u32 x = centred(0x30F740, 0x34);
                wr32(ram, sp, u32(s32(time) % 100));
                out(0x22BAF8, {0x30F750, alpha, 3, 0x10, x, 0x154, u32(s32(time) / 6000), u32(s32(time) / 100 % 60)});
            }
        out(0x1FDB90, {slot});
        line(word(ram, kFrames) - 80, 0x3567D8, 2, 5, 5, 0x122, 0x7F, 0x1B); // RESULT
        count_down();
        if (rd32(ram, kWait) == 60)
            out(0x250C78, {0x3E, 0, 0, 0});
        break;
    }
    case 3: count_down(); break;
    case 4:
        out(0x1BE528);
        out(0x214548, {0});
        if (rd32(ram, kGame) == 2) { // the story: the staff's names
            wr32(ram, kWait, 1);
            out.state(5);
            out(0x265190);
        } else {
            out.state(7);
        }
        [[fallthrough]];
    case 5:
        out(0x2653F8);
        if (out(0x1DE518, {0}) != 0 || out(0x1DE518, {1}) != 0 || out(0x265128) != 0)
            out.state(7);
        break;
    case 6:
        if (out(0x2695A8) == 0 || out(0x201BA0) == 0)
            break;
        out(0x2028B8);
        out.state(7);
        break;
    case 7:
        for (u32 sound : {0x1Du, 0x2Au, 0x1Eu, 0x2Bu})
            out(0x215528, {sound});
        out(0x1FE2E0);
        out(0x1DE768);
        out(0x1FDAC8);
        break;
    default: break;
    }
}

void lines_setup(std::span<u8> ram) {
    wr32(ram, kUsed, 0);
    wr32(ram, kFree, 0);
    for (u32 k = 0; k < 64; k++) {
        const u32 line = kLines + 0x18 * k, head = rd32(ram, kFree);
        wr32(ram, line, 0);
        wr32(ram, line + 4, head);
        if (head != 0)
            wr32(ram, head, line);
        wr32(ram, kFree, line);
    }
    wr32(ram, kLast, 0);
    wr32(ram, kSpeed, 0x3FC00000);
    wr32(ram, kGap, 0);
}

namespace {

void move_line(std::span<u8> ram, u32 line, u32 from, u32 to) {
    const u32 before = rd32(ram, line), after = rd32(ram, line + 4);
    wr32(ram, before == 0 ? from : before + 4, after);
    if (after != 0)
        wr32(ram, after, before);
    wr32(ram, line, 0);
    const u32 head = rd32(ram, to);
    wr32(ram, line + 4, head);
    if (head != 0)
        wr32(ram, head, line);
    wr32(ram, to, line);
}

} // namespace

u32 line_take(std::span<u8> ram) {
    const u32 line = rd32(ram, kFree);
    if (line != 0)
        move_line(ram, line, kFree, kUsed);
    return line;
}

void line_drop(std::span<u8> ram, u32 line) { move_line(ram, line, kUsed, kFree); }

void line_glow(std::span<u8> ram, StepCall call, u32 font, s32 x, u32 y, u32 color, u32 text, s32 alpha) {
    const Out out{ram, call};
    constexpr u32 kFormat = 0x32ACE8;
    if (alpha < 0x80) {
        const u32 blur = u32(alpha > 0x40 ? 0x80 - alpha : alpha);
        out(0x22BAF8, {kFormat, font, u32(x + 2), y, color, blur, text});
        out(0x22BAF8, {kFormat, font, u32(x - 2), y, color, blur, text});
    }
    out(0x22BAF8, {kFormat, font, u32(x), y, color, u32(alpha), text});
}

void lines_draw(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 line = rd32(ram, kUsed); line != 0;) {
        const u32 next = rd32(ram, line + 4), font = u32(half(ram, line + 0x12)), color = u32(half(ram, line + 0x10)), text = rd32(ram, line + 0x14);
        const s32 x = ee::to_int(real(ram, line + 8)), y = ee::to_int(real(ram, line + 0xC));
        if (font == 8) { // the headings fade at both ends of the screen
            const s32 edge = F::raw(0x43600000) < real(ram, line + 0xC) ? 0x1B0 - y : y;
            out(0x264DB8, {font, u32(x), u32(y), color, text, u32(std::clamp(edge * 4, 0, 0x80))});
        } else {
            out(0x22BAF8, {0x32ACF8, font, u32(x), u32(y), color, text});
        }
        if (F() < real(ram, kGap) || rd32(ram, kLast) == 0) {
            put(ram, line + 0xC, real(ram, line + 0xC) - real(ram, kSpeed));
            if (real(ram, line + 0xC) < F::raw(0xC1C00000))
                out(0x264D48, {line});
        }
        line = next;
    }
    const F gap = real(ram, kGap) - real(ram, kSpeed);
    put(ram, kGap, gap < F() ? F() : gap);
}

void lines_add(std::span<u8> ram, StepCall call, u32 text, s32 x, s32 y, u32 font, u32 color, s32 gap) {
    if (const u32 line = Out{ram, call}(0x264CD0); line != 0) {
        wr16(ram, line + 0x12, u16(font));
        wr32(ram, line + 0x14, text);
        wr16(ram, line + 0x10, u16(color));
        put(ram, line + 8, ee::int_to_f(x));
        put(ram, line + 0xC, ee::int_to_f(y));
    }
    put(ram, kGap, ee::int_to_f(gap));
}

void credits_setup(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x264C30);
    out(0x264CA8, {}, {0x3FC00000});
    wr32(ram, kCredits, 0);
    wr32(ram, kCredits + 0xC, 0x32BF50);
    wr32(ram, kCredits + 8, 0);
    wr32(ram, kCredits + 4, 0);
}

void credits_card(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (const auto& [text, format, y] : {std::array<u32, 3>{0x32AD10, 0x32AD20, 0xC0}, {0x32AD38, 0x32AD60, 0xD0}}) {
        const s32 width = s32(out(0x22C2B0, {8, text}));
        out(0x22BAF8, {format, 8, u32((0x280 - width) / 2), y, 7});
    }
}

s32 credits_place(std::span<u8> ram, StepCall call, u32 align, u32 text, u32 font) {
    const auto width = [&] { return s32(Out{ram, call}(0x22C2B0, {font, text})); };
    switch (align) {
    case 0: return 0x48;
    case 1: return 0x20;
    case 2: return 0x140;
    case 3: return 0x136 - width();
    case 4: return (0x280 - width()) / 2;
    default: return 0;
    }
}

void credits_next(std::span<u8> ram, StepCall call, u32 state) {
    const Out out{ram, call};
    if (out(0x264BB0) == 0)
        return;
    const auto line = [&](u32 entry) { // a text, then its place, the gap after it and its font
        const u32 text = rd32(ram, entry), how = rd32(ram, entry + 4), font = u32(s32(s8(ram[entry + 5])));
        const u32 gap = rd32(ram, 0x32ADD8 + 4 * u32(s32(how << 24) >> 28));
        out(0x265048, {text, out(0x265250, {u32(s32(how << 28) >> 28), text, font}), 0x1D8, font, 7, gap});
    };
    line(rd32(ram, state + 0xC));
    if (const u32 entry = rd32(ram, state + 0xC); (rd32(ram, entry + 4) & 0xF) == 1) { // the other half of the line
        wr32(ram, state + 0xC, entry + 8);
        line(entry + 8);
    }
    wr32(ram, state + 0xC, rd32(ram, state + 0xC) + 8);
}

void credits_frame(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kStep = kCredits, kLeft = kCredits + 4;
    const u32 pressed = rd32(ram, ram[rd32(ram, 0x2A9420) + 0x19D] == 0 ? 0x356028 : 0x35602C);
    if (out(0x265118) != 0) {
        out(0x264EC0);
        if (word(ram, kCredits + 8) >= 0)
            wr32(ram, kCredits + 8, rd32(ram, kCredits + 8) + 1);
    }
    const auto to = [&](u32 step, u32 left) {
        wr32(ram, kLeft, left);
        wr32(ram, kStep, step);
    };
    const auto last = [&] { return (rd32(ram, rd32(ram, kCredits + 0xC) + 4) & 0xF) == 5; };
    const s32 left = word(ram, kLeft) - 1;
    const auto skip = [&] {
        to(8, 60);
        out(0x250C78, {0x3F, 0, 0, 0});
        out(0x222F80, {~0u, 60, 0});
    };
    switch (rd32(ram, kStep)) {
    case 1:
        wr32(ram, kLeft, u32(left));
        if (left >= 0)
            return;
        out(0x250CD8, {0x3D, 0, 0, 0});
        to(2, 60);
        break;
    case 2:
        out(0x2651C0);
        to(left >= 0 ? 2 : 3, left >= 0 ? u32(left) : 180);
        break;
    case 3:
        out(0x2651C0);
        wr32(ram, kLeft, u32(left));
        if (left < 0) {
            to(4, 60);
            out(0x250C78, {0x3E, 0, 0, 0});
        }
        break;
    case 4:
        out(0x2651C0);
        to(left >= 0 ? 4 : 5, left >= 0 ? u32(left) : 55);
        break;
    case 5: to(left >= 0 ? 5 : 6, left >= 0 ? u32(left) : 0); break;
    case 6:
        if (last()) {
            out(0x2650F0);
            to(7, 0);
            break;
        }
        out(0x2652D8, {kCredits});
        if (pressed & 0x800)
            skip();
        break;
    case 7: { // the last line stays for 9 seconds
        const bool over = word(ram, kLeft) > 0x21C;
        wr32(ram, kLeft, rd32(ram, kLeft) + 1);
        if (over || (pressed & 0x800) != 0)
            skip();
        break;
    }
    case 8:
        if (!last())
            out(0x2652D8, {kCredits});
        to(left > 0 ? 8 : 9, left > 0 ? u32(left) : 0);
        break;
    default: break;
    }
}

} // namespace t4r::fight
