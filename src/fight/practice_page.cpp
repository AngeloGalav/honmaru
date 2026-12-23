// What practice shows (J8.8), ported from docs/specs/practice.md §3, §4.

#include "fight/practice_page.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kOne = 0x3F800000;
constexpr u32 kPage = 0x2E0F60; // the page's drawing
constexpr u32 kDraw = kPage + 9, kMoved = kPage + 0xD, kLine = kPage + 0xE, kLast = kPage + 0xF, kSaid = kPage + 0x10,
              kOpening = kPage + 0x30;
constexpr u32 kNote = 0x357620, kSaveYes = 0x357624, kSaveAsk = 0x357628, kLeaveYes = 0x35762C, kLeaveAsk = 0x357630;
constexpr u32 kTitles = 0x357638, kStep = 0x35763C, kSettings = 0x357640;
constexpr u32 kHelpBox = 0x1E34168;
constexpr u32 kLeft[3] = {0x2E0E80, 0x2E0EA8, 0x2E0EC8}, kRight[3] = {0x2E0EF0, 0x2E0F18, 0x2E0F38}; // each line's two objects
constexpr s32 kLines[3] = {10, 8, 9};
constexpr u32 kPlain = 0x32CEE0, kChanged = 0x32CEF0; // colours of a value
constexpr u32 kBright = 0x32D020, kWhite = 0x32D030, kArrow = 0x32D040, kDim = 0x32D050, kLow = 0x32D060;
constexpr u32 kMarks = 0x1CE6240; // the recorder's list of objects
constexpr u32 kShown = 0x3573F4;

struct Page {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    u32 list() const { return rd32(ram, kPage + 4); }
    u32 find(u32 id) const { return (*this)(0x2358F8, {list(), id}); }
    void show(u32 id, u32 on = 1) const { wr16(ram, find(id) + 0x52, u16(on)); }
    void show(std::initializer_list<u32> ids, u32 on = 1) const {
        for (u32 id : ids)
            show(id, on);
    }
    void colour(u32 id, u32 from) const { (*this)(0x2368E8, {find(id), from}); }
    void picture(u32 id, u32 of) const {
        const u32 o = find(id);
        (*this)(0x236848, {o, find(of)});
    }
    void value(u32 id, u32 of, bool changed) const {
        colour(id, changed ? kChanged : kPlain);
        picture(id, of);
    }
    bool loaded() const { return (*this)(0x201A88, {0x6B}) != 0; }
    u32 set(u32 k) const { return rd32(ram, rd32(ram, kSettings) + k); }
    u32 page() const { return set(0x280); }
};

} // namespace

void practice_page_open(std::span<u8> ram, StepCall call) {
    const Page p{ram, call};
    wr32(ram, kPage + 0x44, 0x3F000000);
    wr32(ram, kOpening, 1);
    ram[kPage + 8] = 0;
    ram[kDraw] = 0;
    wr32(ram, kPage + 0x48, kOne);
    wr32(ram, kSettings, p(0x1AC2C8));
    if (!p.loaded())
        return;
    const u32 list = p.list();
    for (u32 k = 0; k < rd32(ram, list + 0x28); k++)
        wr32(ram, rd32(ram, list + 0x30 + 4 * k) + 0x5C, kOne);
    wr16(ram, kSaid, 0xFFFF);
    ram[kMoved] = 1;
    p(0x197660, {0xF});
}

u32 practice_page_line(ByteSpan ram) {
    const u32 page = rd32(ram, rd32(ram, kSettings) + 0x280);
    return page < 3 ? rd32(ram, kRight[page] + u32(4 * s32(s8(ram[kLine])))) : ~0u;
}

