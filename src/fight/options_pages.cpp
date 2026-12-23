// The work of the options' pages (J8.8), ported from docs/specs/menus.md §3.5.

#include "fight/options_pages.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kHelp = 0x35769C, kHelpBox = 0x1E34900;
constexpr u32 kBright = 0x2E1EE0, kPlain = 0x2E1EF0, kOther = 0x2E1F00, kPicked = 0x2E1F10, kDim = 0x2E1F20, kChanged = 0x2E1F40, kDefault = 0x2E1F50;
constexpr u32 kRowsA = 0x32D6B0, kRowsB = 0x32D6F0, kRowsPlace = 0x32D710; // the title object of each row

struct Page {
    std::span<u8> ram;
    StepCall call;
    u32 k; // its block: +4 the layout, +0xD a row was changed, +0xE the row, +0x10 the help text shown
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    u32 word(u32 at) const { return rd32(ram, at); }
    void set(u32 at, u32 v) const { wr32(ram, at, v); }
    u32 list() const { return word(k + 4); }
    u32 find(u32 id) const { return (*this)(0x2358F8, {list(), id}); }
    void show(u32 id, u32 on = 1) const { wr16(ram, find(id) + 0x52, u16(on)); }
    void colour(u32 id, u32 from) const { (*this)(0x2368E8, {find(id), from}); }
    void picture(u32 id, u32 of) const {
        const u32 o = find(id);
        (*this)(0x236848, {o, find(of)});
    }
    void value(u32 id, u32 of, bool usual) const {
        picture(id, of);
        colour(id, usual ? kDefault : kChanged);
    }
    bool begin(u32 file) const { // everything shown, once in place
        if ((file != 0 && (*this)(0x201A88, {file}) == 0) || (*this)(0x2791B0, {k}) != 0)
            return false;
        for (u32 i = 0; i < word(list() + 0x28); i++)
            wr16(ram, word(list() + 0x30 + 4 * i) + 0x52, 1);
        return true;
    }
    u32 row() const { return ram[k + 0xE]; }
    F height(u32 id) const { return F::raw(word(find(id) + 0x44)); }
    void bar(F more, u32 rows) const { // the bar behind the row, with its light
        const u32 o = find(0x6E);
        set(o + 0x44, (height(word(rows + 4 * row())) + more).bits);
        set(o + 0x5C, (*this)(0x2481F8, {ram[k + 0xD]}));
    }
    void question(u32 yes, u32 no, u32 asked) const { // DEFAULT's yes and no: the word at `asked` and the one after it
        const u32 on = word(asked) == 1;
        show(no, on), show(yes, on);
        const bool is = word(asked + 4) == 1;
        colour(yes, is ? kBright : kDim);
        colour(no, is ? kDim : kBright);
    }
    void say(u32 text, u32 box, u32 sp) const {
        (*this)(0x248758, {text, sp});
        (*this)(0x234710, {box, sp, 6, 7});
    }
    void help(u32 sp) const { // a new text starts from its beginning
        const u32 text = word(kHelp);
        if (s32(text) != s16(rd16(ram, k + 0x10)) && ram[k + 0xD] != 0) {
            (*this)(0x248750, {text, 0});
            wr16(ram, k + 0x10, u16(word(kHelp)));
        }
        say(text, kHelpBox, sp);
    }
};

} // namespace

