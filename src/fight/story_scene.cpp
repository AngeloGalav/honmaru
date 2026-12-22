// Story mode's scenes (J8.5), ported from docs/specs/fight_states.md §5.

#include "fight/story_scene.h"

#include <algorithm>
#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

constexpr u32 kScene = 0x2D6C18;
constexpr u32 kScenes = 0x329708; // per story: pictures, first voice, music, text file + 0x1B
constexpr u32 kFiles = 0x3296F8;  // the list of a scene's slots
constexpr u32 kHeld = kScene + 0xB4, kPressed = kScene + 0xB8;

// The scene's fields, from kScene.
enum : u32 {
    oLayout = 0x04,
    oTexts = 0x08,   // 4 texts in the file
    oPages = 0x18,   // 4 texts laid out
    oShown = 0x28,   // the pictures are drawn this frame
    oLines = 0x2C,   // subtitle lines, then 8 bytes each: row, first and last frame
    oInfo = 0xB0,    // the scene's entry of kScenes
    oState = 0xC0,   // 0 next picture, 1 showing, 2 ending, 3 over
    oPicture = 0xC4,
    oNext = 0xC8,
    oVoice = 0xCC,   // 0 none, 1 to start, 2 started
    oFrame = 0xD0,
    oFrames = 0xD4,
    oFadeLeft = 0xD8,
    oFade = 0xDC,    // 0 out, 1 in, 2 black at once, 3 none
    oFadeNext = 0xE0,
    oRest = 0xE4,    // frames to stay after the last line
    oDark = 0xE8,
    oGlow = 0xEC,    // the layout object that glows, its alpha and the alpha's step
};

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

bool theater(const Out& out) { return out(0x1978A0) == 13; } // the same scenes, seen from the Theater

// The next step: a state of the fight mode, or the Theater's own.
void go(const Out& out, u32 fight_state, u32 theater_step) {
    const u32 menu = out(0x212598);
    if (theater(out))
        wr32(out.ram, menu + 4, theater_step);
    else
        out(0x197A18, {fight_state});
}

} // namespace

u32 scene_state_begin(std::span<u8> ram, StepCall call, u32 g) {
    const Out out{ram, call};
    out(0x224C60, {1});
    if (!theater(out) && ram[g + 0x1A] != 0 && rd32(ram, kScenes + 16 * out(0x1DEA28) + 8) == 0x28) {
        out(0x197A18, {3}); // seen already: on to the fight
        return 1;
    }
    out(0x214548, {3});
    out(0x2021F0, {3});
    out(0x213E08, {3});
    out(0x215528, {0x60});
    out(0x202060, {kFiles, 0});
    out(0x1FEC88);
    out(0x2028B8);
    if (!theater(out))
        ram[g + 0x1A] = 1;
    go(out, 26, 0x18);
    return 0;
}

u32 scene_state_load(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 story = out(0x1DEA28);
    wr32(ram, kScene + oInfo, kScenes + 16 * story);
    if (out(0x248C80, {kScene}) != 0) // it speaks
        out(0x201AD0, {0x60, story, story, 1});
    out(0x202130, {kFiles, 0, story, story});
    out(0x249DB8, {story});
    go(out, 27, 0x19);
    return 0;
}

u32 scene_state_wait(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x248C80, {kScene}) != 0 && out(0x201A88, {0x60}) == 0)
        return 0;
    if (out(0x1FEC68) == 0 || out(0x201F18, {kFiles, 0}) == 0)
        return 0;
    out(0x248EC0, {kScene});
    go(out, 28, 0x1A);
    return 0;
}

