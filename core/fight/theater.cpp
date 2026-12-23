// The Theater (J8.8), ported from docs/specs/theater.md.

#include "fight/theater.h"

#include <algorithm>
#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kNext = kTheater + 4, kMayLeave = kTheater + 0xC, kReady = 0x1B34D04, kPort = 0x1B34D64;
constexpr u32 kFiles = 0x356BD0, kPressed = 0x356054, kRepeats = 0x356058, kLayout = 0x3579D4;
constexpr u32 kBack = 0x3569FC, kMenuOn = 0x356A00, kFilmsOn = 0x356A04, kMusicOn = 0x356A08, kReplaysOn = 0x356A0C, kSelectOn = 0x3569F8;
constexpr u32 kDark = 0x3129B0, kLit = 0x3129D0; // two colours each, off and on
constexpr u32 kFilmPlaces = 0x312A30, kFilmRows = 0x312AC0, kSongs = 0x313030;
constexpr u32 kFound = 0x1B34EC0, kOrder = 0x1B3CEC0, kOrders = 0x2C87B0, kStages = 0x2C8748;
constexpr u32 kPrint = 0x3127C0, kPrintSpaced = 0x312860;
constexpr u32 kOne = 0x3F800000, kHalf = 0x3F000000;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    u32 word(u32 at) const { return rd32(ram, at); }
    s32 value(u32 at) const { return s32(rd32(ram, at)); }
    void set(u32 at, u32 v) const { wr32(ram, at, v); }
    void go(u32 state) const { set(kNext, state); }
    void sound(u32 id) const { (*this)(0x2248A0, {id, 0, 0x100}); }
    void show(u32 o, u32 on) const { wr16(ram, o + 0x52, u16(on)); }
    void shown_at(u32 at, u32 on) const { show(word(at), on); }
    void colour(u32 o, u32 from) const { (*this)(0x2368E8, {o, from}); }
};

s32 rows_of(const Out& out, u32 p) { // the replays found, without the row of EXIT
    const s32 n = out.value(p + 0x44);
    return n > 0 ? n - 1 : 0;
}

void sort_replays(const Out& out, u32 p) { // the pointers, by the order chosen
    const s32 n = rows_of(out, p);
    const u32 order = out.word(kOrders + 4 * u32(s32(s8(out.ram[p + 0x5C]))));
    for (s32 i = 1; i < n; i++) {
        const u32 it = out.word(kOrder + 4 * u32(i));
        s32 k = i - 1;
        for (; k >= 0 && s32(out(order, {out.word(kOrder + 4 * u32(k)), it})) > 0; k--)
            out.set(kOrder + 4 * u32(k + 1), out.word(kOrder + 4 * u32(k)));
        out.set(kOrder + 4 * u32(k + 1), it);
    }
}

} // namespace

// --- the lists ---

void scroll_top(std::span<u8> ram, u32 list) {
    for (u32 k : {0x14u, 4u, 8u})
        wr32(ram, list + k, 0);
}

void scroll_size(std::span<u8> ram, u32 list, u32 count, u32 window) {
    const u32 seen = s32(count) >= s32(window) ? window : count - 1;
    wr32(ram, list, count), wr32(ram, list + 0x1C, count);
    wr32(ram, list + 0x18, seen), wr32(ram, list + 0x20, seen);
}

void scroll_begin(std::span<u8> ram, u32 list, u32 count, u32 x, u32 y, u32 window) {
    scroll_size(ram, list, count, window);
    scroll_top(ram, list);
    wr32(ram, list + 0xC, x), wr32(ram, list + 0x10, y);
    wr32(ram, list + 0x28, rd32(ram, list + 0x20));
    wr32(ram, list + 0x24, 0);
}

void scroll_move(std::span<u8> ram, StepCall call, u32 list, u32 pressed, u32 repeats) {
    const Out out{ram, call};
    const s32 size = out.value(list + 0x1C), window = out.value(list + 0x20), count = out.value(list);
    if (size > 0) {
        const s32 at = out.value(list + 4);
        // At an end only a new press goes round.
        u32 bits = at == size - 1 ? pressed : repeats;
        if (at != 0)
            out.set(list + 8, u32(at));
        else if (out.word(list + 8) == 1)
            bits = pressed;
        else
            out.set(list + 8, 0);
        if ((bits & 0x5000) != 0) {
            out.set(list + 4, u32((bits & 0x4000) != 0 ? at + 1 : at - 1));
            out.sound(0xB);
        }
    }
    s32 at = out.value(list + 4);
    const auto view = [&](s32 top, s32 bottom) { out.set(list + 0x24, u32(std::max(top, 0))), out.set(list + 0x28, u32(bottom)); };
    if (at < out.value(list + 0x24)) {
        out.set(list + 0x24, u32(at)), out.set(list + 0x28, u32(at + window));
    } else if (at >= out.value(list + 0x28) && at != size - 1) {
        view(at + 1 - window, at + 1);
    }
    if (at >= count) {
        at = 0;
        out.set(list + 4, 0);
        view(0, window);
    }
    if (at < 0) {
        at = count - 1;
        out.set(list + 4, u32(at));
        view(size - 1 - window, size - 1);
    }
    out.set(list + 0x14, u32(at - out.value(list + 0x24)));
}

void scroll_menu(std::span<u8> ram, StepCall call, u32 list) {
    const Out out{ram, call};
    const u32 bits = out.word(kRepeats), window = out.word(list + 0x20);
    const s32 count = out.value(list);
    s32 at = out.value(list + 4);
    out.set(list + 8, u32(at));
    if ((bits & 0x5000) != 0) {
        at += (bits & 0x4000) != 0 ? 1 : -1;
        out.set(list + 4, u32(at));
        out.sound(0xB);
    }
    const auto view = [&](u32 top, u32 bottom) { out.set(list + 0x24, top), out.set(list + 0x28, bottom); };
    if (at < out.value(list + 0x24))
        view(u32(at), u32(at) + window);
    else if (at >= out.value(list + 0x28))
        view(u32(at) + 1 - window, u32(at) + 1);
    if (at >= count) {
        at = 0;
        out.set(list + 4, 0);
        view(0, window);
    }
    if (at < 0) {
        out.set(list + 4, u32(count - 1));
        view(out.word(list + 0x1C) - window, out.word(list + 0x1C));
    }
    if (out.value(list + 0x14) >= out.value(list + 0x18))
        out.set(list + 4, out.word(list + 0x18) - 1);
    out.set(list + 0x14, out.word(list + 4) - out.word(list + 0x24));
}