void options_game_page(std::span<u8> ram, StepCall call, const u32* v, u32 sp) {
    const Page p{ram, call, 0x1E34C70};
    constexpr u32 kAsked = 0x357C38;
    if (!p.begin(0x65))
        return;
    const u32 row = p.row(), level = v[0] & 0xFF, rounds = v[1], time = v[2];
    p.bar(F(5.0f), kRowsPlace);
    p.show(300, row != 7);
    p.colour(400, row == 7 ? kPicked : kOther);
    if (row != 7)
        p.set(p.find(300) + 0x44, (p.height(p.word(kRowsPlace + 4 * row)) + F(5.0f) + F(5.0f)).bits);
    for (u32 i = 0; i < 8; i++)
        p.colour(p.word(kRowsA + 4 * i), kPlain);
    p.colour(p.word(kRowsA + 4 * row), kBright);
    p.colour(p.word(kRowsA + 4 * 6), kDefault);
    static constexpr u32 kLevels[5] = {600, 500, 601, 603, 602}, kTimes[6][2] = {{700, 703}, {700, 704}, {700, 706}, {700, 708}, {709, 709}, {711, 710}};
    if (level < 5)
        p.value(500, kLevels[level], level == 1);
    if (rounds < 5)
        p.value(510, 701 + rounds, rounds == 1);
    if (time < 6) {
        p.picture(520, kTimes[time][0]), p.picture(521, kTimes[time][1]);
        for (u32 id : {520u, 521u})
            p.colour(id, time == 2 ? kDefault : kChanged);
    }
    static constexpr u32 kSwitches[3][2] = {{530, 630}, {540, 640}, {550, 630}};
    for (u32 i = 0; i < 3; i++)
        if (v[3 + i] < 2)
            p.value(kSwitches[i][0], kSwitches[i][v[3 + i]], v[3 + i] == 0);
    p.question(560, 561, kAsked);
    if (row == 0 && level < 5) {
        p.set(kHelp, 0x1A + level);
    } else if (row == 1 && rounds < 5) {
        p.set(kHelp, 0x1F + rounds);
    } else if (row == 2 && time < 6) {
        p.set(kHelp, time < 5 ? 0x24 + time : p(0x1EC490) != 0 ? 0x91 : 0x29);
    } else if (row >= 3 && row <= 5 && v[row] < 2) {
        p.set(kHelp, 0x2A + 2 * (row - 3) + v[row]);
    } else if (row == 6) {
        p.set(kHelp, p.word(kAsked) != 1 ? 0x30 : p.word(kAsked + 4) == 1 ? 0x4D : 0x4C);
    } else if (row == 7) {
        p.set(kHelp, 0x31);
    }
    p.help(sp);
}

void options_sound_page(std::span<u8> ram, StepCall call, u32 stereo, u32 music, u32 effects, u32 sp) {
    const Page p{ram, call, 0x1E34CC0};
    constexpr u32 kAsked = 0x357C40;
    if (!p.begin(0))
        return;
    const u32 row = p.row(), title = p.word(kRowsB + 4 * row);
    p.bar(F(-6.0f), kRowsB);
    p.show(300, row < 4);
    p.set(p.find(300) + 0x44, p.height(title).bits);
    for (u32 id = 200; id < 205; id++)
        p.colour(id, kPlain);
    p.colour(title, kBright);
    p.colour(p.word(kRowsA + 12), kDefault);
    p.colour(400, row == 4 ? kPicked : kOther);
    p.value(700, stereo == 1 ? 700 : 701, stereo == 1);
    for (u32 i = 0; i < 2; i++) { // a volume: one digit, or 10 in two
        const u32 one = 610 + 10 * i, two = one + 1, v = i ? effects : music;
        if (v == 10) {
            p.picture(two, two), p.picture(one, one);
            p.colour(two, kDefault), p.colour(one, kDefault);
            p.show(two), p.show(one);
        } else {
            p.show(two, 0);
            p.picture(one, p.word(0x32D5B8 + 4 * v));
            p.colour(one, kChanged);
        }
    }
    p.question(710, 711, kAsked);
    if (row == 0)
        p.set(kHelp, stereo == 1 ? 0x32 : 0x33);
    else if (row == 1)
        p.set(kHelp, music == 10 ? 0x34 : 0x57 - music);
    else if (row == 2)
        p.set(kHelp, effects == 10 ? 0x35 : 0x61 - effects);
    else if (row == 3)
        p.set(kHelp, p.word(kAsked) != 1 ? 0x36 : p.word(kAsked + 4) == 1 ? 0x63 : 0x62);
    else if (row == 4)
        p.set(kHelp, 0x37);
    p.help(sp);
}