u32 scene_state_play(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (s32(rd32(ram, kScene + oPicture)) > 3)
        return 0;
    wr32(ram, kHeld, 0);
    wr32(ram, kPressed, 0);
    if (theater(out)) {
        wr32(ram, kHeld, rd32(ram, 0x356050));
        wr32(ram, kPressed, rd32(ram, 0x356054));
    } else {
        for (u32 p = 0; p < 2; p++)
            if (out(0x197BF0, {p}) != 0) { // who plays
                wr32(ram, kHeld, rd32(ram, kHeld) | rd32(ram, 0x356020 + 4 * p));
                wr32(ram, kPressed, rd32(ram, kPressed) | rd32(ram, 0x356028 + 4 * p));
            }
    }
    out(0x249480, {kScene});
    if (const u32 glow = rd32(ram, kScene + oGlow); glow != 0) {
        const ee::F alpha = ee::F::raw(rd32(ram, kScene + 0xF0)) + ee::F::raw(rd32(ram, kScene + 0xF4));
        const u32 v = ee::max(ee::min(alpha.bits, 0x3F800000), 0x3E800000);
        wr32(ram, kScene + 0xF0, v);
        wr32(ram, glow + 0x5C, v);
    }
    if (rd32(ram, kScene + oPages + 4 * rd32(ram, kScene + oPicture)) != 0 && rd32(ram, kScene + oDark) == 0)
        out(0x248DE0, {kScene});
    return 0;
}

void scene_draw(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    const u32 layout = rd32(ram, kScene + oLayout);
    if (layout != 0 && rd32(ram, kScene + oShown) != 0) {
        constexpr u32 k200 = 0x43480000, k2048 = 0x45000000;
        const u32 world = sp + 0x10, view = sp + 0x50;
        out(0x235810, {world}, {k200});
        wr32(ram, sp, rd32(ram, 0x355A98));
        out(0x1D5EE0, {view}, {k200, 0x3F800000, rd32(ram, 0x355A9C), k2048, k2048, 0, rd32(ram, 0x355AA0), k200});
        out(0x235610, {world, view});
        const u32 picture = out(0x2358F8, {rd32(ram, kScene + oLayout), rd32(ram, kScene + oPicture)});
        if (picture != 0)
            out(0x236828, {picture});
        out(0x2359A0, {rd32(ram, kScene + oLayout)});
        out(0x22BAF8, {0x3296E8, 0x201, 0x195, 6, 7});
    }
    wr32(ram, kScene + oShown, 0);
}

bool scene_fade(std::span<u8> ram, StepCall call, u32 o) {
    const Out out{ram, call};
    bool busy = rd32(ram, o + oFade) < 3;
    if (const u32 next = rd32(ram, o + oFadeNext); rd32(ram, o + oFade) != next) {
        wr32(ram, o + oFade, next);
        busy = busy || next < 3;
        switch (next) {
        case 0:
            out(0x250C78, {90, 0, 0, 0});
            wr32(ram, o + oFadeLeft, 90);
            out(0x225188);
            wr32(ram, o + oVoice, 0);
            break;
        case 1:
            out(0x250CD8, {90, 0, 0, 0});
            wr32(ram, o + oDark, 0);
            wr32(ram, o + oFadeLeft, 90);
            break;
        case 2:
            out(0x250D40, {0, 0, 0}, {0x43000000});
            wr32(ram, o + oFadeLeft, 1);
            break;
        default:
            break;
        }
    }
    const s32 left = s32(rd32(ram, o + oFadeLeft) - 1);
    wr32(ram, o + oFadeLeft, u32(left));
    if (left > 1)
        return busy;
    if (const u32 now = rd32(ram, o + oFade); now == 0 || now == 2)
        wr32(ram, o + oDark, 1);
    wr32(ram, o + oFadeNext, 3);
    wr32(ram, o + oFadeLeft, 0xFFFFFFFF);
    return busy;
}

