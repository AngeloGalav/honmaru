#include "fight/move_list.h"

#include "base/ee_float.h"

namespace t4r::fight {

std::vector<TextClip> text_clips;

namespace {

constexpr u32 kWindows = 0x1CE5D20, kBox = 0x1CE5CD0, kNarrow = 0x1CE5C80; // the second box squeezes a long text
constexpr u32 kKind = 0x2A8BF8, kHeld = 0x356020, kEdges = 0x356028, kRepeats = 0x356030, kSides = 0x356038;
constexpr u32 kCursor = 0x2AE62C, kReading = 0x2AE638;

// A window's words.
enum : u32 {
    kTop = 0, kGoal = 4, kTops = 8, kStep = 0xC, kEnd = 0x10, kSteps = 0x14, kPick = 0x18, kRows = 0x1C, kSpeed = 0x20,
    kPlace = 0x28, kPlaces = 0x2C, kY = 0x30, kH = 0x34, kSide = 0x38, kWho = 0x3C, kFace = 0x40, kShown = 0x44
};

struct List {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    s32 half(u32 at) const { return s16(rd16(ram, at)); }
    void sound(u32 id) const { (*this)(0x2248A0, {id, 0, 0x100}); }
    bool recording() const { return rd32(ram, kKind) == 7 && (*this)(0x1AC2D8) == 2; } // practice shows what to record
};

s32 type_of(std::span<const u8> ram, u32 move) { return s16(rd16(ram, move + 0x32)); }

// Whether `to` lies ahead of `at`, the shorter way round when the count wraps.
bool ahead(s32 at, s32 to, s32 wrap) { return wrap < 1 ? at < to : (to - at + wrap) % wrap < wrap >> 1; }

s32 forward(s32 v, s32 wrap) { return wrap > 0 && v + 1 >= wrap ? 0 : v + 1; }
s32 back(s32 v, s32 wrap) { return wrap > 0 && v - 1 < 0 ? wrap - 1 : v - 1; }

// Steps a window towards the row it wants first.
void roll(const List& c, u32 w) {
    const auto get = [&](u32 at) { return s32(rd32(c.ram, w + at)); };
    const auto put = [&](u32 at, s32 v) { wr32(c.ram, w + at, u32(v)); };
    if (get(kStep) != get(kEnd)) {
        const s32 steps = get(kSteps);
        put(kStep, ahead(get(kStep), get(kEnd), steps) ? forward(get(kStep), steps) : back(get(kStep), steps));
        if (get(kStep) == get(kEnd)) {
            put(kEnd, 0), put(kStep, 0), put(kSteps, 0);
            if (ahead(get(kTop), get(kGoal), get(kTops)) && get(kTop) != get(kGoal))
                put(kTop, forward(get(kTop), get(kTops)));
        }
    }
    if (get(kTop) != get(kGoal) && get(kStep) == get(kEnd)) { // the next row
        if (ahead(get(kTop), get(kGoal), get(kTops))) {
            put(kStep, 0), put(kEnd, get(kSpeed));
        } else {
            put(kTop, back(get(kTop), get(kTops)));
            put(kStep, get(kSpeed)), put(kEnd, 0);
        }
        put(kSteps, 0);
    }
}

void clip(const List& c, u32 y, u32 h) {
    constexpr u32 kAll = 0x280;
    c(0x251300, {0, kAll, y, h});
    icon_register(c.ram, 0x41, u64(kAll) << 16 | u64(y) << 32 | u64(h) << 48);
}

// How far the rows of a window have moved: written at `sp`, and what a place becomes with it.
struct Shift {
    std::span<u8> ram;
    u32 sp;
    void at(const List& c, u32 w, u32 place) const {
        c(0x1D4ED8, {sp, place - 16, place}, {ee::div(ee::from_int(s32(rd32(ram, w + kStep))), ee::from_int(s32(rd32(ram, w + kSpeed))))});
    }
    u32 right(u32 v) const { return u32(ee::to_int(ee::add(v, rd32(ram, sp)))); }
    u32 down(u32 v) const { return u32(-ee::to_int(ee::add(v, rd32(ram, sp + 4)))); }
};

// Prints the rows of a window: a move's name and its command, or how often it hit.
void print_rows(const List& c, u32 w, u32 moves, s32 count, u32 sp) {
    const auto ram = c.ram;
    const auto get = [&](u32 at) { return s32(rd32(ram, w + at)); };
    const Shift by{ram, sp};
    u32 place = rd32(ram, w + kPlaces);
    u32 who = rd32(ram, w + kWho); // L2 or R2 held: how often each move hit
    if (who != 0 && (rd32(ram, kHeld + 4 * u32(c.half(who + 0x3C))) & 0xC) == 0)
        who = 0;
    const bool recording = c.recording();
    clip(c, rd32(ram, w + kY), rd32(ram, w + kH));
    if (count < 1) {
        by.at(c, w, place);
        wr32(ram, kBox, by.right(rd32(ram, kBox + 0x40)));
        wr32(ram, kBox + 4, by.down(rd32(ram, kBox + 0x44)));
        c(0x234710, {kBox, 0x3573D0, 6, 7});
    }
    s32 i = get(kTop);
    for (s32 n = count < 1 ? 0 : get(kRows); n > 0; n--, i++, place += 16) {
        by.at(c, w, place);
        if (i >= count)
            i = 0;
        const bool grey = recording && c(0x1AD340, {u32(i)}) == 0;
        const u32 move = rd32(ram, moves + 4 * u32(i));
        const s32 type = type_of(ram, move);
        if (const u32 name = rd32(ram, move + (type == 6 ? 0x10 : 4)); name != 0) {
            const bool wide = who == 0 && s32(rd32(ram, kBox + 8)) < s32(c(0x22C2B0, {6, name}));
            const u32 box = wide ? kNarrow : kBox;
            wr32(ram, box, by.right(rd32(ram, box + 0x40)));
            wr32(ram, box + 4, by.down(rd32(ram, box + 0x44)));
            c(0x234710, {box, name, 6, grey ? 11u : 7u});
        }
        u32 text = type == 6 ? 0 : rd32(ram, move + 0x10), font = 6;
        if (who != 0) {
            if (type == 5 || type == 8 || type == 9) {
                text = 0x329B58;
            } else {
                font = 7;
                if (type != 6) {
                    const s32 rate = s32(c(0x1AB1F0, {who, move}));
                    text = sp + 0x10;
                    c(0x2A2A00, {text, 0x329B68, u32(rate / 100), u32(rate % 100)});
                }
            }
        }
        if (text == 0)
            continue;
        const bool wide = who == 0 && s32(rd32(ram, kBox + 0x28)) < s32(c(0x22C2B0, {6, text}));
        const u32 box = wide ? kNarrow : kBox;
        wr32(ram, box + 0x20, by.right(rd32(ram, box + 0x48)));
        wr32(ram, box + 0x24, by.down(rd32(ram, box + 0x4C)));
        c(0x1DC638, {grey ? 3u : 1u});
        c(0x234710, {box + 0x20, text, font, grey ? 10u : 7u});
        c(0x1DC638, {1});
    }
    clip(c, 0, 0x1C0);
}

} // namespace

s32 move_list_moving(std::span<u8> ram, u32 fighter) {
    const u32 w = kWindows + 0x50 * u32(s32(s16(rd16(ram, fighter + 0x3C))));
    return s32((rd32(ram, w + kTop) - rd32(ram, w + kGoal)) * rd32(ram, w + kSpeed) + rd32(ram, w + kStep));
}

void clip_rows(std::span<u8> ram, u32 x, u32 w, u32 y, u32 h, StepCall call) {
    const List c{ram, call};
    const u32 next = c(0x251088, {2}), at = next & 0x1FFFFFFF; // the pointer is to the uncached mirror
    for (u32 k = 0; k < 16; k += 4)
        wr32(ram, at + k, rd32(ram, 0x32A140 + k));
    wr32(ram, at + 0x10, x | w << 16);
    wr32(ram, at + 0x14, y | h << 16);
    wr32(ram, at + 0x18, 0x41);
    wr32(ram, at + 0x1C, 0);
    c(0x2510A8, {next + 0x20, 2});
    text_clips.push_back({rd32(ram, 0x1CD07A0), int(y), int(y + h) + 1});
}

void icon_register(std::span<u8> ram, u64 reg, u64 value) {
    constexpr u32 kSets = 0x36B550;
    const u32 at = (rd32(ram, kSets + 0x220) - 0x210 - kSets) << 4;
    for (u32 s = 0; s < 5; s++)
        wr32(ram, kSets + 0x230 * s + 0x220, rd32(ram, kSets + 0x230 * s + 0x220) + 1);
    wr32(ram, at + 0x36C040, u32(value)), wr32(ram, at + 0x36C044, u32(value >> 32));
    wr32(ram, at + 0x36C048, u32(reg)), wr32(ram, at + 0x36C04C, u32(reg >> 32));
}

void icons_empty(std::span<u8> ram) {
    if (rd32(ram, 0x356268) == 0) // their pictures are not up
        return;
    for (u32 set = 0x36B550; set < 0x36B550 + 5 * 0x230; set += 0x230) {
        const u32 cells = rd32(ram, set + 0x204), used = rd32(ram, set + 0x220);
        if (s32(rd32(ram, set + 0x208) - cells) > 0) // each part's count
            for (u32 n = set + 0x210; n == set + 0x210 || n <= used; n++)
                ram[n] = 0;
        wr32(ram, set + 0x208, cells), wr32(ram, set + 0x220, set + 0x210);
    }
}

u32 move_list_gather(std::span<u8> ram, u32 fighter, u32 out, StepCall call) {
    const List c{ram, call};
    const u32 set = rd32(ram, fighter + 0x54), first = rd32(ram, set + 0x154);
    const bool recording = c.recording(), practice = rd32(ram, kKind) == 7;
    if (!recording && rd16(ram, fighter + 0x42) == 0x12)
        return 0;
    u32 n = 0;
    for (s32 i = 0; i < s32(rd32(ram, set + 0x158)); i++) {
        const u32 move = first + 0x38 * u32(i);
        bool in = false;
        switch (type_of(ram, move)) {
        case 0: case 5: case 6: in = true; break;
        case 1: in = c(0x1B7308, {fighter}) != 0; break;
        case 2: in = c(0x1B7390, {fighter}) != 0; break;
        case 8: in = practice; break;
        }
        if (in && (!recording || rd16(ram, move + 0x34) != 0))
            wr32(ram, out + 4 * n++, move);
    }
    for (u32 k = 0; practice && k < 3; k++) { // the ones the player recorded
        const u32 move = c(0x1AD470, {fighter, k});
        if (recording && c.half(move + 0x28) == -1)
            continue;
        wr32(ram, out + 4 * n, move);
        wr16(ram, move + 0x36, u16(n++));
    }
    return n;
}

void move_list_window(std::span<u8> ram, u32 fighter, u32 two, u32 moves, s32 picked, s32 count, u32 sp, StepCall call) {
    const List c{ram, call};
    const bool shown = c(0x231730) == 0;
    wr32(ram, 0x3573B0, shown);
    const bool none = c.half(fighter + 0x42) == 0x12 && count < 1; // the character whose moves change: dashes
    if (none)
        picked = 0, moves = 0x2D7190, count = 999;
    const u32 seat = u32(c.half(fighter + 0x3C)), w = kWindows + 0x50 * seat, edges = 0x1CE60B0;
    const auto get = [&](u32 at) { return s32(rd32(ram, w + at)); };
    const auto put = [&](u32 at, s32 v) { wr32(ram, w + at, u32(v)); };
    put(kShown, 1);
    const u32 above = two == 0 ? 0 : seat, under = two == 0 ? 2 : seat + 1;
    put(kRows, two == 0 ? 4 : 2);
    put(kY, s32(rd32(ram, edges + 4 * above)));
    put(kH, s32(rd32(ram, edges + 4 * under)) - 1);
    put(kPlace, two == 0 ? 0 : s32(2 * seat));
    put(kSide, two == 0 ? 0 : s32(seat));
    put(kWho, rd32(ram, fighter + 0x4C) == 0 && ram[fighter + 0x19D] == 0 ? s32(fighter) : 0);
    put(kFace, s32(c(0x1E2FF8, {u32(c.half(fighter + 0x48))})));

    // The row picked stays in the window, and the window goes where that needs.
    const s32 goal = get(kGoal), rows = get(kRows);
    s32 left = (get(kTop) - goal) * get(kSpeed) + get(kStep);
    left = left < 0 ? -left : left;
    if (get(kPick) < 0)
        put(kPick, 0);
    else if (get(kPick) >= rows)
        put(kPick, rows - 1);
    if (picked == 0)
        put(kPick, 0);
    else if (picked == count - 1)
        put(kPick, rows - 1);
    else if (picked > goal && picked < goal + rows - 1)
        put(kPick, picked - goal);
    s32 row = get(kPick);
    const s32 top = picked - row, over = top + rows - count;
    if (top < 0)
        row += top;
    if (over > 0)
        row += over;
    put(kPick, row);
    put(kGoal, picked - row);
    s32 far = picked - row - goal;
    far = far < 0 ? -far : far;
    if (left < 2)
        put(kSpeed, far > 1 ? 1 : 4);
    roll(c, w);
    put(kPlaces, 0x1CE6020 + 16 * get(kPlace));
    if (get(kTop) != get(kGoal) || get(kStep) != get(kEnd))
        put(kRows, get(kRows) + 1);

    if (shown)
        print_rows(c, w, moves, count, sp);

    // The page's own objects: the face, the name, and which move of how many.
    s32 number = none ? 0 : get(kTop) + get(kPick) + 1;
    const u32 list = rd32(ram, 0x3573A0);
    for (s32 k = 0; k < s32(rd32(ram, list + 0x28)); k++) {
        const u32 o = rd32(ram, list + 0x30 + 4 * u32(k)), id = rd32(ram, o + 0x54);
        if (id - 0x154 < 8 || id == 0xCA || id == 0xCB || id == 0x105)
            wr16(ram, o + 0x52, u16(two));
    }
    const u32 side = rd32(ram, w + kSide);
    if (c(0x201A88, {0x6C}) != 0 && c(0x2154F0, {0x6C}) == 0) {
        const u32 face = c(0x27E000, {rd32(ram, w + kFace)});
        c(0x236848, {c(0x2358F8, {list, side == 0 ? 0xC9u : 0xCBu}), face});
        const u32 name = c(0x27E048, {rd32(ram, w + kFace)});
        c(0x236848, {c(0x2358F8, {list, side == 0 ? 0x104u : 0x105u}), name});
    }
    const u32 digits = c(0x235930, {list, 0x15F});
    const auto write = [&](u32 id, s32 v) {
        u32 at = c(0x235930, {list, id});
        for (u32 k = 0; k < 3; k++, at += 4, v /= 10) {
            const u32 o = rd32(ram, at);
            wr16(ram, o + 0x52, 1);
            c(0x236848, {o, v % 10 == 0 ? o : rd32(ram, digits + 4 * u32(v % 10) - 4)});
        }
    };
    write(side * 10 + 0x14E, count);
    write(side * 10 + 0x14B, number);
    wr32(ram, 0x3573AC, 1);
    u32 help = 0xE2;
    if (two == 0 && rd32(ram, kKind) == 7) {
        if (c(0x1AC2D8) == 2) {
            help = c(0x1AD340, {u32(picked)}) == 0 ? 0xD9 : 0xDA;
        } else {
            const u32 move = rd32(ram, moves + 4 * u32(picked));
            const s32 type = type_of(ram, move);
            if (type != 6)
                help = type != 9 ? 0xDF : c.half(move + 0x28) == -1 ? 0xE1 : 0xE0;
        }
    }
    wr32(ram, 0x357AE8, help);
}

void move_list_frame(std::span<u8> ram, u32 fighter, u32 other, u32 sp, StepCall call) {
    const List c{ram, call};
    const bool shown = c(0x231730) == 0;
    const u32 seat = rd16(ram, fighter + 0x3E) & 1;
    const s32 n = s32(c(0x1AAFA0, {fighter, sp}));
    const u32 across = ram[fighter + 0x19D] == 0 && ram[other + 0x19D] == 0 ? 2 : 4;
    const bool practice = rd32(ram, kKind) == 7;
    u32 pad = seat;
    if (c.recording()) { // whoever plays
        u32 player = rd32(ram, 0x2A9420);
        if (ram[player + 0x19D] != 0)
            player = rd32(ram, 0x2A9424);
        pad = rd16(ram, player + 0x3E);
    }
    const u32 held = rd32(ram, kHeld + 4 * pad), pressed = rd32(ram, kEdges + 4 * pad);
    if (rd32(ram, kReading) != 0) {
        c(0x26FDC0, {1});
        if ((pressed & 0x10) != 0 && shown) {
            c.sound(8);
            wr32(ram, kReading, 0);
        }
        return;
    }
    c(0x22BAF8, {0x3560B8, 6, 7});
    s32 at = s32(rd32(ram, kCursor + 4 * seat));
    at = n != 0 ? at % n : at;
    const auto chosen = [&] { return rd32(ram, sp + 4 * u32(at)); };
    const auto still = [&] { return c(0x24A718, {fighter}) == 0; };
    const auto stop = [&] { // no demonstration, no recording
        if (c(0x1AD460) != 0 || c(0x1AD440) != 0) {
            c(0x1A9F38);
            c(0x1AD450, {0});
            c(0x19BE08, {0, 0});
        }
    };
    const auto mine = [&](s32 type) { return (type == 1 && c(0x1B7308, {fighter}) != 0) || (type == 2 && c(0x1B7390, {fighter}) != 0); };
    if (practice && n >= 1 && shown) {
        const bool idle = (held & 0xA000) == 0;
        if (c(0x1AC2D8) == 2) {
            if (c(0x1AC2D8) == 2 && (pressed & 0x40)) {
                bool added = false;
                if (still() && c(0x1AD340, {u32(at)}) == 0 && rd16(ram, chosen() + 0x34) != 0) {
                    const s32 type = type_of(ram, chosen());
                    if ((type == 0 || mine(type) || type == 4 || type == 5 || type == 8 ||
                         (type == 9 && c.half(chosen() + 0x28) != -1)) && idle) {
                        c.sound(0x10A9);
                        c(0x1AD318, {u32(at), chosen()});
                        added = true;
                    }
                }
                if (!added && still() && c(0x1AD340, {u32(at)}) != 0 && idle) {
                    c.sound(0x10A8);
                    c(0x1AD318, {u32(at), 0});
                }
            }
        } else {
            if ((pressed & 0x40) && still() && idle && c(0x1AA0E0) == 0) { // show it
                const s32 type = type_of(ram, chosen());
                if ((type == 0 || mine(type) || type == 5 || type == 8 || type == 9) && c.half(chosen() + 0x28) != -1 &&
                    (c(0x1AD440) != chosen() || c(0x1AD440) == 0)) {
                    c(0x1AD430, {chosen()});
                    if (type_of(ram, chosen()) == 9) {
                        c(0x1AD570);
                        c(0x1AD518, {u32(2 - (n - (at + 1)))});
                    }
                    stop();
                    c.sound(9);
                }
            }
            if (c(0x197A48) != 0 && c(0x1AD460) != 0 && c(0x1AD4B0) == 0) {
                c(0x19AC20);
                for (u32 p : {0x2A9420u, 0x2A9424u})
                    c(0x19A2E0, {rd32(ram, p), c(0x1AA398, {rd32(ram, p)})});
                c(0x1AD450, {0});
                c(0x19BE08, {0, 0});
                c(0x198DD0, {0x19});
                c(0x1A9050, {1});
                c(0x1AA0D0, {0});
            }
        }
        if ((pressed & 0x100) && still() && type_of(ram, chosen()) == 9 &&
            (c(0x1AD440) != chosen() || c(0x1AD440) == 0) && idle) { // record over it
            c(0x1AD430, {chosen()});
            c(0x1AD4C0, {1});
            c(0x1AD518, {u32(2 - (n - (at + 1)))});
            wr32(ram, 0x2AE640, 0);
            stop();
        } else if ((pressed & 0x10) && still() && type_of(ram, chosen()) == 9 && c(0x1AD440) == 0) {
            c.sound(8);
            wr32(ram, kReading, 1);
            c(0x26FDA0);
        }
    }
    if (c(0x1AD440) == 0 && c(0x1AD460) == 0 && shown) {
        at = s32(rd32(ram, kCursor + 4 * seat));
        const u32 moving = c(0x24A718, {fighter});
        if (n > 0) {
            const u32 repeats = rd32(ram, kRepeats + 4 * pad), sides = rd32(ram, kSides + 4 * pad);
            const bool up = moving < 2 && at > 0, down = moving + 1 < 2 && at < n - 1;
            s32 by = 0;
            if (held & 0x1000)
                by = (repeats & 0x1000) && up ? -1 : 0;
            else if (held & 0x4000)
                by = (repeats & 0x4000) && down ? 1 : 0;
            else if (held & 0x8000)
                by = (sides & 0x8000) && up ? -s32(across) : 0;
            else if (held & 0x2000)
                by = (sides & 0x2000) && down ? s32(across) : 0;
            if (by != 0) {
                at += by;
                c.sound(0xB);
            }
        }
        at = at < 0 ? 0 : at;
        at = n <= at ? n - 1 : at;
        wr32(ram, kCursor + 4 * seat, u32(at));
    }
    const bool one = c.recording() || ram[other + 0x19D] != 0;
    c(0x24BAA8, {fighter, !one, sp, u32(at), u32(n)});
    u32 leave = 0xF0, unless = 0;
    if (n >= 1 && rd32(ram, kKind) == 7) {
        const bool own = type_of(ram, chosen()) == 9;
        leave = own ? 0xA0 : 0xB0, unless = own ? 0x50 : 0x40;
    }
    const u32 now = rd32(ram, kEdges + 4 * pad);
    if ((now & leave) != 0 && (now & unless) == 0 && shown && c(0x1AD440) == 0) {
        c.sound(8);
        c(0x1A9008, {0, 0});
        c(0x26F4B0, {1});
        c(0x272990, {1});
    }
}

namespace {

constexpr u32 kCommands = kWindows + 0xA0, kLit = 0x1CE60C0; // the third window; from which row and byte to which row and byte is lit
constexpr u32 kOpen = 0x3573E8, kClose = 0x3573F0;           // the wide brackets

bool a_button(u32 code) { return code - 0x40 < 0x10 || code - 0x55 < 0xF; }

// Which part of the commands is being done: the buttons past `done` of them, to the one at `now`.
void find_lit(const List& c, u32 moves, s32 count, u32 now, u32 done) {
    const auto ram = c.ram;
    const auto keep = [&](u32 to, s32 row, u32 byte) { wr32(ram, kLit + to, u32(row)), wr32(ram, kLit + to + 4, byte); };
    keep(0, count, 0), keep(8, count, 0);
    const auto text = [&](s32 row) { return rd32(ram, rd32(ram, moves + 4 * u32(row)) + 0x10); };
    u32 at = text(0), line = at;
    s32 left = s32(now), before = s32(done), row = 0;
    bool aside = false;
    do {
        while (at == 0 || ram[at] == 0) {
            if (++row >= count)
                return;
            at = line = text(row);
        }
        const u32 ch = ram[at];
        if (c(0x1EC678, {ch}) == 0) {
            if (ch == '(')
                aside = true;
            else if (ch == ')')
                aside = false;
            at++;
            if (ch == '\n')
                line = at;
            continue;
        }
        if (!aside && ch == 0xF0 && a_button(ram[at + 1])) {
            if (before == 0)
                keep(0, row, at - line);
            if (left-- == 0)
                keep(8, row, at - line);
            before--;
        }
        const u32 pair = u32(ram[at + 1]) << 8 | ch;
        if (pair == rd16(ram, kOpen))
            aside = true;
        else if (pair == rd16(ram, kClose))
            aside = false;
        at += 2;
    } while (left >= 0);
}

// Prints a piece of a command: what stands between brackets in one colour, the rest in another.
void print_piece(const List& c, u32 from, u32 to, u32 plain, u32 inside) {
    const auto ram = c.ram;
    bool out = true;
    u32 end = to;
    const auto flush = [&](u32 style) {
        ram[end] = 0;
        c(0x1DC638, {style});
        c(0x22BAF8, {0x3573B8, to});
        end = to;
    };
    for (;;) {
        const u32 ch = ram[from++];
        if (c(0x1EC678, {ch}) != 0) {
            const u32 pair = u32(ram[from]) << 8 | ch;
            if (pair == rd16(ram, kOpen))
                flush(plain), out = false;
            else if (pair == rd16(ram, kClose))
                flush(inside), out = true;
            ram[end] = u8(ch), ram[end + 1] = ram[from++];
            end += 2;
            continue;
        }
        if (ch == 0)
            break;
        if (ch == '(')
            flush(plain), out = false;
        else if (ch == ')')
            flush(inside), out = true;
        ram[end++] = u8(ch);
    }
    flush(out ? plain : inside);
}

// Whether a line of a command has a button outside its brackets.
bool has_button(std::span<const u8> ram, u32 at) {
    bool aside = false;
    for (u32 ch = ram[at++]; ch != 0; ch = ram[at++]) {
        if (ch == '(' || ch == ')') {
            aside = ch == '(';
        } else if (ch == 0xF0) {
            if (a_button(ram[at++]) && !aside)
                return true;
        }
    }
    return false;
}

} // namespace

void command_window(std::span<u8> ram, u32 fighter, u32 moves, s32 count, u32 lit, u32 sp, StepCall call) {
    const List c{ram, call};
    constexpr u32 w = kCommands;
    const auto get = [&](u32 at) { return s32(rd32(ram, w + at)); };
    const auto put = [&](u32 at, s32 v) { wr32(ram, w + at, u32(v)); };
    wr32(ram, 0x3573B0, 1);
    s32 goal = 0;
    if (lit != 0) {
        find_lit(c, moves, count, ram[fighter + 0x273], ram[fighter + 0x276]);
        goal = s32(rd32(ram, kLit));
        if (goal >= count)
            goal = count - 1;
    }
    goal -= goal > 0; // the row before stays in sight
    put(kRows, count < 3 ? count : 2);
    put(0x24, s32(0x1CE5F10 + 0x80 * u32(c.half(fighter + 0x3C))));
    put(kShown, 1);
    if (goal == 0)
        put(kTop, get(kGoal)), put(kStep, 0), put(kEnd, 0), put(kSteps, 0);
    else
        roll(c, w);
    put(kSpeed, 4);
    const u32 first = 0x1CE60A0 - 16 * u32(get(kRows));
    if (get(kTop) != goal || get(kStep) != get(kEnd))
        put(kRows, get(kRows) + 1);
    put(kGoal, goal);
    put(kPlaces, s32(first));
    if (lit == 0) {
        print_rows(c, w, moves, count, sp);
        return;
    }
    clip(c, rd32(ram, w + kY), rd32(ram, w + kH));
    const Shift by{ram, sp};
    const u32 page = sp + 0x70, lines_at = sp + 0x60, piece = page + 0xA88, part = page + 0x988;
    s32 i = get(kTop);
    u32 place = first;
    for (s32 n = count > 0 ? get(kRows) : 0; n > 0; n--, i++, place += 16) {
        by.at(c, w, place);
        if (i >= count)
            i = 0;
        const s32 from_row = s32(rd32(ram, kLit)), to_row = s32(rd32(ram, kLit + 8));
        s32 from = 0, to = 0; // the bytes of the row that are lit; -1 for up to its end
        if (i < from_row) {
            from = to = -1;
        } else if (i <= to_row) {
            from = i == from_row ? s32(rd32(ram, kLit + 4)) : 0;
            to = i == to_row ? s32(rd32(ram, kLit + 12)) : -1;
        }
        const u32 move = rd32(ram, moves + 4 * u32(i));
        if (const u32 name = rd32(ram, move + 4); name != 0) {
            const u32 box = s32(rd32(ram, kBox + 8)) < s32(c(0x22C2B0, {6, name})) ? kNarrow : kBox;
            wr32(ram, box, by.right(rd32(ram, box + 0x40)));
            wr32(ram, box + 4, by.down(rd32(ram, box + 0x44)));
            c(0x234710, {box, name, 6, 7});
        }
        const u32 text = rd32(ram, move + 0x10);
        if (text == 0)
            continue;
        const u32 box = s32(rd32(ram, kBox + 0x28)) < s32(c(0x22C2B0, {6, text})) ? kNarrow : kBox;
        wr32(ram, box + 0x20, by.right(rd32(ram, box + 0x48)));
        wr32(ram, box + 0x24, by.down(rd32(ram, box + 0x4C)));
        wr32(ram, lines_at, page + 8);
        c(0x234CA8, {page, text, box + 0x20, 6, lines_at});
        c(0x22BAF8, {0x3573C0, 6, 7});
        const auto length = [&](u32 at) { return s32(c(0x22B330, {at})); };
        for (u32 line = page + 8, left = rd32(ram, page); s32(left) > 0; left--, line += 0x98) {
            c(0x22BAF8, {0x3573C8, rd32(ram, line), rd32(ram, line + 4)});
            u32 at = line + 0x18;
            // Before the lit part, the lit part; false once the line has ended.
            const auto piece_of = [&](s32 bytes, u32 plain) {
                if (bytes <= 0)
                    return true;
                c(0x22B258, {part, at, u32(bytes)});
                ram[part + u32(bytes)] = 0;
                print_piece(c, part, piece, plain, 2);
                const s32 done = length(part);
                at += u32(done);
                return bytes - done < 1;
            };
            if (has_button(ram, at)) {
                const s32 all = length(at) + 1, before = from < 0 ? all : from, now = to >= 0 ? to - from : from < 0 ? all : all - from;
                if (!piece_of(before, 1) || !piece_of(now, 0))
                    continue;
            }
            print_piece(c, at, piece, 3, 2);
        }
        c(0x1DC638, {1});
    }
    clip(c, 0, 0x1C0);
}

} // namespace t4r::fight