void options_card_page(std::span<u8> ram, StepCall call, u32 autosave, u32 sp) {
    const Page p{ram, call, 0x1E34DB0};
    if (p.row() == 4 || p.row() == 5)
        return;
    if (s8(p.row()) > 6)
        ram[p.k + 0xE] = 0;
    if (!p.begin(0x69))
        return;
    const u32 row = p.row(), title = p.word(kRowsB + 4 * u32(s32(s8(row))));
    for (u32 id : {700u, 602u, 603u})
        p.show(id, 0);
    p.bar(F(-5.0f), kRowsB);
    if (row == 2)
        p.set(p.find(300) + 0x44, p.height(title).bits);
    p.show(300, row == 2);
    for (u32 id = 200; id < 204; id++)
        p.colour(id, kPlain);
    p.colour(title, kBright);
    if (row < 4) {
        p.set(kHelp, row == 0 ? 0x47 : row == 1 ? 0x48 : row == 3 ? 0x4B : autosave == 1 ? 0x49 : 0x4A);
        p.colour(401, row == 0 ? kPicked : kOther);
        p.colour(402, row == 1 ? kPicked : kOther);
        p.colour(400, row == 3 ? kPicked : kOther);
    }
    p.value(600, autosave == 1 ? 600 : 601, autosave != 1);
    p.help(sp);
}

void options_screen_page(std::span<u8> ram, StepCall call, u32 sp) {
    const Page p{ram, call, 0x1E34D10};
    constexpr u32 kFixed = 0x3576B0, kSaid = 0x3576B8; // the picture's mode can't be changed; which text (a byte)
    if (p(0x201A88, {0x68}) == 0)
        return;
    if (!p.begin(0)) {
        ram[kSaid] = 0;
        return;
    }
    const auto wide = [&] { return p(0x1E2108) != 0; };
    if (p.word(kFixed) == 1) {
        for (u32 id : {200u, 300u, 303u})
            p.show(id, 0);
        p.picture(202, 200), p.picture(304, 300);
        p.show(202), p.show(304);
    } else {
        for (u32 id : {200u, 201u, 202u, 300u, 301u, 302u, 303u, 304u}) {
            p.show(id);
            p.picture(id, id);
        }
        const bool is = wide();
        p.show(304, !is), p.show(303, is);
        p.set(0x3576B4, 0);
    }
    const u32 pressed = p.word(0x356054), repeats = p.word(0x356058);
    if ((pressed & 0x10) != 0)
        ram[kSaid] = 1;
    if ((repeats & 0xF000) != 0)
        ram[kSaid] = 0;
    if ((pressed & 0x80) != 0 && p.word(kFixed) == 0)
        ram[kSaid] = wide() ? 3 : 2;
    const u32 said = ram[kSaid], fixed = p.word(kFixed);
    if (said == 1)
        p.set(kHelp, 0x8F);
    else if (said == 0)
        p.set(kHelp, fixed == 1 ? 0x90 : 0x44);
    else if (said < 4 && fixed == 0)
        p.set(kHelp, said == 2 ? 0x46 : 0x45);
    p.say(p.word(kHelp), kHelpBox, sp);
}

namespace {

// The pads' page: a column a port, objects 1000 apart, words one after the other.
constexpr u32 kPadRow = 0x357C50, kPadButton = 0x357C60, kPadAsked = 0x357C68, kPadYes = 0x357C70, kPadHelp = 0x3576A0, kPadChanged = 0x3576C0;

} // namespace