void scene_step(std::span<u8> ram, StepCall call, u32 o) {
    const Out out{ram, call};
    bool busy = out(0x249260, {o}) != 0;
    if (s32(rd32(ram, o + oFadeLeft)) < 1 && out(0x248C70, {o}) == 0 &&
        (out(0x248C80, {o}) == 0 || out(0x2251B8, {1}) != 0)) // the lines and the voice are over
        wr32(ram, o + oRest, rd32(ram, o + oRest) - 1);
    if (rd32(ram, o + oDark) == 0)
        wr32(ram, o + oShown, 1);
    if (rd32(ram, kPressed) & 0x800) { // Start skips it all
        wr32(ram, o + oState, 3);
        wr32(ram, o + oFadeNext, 2);
        busy = false;
    }
    if (busy)
        return;
    const u32 state = rd32(ram, o + oState);
    wr32(ram, o + 0xBC, state);
    constexpr u32 kSteps[4] = {0x2490A8, 0x249150, 0x2493B0, 0x2493F8};
    if (state < 4)
        out(kSteps[state], {o});
    out(0x248CD0, {o});
}

void scene_picture(std::span<u8> ram, StepCall call, u32 o) {
    const Out out{ram, call};
    const u32 next = rd32(ram, o + oNext);
    if (rd32(ram, o + oPicture) == next)
        return;
    if (s32(next) < 0 || s32(next) >= s32(rd32(ram, rd32(ram, o + oInfo)))) {
        wr32(ram, o + oState, 2);
        return;
    }
    wr32(ram, o + oPicture, next);
    out(0x248F20, {o});
    wr32(ram, o + oFrame, 0xFFFFFFFF);
    if (rd32(ram, o + oGlow) != 0) {
        wr32(ram, o + 0xF4, 0);
        wr32(ram, o + 0xF0, 0x3E800000);
    }
    wr32(ram, o + oDark, 0);
    out(0x248C98, {o});
    out(0x225188);
    wr32(ram, o + oVoice, 0);
    wr32(ram, o + oState, 1);
    wr32(ram, o + oFadeNext, 1);
}

void scene_picture_run(std::span<u8> ram, StepCall call, u32 o) {
    const Out out{ram, call};
    if (rd32(ram, o + oFrame) < 20 && out(0x248C80, {o}) != 0 && out(0x2251B8, {1}) == 0 &&
        s32(rd32(ram, o + oVoice)) <= 0)
        wr32(ram, o + oVoice, 1);
    if (out(0x248C70, {o}) != 0) { // lines still to come: Cross hurries them
        wr32(ram, o + oFrame, rd32(ram, o + oFrame) + (rd32(ram, kHeld) & 0x20 ? 20 : 1));
        return;
    }
    if (rd32(ram, o + oGlow) != 0)
        wr32(ram, o + 0xF4, rd32(ram, 0x355A94));
    if ((rd32(ram, kPressed) & 0x20) == 0 && out(0x248D88, {o}) == 0)
        return;
    wr32(ram, o + oNext, rd32(ram, o + oPicture) + 1);
    out(0x222FC0, {60});
    wr32(ram, o + oVoice, 0);
    if (s32(rd32(ram, o + oNext)) < s32(rd32(ram, rd32(ram, o + oInfo)))) {
        wr32(ram, o + oState, 0);
        wr32(ram, o + oFadeNext, 0);
    } else {
        wr32(ram, o + oState, 2);
    }
}

void scene_ending(std::span<u8> ram, StepCall call, u32 o) {
    const Out out{ram, call};
    wr32(ram, o + oFadeNext, 0);
    out(0x222FC0, {60});
    wr32(ram, o + oVoice, 0);
    out(0x222F80, {0xFFFFFFFF, 60, 0});
    wr32(ram, o + oState, 3);
}

void scene_end(std::span<u8> ram, StepCall call, u32 o) {
    const Out out{ram, call};
    if (s32(rd32(ram, o + oFadeLeft)) > 0)
        return;
    wr32(ram, o + oDark, 1);
    if (rd32(ram, o + oVoice) == 1)
        return;
    out(0x224B58, {1});
    wr32(ram, o + oVoice, 0);
    out(0x222F60, {0});
    go(out, 3, 0xB);
}