void practice_page_title(std::span<u8> ram, StepCall call) {
    const Page p{ram, call};
    const u32 page = p.page();
    if (page > 2)
        return;
    p.picture(ram[kTitles], ram[kTitles + page]);
    p.show(0xCB);
    p.show(0xCC, page != 1);
    p.show(0xCD, page == 0);
    p.picture(0xCB, page == 0 ? 0xCB : page == 1 ? 0xD2 : 0xD3);
    if (page == 2) {
        p.picture(0xCC, 0xCC);
        p.picture(500, 0x20C);
        p.show(500);
        p.picture(501, 501);
    }
    p.show(0x68, page != 1);
    p.show(0x69, page == 0);
    p.show(501, page != 1);
    p.show(502, page == 0);
}

void practice_page_help(std::span<u8> ram, StepCall call, u32 sp) {
    const Page p{ram, call};
    const s32 line = s8(ram[kLine]);
    const auto option = [&](u32 at, u32 n, u32 first) { return p.set(at) < n ? s32(first + p.set(at)) : -1; };
    const auto on_off = [&](u32 at, u32 off, u32 on) { return p.set(at) == 0 ? s32(off) : p.set(at) == 1 ? s32(on) : -1; };
    const auto ask = [&](u32 open, u32 yes, u32 plain, u32 asked) {
        return s32(rd32(ram, open) != 1 ? plain : rd32(ram, yes) == 1 ? asked + 1 : asked);
    };
    const auto save = [&](u32 plain) { return ask(kSaveAsk, kSaveYes, plain, 0xDB); };
    const auto leave = [&](u32 plain) { return ask(kLeaveAsk, kLeaveYes, plain, 0xDD); };
    s32 text = -1;
    const u32 page = p.page();
    constexpr u32 kFirst[3] = {0xA1, 0xB7, 0xC5};
    if (page < 3 && line >= 0 && line < 3)
        text = s32(kFirst[page]) + line;
    else if (page == 0)
        switch (line) {
        case 3: text = option(0x2D0, 11, 0xA4); break;
        case 4: text = on_off(0x29C, 0xAF, 0xD3); break;
        case 5: text = on_off(0x2A0, 0xB0, 0xD4); break;
        case 6: text = option(0x294, 3, 0xB1); break;
        case 7: text = on_off(0x298, 0xB4, 0xD5); break;
        case 8: text = save(0xB5); break;
        case 9: text = leave(0xB6); break;
        }
    else if (page == 1)
        switch (line) {
        case 3: text = option(0x2D8, 5, 0xBA); break;
        case 4: text = option(0x294, 3, 0xBF); break;
        case 5: text = on_off(0x298, 0xC2, 0xD6); break;
        case 6: text = save(0xC3); break;
        case 7: text = leave(0xC4); break;
        }
    else if (page == 2)
        switch (line) {
        case 3: text = option(0x2C8, 3, 0xC8); break;
        case 4: text = on_off(0x29C, 0xCB, 0xD7); break;
        case 5: text = option(0x294, 3, 0xCC); break;
        case 6: text = on_off(0x298, 0xCF, 0xD8); break;
        case 7: text = save(0xC3); break;
        case 8: text = leave(0xD1); break;
        }
    if (ram[kLine] != ram[kLast] || (line == 0 && text != s16(rd16(ram, kSaid)))) { // from its first letter
        p(0x248750, {u32(text), 0});
        wr16(ram, kSaid, u16(text));
    }
    p(0x248758, {u32(text), sp});
    p(0x234710, {kHelpBox, sp, 6, 7});
}

void practice_page_values(std::span<u8> ram, StepCall call) {
    const Page p{ram, call};
    const u32 page = p.page();
    if (page == 0) {
        if (const u32 move = p.set(0x2D0); move < 11)
            p.value(500, move == 0 ? 500 : 0x1F8 + move, move != 0);
    } else if (page == 1) {
        if (const u32 acts = p.set(0x2D8); acts < 5)
            p.value(500, 0x206 + acts, acts != 1);
    } else if (page == 2) {
        if (const u32 hits = p.set(0x29C); hits < 2)
            p.value(501, hits ? 0x203 : 501, hits != 0);
        constexpr u32 kLevels[3] = {0x20D, 0x20C, 0x20B};
        if (const u32 level = p.set(0x2C8); level < 3)
            p.value(500, kLevels[level], level != 1);
    }
}

