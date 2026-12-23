// The work of the options' page of records (J8.8), ported from docs/specs/menus.md §3.6.

#include "fight/records_page.h"

#include <algorithm>
#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

using ee::F;

// The page: which of the five, the list's offset, the row in sight, the row in all, one character's own list or everybody's.
constexpr u32 kPage = 0x3576C8, kScroll = 0x3576CC, kRow = 0x3576D0, kKeptRow = 0x3576D4, kKeptScroll = 0x3576D8, kAt = 0x3576DC, kOf = 0x3576E0,
              kOne = 0x3576E4, kWasScroll = 0x3576F8, kMoved = 0x3576FC, kHelp = 0x357C88, kName = 0x357C8C;
constexpr u32 kShared = 0x1E34E00, kLists[5] = {0x1E366B0, 0x1E361C0, 0x1E35CD0, 0x1E357E0, 0x1E352F0};
constexpr u32 kRows = 0x39AF38, kRowSize = 0x18;
constexpr u32 kWinsBits = 0x1E36CB0, kUseBits = 0x1E36CC8;
constexpr s32 kStep = 69, kEnd = -0x450;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    u32 word(u32 at) const { return rd32(ram, at); }
    s32 value(u32 at) const { return s32(rd32(ram, at)); }
    void set(u32 at, u32 v) const { wr32(ram, at, v); }
    u32 find(u32 list, u32 id) const { return (*this)(0x2358F8, {list, id}); }
    void digit(u32 own, u32 id, u32 all, s32 d) const { // an object is itself a 0
        const u32 o = find(own, id);
        (*this)(0x236848, {o, d == 0 ? o : find(all, 0x2773 + u32(d))});
    }
    void character(u32 row, u32 who, u32 all) const { // the name and the picture
        const u32 name = find(all, 100 * row + 0x7E5);
        (*this)(0x236848, {name, (*this)(0x2799E0, {who, all})});
        const u32 picture = find(all, 100 * row + 0x7E6);
        (*this)(0x236848, {picture, (*this)(0x279A10, {who, all})});
    }
    void initials(u32 row, u32 name, u32 id, u32 own, u32 all) const {
        for (u32 i = 0; i < 3; i++)
            (*this)(0x279848, {row, ram[name + i], id + i, 0, own, all});
    }
    void sound(u32 id) const { (*this)(0x2248A0, {id, 0, 0x100}); }
};

} // namespace

u32 open_characters(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    u32 n = 0;
    for (u32 c = 0; c < 0x13; c++)
        n += out(0x1E2DD8, {c}) != 0;
    return n;
}

u32 record_rows(std::span<u8> ram, StepCall call, u32 kind, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kCount = 0x35793C;
    const u32 records = out(0x1EA970);
    out.set(kCount, 0);
    if (kind > 4)
        return 0;
    if (kind == 2) {
        out.set(kCount, out(0x1EB7F0, {kRows}));
        return kRows;
    }
    // Where each kind's best records are, how far apart, and whether the smallest is the best.
    struct Kind {
        u32 at, stride, order;
    };
    static constexpr Kind kKinds[5] = {{0, 0xF0, 1}, {0x11D0, 0xF0, 0}, {}, {0x23A0, 0x30, 1}, {0x2730, 0xC, 0}};
    const Kind& k = kKinds[kind];
    const u32 all = kind == 4 || (kind == 1 && out.word(0x357938) != 0) ? 0x14 : 0x13;
    u32 n = 0;
    for (u32 c = 0; c < all; c++) {
        if (kind != 4 && out(0x1E2DD8, {c}) == 0)
            continue;
        out.set(sp + 8 * n, c);
        out.set(sp + 8 * n + 4, out.word(records + k.at + k.stride * c + 8));
        n++;
    }
    out.set(kCount, n);
    out(0x22B5D0, {sp, n, k.order});
    s32 last = -1;
    u32 place = 0;
    for (u32 i = 0; i < n; i++) {
        const u32 row = kRows + kRowSize * i, c = out.word(sp + 8 * i), from = records + k.at + k.stride * c;
        const s32 value = out.value(sp + 8 * i + 4);
        out.set(row + 4, kind == 4 ? out(0x1E2FA0, {rd16(ram, from + 4)}) : c);
        out.set(row + 0x10, u32(value));
        if (value != last) // the same record, the same place
            place = i;
        last = value;
        out.set(row, place);
        out(0x22B258, {row + 0x14, from, 3});
        out.set(row + 8, rd16(ram, from + 4));
        ram[row + 0x17] = 0;
    }
    return kRows;
}