void scene_voice(std::span<u8> ram, StepCall call, u32 o) {
    const Out out{ram, call};
    if (rd32(ram, o + oVoice) == 1) {
        const auto first = [&] { return rd32(ram, rd32(ram, o + oInfo) + 4); };
        if (out(0x248C80, {o}) != 0 && out(0x2251B8, {1}) == 0)
            out(0x224A48, {0, first() + rd32(ram, o + oPicture), 1, 0x100});
        out(0x248C98, {o});
        if (first() == 0x1E00 && rd32(ram, o + oPicture) == 1)
            wr32(ram, o + oRest, 120);
    }
    if (const u32 v = rd32(ram, o + oVoice); v - 1 < 2)
        wr32(ram, o + oVoice, v + 1);
}

void scene_start(std::span<u8> ram, StepCall call, u32 o) {
    const Out out{ram, call};
    out(0x225188);
    out(0x222EF0, {rd32(ram, rd32(ram, o + oInfo) + 8)});
    wr32(ram, o + oFrame, 0xFFFFFFFF);
    wr32(ram, o + oFade, 3);
    wr32(ram, o + oDark, 1);
    wr32(ram, o + oState, 0);
    wr32(ram, o + oRest, 0xFFFFFFFF);
    wr32(ram, o + oPicture, 0xFFFFFFFF);
    wr32(ram, o + oNext, 0);
    wr32(ram, o + oFadeNext, 3);
    wr32(ram, o + oVoice, 0);
}

void scene_time_lines(std::span<u8> ram, StepCall call, u32 o) {
    const Out out{ram, call};
    const u32 text = rd32(ram, o + oPages + 4 * rd32(ram, o + oPicture));
    if (text == 0)
        return;
    const s32 pages = s32(rd32(ram, text));
    wr32(ram, o + oFrames, 0);
    u32 page = rd32(ram, text + 8), at = 0, n = 0;
    bool blank = false, spoke = false; // the row before was blank, a row had text
    for (s32 p = 0; p < pages; p++, page += 8) {
        const s32 rows = s32(rd32(ram, page));
        u32 row = rd32(ram, page + 4);
        wr32(ram, o + oFrames, 0);
        for (s32 i = 0; i < rows; i++, n++, row += 0x98) {
            const u32 e = o + 0x30 + 8 * n;
            wr32(ram, e, row);
            wr32(ram, e + 4, 0);
            const bool empty = out(0x234A28, {row}) != 0;
            // A row takes 150 frames; the first blank one after text a pause of 75.
            const u32 lasts = !empty ? 150 : spoke && !blank ? 75 : 0;
            if (lasts != 0) {
                wr16(ram, e + 4, u16(at));
                at += lasts;
                wr16(ram, e + 6, u16(at));
                wr32(ram, o + oFrames, u32(s32(s16(at))));
            }
            spoke = spoke || !empty;
            blank = empty;
        }
    }
    wr32(ram, o + oLines, n);
}

void scene_subtitles(std::span<u8> ram, StepCall call, u32 o) {
    const Out out{ram, call};
    constexpr u32 kAlpha = 0x357AE4; // of the line that appears
    const u32 lines = rd32(ram, o + oLines);
    out(0x2350B0, {rd32(ram, o + oPages + 4 * rd32(ram, o + oPicture))});
    const ee::F step = ee::F::raw(rd32(ram, 0x355A90));
    for (u32 e = o + 0x30; e != o + 0x30 + 8 * lines; e += 8) {
        if (out(0x234A28, {rd32(ram, e)}) != 0)
            continue;
        const s32 from = s16(rd16(ram, e + 4)), to = s16(rd16(ram, e + 6)), now = s32(rd32(ram, o + oFrame));
        if (from >= now)
            continue;
        u32 alpha = 0x43000000;
        if (to >= now) {
            if (from + 1 == now)
                wr32(ram, kAlpha, 0);
            alpha = ee::min((ee::F::raw(rd32(ram, kAlpha)) + step).bits, 0x43000000);
            wr32(ram, kAlpha, alpha);
        }
        out(0x234C78, {rd32(ram, e), u32(ee::to_int(alpha))});
    }
}