void practice_page_switches(std::span<u8> ram, StepCall call) {
    const Page p{ram, call};
    if (const u32 v = p.set(0x29C); v < 2)
        p.value(501, v ? 0x203 : 501, v != 0);
    if (const u32 v = p.set(0x2A0); v < 2)
        p.value(502, v ? 0x203 : 501, v != 0);
    constexpr u32 kThree[3] = {501, 0x204, 0x205};
    if (const u32 v = p.set(0x294); v < 3)
        p.value(503, kThree[v], v != 1);
    if (const u32 v = p.set(0x298); v < 2)
        p.value(504, v ? 0x203 : 504, v != 0);
}

void practice_page_arrow(std::span<u8> ram, StepCall call) {
    const Page p{ram, call};
    const u32 page = p.page();
    const s32 line = s8(ram[kLine]);
    const s32 with = page == 0 ? 5 : page == 2 ? 4 : 3; // the lines with a value
    const bool on = line == 0 || (line >= 3 && line < 3 + with);
    p.show(300, on);
    if (!on)
        return;
    const u32 arrow = p.find(300), at = p.find(rd32(ram, kLeft[page < 3 ? page : 1] + u32(4 * line)));
    wr32(ram, arrow + 0x44, ee::add(rd32(ram, at + 0x44), 0x41200000));
}

void practice_page_bar(std::span<u8> ram, StepCall call) {
    const Page p{ram, call};
    const u32 bar = p.find(0x6E), page = p.page();
    wr32(ram, bar + 0x5C, p(0x2481F8, {ram[kMoved]}));
    if (page > 2)
        return;
    const u32 at = p.find(rd32(ram, kLeft[page] + u32(4 * s32(s8(ram[kLine])))));
    for (u32 k = 0x40; k < 0x50; k += 4)
        wr32(ram, bar + k, rd32(ram, at + k));
    wr32(ram, bar + 0x44, ee::add(rd32(ram, bar + 0x44), 0x40A00000));
}

void practice_page_set(std::span<u8> ram, StepCall call) {
    const Page p{ram, call};
    if (rd32(ram, kOpening) != 0)
        return;
    p(0x26E318);
    p(0x26E650);
    const u32 page = p.page();
    if (page < 3) {
        if (page == 0)
            for (u32 id = 100; id < 110; id++)
                p.show(id);
        else
            for (u32 k = 0; k < 8; k++) // page 1's, on page 2 too
                p.show(rd32(ram, kLeft[1] + 4 * k));
        for (s32 k = 0; k < kLines[page]; k++) {
            const u32 id = rd32(ram, kRight[page] + 4 * u32(k));
            p.show(id);
            p.colour(id, kWhite);
        }
        p.show({400, 401, 402, 403, 500, 503, 504, 0x6E});
        if (page == 0)
            p.show({501, 502});
        const auto colours = [&](std::initializer_list<std::pair<u32, u32>> list) {
            for (const auto& [id, from] : list)
                p.colour(id, from);
        };
        // The buttons' names at the bottom.
        const s32 line = s8(ram[kLine]), save = kLines[page] - 2;
        if (line == 0)
            colours({{400, kArrow}, {401, kArrow}, {403, kDim}});
        else if (line == 1)
            colours({{400, kBright}, {401, kArrow}});
        else if (line == 2)
            colours({{401, kBright}, {400, kArrow}});
        else if (line == 3)
            colours({{401, kArrow}});
        else if (line == save - 1 || (page == 2 && line == save - 2))
            colours({{402, kArrow}});
        else if (line == save)
            colours({{402, kBright}, {403, kDim}});
        else if (line == save + 1)
            colours({{403, kLow}, {402, kArrow}});
    }
    p(0x26D878);
    p.colour(p(0x26D660), kBright);
    p(0x26D988);
    p(0x26DFD8);
    p(0x26D6E8);
}