u32 records_character(std::span<u8> ram, StepCall call, u32 character, u32 table, u32 stride, u32 closed, u32 open) {
    const Out out{ram, call};
    if (character != 0xF)
        return out.word(table + stride * character);
    out(0x1E2F50, {0xF, 0});
    return out(0x1E2DA0, {out(0x1E2F50, {0xF, 2})}) != 0 ? open : closed;
}

void records_letter(std::span<u8> ram, StepCall call, u32 row, s32 letter, u32 id, u32 own, u32 all) {
    const Out out{ram, call};
    const u32 o = out.find(own, 100 * row + id);
    u32 from = 0;
    if (letter == '0') {
        from = out.find(out(0x277D18), 0x7F8);
    } else {
        const u32 glyph = out(0x1FBB58, {u32(letter)});
        if (glyph == ~0u) {
            wr16(ram, o + 0x52, 0);
            return;
        }
        from = out.find(all, out.word(0x2E2B70 + 4 * glyph));
    }
    out(0x236848, {o, from});
}

void records_time_row(std::span<u8> ram, StepCall call, u32 first, u32 row, u32 character, s32 time, u32 name, u32 own, u32 all) {
    const Out out{ram, call};
    const s32 t = std::min(time, 599999), hundredths = t % 100, seconds = t / 100 % 60, minutes = (t - hundredths) / 6000;
    const s32 digits[6] = {hundredths % 10, hundredths / 10, seconds % 10, seconds / 10, minutes % 10, minutes / 10};
    for (u32 i = 0; i < 6; i++)
        out.digit(own, 100 * row + first + 2 + i, all, digits[i]);
    out.character(row, character, all);
    out.initials(row, name, first + 10, own, all);
}

void records_score_row(std::span<u8> ram, StepCall call, u32 row, u32 character, s32 score, u32 name, u32 own, u32 all) {
    const Out out{ram, call};
    s32 left = std::min(score, 999999);
    for (u32 i = 0; i < 6; i++, left /= 10)
        out.digit(own, 100 * row + 0xC37A + i, all, left % 10);
    out.character(row, character, all);
    out.initials(row, name, 0xC382, own, all);
}

void records_wins_row(std::span<u8> ram, StepCall call, u32 row, u32 character, s32 wins, u32 name, u32 own, u32 all) {
    const Out out{ram, call};
    const u32 base = 100 * row;
    const s32 hundreds = wins / 100, tens = wins % 100 / 10, ones = wins % 10;
    const auto place = [&](u32 id, u32 x) { out.set(out.find(own, base + id) + 0x40, x); };
    place(0x102C, 0xC4E10000);
    place(0x102D, out.word(0x355F3C));
    place(0x102E, out.word(0x355F40));
    place(0x102F, out.word(0x355F44));
    wr16(ram, out.find(own, base + 0x1030) + 0x52, 0);
    place(0x1033, 0xC4EB0000);
    place(0x1032, out.word(0x355F48));
    place(0x1031, out.word(0x355F4C));
    out.digit(own, base + 0x1033, all, hundreds);
    out.digit(own, base + 0x1032, all, tens);
    out.digit(own, base + 0x1031, all, ones);
    out.character(row, character, all);
    out.initials(row, name, 0x1036, own, all);
    // What the drawing shows: the plural, the tens, the hundreds.
    ram[kWinsBits + row] = u8((wins != 1 ? 1 : 0) | (hundreds > 0 ? 4 | 8 : 0) | (tens > 0 ? 8 : 0));
}

void records_use_row(std::span<u8> ram, StepCall call, u32 row, u32 character, s32 share, u32 own, u32 all) {
    const Out out{ram, call};
    const u32 base = 100 * row;
    const s32 use = std::min(s32(out(0x1EAC90, {character})), 999999);
    const s32 a[4] = {share / 1000, share % 1000 / 100, share % 100 / 10, share % 10};
    const s32 b[4] = {use % 10, use % 100 / 10, use % 1000 / 100, use / 1000};
    ram[kUseBits + row] = 0;
    for (u32 i = 0; i < 4; i++)
        out.digit(own, base + 0x802 + i, all, a[i]);
    for (u32 i = 0; i < 4; i++)
        out.digit(own, base + 0x7F8 + i, all, b[i]);
    out.character(row, character, all);
    const bool thousands = b[3] > 0, hundreds = thousands || b[2] > 0, tens = hundreds || b[1] > 0;
    ram[kUseBits + row] = u8((a[0] > 0 ? 0x10 | 0x20 : 0) | (a[1] > 0 ? 0x20 : 0) | (thousands ? 2 : 0) | (hundreds ? 4 : 0) | (tens ? 8 : 0));
}