void scene_text_build(std::span<u8> ram, StepCall call, u32 data) {
    const Out out{ram, call};
    const u32 texts = data + rd32(ram, data + 4);
    const s32 parts = s32(rd32(ram, data)) - 1; // the texts, then where each one's rows go
    const s32 count = s32(out(0x257D70, {texts}));
    s32 i = 0;
    for (; i < count; i++)
        wr32(ram, kScene + oTexts + 4 * u32(i), out(0x257D48, {u32(i), texts}));
    for (; i < 4; i++)
        wr32(ram, kScene + oTexts + 4 * u32(i), 0);
    for (u32 k = 0; s32(k) < parts; k++) {
        const u32 text = rd32(ram, kScene + oTexts + 4 * k);
        if (text == 0) {
            wr32(ram, kScene + oPages + 4 * k, 0);
            return;
        }
        const u32 places = data + rd32(ram, data + 8 * (k + 1) + 4);
        if (places == 0)
            return;
        out(0x249730, {k, text, places});
    }
}

void scene_text_page(std::span<u8> ram, StepCall call, u32 i, u32 text, u32 places, u32 sp) {
    const Out out{ram, call};
    const u32 size = out(0x235218, {sp, sp + 4, sp + 8, text});
    const u32 to = out(0x213E70, {3, size, (i + 7) | 0x70000, 0x10});
    wr32(ram, kScene + oPages + 4 * i, to);
    if (to == 0)
        return;
    const u32 pages = to + 12 * rd32(ram, sp), count = rd32(ram, sp + 4);
    out(0x234928, {places, count});
    out(0x235008, {to, text, places, 7, pages, pages + 8 * count});
}

void text_pages_build(std::span<u8> ram, StepCall call, u32 to, u32 text, u32 places, u32 color, u32 lines, u32 rows,
                      u32 sp) {
    const Out out{ram, call};
    wr32(ram, sp, rows);
    wr32(ram, to + 4, color);
    wr32(ram, to + 8, lines);
    wr32(ram, to, 0);
    for (places += 0x20; s32(out(0x2349D8, {text})) < 4; places += 0x20, lines += 8) {
        text = out(0x234CA8, {lines, text, places, color, sp});
        wr32(ram, to, rd32(ram, to) + 1);
    }
}

u32 text_page_build(std::span<u8> ram, StepCall call, u32 page, u32 text, u32 place, u32 font, u32 rows_at) {
    const Out out{ram, call};
    const auto s = [&](u32 at) { return s32(rd32(ram, at)); };
    const u32 first = rd32(ram, rows_at);
    const s32 width = s(place + 8), height = s(place + 0xC);
    u32 row = first, stop;
    wr32(ram, page, 0);
    wr32(ram, page + 4, first);
    while (s32(stop = out(0x2349D8, {text})) < 3) {
        wr32(ram, page, rd32(ram, page) + 1);
        text = out(0x234B20, {row, text, font, u32(width)});
        row += 0x98;
    }
    wr32(ram, rows_at, row);
    if (stop == 3)
        text++;
    const s32 line = ram[out(0x22C210, {font}) + 7], count = s(page);
    const u32 across = rd32(ram, place + 0x10), down = rd32(ram, place + 0x14); // where the text sits in its box
    s32 x = s(place), y = s(place + 4);
    const auto each = [&](auto&& f) {
        for (s32 i = 0; i < count; i++)
            f(first + 0x98 * u32(i));
    };
    if (across == 1) {
        x += width >> 1;
    } else if (across == 2) {
        x += width;
    } else if (across == 3) { // justified to the longest row
        s32 longest = 0;
        each([&](u32 r) { longest = std::max(longest, s32(out(0x22C2B0, {font, r + 0x18}))); });
        x += (width - longest) / 2;
        each([&](u32 r) {
            const s32 left = longest - s32(out(0x22C2B0, {rd32(ram, r + 0x14), r + 0x18})), gaps = s(r + 0x10);
            if (gaps > 0) {
                wr32(ram, r + 8, u32(left / gaps));
                wr32(ram, r + 0xC, u32(left % gaps));
            }
        });
    }
    s32 full = 0, gap = 0;
    each([&](u32 r) { full += ram[r + 0x18] != 0; });
    const s32 rest = height - line * full, between = count - 1;
    if (down == 0) {
        gap = between != 0 ? rest / between : 0;
        y += (rest - gap * between) >> 1;
    } else if (down <= 3) {
        gap = s(place + 0x18);
        if (down == 2)
            y += (rest - gap * between) >> 1;
        else if (down == 3)
            y += rest - gap * between;
    }
    each([&](u32 r) {
        const s32 w = s32(out(0x22C2B0, {font, r + 0x18}));
        wr32(ram, r + 4, u32(y));
        if (ram[r + 0x18] != 0)
            y += line;
        wr32(ram, r, u32(across == 1 ? x - (w >> 1) : across == 2 ? x - w : x));
        y += gap;
    });
    return text;
}