// --- the Theater itself ---

u32 theater_leave(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const bool here = out(0x1978A0) == 13;
    for (u32 port = 0; port < 2; port++)
        if ((out.word(0x356020 + 4 * port) & ~0xCu) == 0x900 && (out.word(0x356028 + 4 * port) & 0x100) != 0 && (here || out(0x197BF0, {port}) != 0))
            return 1;
    return 0;
}

void theater_frame(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 t = kTheater, m = kTheaterFilms, u = kTheaterMusic, p = kTheaterReplays;
    if (out.word(kMayLeave) != 0 && out(0x1DDEA8) != 0) {
        out.set(t + 8, 0);
        out(0x20FB38, {m}), out(0x2106F0, {u}), out(0x2111F0, {p});
        out.sound(10);
        out.go(0x1B);
    }
    out(0x235610, {out(0x248160), out(0x248170)});
    if (out(0x1DE0E8) != 0) // the notice is up
        return;
    out(0x213000, {t});
    const u32 state = out.word(kNext);
    out.set(t, state);
    // What each state calls and with which part.
    struct State {
        u32 fn, part;
    };
    static constexpr State kStates[0x1C] = {
        {}, {}, {}, {}, {0x213150, t}, {0x2131E8, t}, {0x213468, t}, {}, {0x210298, m}, {0x210460, m}, {0x20FF90, m}, {0x210000, m}, {0x2106B8, m}, {},
        {0x210DE8, u}, {0x210EA8, u}, {0x210F18, u}, {0x212048, p}, {0x2120C8, p}, {0x212410, p}, {0x211D78, p}, {0x211AF0, p}, {0x212510, p},
        {0x249B50, 0x2A8BF8}, {0x249C50, 0x2A8BF8}, {0x249D10, 0x2A8BF8}, {0x249940, 0x2A8BF8}, {0x2134B0, t}};
    switch (state) {
    case 0:
        out(0x224C60, {1}), out(0x2021F0, {5}), out(0x213E08, {5});
        out.set(kMayLeave, 0);
        out.go(1);
        ram[0x2A8C12] = 0;
        for (u32 on : {kMenuOn, kFilmsOn, kMusicOn, kReplaysOn})
            out.set(on, 0);
        return;
    case 1:
        out(0x202130, {kFiles, 0, 3, 3});
        out.set(0x1B34D00, 0), out.set(kReady, 0);
        out(0x213110, {t}), out(0x210D98, {u}), out(0x212020, {p}), out(0x210228, {m});
        out.go(2);
        return;
    case 2:
        if (out(0x201F18, {kFiles, 0}) == 0)
            return;
        out(0x27DF50, {out.word(0x3579D0), out.word(kLayout)});
        out(0x210298, {m});
        out.set(kMayLeave, 1);
        out(0x210198, {m, 0}), out(0x210700, {u, 0}), out(0x211220, {p, 0});
        out.set(kSelectOn, 1);
        out(0x24CDD8);
        out.go(3);
        return;
    case 3: case 7: case 13:
        out.go(state + 1);
        return;
    default:
        if (state < 0x1C)
            out(kStates[state].fn, {kStates[state].part});
    }
}

void theater_enter(std::span<u8> ram, StepCall call, u32 t) {
    const Out out{ram, call};
    out(0x212CE8, {t + 0x278});
    out.set(kMenuOn, 1);
    if (out.word(kBack) == 0 || out.word(0x3579C8) != out.word(t)) {
        out.set(t + 4, 5);
        out.set(t + 8, 1);
        return;
    }
    out.set(kBack, 0); // back from a film or a replay, to where it was picked
    const u32 to = out.word(0x3579CC);
    out.set(t + 4, to);
    if (to == 9)
        out.set(t + 0x2AC, 0);
    else if (to == 0x13)
        out.set(t + 0x2AC, 2);
}

void theater_exit(std::span<u8> ram, StepCall call, u32 t) {
    const Out out{ram, call};
    out(0x222F60, {0});
    out.set(kSelectOn, 0);
    out(0x27DFA8);
    out.set(t + 4, 0);
    const u32 file = out(0x205CE8, {0x4C});
    out(0x27D830, {file + out.word(file + 4), file + out.word(file + 0xC)});
    out.set(kMenuOn, 0);
    out.set(kReady, 0);
    out(0x196F60, {2});
}

u32 theater_menu_bits(std::span<u8> ram, u32 bits, u32 port, u32 keep) {
    bits &= 0x28F0;
    if (keep != 0)
        ram[kPort] = bits != 0 ? u8(port) : 0;
    return bits;
}

u32 theater_menu_pick(std::span<u8> ram, StepCall call, u32 t) {
    const Out out{ram, call};
    u32 bits = out(0x213008, {t, out.word(0x356028), 0, 1});
    if (bits == 0)
        bits = out(0x213008, {t, out.word(0x35602C), 1, 1});
    const u32 at = out.word(t + 0x2AC);
    if ((bits & 0x28F0) == 0 || (at == 3 && (bits & 0x2000) != 0))
        return 0;
    out.set(t + 8, 0);
    out.sound(8);
    out.set(t + 4, out.word(0x3129F0 + 16 * at));
    return 1;
}

void theater_menu(std::span<u8> ram, StepCall call, u32 t) {
    const Out out{ram, call};
    out.set(t + 8, 1);
    out.set(t + 0x274, 1);
    out.set(kMayLeave, 1);
    if (out(0x213058, {t}) == 0)
        out(0x212ED0, {t + 0x2A8});
}