void options_pads_help(std::span<u8> ram) {
    static constexpr u32 kTexts[2][4] = {{0x38, 0x39, 0, 0x3E}, {0xE9, 0xEA, 0, 0xEF}};
    for (u32 port = 0; port < 2; port++)
        if (const u32 row = rd32(ram, kPadRow + 4 * port); row < 4)
            wr32(ram, kPadHelp + 4 * port, row == 2 ? rd32(ram, 0x357718 + 4 * port) : kTexts[port][row]);
}

void options_pads_show(std::span<u8> ram, StepCall call, u32 port, u32 on, u32 list) {
    for (u32 i = 0; i < 40; i++) {
        const u32 a[2] = {list, rd32(ram, 0x2E1DA0 + 0xA0 * port + 4 * i)};
        wr16(ram, call(ram, 0x2358F8, a, 2, nullptr, 0) + 0x52, u16(on));
    }
}

void options_pads_page(std::span<u8> ram, StepCall call, u32 block, u32 sp) {
    const Page p{ram, call, 0x1E34D60};
    if (!p.begin(0x67))
        return;
    const auto row = [&](u32 port) { return p.word(kPadRow + 4 * port); };
    const auto title = [&](u32 port) { return p.word(0x32D690 + 16 * port + 4 * row(port)); };
    const auto button = [&](u32 port, u32 i) { return p.word(0x32D650 + 32 * port + 4 * i); };
    const auto absent = [&](u32 port) { return p(0x275F08, {port}) != 0; };
    for (u32 port = 0; port < 2; port++)
        if (row(port) != 2)
            p.set(kPadAsked + 4 * port, 0);
    p(0x275F30);
    for (u32 port = 0; port < 2; port++) {
        const u32 base = 1000 * port;
        if (absent(port)) {
            p.say(p.word(0x357698), 0x1E348A0 - 0x20 * port, sp);
            p(0x275FF8, {port, 0, p.list()});
            continue;
        }
        p(0x275FF8, {port, 1, p.list()});
        p.set(p.find(base + 1300) + 0x44, (p.height(title(port)) + F(10.0f)).bits);
        p.show(base + 1300, row(port) != 3);
        p.colour(base + 1409, row(port) == 3 ? kPicked : kOther);
    }
    for (u32 port = 0; port < 2; port++)
        for (u32 i = 0; i < 8; i++) {
            const u32 id = button(port, i);
            p.show(id, 0);
            p(0x236A50, {p.find(id + 10)}, {p.word(0x355F30)});
            p.colour(id + 200, kPlain);
        }
    for (u32 port = 0; port < 2; port++) // DEFAULT's yes and no
        p.show(1000 * port + 1510, 0), p.show(1000 * port + 1511, 0);
    for (u32 port = 0; port < 2; port++) {
        const u32 yes = 1000 * port + 1510, no = yes + 1;
        const bool asked = p.word(kPadAsked + 4 * port) == 1, is = p.word(kPadYes + 4 * port) == 1;
        if (asked && !absent(port))
            p.show(yes), p.show(no);
        if (row(port) == 2)
            p.set(kPadHelp + 4 * port, p.word((!asked ? 0x357718 : is ? 0x357708 : 0x357710) + 4 * port));
        if (asked) {
            p.colour(yes, is ? kBright : kDim);
            p.colour(no, is ? kDim : kBright);
        }
    }
    for (u32 port = 0; port < 2; port++)
        if (const u32 i = p.word(kPadButton + 4 * port); i != 8 && !absent(port)) { // the button being set
            p.show(button(port, i));
            p(0x236A50, {p.find(button(port, i) + 10)}, {0x3F000000});
        }
    for (u32 port = 0; port < 2; port++) {
        const u32 bar = p.find(1000 * port + 1110);
        p.set(bar + 0x44, (p.height(title(port)) + F(5.0f)).bits);
        p.set(bar + 0x5C, (F::raw(p(0x2481F8, {0})) * F::raw(p.word(0x355F34)) + F::raw(p.word(0x355F38))).bits);
    }
    for (u32 port = 0; port < 2; port++) {
        const u32 first = 1000 * port + 1200;
        for (u32 i : {0u, 1u, 3u})
            p.colour(first + i, kPlain);
        if (row(port) != 2)
            p.colour(first + row(port), kBright);
    }
    for (u32 port = 0; port < 2; port++) { // the vibration
        const u32 id = 1000 * port + 1500;
        if (p(0x221560, {port}) != 2) { // a pad without
            p.colour(1000 * port + 1201, kDim);
            p.show(id, 0);
            continue;
        }
        const bool on = p(0x1E20F0, {port}) != 0;
        if (row(port) == 1)
            p.set(kPadHelp + 4 * port, (port ? 0xEB : 0x3A) - on);
        p.show(id);
        p.value(id, on ? 1501 : id, !on);
    }
    for (u32 port = 0; port < 2; port++)
        for (u32 i = 0; i < 8; i++)
            p.picture(p.word(0x32D610 + 32 * port + 4 * i), p.word(0x32D5E0 + 4 * ram[block + 0xB + 8 * port + i]));
    for (u32 port = 0; port < 2; port++) {
        if (absent(port))
            continue;
        const u32 text = p.word(kPadHelp + 4 * port), last = p.k + 0x12 + 2 * port;
        if (s32(text) != s16(rd16(ram, last)) && p.word(kPadChanged + 4 * port) != 0) {
            p(0x248750, {text, 0});
            wr16(ram, last, u16(text));
        }
        p.say(text, 0x1E348E0 - 0x20 * port, sp);
    }
}