void records_page_show(std::span<u8> ram, u32 page, u32 on) {
    if (page > 4)
        return;
    const u32 most = rd32(ram, 0x357C80);
    const auto all = [&](u32 list, u32 v) {
        for (u32 i = 0; i < most && i < rd32(ram, list + 0x28); i++)
            wr16(ram, rd32(ram, list + 0x30 + 4 * i) + 0x52, u16(v));
    };
    for (u32 p = 0; p < 5; p++)
        all(kLists[p], p == page ? on : 0);
    all(kShared, 0);
}

void records_page_fill(std::span<u8> ram, StepCall call, u32 page, u32 own, u32 all, u32 sp) {
    const Out out{ram, call};
    const u32 records = out(0x1EA970);
    if (page == 0) {
        for (u32 i = 0; i < 0x14; i++) {
            const u32 r = records + 0x2730 + 0xC * i;
            out(0x27A400, {i, out(0x1E2FA0, {rd16(ram, r + 4)}), out.word(r + 8), r, own, all});
        }
        out.set(kHelp, 0x42);
    } else if (page == 4) {
        const u32 rows = out(0x1FDBD0, {2});
        for (u32 i = 0; s32(i) < s32(out(0x1FE048)); i++)
            out(0x27A798, {i, out.word(rows + kRowSize * i + 4), out.word(rows + kRowSize * i + 0xC), own, all});
        out.set(kHelp, 0x3F);
    } else if (page < 4) {
        // Its kind of record, one character's records and how many, the row's routine, the help for all and for one.
        struct Of {
            u32 kind, one, rows, fill, help, helpOne;
        };
        static constexpr Of kOfs[3] = {
            {3, 0x1EA940, 4, 0x27A098, 0x43, 0x8E}, {0, 0x1EA900, 0x14, 0x279D60, 0x40, 0x8C}, {1, 0x1EA920, 0x14, 0x279A40, 0x41, 0x8D}};
        const Of& k = kOfs[page - 1];
        const auto shown = [&](u32 at) { return page == 3 ? out.word(at) : u32(s32(out.word(at) * 100) / 60); }; // frames, in hundredths
        const u32 rows = out(0x1FDBD0, {k.kind});
        const bool one = out(0x277D90) != 0;
        if (one) {
            const u32 r = out(k.one, {out.word(rows + kRowSize * out(0x277D88) + 4)});
            for (u32 i = 0; i < k.rows; i++)
                out(k.fill, {i, out.word(rows + kRowSize * out(0x277D88) + 4), shown(r + 0xC * i + 8), r + 0xC * i, own, all});
        } else {
            u32 r = rows;
            for (u32 i = 0; s32(i) < s32(out(0x1FE048)); i++) {
                if (page != 1 && out(0x1E2DD8, {out.word(r + 4)}) == 0)
                    continue;
                out(k.fill, {i, out.word(r + 4), shown(r + 0x10), r + 0x14, own, all});
                r += kRowSize;
            }
        }
        out.set(kHelp, one ? k.helpOne : k.help);
        out.set(kName, out(0x27AC28, {out.word(rows + kRowSize * out(one ? 0x277D88 : 0x277D80) + 4)}));

        // The character's name inside the help for one: as wide as the widest name, right after the text before it.
        const u32 line = sp + 0x400;
        s32 widest = 0;
        for (u32 text = 0x78; text < 0x8C; text++) {
            out(0x248758, {text, line});
            widest = std::max(widest, s32(out(0x22C2B0, {6, line})));
        }
        out(0x248758, {k.helpOne, sp});
        u32 at = sp, last = sp, to = line;
        for (; ram[at] != 0 && ram[at] != '('; at++)
            if (ram[at] == '\n') {
                ram[to++] = ' ';
                ram[to++] = '\n';
                last = at + 1;
            }
        ram[at] = 0;
        out.set(0x1E36C98, u32(widest));
        out.set(0x1E36C90, out(0x22C2B0, {6, last}) + 0x24);
        out(0x248758, {out.word(kName), to});
        out(0x234710, {0x1E36C90, line, 6, 7});
    }
    out(0x248758, {out.word(kHelp), sp});
    if (out(0x277D28) == 0)
        out(0x234710, {0x1E36C70, sp, 6, 7});
    else
        out(0x248750, {out.word(kHelp), 0});
}