void theater_fader_begin(std::span<u8> ram, u32 at) {
    const u32 values[12] = {0, 1, 0, 100, 0, 0, 0, 100, 0, rd32(ram, 0x3554BC), 0, 0x43000000};
    for (u32 i = 0; i < 12; i++)
        wr32(ram, at + 4 * i, values[i]);
}

void theater_fader_step(std::span<u8> ram, u32 at) {
    const auto w = [&](u32 k) { return rd32(ram, at + k); };
    s32 v = s32(w(0) + w(4));
    v = v < s32(w(8)) ? s32(w(8)) : v;
    wr32(ram, at, u32(s32(w(0xC)) < v ? s32(w(0xC)) : v));
    F f = F::raw(w(0x20)) + F::raw(w(0x24));
    if (f < F::raw(w(0x28)))
        f = F::raw(w(0x28));
    if (F::raw(w(0x2C)) < f)
        f = F::raw(w(0x2C));
    wr32(ram, at + 0x20, f.bits);
}

void theater_title(std::span<u8> ram, StepCall call, u32 at, u32 mode) {
    const Out out{ram, call};
    out.set(0x3579C4, mode == 9 ? 0x356BB8 : mode == 6 ? 0x356BB0 : mode == 0x13 ? 0x356BC0 : 0x356BC8);
    out(0x212D40, {at});
}

void theater_menu_draw(std::span<u8> ram, StepCall call, u32 t) {
    const Out out{ram, call};
    constexpr u32 kMark = 0x1B34D94, kBar = 0x1B34D98, kPanel = 0x1B34D9C, kTitles = 0x1B34D70, kLast = 0x356BCC;
    out(0x212DC0, {t + 0x278, out.word(t)});
    out.shown_at(kMark, out.word(t + 8)), out.shown_at(kBar, out.word(t + 8));
    const u32 at = out.word(t + 0x2AC);
    if (at != 3) { // what the row would open shows behind
        const u32 row = 0x3129F0 + 16 * at;
        out(0x210198, {t + 0x10, out.word(row + 4)});
        out(0x210700, {t + 0xC0, out.word(row + 8)});
        out(0x211220, {t + 0x210, out.word(row + 0xC)});
        const u32 music = out.word(row + 8) != 0;
        for (u32 i = 0; i < 0x16; i++)
            out.shown_at(kTheaterMusic + 4 * i, music);
    }
    for (u32 i = 0; i < 4; i++)
        out.colour(out.word(kTitles + 4 + 4 * i), (i == out.word(t + 0x2AC) ? kDark : kLit) + (out.word(t + 8) != 0 ? 0x10 : 0));
    const u32 now = out.word(t + 0x2AC);
    out.shown_at(kBar, now != 3);
    out.set(out.word(kPanel) + 0x5C, now == 3 ? 0x40000000 : kOne);
    const F y = F::raw(out.word(out.word(kTitles + 0x14 + 4 * now) + 0x44));
    if (out.word(t + 8) != 0) {
        out.set(out.word(kMark) + 0x44, (y + F(5.0f)).bits);
        const F light = F::raw(out(0x2481F8, {out.word(kLast) != now}));
        out.set(out.word(kMark) + 0x5C, (light * F::raw(out.word(0x3554C0)) + F::raw(out.word(0x3554C4))).bits);
        out.set(kLast, now);
    }
    out.set(out.word(kBar) + 0x44, (y + F(10.0f)).bits);
}

void theater_draw(std::span<u8> ram, StepCall call, u32 layouts, u32 sp) {
    const Out out{ram, call};
    if (out.word(kLayout) == 0 || out.word(kReady) == 0 || out(0x201F18, {kFiles, 0}) == 0)
        return;
    if (out.word(kMenuOn) == 0 && out.word(kFilmsOn) == 0 && out.word(kMusicOn) == 0 && out.word(kReplaysOn) == 0)
        return;
    if (layouts != 0) {
        out(0x24CC60, {}, {kOne});
        out(0x24CDE8, {out.word(0x1B34D70), 0}, {kOne});
    }
    const u32 view = sp + 0x10, lens = sp + 0x50;
    out(0x235810, {view}, {0x43480000});
    out.set(sp, out.word(0x3554C8));
    out(0x1D5EE0, {lens}, {0x43480000, kOne, out.word(0x3554CC), 0x45000000, 0x45000000, 0, out.word(0x3554D0), 0x43480000}); // the ninth is on the stack
    out(0x235610, {view, lens});
    if (layouts != 0) {
        if (out.word(kMenuOn) != 0)
            out(0x213200, {kTheater});
        if (out.word(kFilmsOn) != 0)
            out(0x20FB50, {kTheaterFilms});
        if (out.word(kMusicOn) != 0)
            out(0x2108C0, {kTheaterMusic});
    }
    if (out.word(kReplaysOn) != 0)
        out(0x2115F0, {kTheaterReplays, layouts});
    if (layouts == 0)
        return;
    static constexpr s32 kDrawn[][2] = {{1000, 1001},   {0x3F2, 0x3F5}, {0x3FC, 0x3FF}, {0x406, 0x413}, {0x41A, 0x421}, {0x424, 0x427}, {0x42E, 0x42E}, {0x438, 0x442},
                                        {2000, 0x7D5}, {0x7DB, 0x7DC}, {0x7E4, 0x7E7}, {0x7EE, 0x7F3}, {0x7F8, 0x803}};
    const u32 list = out.word(kLayout);
    const s32 count = out.value(list + 0x28);
    for (s32 i = 0; i < count; i++) {
        const u32 o = out.word(list + 0x30 + 4 * u32(i));
        const s32 id = out.value(o + 0x54);
        if (id == 5) { // the header, drawn first in the next frame
            out.set(0x1B34D70, o);
            out.show(o, 0);
        }
        for (const auto& r : kDrawn)
            if (id >= r[0] && id <= r[1])
                out(0x236EB8, {o});
    }
    if (out.word(kSelectOn) != 0)
        out(0x27F9A8);
}

// --- the films ---