void practice_page_draw(std::span<u8> ram, StepCall call) {
    const Page p{ram, call};
    if (!p.loaded())
        return;
    const u32 view = p(0x248160);
    p(0x235610, {view, p(0x248170)});
    const u32 frame = p.find(0), panel = p.find(7);
    p.show({0x20E, 0x20F, 0x210, 0x211}, 0);
    if (ram[kDraw] == 1) {
        p(0x24CB90, {}, {kOne});
        p(0x24CDE8, {frame, 0}, {kOne});
        p(0x2359A0, {p.list()});
        if (rd32(ram, kSaveAsk) == 1)
            p(0x27C460, {p.list(), rd32(ram, kSaveYes), 0});
        if (rd32(ram, kLeaveAsk) == 1)
            p(0x27C460, {p.list(), rd32(ram, kLeaveYes), 1});
        ram[kDraw] = 0;
    } else if (rd32(ram, kNote) == 1) {
        p(0x236828, {panel});
        wr32(ram, kNote, 0);
    }
}

void page_answers(std::span<u8> ram, StepCall call, u32 list, u32 yes, u32 question) {
    const Page p{ram, call};
    const auto find = [&](u32 id) { return question < 2 ? p(0x2358F8, {list, id + 2 * question}) : 0; };
    const u32 a = find(0x20E), b = find(0x20F);
    constexpr u32 kChosen = 0x2E3080, kOther = 0x2E3090;
    p(0x2368E8, {a, yes == 1 ? kOther : kChosen});
    p(0x2368E8, {b, yes == 1 ? kChosen : kOther});
    p(0x236828, {a});
    p(0x236828, {b});
}

void practice_page_slide_title(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 now) {
    if (now < from || to < now)
        return;
    const auto num = [](u32 v) { return F::raw(ee::from_int(s32(v))); };
    const F by = F::raw(0x43080000) / (num(to) - num(from));
    const u32 title = Page{ram, call}.find(ram[kTitles]);
    wr32(ram, title + 0x40, (by * (num(now) - num(from)) + F::raw(0xC34C0000)).bits);
}

void practice_page_slide_frame(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 now) {
    if (now < from || to < now)
        return;
    if (const u32 panel = Page{ram, call}.find(7); panel != 0)
        wr32(ram, panel + 0x24, ee::div(ee::mul(ee::from_int(s32(now - from)), 0x41000000), ee::from_int(s32(to - from))));
}

void practice_page_slide_lines(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 now) {
    const Page p{ram, call};
    if (now < from || now >= to)
        return;
    constexpr u32 kFrom[3] = {0x32D0E8, 0x32D110, 0x32D130}, kWith[3] = {0x32D158, 0x32D180, 0x32D1A0}; // the lines' order
    const u32 page = p.page();
    if (page > 2)
        return;
    const u32 k = (now - from) * u32(kLines[page]) / (to - from);
    p.show(rd32(ram, kFrom[page] + 4 * k));
    p.show(rd32(ram, kWith[page] + 4 * k));
    if ((page == 1 && (k == 4 || k == 5)) || (page == 2 && k == 5))
        return;
    p.colour(200 + k, kWhite);
}