void options_screen_keys(std::span<u8> ram, StepCall call, u32 page, u32 pressed, u32 repeats) {
    const Page p{ram, call, 0};
    const auto sound = [&](u32 id) { p(0x2248A0, {id, 0, 0x100}); };
    constexpr u32 kWide = 0x36C2E3;
    // The place of the picture for each of the three video modes, and its limits: usual x and y, most, least.
    const u32 mode = p(0x22A0C8) != 0 ? 2 : p(0x22A0D8) != 0 ? 1 : 0, at = 0x36C2E4 + 2 * mode, limits = 0x2B9F58 + 6 * mode;
    const auto limit = [&](u32 i) { return s32(s8(ram[limits + i])); };
    const s32 was[2] = {s8(ram[at]), s8(ram[at + 1])};
    const auto bit = [&](u32 b) { return s32(repeats >> b & 1); };
    s32 to[2] = {was[0] + bit(13) - bit(15), was[1] + bit(14) - bit(12)};
    for (u32 i = 0; i < 2; i++) {
        to[i] = std::min(to[i], limit(2 + i));
        to[i] = std::max(to[i], limit(4 + i));
    }
    if (pressed == 0x10) {
        to[0] = limit(0), to[1] = limit(1);
        ram[kWide] = 0;
        p(0x1E2520, {0});
        sound(8);
    } else if (to[0] != was[0] || to[1] != was[1]) {
        sound(0xB);
    }
    ram[at] = u8(to[0]), ram[at + 1] = u8(to[1]);
    p(0x22A040, {u32(to[0]), u32(to[1])});
    const bool usual = p(0x22A0C8) == 0 && p(0x22A0D8) == 0;
    ram[page + 6] = usual;
    if (usual && pressed == 0x80) {
        ram[kWide] = ram[kWide] == 0;
        sound(0xB);
        p(0x1E2520, {ram[kWide]});
    }
    if ((pressed & 0x60) != 0) {
        p(0x197A18, {2});
        sound(8);
        p(0x279130);
    }
}

namespace {

constexpr u32 kEnterTitles = 0x32D6D0; // the objects behind the rows, in the order they come in

// How many of `count` parts are in.
bool entering(u32 from, u32 to, u32 step, u32 count, u32& part) {
    if (step < from || step > to)
        return false;
    part = u32(s32((step - from) * count) / s32(to - from));
    return true;
}

} // namespace