void films_mask(std::span<u8> ram, u32 m) {
    u32 mask = 0;
    for (u32 i = 0; i < 0x18; i++)
        if (const u32 c = rd16(ram, kFilmPlaces + 6 * i); c != 0x15)
            mask |= 1u << (c & 31);
    const u32 s = rd32(ram, m);
    for (u32 k : {0x23u, 0x20u, 0x21u, 0x22u})
        ram[s + k] = 0;
    wr32(ram, s + 0x24, mask);
}

void films_open(std::span<u8> ram, StepCall call, u32 m) {
    const Out out{ram, call};
    out.set(m, out(0x1E4FD8));
    out.set(kMayLeave, 0);
    ram[0x356AE8] = 1;
    out(0x20FB40, {m, out.word(kBack) == 0 ? 8 : out.word(m + 8)});
    out(0x210120, {m});
    out(0x27DEF8);
}

void films_begin(std::span<u8> ram, StepCall call, u32 m) {
    const Out out{ram, call};
    out(0x210198, {m, 1});
    const u32 s = out.word(m);
    out.set(m + 4, out.word(s));
    ram[s + 0x22] = 0;
    ram[s + 0x21] = 3;
    out.set(s + 0x38, 0);
    out.go(9);
}

void films_show(std::span<u8> ram, u32 m, u32 on) {
    if (on == 0)
        for (u32 i = 0; i < 0x1A; i++)
            wr16(ram, rd32(ram, m + 0x3C + 4 * i) + 0x52, 0);
    const u32 list = rd32(ram, kLayout);
    const s32 count = s32(rd32(ram, list + 0x28));
    for (s32 i = 0; i < count; i++)
        if (const u32 o = rd32(ram, list + 0x30 + 4 * u32(i)); rd32(ram, o + 0x54) - 100 < 900)
            wr16(ram, o + 0x52, u16(on));
    wr16(ram, rd32(ram, 0x1B34BA8) + 0x52, 0);
    wr32(ram, kFilmsOn, on);
}

void films_move(std::span<u8> ram, StepCall call, u32 m) {
    const Out out{ram, call};
    const u32 bits = out.word(kPressed);
    if ((bits & 0xF000) == 0)
        return;
    const u32 way = (bits & 0x2000) != 0 ? 3 : (bits & 0x8000) != 0 ? 2 : (bits & 0x1000) != 0 ? 0 : 1;
    const u32 from = out.word(out.word(m)), to = ram[kFilmPlaces + 2 + 6 * from + way];
    out.set(m + 4, to);
    if (to == 0xFF)
        return;
    const s32 character = s16(rd16(ram, kFilmPlaces + 6 * to));
    if (character != 0x16 && character != 0x15) {
        const auto open = [&] { return out(0x1E2DA0, {out(0x1E2F50, {u32(character), 0})}) != 0; };
        if (!open()) { // a character still closed can't be picked
            out.set(m + 4, from);
            return;
        }
        if (!open())
            return;
    }
    out.sound(0xB);
}

void films_frame(std::span<u8> ram, StepCall call, u32 m) {
    const Out out{ram, call};
    constexpr u32 kFilm = kTheaterFilms + 0xA4, kList = kTheaterFilms + 0xA8;
    out.set(m + 0xC, 1);
    out.set(kSelectOn, 1);
    out.set(kMayLeave, 1);
    out.set(kReady, 1);
    out(0x2102F0, {m});
    out(0x210340, {m});
    const u32 bits = out.word(kPressed);
    const u32 slot = (bits & 0x20) != 0 ? 0 : (bits & 0x10) != 0 ? 2 : (bits & 0x40) != 0 ? 1 : (bits & 0x80) != 0 ? 3 : 5;
    if ((bits & 0x8000) != 0 && out.word(kTheaterFilms + 4) >= 0x18) { // off the right edge: back to the menu
        out.sound(8);
        out(0x20FF80, {kTheaterFilms});
        return;
    }
    const u32 row = kFilmRows + 0x34 * out.word(m + 4), film = slot == 5 ? 0 : row + 4 + 0xC * slot;
    out.set(kFilm, film);
    const s32 kind = film != 0 ? s8(ram[film + 1]) : -1;
    const auto start = [&](u32 state) {
        out.go(state);
        out.set(kReady, 0);
        out.sound(9);
    };
    const auto take = [&] {
        const u32 list = out.word(out.word(kFilm) + 4);
        out.set(kList, list);
        return list;
    };
    const auto id = [&](u32 list) { return u32(s32(s16(rd16(ram, list + 2)))); };
    if ((kind == 0 || kind == 1) && out(0x20F988, {u32(s32(s8(ram[row]))), slot}) != 0) {
        const u32 list = take();
        out(s8(ram[list]) == 2 ? 0x1FEBE8 : 0x249DB8, {id(list)});
        start(10);
    } else if (kind == 2) {
        out(0x1FEBE8, {id(take())});
        start(10);
    } else if (kind == 3) {
        take();
        start(11);
    } else if (kind == 6) {
        out.go(12);
        out.sound(8);
    } else {
        out.set(out.word(m) + 8, out(0x20FB08, {out.word(m + 4)}));
        out(0x210300, {m});
    }
}

void films_step(std::span<u8> ram, StepCall call, u32 m) {
    const Out out{ram, call};
    const u32 list = out.word(m + 0xA8);
    const s32 what = s8(ram[list]), id = s16(rd16(ram, list + 2));
    if (what == 7) { // the end
        out.go(9);
        out(0x215528, {0x77});
        return;
    }
    if (what == 0 || what == 1) { // a scene of a story
        out(0x20FFC0, {u32(id)});
    } else if (what == 2 && id != -1) { // a film
        out.set(kMayLeave, 0);
        out(0x228580, {u32(id), 1, 0xD, 0, 0xD, 0});
    } else if (what == 3) { // a fight to look at
        out.set(kMayLeave, 0);
        out(0x1DFFB8, {0xD, 0});
        out(0x20F968, {0, 4, 9});
        out(0x197BD8, {0, 0}), out(0x197BD8, {1, 0});
        ram[0x2A8C16] = u8(id);
        out(0x1DD7F8, {10, 0});
    }
    out.set(m + 0xA8, out.word(m + 0xA8) + 4);
}