u32 practice_page_slide(std::span<u8> ram, StepCall call) {
    const Page p{ram, call};
    if (!p.loaded())
        return 1;
    wr32(ram, kSettings, p(0x1AC2C8));
    if (rd32(ram, kOpening) == 1) {
        p(0x24CDD8);
        const u32 title = p.find(ram[kTitles]);
        wr32(ram, title + 0x40, ee::sub(rd32(ram, title + 0x40), 0x44000000));
        for (u32 table : {kLeft[0], kRight[0]})
            for (u32 k = 0; k < 10; k++)
                p.show(rd32(ram, table + 4 * k), 0);
        p.show({400, 401, 402, 403, 500, 501, 502, 503, 504, 0x6E, 300}, 0);
        wr32(ram, kOpening, 0);
        wr32(ram, kStep, 0);
    }
    if (const u32 step = rd32(ram, kStep); step < 17) {
        p(0x26F748, {0, 8, step});
        p(0x26FC68, {0, 8, step});
        p(0x26F880, {6, 16, step});
        wr32(ram, kStep, step + 1);
        return 1;
    }
    p.show({400, 401, 402, 403});
    wr32(ram, p.find(ram[kTitles]) + 0x40, 0xC2880000);
    return 0;
}

void practice_note(std::span<u8> ram, StepCall call, u32 text, u32 sp) {
    const Page p{ram, call};
    p(0x248758, {text, sp});
    wr32(ram, kNote, 1);
    p(0x234710, {kHelpBox, sp, 6, 7});
}

u32 practice_card_text(std::span<u8> ram, StepCall call, u32 other, u32 sp) {
    const Page p{ram, call};
    const u32 box = sp, text = sp + 0x20, foot = sp + 0x420, result = 0x357C10;
    p(0x2346E8, {box, 0, 0x72, 0x280, 0x15E, 3, 1, 4});
    p(0x24BA98);
    wr32(ram, result, p(0x248758, {other ? 0x12u : 0x11u, text}));
    p(0x2346E8, {foot, 0x18, 400, 0x250, 0x18, 1, 0, 0});
    u32 at = text; // its last line, beside a button
    while (ram[at] != 0)
        at++;
    while (ram[at] != '\n')
        at--;
    if (const s32 x = s32(p(0x248818, {6, 2})); x >= 0) {
        if (other != 0) {
            wr32(ram, foot, u32(x + 0x18));
            wr32(ram, foot + 8, p(0x22C2B0, {6, at + 1}));
            wr32(ram, foot + 0x10, 0);
        }
        p(0x234710, {foot, at + 1, 6, 7});
        ram[at] = 0;
    }
    p(0x234710, {box, text, 6, 7});
    return rd32(ram, result);
}

namespace {

// A number in `n` objects of `list` from `id` on, the lowest digit first.
void number(const Page& p, u32 list, u32 id, s32 v, s32 n, u32 digits, bool blank) {
    u32 at = p(0x235930, {list, id});
    for (s32 k = 0; k < n; k++, at += 4) {
        const u32 o = rd32(p.ram, at);
        const bool on = k == 0 || v != 0 || !blank;
        wr16(p.ram, o + 0x52, on);
        if (on)
            p(0x236848, {o, rd32(p.ram, digits + u32(4 * (v % 10)))});
        v /= 10;
    }
}

} // namespace