void options_game_enter(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 step) {
    const Page p{ram, call, 0x1E34C70};
    if (u32 i; entering(from, to, step, 7, i))
        p.show(p.word(kEnterTitles + 4 * i)), p.show(p.word(kRowsA + 4 * i));
}

void options_sound_enter(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 step) {
    const Page p{ram, call, 0x1E34CC0};
    if (u32 i; entering(from, to, step, 4, i))
        for (u32 id : {5u, 7u, p.word(kEnterTitles + 12 + 4 * i), p.word(kRowsA + 4 * i)})
            p.show(id);
}

void options_card_enter(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 step) {
    const Page p{ram, call, 0x1E34DB0};
    if (u32 i; entering(from, to, step, 3, i))
        for (u32 id : {5u, 7u, p.word(kEnterTitles + 16 + 4 * i), p.word(kRowsA + 4 * i)})
            p.show(id);
}

void options_screen_enter(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 step) {
    const Page p{ram, call, 0x1E34D10};
    if (step < from || step > to)
        return;
    for (u32 i = 0; i < p.word(p.list() + 0x28); i++)
        wr16(ram, p.word(p.list() + 0x30 + 4 * i) + 0x52, 1);
    const bool fixed = p.word(0x3576B0) == 1;
    for (u32 id : {200u, 201u, 202u, 300u, 301u, 302u, 303u, 304u})
        p.show(id, !fixed);
    if (!fixed) {
        const bool wide = p(0x1E2108) != 0;
        p.show(304, !wide), p.show(303, wide);
    }
}

void options_pads_enter(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 step) {
    const Page p{ram, call, 0x1E34D60};
    u32 row = 0, part = 0;
    if (!entering(from, to, step, 3, row))
        return;
    entering(from, to, step, 5, part);
    p.show(0x3ED), p.show(0x3EF);
    const u32 light = (F::raw(ee::from_int(s32(step - from))) / F::raw(ee::from_int(s32(to - from)))).bits;
    for (u32 port = 0; port < 2; port++) {
        const u32 base = 1000 * port;
        p.set(p.find(base + 1410) + 0x5C, light);
        if (p(0x275F08, {port}) != 0)
            continue;
        p.show(base + 1200 + row), p.show(base + 1103 - row);
        if (part < 2) // the buttons, two at a time, then one
            p.show(base + 1411 + part), p.show(base + 1413 + part);
        else if (part < 6)
            p.show(base + 1413 + part);
    }
}

void records_enter(std::span<u8> ram, StepCall call, s32 from, s32 to, s32 step) {
    const Page p{ram, call, 0};
    constexpr u32 kSliding = 0x357C84, kShared = 0x1E34E00;
    if (step < from || step > to) {
        p.set(kSliding, 0);
        return;
    }
    const u32 light = step == to ? 0x3F800000 : (F::raw(ee::from_int(step - from)) / F::raw(ee::from_int(to - from))).bits;
    p(0x278180, {3, 0}), p(0x278180, {4, 0});
    for (u32 i = 0; i < p.word(kShared + 0x28); i++)
        p.set(p.word(kShared + 0x30 + 4 * i) + 0x5C, light);
    p(0x278118, {1});
    p.set(kSliding, 1);
}

void options_pads_row(std::span<u8> ram, StepCall call, u32 row) {
    const Page p{ram, call, 0};
    const u32 port = p.word(0x357C48), at = kPadRow + 4 * port, was = p.word(at);
    p.set(0x357C58 + 4 * port, was);
    p.set(at, ram[row]);
    p.set(kPadChanged + 4 * port, ram[row] != was);
    if (p(0x221560, {port}) != 2 && p.word(at) == 1) { // a pad without vibration: on past it
        if (was == 0)
            p.set(at, 2);
        else if (was == 2)
            p.set(at, 0);
    }
    ram[row] = u8(p.word(at));
}

} // namespace t4r::fight