void films_draw(std::span<u8> ram, StepCall call, u32 m) {
    const Out out{ram, call};
    const auto part = [&](u32 i) { return out.word(m + 4 * i); };
    const auto place = [&](u32 o, u32 y) { out.show(o, 1), out.set(o + 0x44, y); };
    const bool on = part(3) != 0;
    for (u32 i = 0; i < 0x1A; i++) {
        out.show(part(0xF + i), 0);
        if (i != 0xC)
            out.colour(part(0xF + i), kLit + 16 * part(3));
    }
    out.set(part(0x19) + 0x44, out.word(0x1B34DC4));
    u32 films = 0, scenes = 0, endings = 0, fights = 0, rows = 0;
    for (u32 slot = 0; slot < 4; slot++) { // the four films of the character, each with its button
        const u32 row = kFilmRows + 0x34 * out.word(out.word(m));
        F light = out(0x20F988, {u32(s32(s8(ram[row]))), slot}) != 0 ? F(1.0f) : F(0.5f);
        if (!on)
            light = light * F(0.5f);
        const s32 kind = s8(ram[row + 5 + 0xC * slot]);
        if (kind == 0 || kind == 1) {
            const u32 y = out.word(0x1B34DE4 + 16 * rows), n = kind == 1 ? endings++ : scenes++;
            for (u32 first : {kind == 1 ? 0x25u : 0x21u, kind == 1 ? 0x27u : 0x23u}) {
                out.set(part(first + n) + 0x5C, light.bits);
                place(part(first + n), y);
            }
            out.set(part(0x1D + rows) + 0x5C, light.bits);
            out.show(part(0x1D + rows), 1);
            rows++;
        } else if (kind == 2 || kind == 3) {
            const u32 first = kind == 2 ? 0xF : 0x11, n = kind == 2 ? films++ : fights++;
            place(part(first + n), out.word(0x1B34DA4 + 16 * slot));
            out.show(part(first + 4 + n), 1);
            out.show(part(0x17 + slot), 1);
            rows++;
        }
    }
    out.show(part(0x1B), 1), out.show(part(0x1C), 1);
    const bool exit = s8(ram[kFilmRows + 0x34 * out.word(out.word(m))]) == 0x16;
    ram[0x356AE8] = !exit;
    ram[0x356AE9] = !exit && on;
    out.colour(part(0x1C), (exit ? kDark : kLit) + 16 * part(3));
    out.set(part(0x1B) + 0x5C, exit ? (on ? 0x3FC00000 : kOne) : on ? kOne : kHalf);
}

// --- the music ---

void music_show(std::span<u8> ram, u32 u, u32 on) {
    for (u32 i = 0x1A; i < 0x23; i++)
        wr16(ram, rd32(ram, u + 4 * i) + 0x52, u16(on));
    wr32(ram, kMusicOn, on);
}

void music_begin(std::span<u8> ram, StepCall call, u32 u) {
    const Out out{ram, call};
    out.set(u + 0x8C, 1);
    out(0x210700, {u, 1});
    out.set(kMayLeave, 0);
    out(0x225308, {1});
    out(0x1D59D8, {u + 0xC0}), out(0x1D59D8, {u + 0x100});
    out.shown_at(u + 0x60, 1);
    out.go(0xF);
}

u32 music_bits(u32 bits) {
    for (u32 b : {0x8000u, 0x20u, 0x10u, 0x1000u, 0x4000u})
        if ((bits & b) != 0)
            return b;
    return 0;
}

void music_frame(std::span<u8> ram, StepCall call, u32 u) {
    const Out out{ram, call};
    const u32 pressed = out(0x210E60, {u, out.word(kPressed)}), repeats = out(0x210E60, {u, out.word(kRepeats)});
    out.set(kMayLeave, 1);
    out.set(kReady, 1);
    out(0x213CA0, {u + 0x90, pressed, repeats});
    out(0x210CB0, {u, pressed});
}

void music_stop(std::span<u8> ram, StepCall call, u32 u) {
    const Out out{ram, call};
    out.set(u + 0xBC, 0);
    out.set(u + 0x140, ~0u);
    out(0x222F80, {~0u, 0x3C, 0});
    out.shown_at(u + 0x5C, 0), out.shown_at(u + 0x60, 1), out.shown_at(u + 0x64, 0);
}

u32 music_keys(std::span<u8> ram, StepCall call, u32 u, u32 bits) {
    const Out out{ram, call};
    if ((bits & 0x8000) != 0) {
        out.sound(8);
        out(0x210C78, {u});
        return 0;
    }
    if ((bits & 0x20) != 0) {
        const u32 at = out.word(u + 0x94), song = out.word(kSongs + 8 * at);
        if (song == ~0u) { // EXIT
            out.sound(8);
            out(0x210C78, {u});
            return 1;
        }
        out.set(u + 0x140, at);
        out.set(u + 0xBC, 1);
        out(0x222EF0, {song});
        out.shown_at(u + 0x5C, 1), out.shown_at(u + 0x60, 0), out.shown_at(u + 0x64, 1), out.shown_at(u + 0x70, 1);
        return 1;
    }
    if ((bits & 0x10) == 0)
        return 0;
    out(0x210C20, {u});
    return 1;
}

void music_end(std::span<u8> ram, StepCall call, u32 u) {
    const Out out{ram, call};
    out.set(u + 0x8C, 0);
    if (out.word(u + 0x94) == out.word(u + 0x90) - 1)
        out(0x212E38, {u + 0x90});
    out(0x225308, {0});
    out.go(6);
}

void music_reel(std::span<u8> ram, StepCall call, u32 turn, u32 o, u32 matrix, u32 from, u32 sp) {
    const Out out{ram, call};
    out(0x1D59D8, {sp});
    out(0x1D5CD0, {sp, sp}, {(F::raw(turn) * F::raw(out.word(0x3554B8))).bits});
    out(0x1D57C0, {matrix, sp, matrix});
    out(0x1D57C0, {o + 0x10, from, matrix});
    out.show(o, 1);
}