void practice_lines_set(std::span<u8> ram, StepCall call, u32 set) {
    const Page p{ram, call};
    if (p(0x201A88, {0x6D}) == 0)
        return;
    const u32 list = rd32(ram, 0x357AEC);
    const auto word = [&](u32 k) { return s32(rd32(ram, set + k)); };
    const auto show = [&](u32 l, std::initializer_list<u32> ids) {
        for (u32 id : ids)
            wr16(ram, p(0x2358F8, {l, id}) + 0x52, 1);
    };
    if (word(0x294) != 0) {
        constexpr u32 kDigits = 0x1CE62A8, kHitDigits = 0x1CE62D0;
        wr32(ram, kShown, 1);
        if (word(0x2EC) > 0) { // the hits and their damage
            if (word(0x2E8) > 1) {
                number(p, list, 0xB4, word(0x2E8), 2, kHitDigits, true);
                show(list, {0xB6});
            }
            number(p, list, 0xBE, word(0x2F0), 3, kHitDigits, true);
            show(list, {0xC1});
        }
        if (word(0x294) == 2) {
            number(p, list, 0x6E, word(0x318), 5, kDigits, false);
            number(p, list, 0x82, word(0x31C), 5, kDigits, false);
            show(list, {0x64, 0x65, 0x78, 0x79});
        }
        if (word(0x308) >= 0) {
            number(p, list, 0xA0, word(0x308), 3, kDigits, true);
            number(p, list, 0x96, ee::to_int(rd32(ram, set + 0x314)), 3, kDigits, true);
            show(list, {0x8C, 0x8D});
        }
        if (word(0x300) != 0)
            show(list, {0xAA});
        if (word(0x304) != 0)
            show(list, {0xAB});
        if (word(0x630) > 0)
            show(list, {0xAC});
    }
    // The recorder's marks.
    constexpr u32 kHigh = 0x1CE6300, kUnder = 0x1CE6310; // two places
    const auto place = [&](u32 id, u32 from) {
        const u32 o = p(0x2358F8, {kMarks, id});
        for (u32 k = 0; k < 16; k += 4)
            wr32(ram, o + 0x40 + k, rd32(ram, from + k));
        return o;
    };
    const auto mark = [&](u32 id, u32 from) { wr16(ram, place(id, from) + 0x52, 1); };
    const auto five = [&](u32 id) {
        const u32 at = p(0x235930, {kMarks, id});
        for (u32 k = 0; k < 5; k++)
            wr16(ram, rd32(ram, at + 4 * k) + 0x52, 1);
    };
    const auto blink = [&] { return (p(0x22A020) & 0x30) != 0; };
    if (p(0x1AC2D8) == 2) {
        if (p(0x1AD3E0) == 0) { // nothing marked to play
            p(0x26FD60, {0xD2});
            return;
        }
        show(kMarks, {0xDD, 0xDF});
        mark(word(0x2BC) == 0 ? 0xE6 : 0x136, kHigh);
    } else if (p(0x1AD4B0) != 0) {
        mark(0x136, kHigh);
        show(kMarks, {0xDD, 0xDF});
    } else {
        if (word(0x2A0) == 0 || p(0x1AD460) != 0 || rd32(ram, 0x35601C) < 2 || rd32(ram, p(0x1AC2C8) + 0x280) != 0)
            return;
        show(kMarks, {0xD2});
        const u32 step = rd16(ram, set + 0x2B0);
        if (step == 1) {
            mark(0x136, kUnder);
            show(kMarks, {0xE7, 0xE9});
            if (blink())
                show(kMarks, {0xDC});
        } else if (step == 2 || (step == 0 && word(0x2A8) != 0)) {
            mark(0x136, kUnder);
            show(kMarks, {0xE7, 0xE9});
            if (blink())
                mark(0xE6, kHigh);
        } else if (step == 0 && rd16(ram, set + 0x2B2) != 0) {
            if (blink())
                show(kMarks, {0xDC, 0xE1});
        } else if (step == 0) {
            five(0xDC);
            if (word(0x2A4) != 0) {
                place(0xE6, kUnder);
                five(0xE6);
            }
        }
    }
    wr32(ram, kShown, 1);
}

void practice_lines_draw(std::span<u8> ram, StepCall call) {
    const Page p{ram, call};
    if (rd32(ram, kShown) == 0 || p(0x201A88, {0x6D}) == 0)
        return;
    const u32 view = p(0x248160);
    p(0x235610, {view, p(0x248170)});
    p(0x2359E8, {rd32(ram, 0x357AEC)});
    p(0x2359E8, {kMarks});
    wr32(ram, kShown, 0);
}

void layout_list_draw(std::span<u8> ram, StepCall call, u32 list) {
    for (s32 k = 0, n = s32(rd32(ram, list + 0x28)); k < n; k++) {
        const u32 o = rd32(ram, list + 0x30 + 4 * u32(k));
        Page{ram, call}(0x236EB8, {o});
        wr16(ram, o + 0x52, 0);
    }
}

} // namespace t4r::fight