u32 text_row_build(std::span<u8> ram, StepCall call, u32 row, u32 text, u32 font, s32 width, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kSpace = 0x357298, kJoin = 0x3572A0;
    const u32 body = row + 0x18;
    ram[body] = 0;
    wr32(ram, row + 0x14, font);
    wr32(ram, row + 8, out(0x22C2B0, {font, kSpace}));
    wr32(ram, row + 0x10, 0xFFFFFFFF); // the gaps between words
    s32 total = 0;
    u32 stop = out(0x2349D8, {text});
    while (s32(stop) < 2) {
        if (s32(rd32(ram, row + 0x10)) >= 0)
            out(0x22B078, {body, kJoin});
        const u32 next = out(0x234A90, {row, sp, text});
        total += s32(out(0x22C2B0, {font, sp}));
        if (width < total) {
            if (ram[body] == 0) { // one word too long for the row is dropped
                text = next;
                stop = out(0x2349D8, {text});
                ram[body] = ' ';
                ram[body + 1] = 0;
            }
            break;
        }
        out(0x22B078, {body, sp});
        text = next;
        wr32(ram, row + 0x10, rd32(ram, row + 0x10) + 1);
        stop = out(0x2349D8, {text});
    }
    out(0x235488, {row, u32(width)});
    return stop == 2 ? text + 1 : text;
}

u32 text_is_blank(std::span<u8> ram, StepCall call, u32 row) {
    const Out out{ram, call};
    for (u32 at = row + 0x18; ram[at] != 0; at++)
        if (out(0x1EC678, {u32(s32(s8(ram[at])))}) != 0 || ram[at] != ' ')
            return 0;
    return 1;
}

void voices_stop(std::span<u8> ram, u32 only_waiting) {
    u32 bits[2] = {}; // the second half's twelve, then the first's
    for (u32 i = 0; i < 36; i++) {
        const u32 at = 0x1CCA6B8 + 12 * i;
        if (only_waiting != 0 && rd16(ram, at) < 2)
            continue;
        wr16(ram, at, 0);
        bits[i < 12] |= 1u << (i < 12 ? i : i - 12);
    }
    const u32 queued = rd32(ram, 0x1CCA8D8);
    if ((bits[0] | bits[1]) == 0 || s32(queued) >= 12)
        return;
    const u32 to = rd32(ram, 0x1CCA8E4);
    wr32(ram, to, bits[0]);
    wr32(ram, to + 4, bits[1]);
    wr32(ram, 0x1CCA8E4, to + 8);
    wr32(ram, 0x1CCA8D8, queued + 1);
}

} // namespace t4r::fight