void theater_mark(std::span<u8> ram, StepCall call, u32 y, u32 exit, u32 on, u32 lit, u32 moved) {
    const Out out{ram, call};
    const u32 mark = out.word(0x1B34BA8);
    out.show(mark, on);
    if (on != 0) {
        const F light = F::raw(out(0x2481F8, {moved}));
        out.set(mark + 0x5C, (light * F::raw(out.word(0x3554B0)) + F::raw(out.word(0x3554B4))).bits);
        out.set(mark + 0x44, (F::raw(y) + F(5.0f)).bits);
    }
    out.colour(out.word(0x1B34BCC), (exit == 0 ? kLit : kDark) + 16 * lit);
}

void music_draw(std::span<u8> ram, StepCall call, u32 u, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kRuns = 0x3579C0, kRunAt = 0x356AEC, kRunRest = 0x356AF0, kLast = 0x356AF4;
    const u32 on = out.word(u + 0x8C);
    const F light = on != 0 ? F(1.0f) : F(0.5f);
    const u32 alpha = on != 0 ? 0x80 : 0x40;
    for (u32 at : {0x1B34BD4u, 0x1B34BC4u, 0x1B34BCCu, 0x1B34BD0u})
        out.shown_at(at, 1);
    if (out.word(u + 0xBC) != 0 && out(0x222950) != 0) { // the reels turn while it plays
        out(0x210838, {out.word(u + 0x64), u + 0xC0, 0x1B34E20}, {0xC2400000});
        out(0x210838, {out.word(u + 0x70), u + 0x100, 0x1B34E60}, {0xC1400000});
    }
    u32 y = 0x61;
    for (s32 i = out.value(u + 0xB4); i < out.value(u + 0xB8); i++, y += 0x18)
        out(0x22BAF8, {kPrint, 0xE2, y, 8, i == out.value(u + 0x94) ? 0x10u : 7u, alpha, out.word(kSongs + 4 + 8 * u32(i))});
    if (out.word(u + 0xBC) == 0 || out.word(kRuns) != out.word(u + 0x140)) {
        out.set(kRunRest, 0);
        out.set(kRunAt, 0x37);
    } else { // the name of the song playing runs in from the right
        for (u32 i = 0; i < 0x200; i++)
            ram[sp + i] = ' ';
        out(0x2A2A00, {sp + out.word(kRunAt) + 0x80, 0x3127D0, out.word(kSongs + 4 + 8 * out.word(u + 0x140))});
        ram[sp + 0xFF] = 0;
        out(0x22BAF8, {kPrint, 0xCE, y, 8, 2, alpha, sp + 0x80});
        if (out.word(kRunRest) == 0) {
            out.set(kRunAt, out.word(kRunAt) - 1);
            if (out.word(kRunAt) == 0)
                out.set(kRunRest, 0x78);
        }
    }
    out.set(kRuns, out.word(u + 0x140));
    for (u32 i = 0; i < 0xB; i++)
        out.set(out.word(u + 4 * i) + 0x5C, (i == out.word(u + 0xA4) ? light + light : light).bits);
    for (u32 k : {0x74u, 0x78u, 0x84u, 0x88u, 0x7Cu, 0x70u})
        out.colour(out.word(u + k), kLit + 16 * out.word(u + 0x8C));
    const u32 at = out.word(u + 0x94);
    const bool exit = at == out.word(u + 0x90) - 1;
    const u32 row = exit ? out.word(0x1B34BD0) : out.word(kTheaterMusic + 4 * (out.word(u + 0xA4) + 0xB));
    out(0x210740, {exit, on, out.word(u + 0x8C), out.word(kLast) != at}, {out.word(row + 0x44)});
    out.set(kLast, out.word(u + 0x94));
}

// --- the replays ---

s32 replays_newer(std::span<u8> ram, u32 a, u32 b) {
    s32 d = s32(rd16(ram, a + 6)) - s32(rd16(ram, b + 6));
    for (u32 k = 5; k > 0 && d == 0; k--)
        d = s32(ram[a + k]) - s32(ram[b + k]);
    return -d;
}

s32 replays_order(std::span<u8> ram, StepCall call, u32 kind, u32 a, u32 b) {
    const Out out{ram, call};
    const auto who = [&](u32 r, u32 k) { return s32(s8(ram[0x3130E0 + ram[r + k]])); };
    s32 d = 0;
    if (kind == 1 || kind == 3) // the first, the second character
        d = who(a, kind == 1 ? 0x13 : 0x14) - who(b, kind == 1 ? 0x13 : 0x14);
    else if (kind == 2)
        d = s32(ram[b + 0x10]) - s32(ram[a + 0x10]);
    else // the stage's name
        d = s32(out(0x22B120, {out.word(kStages + 4 * ram[a + 0x12]), out.word(kStages + 4 * ram[b + 0x12])}));
    return d != 0 ? d : s32(out(0x210F60, {a, b}));
}

void replays_size(std::span<u8> ram, StepCall call, u32 p, u32 count) {
    const Out out{ram, call};
    if (out.word(kBack) != 0)
        return;
    out(0x212E68, {p + 0x28, count, 0xD0, 0x5D, 10});
    if (count == 0)
        out(0x211250, {p});
}

void replays_show(std::span<u8> ram, u32 p, u32 on) {
    for (u32 i = 0; i < 6; i++)
        wr16(ram, rd32(ram, p + 4 * i) + 0x52, 0);
    wr32(ram, kReplaysOn, on);
}

void replays_search(std::span<u8> ram, StepCall call, u32 p) {
    const Out out{ram, call};
    out.set(p + 0x18, 0), out.set(p + 0x1C, 0);
    ram[p + 0x5D] = 0;
    out.set(kMayLeave, 0);
    if (out.word(p + 0x24) != 0) {
        out.set(p + 0x20, 0);
        out.set(p + 0x44, 1);
        if (out(0x231EB0, {p + 0x44, kFound, 0x200, u32(s32(s8(ram[kPort])))}) == 0)
            return;
        ram[p + 0x5C] = 0;
    }
    out.go(0x12);
}