void records_page_frame(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    const s32 foot = (s32(out(0x1FE048)) - 4) * -kStep;
    if (out(0x201A88, {0x6A}) == 0)
        return;
    for (u32 m : {0x1E36BF0u, 0x1E36C30u})
        out(0x1D5990, {m, out(0x248160)});
    out.set(0x3576E8, out.word(kPage));
    for (u32 k = 0; k < 12; k += 4) // where it was, for the mark's light
        out.set(0x3576EC + k, out.word(kAt + k));
    if (out(0x2791B0, {0x1E36B98}) == 0) {
        const u32 pressed = out.word(0x356054), repeats = out.word(0x356058);
        out.set(0x357C84, 0);
        const auto turn = [&](s32 by) {
            out.set(kOne, 0);
            const s32 to = out.value(kPage) + by;
            out.set(kPage, to > 4 ? 0 : to < 0 ? 4 : u32(to));
            out.set(kScroll, 0), out.set(kRow, 0);
            out.sound(8);
        };
        if ((pressed & 0x8000) != 0)
            turn(1);
        if ((pressed & 0x2000) != 0)
            turn(-1);
        const s32 page = out.value(kPage);
        // The step was heard, or, at an end, is heard once more.
        const auto step = [&] { out.sound(0xB), out.set(kMoved, 1); };
        const auto stop = [&] {
            if (out.value(kMoved) == 1)
                out.sound(0xB), out.set(kMoved, 0);
        };
        if ((repeats & 0x4000) != 0) { // down
            const bool one = out.value(kOne) == 1;
            s32 row = out.value(kRow) + 1, scroll = out.value(kScroll);
            out.set(kWasScroll, u32(scroll));
            if (row == 4) {
                scroll -= kStep;
                if (page == 0 || (one && page != 1 && page != 4))
                    scroll = std::max(scroll, kEnd);
                else if (one && page == 1)
                    scroll = 0;
                else if (scroll <= (page == 4 ? foot : foot - kStep))
                    scroll = foot;
                out.set(kScroll, u32(scroll));
            }
            row = row > 2 ? 3 : row;
            out.set(kRow, u32(row));
            if (!one || page != 0) {
                const s32 end = one ? (page == 1 ? 0 : kEnd) : page == 0 ? kEnd : foot;
                if (scroll == end && row > 2)
                    stop();
                else
                    step();
            }
        }
        if ((repeats & 0x1000) != 0) { // up
            s32 row = out.value(kRow) - 1, scroll = out.value(kScroll);
            out.set(kWasScroll, u32(scroll));
            if (row == -1) {
                scroll = std::min(scroll + kStep, 0);
                out.set(kScroll, u32(scroll));
            }
            row = std::max(row, 0);
            out.set(kRow, u32(row));
            if (scroll == 0 && row == 0)
                stop();
            else
                step();
        }
        if ((pressed & 0x60) != 0 && page != 0 && page != 4) { // one character's list, or back
            const u32 one = out.word(kOne) ^ 1;
            out.set(kOne, one);
            out.set(kOf, out.word(kAt));
            out(0x279828, {out.word(kScroll)});
            if (one == 0) {
                out.set(kScroll, out.word(kKeptScroll)), out.set(kRow, out.word(kKeptRow));
            } else {
                out.set(kKeptScroll, out.word(kScroll)), out.set(kKeptRow, out.word(kRow));
                out.set(kScroll, 0), out.set(kRow, 0);
            }
            out.sound(0xB);
        }
        out.set(kAt, u32(-out.value(kScroll) / kStep + out.value(kRow)));
        out(0x278180, {out.word(kPage), 1});
    } else {
        out.set(0x357C84, 1);
    }
    const u32 page = out.word(kPage);
    const F aside = F::raw(ee::from_int(s32(page))) * F(640.0f);
    const auto add = [&](u32 at, F v) { out.set(at, (F::raw(out.word(at)) + v).bits); };
    add(0x1E36C24, F::raw(ee::from_int(out.value(kScroll))));
    add(0x1E36C60, aside);
    add(0x1E36C20, aside);
    if (page < 5)
        out(0x27AC90, {page, kLists[page], kShared});
}

} // namespace t4r::fight