void replays_found(std::span<u8> ram, StepCall call, u32 p) {
    const Out out{ram, call};
    out.set(kMayLeave, 0);
    bool good = true;
    if (out.word(p + 0x24) != 0) {
        if (out(0x231730) != 0) { // the card is being read
            out.set(p + 0x1C, 1);
            return;
        }
        out.set(p + 0x20, 1);
        const u32 end = out(0x231740);
        if (end == 2) {
            out(0x2111B8, {p});
            out.set(p + 0x1C, 0);
            out(0x211950, {p});
            return;
        }
        good = end == 1;
        if (good)
            out.set(p + 0x1C, 0);
    }
    if (!good || out.word(p + 0x44) == 0) {
        out(0x2111B8, {p});
        out(0x211990, {p});
        return;
    }
    out.set(p + 0x18, 1), out.set(p + 0x20, 1);
    if (out.word(p + 0x24) != 0) {
        out.set(p + 0x24, 0);
        const u32 n = out.word(p + 0x44) + 1;
        out.set(p + 0x44, n);
        out(0x211FC8, {p, n});
    }
    out(0x211220, {p, 1});
    out.set(kReplaysOn, 1);
    out(0x211128, {kOrder, u32(rows_of(out, p)), kFound, u32(s32(s8(ram[p + 0x5C])))});
    sort_replays(out, p);
    out.go(0x13);
}

u32 replays_repeat(std::span<u8> ram, u32 held, u32 pressed, u32 port) {
    const u32 beats = 0x1B34A50 + 16 * port, frames = 0x1B34A70 + 16 * port;
    u32 bits = 0;
    for (u32 i = 0; i < 16; i++, held <<= 1, pressed <<= 1) {
        u8 &beat = ram[beats + i], &frame = ram[frames + i];
        bits <<= 1;
        if ((held & 0x8000) == 0) {
            beat = frame = 0;
        } else if ((pressed & 0x8000) != 0) {
            beat = frame = 1;
            bits |= 1;
        } else { // after 20 frames every fourth, after 110 every other
            beat++, frame++;
            if (frame >= 0x6E) {
                bits |= ~u32(frame) & 1;
                frame--;
            } else if (beat >= 0x14) {
                bits |= (beat & 3) == 0;
                beat = u8(beat - 4);
            }
        }
    }
    return bits;
}

u32 replays_bits(std::span<u8> ram, u32 bits, u32 port, u32 keep) {
    if (keep != 0)
        ram[kPort] = (bits & 0x30) != 0 ? u8(port) : 0;
    for (u32 b : {0x20u, 0x10u, 0x8000u, 0x80u, 0x1000u})
        if ((bits & b) != 0)
            return b;
    return bits & 0x4000;
}

void replays_frame(std::span<u8> ram, StepCall call, u32 p) {
    const Out out{ram, call};
    out(0x19AAE8, {0});
    const u32 first = out(0x212328, {out.word(0x356020), out.word(0x356028), 0}), second = out(0x212328, {out.word(0x356024), out.word(0x35602C), 1});
    const auto either = [&](u32 a, u32 b, u32 keep) {
        const u32 bits = out(0x2122C8, {p, a, 0, keep});
        return bits != 0 ? bits : out(0x2122C8, {p, b, 1, keep});
    };
    const u32 pressed = either(out.word(0x356028), out.word(0x35602C), 1), repeats = either(first, second, 0);
    out.set(kReady, 1);
    out.set(p + 0x20, 1);
    out(0x213CA0, {p + 0x28, pressed, repeats});
    out(0x211DC0, {p, pressed});
}

u32 replays_keys(std::span<u8> ram, StepCall call, u32 p, u32 bits) {
    const Out out{ram, call};
    const u32 at = out.word(p + 0x2C);
    if ((bits & 0x8000) != 0 || ((bits & 0x30) != 0 && at == out.word(p + 0x28) - 1)) {
        out.sound(8);
        out(0x211990, {p});
        return 1;
    }
    if ((bits & 0x30) != 0) { // look at it, or delete it
        out.sound(10);
        out.set(p + 0x54, out.word(kOrder + 4 * at) + 0x20);
        out.set(p + 0x58, (bits & 0x20) == 0);
        out.go(0x14);
        return 1;
    }
    if ((bits & 0x80) == 0)
        return 0;
    out.sound(8); // the next order
    ram[p + 0x5D] = 1;
    ram[p + 0x5C]++;
    if (s8(ram[p + 0x5C]) > 4)
        ram[p + 0x5C] = 0;
    sort_replays(out, p);
    return 1;
}

void replays_load(std::span<u8> ram, StepCall call, u32 p) {
    const Out out{ram, call};
    out.set(kMayLeave, 0);
    if (out(0x19D3E0, {out.word(p + 0x54), u32(s32(s8(ram[kPort])))}) == 0) {
        out.set(p + 0x1C, 1);
        return;
    }
    const s32 end = s32(out(0x231740));
    if (end == 1) {
        const u32 name = out.word(p + 0x54);
        out(0x1DFFB8, {0xD, 0});
        out(0x20F968, {0, 4, 0x13});
        out(0x197BD8, {0, 0}), out(0x197BD8, {1, 0});
        out(0x19D750, {name});
        out.set(p + 0x1C, 0);
        out.set(p + 0x20, 0);
    } else if (end == 2) {
        out.set(p + 0x1C, 0);
        out.go(0x13);
    } else {
        out.set(p + 0x1C, 1);
        out.set(p + 0x24, 1);
        out(0x211990, {p});
    }
}

void replays_deleted(std::span<u8> ram, StepCall call, u32 p) {
    const Out out{ram, call};
    out.set(kMayLeave, 0);
    if (out(0x231730) != 0)
        return;
    const s32 end = s32(out(0x231740));
    if (end == 1) {
        out.set(p + 0x1C, 0);
        const u32 n = u32(rows_of(out, p)), gone = out.word(kOrder + 4 * out.word(p + 0x2C));
        for (u32 i = 0; i < n; i++)
            if (kFound + 0x40 * i == gone) { // the ones after it move up
                std::copy_n(ram.begin() + gone + 0x40, 0x40 * (n - i), ram.begin() + gone);
                break;
            }
        out.set(p + 0x44, n);
        out(0x212E48, {p + 0x28, n, 10});
        out(0x211128, {kOrder, u32(rows_of(out, p)), kFound, u32(s32(s8(ram[p + 0x5C])))});
        sort_replays(out, p);
    } else if (end == 2) {
        out.set(p + 0x1C, 0);
    } else {
        out(0x2111B8, {p});
        out(0x211990, {p});
        return;
    }
    out.go(0x13);
}

void replays_end(std::span<u8> ram, StepCall call, u32 p) {
    const Out out{ram, call};
    out.set(p + 0x24, 1);
    out.set(p + 0x18, 0), out.set(p + 0x1C, 0);
    if (out.word(p + 0x2C) == out.word(p + 0x28) - 1 && out.value(p + 0x44) > 0)
        out(0x212E38, {p + 0x28});
    out.go(6);
}

void replays_rows(std::span<u8> ram, StepCall call, u32 p, u32 layouts, u32 sp) {
    const Out out{ram, call};
    const bool ready = out.word(p + 0x18) != 0 && out.word(p + 0x1C) == 0;
    const u32 alpha = ready ? 0x80 : 0x40;
    F y = F(114.0f);
    u32 line = 0x5D + 10;
    for (s32 i = out.value(p + 0x4C); i < out.value(p + 0x50); i++, line += 0x1C, y = y - F(28.0f)) {
        if (i >= out.value(p + 0x28) - 1)
            continue;
        const bool picked = i == out.value(p + 0x2C);
        const u32 r = out.word(kOrder + 4 * u32(i)), colour = picked ? 0x10 : 7;
        if (layouts == 0) {
            const u32 kind = ram[r + 0x10];
            if (kind < 2)
                out(0x22BAF8, {kPrint, kind == 0 ? 0xDEu : 0xE6u, line, 6, colour, picked ? alpha : alpha / 2, kind == 0 ? 0x356BA0u : 0x356BA8u});
            out(0x22BAF8, {kPrintSpaced, 0x11E, line, 6, colour, alpha, out.word(kStages + 4 * ram[r + 0x12])});
            out(0x22BAF8, {kPrintSpaced, 0x1C0, line, 6, colour, alpha, out(0x211158, {r})});
        }
        for (u32 side = 0; side < 2; side++) { // the two names, small
            const u32 o = out(0x27E000, {out(0x1E2FF8, {ram[r + 0x13 + side]})});
            if (o == 0)
                continue;
            const u32 matrix = sp + 0x20, scale = sp + 0x60;
            for (u32 k = 0; k < 16; k += 4)
                out.set(scale + k, out.word(0x3128B0 + k));
            out(0x1D6A08, {matrix, o + 0x10, scale});
            out.set(matrix + 0x30, side == 0 ? 0xC2C40000 : 0xC2480000); // -98, -50
            out.set(matrix + 0x34, y.bits);
            out(0x236848, {o, o});
            out.colour(o, (picked ? 0x312890 : 0x312870) + (ready ? 0x10 : 0));
            out(0x2367E8, {o, matrix});
        }
    }
}

void replays_draw(std::span<u8> ram, StepCall call, u32 p, u32 layouts) {
    const Out out{ram, call};
    constexpr u32 kLast = 0x356BAC;
    const u32 ready = out.word(p + 0x18) != 0 && out.word(p + 0x1C) == 0;
    const bool live = ready != 0 && out.word(p + 0x20) != 0;
    const s32 rows = rows_of(out, p);
    const u32 at = out.word(p + 0x2C), alpha = live ? 0x80 : 0x40;
    out.shown_at(p + 0x14, 1), out.shown_at(p + 4, 1);
    out.colour(out.word(p + 0x14), kLit), out.colour(out.word(p + 4), kLit);
    for (u32 o : {0x1B34BD4u, 0x1B34BC4u, 0x1B34BCCu, 0x1B34BD0u})
        out.shown_at(o, 1);
    if (layouts == 0) {
        if (live && rows != 0 && ram[p + 0x5D] != 0) // the order chosen, over its column
            out(0x22BAF8, {0x3128D8, out.word(0x3128C0 + 4 * u32(s32(s8(ram[p + 0x5C])))), 0x4B, 6, 7, alpha});
        if (out.word(p + 0x20) != 0) {
            const u32 colour = rows == 0 ? 3 : live ? 7 : 10;
            const auto print = [&](u32 text, u32 x, u32 v) { out(0x22BAF8, {text, x, 0x17C, 6, colour, alpha, v}); };
            if (rows == 0) {
                out(0x22BAF8, {0x312920, 0xDC, 0x17C, 6, colour, alpha});
            } else {
                if (rows >= s32(at) + 1) {
                    print(0x3128E8, 0xDC, at + 1);
                    out(0x22BAF8, {0x3128F8, 0x103, 0x17C, 6, colour, alpha});
                }
                print(0x3128E8, 0x110, u32(rows));
                print(0x312908, 0x137, rows == 1 ? ' ' : 's');
            }
        }
    }
    if (out.word(p + 0x20) != 0 && rows != 0)
        out(0x211268, {p, layouts});
    for (u32 o : {out.word(p + 0x14), out.word(p + 4), out.word(0x1B34BC4), out.word(0x1B34BD4)})
        out.colour(o, kLit + 16 * ready);
    if (layouts == 0)
        return;
    const u32 now = out.word(p + 0x2C);
    const bool exit = now == out.word(p + 0x28) - 1;
    const u32 y = exit ? out.word(out.word(0x1B34BD0) + 0x44) : (F(100.0f) - F::raw(ee::from_int(out.value(p + 0x3C) * 0x1C))).bits;
    out(0x210740, {exit, live, ready, out.word(kLast) != now}, {y});
    out.set(kLast, out.word(p + 0x2C));
}

} // namespace t4r::fight
