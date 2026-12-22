// Tekken Force's ends (J8.7): a stage cleared, and the names after the last one. From docs/specs/tekken_force.md §6.

#include <initializer_list>

#include "base/ee_float.h"
#include "fight/force_draw.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kForce = 0x357468, kFighters = 0x2A9420, kStage = 0x2A8C28;
constexpr u32 kStep = 0x2DDF20, kTime = 0x2DDF24, kCode = 0x2DDF28, kLeft = 0x2DDF38, kCount = 0x2DDF54, kScores = 0x2DDF70, kShowCode = 0x2DDF80, kWorth = 0x2DDF88;
constexpr u32 kSeconds = 0x356064, kFull = 0x43000000, kStart = 0x800;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

s32 word(ByteSpan ram, u32 at) { return s32(rd32(ram, at)); }

} // namespace

u32 force_rank(ByteSpan ram, u32 score) {
    for (u32 i = 0; i < 20; i++)
        if (rd32(ram, 0x36ED30 + 12 * i) < score)
            return i + 1;
    return 0;
}

void force_code(std::span<u8> ram, StepCall call, u32 to, u32 who, u32 score) {
    const Out out{ram, call};
    const auto field = [&](u32 v, u32 at, u32 count) { out(0x1FF2E0, {to, v, at, count}); };
    const u32 zero = out(0x20BC40), id = out(0x20BB50, {who});
    field(2, 5, 2);
    field(2, 0x17, 2);
    field(id, 7, 5);
    field(zero, 0xC, 1);
    const u32 noise = out(0x20BC48, {5});
    field(noise, 0, 5);
    field(noise, 0x23, 5);
    field(score >> 15 & 31, 0xD, 5);
    field(score >> 10 & 31, 0x12, 5);
    field(score >> 5 & 31, 0x19, 5);
    field(score & 31, 0x1E, 5);
    field(score >> 15 & 31, 0x28, 5);
    field(score & 7, 0x2D, 3);
}

void force_all_away(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    u32 at = rd32(ram, rd32(ram, kForce) + 0x1B0), who = out(0x1B9E08, {0});
    for (s32 n = s32(out(0x1B9DF8)); n > 0; n--, who += 0xF20) {
        ram[who + 0x19B] = 0;
        wr32(ram, who + 0x6BC, 0);
        wr16(ram, who + 0x27E, 60);
    }
    while (at != 0) {
        const u32 next = rd32(ram, at + 0xC);
        out(0x25CB48, {at});
        at = next;
    }
    wr32(ram, rd32(ram, kForce) + 0x1B4, 0);
    ram[rd32(ram, rd32(ram, kForce) + 0x1754) + 0x19B] = 0;
}

namespace {

// The page of force_clear: each line comes with its step. Returns the score's place in the records, 0 for none.
s32 clear_page(std::span<u8> ram, const Out& out, u32 blk, u32 sp) {
    const auto print = [&](std::initializer_list<u32> a) { out(0x22BAF8, a); };
    const auto step = [&] { return word(ram, kStep); };
    const auto during = [&](s32 from, s32 to) { return step() >= from && step() <= to; };
    const auto worth = [&](u32 i) { return rd32(ram, kCount + 4 * i) * rd32(ram, kWorth + 4 * i); };
    const auto shine = [&] { return u32((word(ram, kTime) >> 1) % 8); };
    print({0x357548, 1});
    const s32 leave = step() == 15 ? word(ram, kTime) * 24 : 0; // the lines go to both sides
    if (during(3, 15))
        for (u32 k : {1u, 0u})
            print({0x32AB80, k ? 1u : 7u, u32(0x70 + 2 * s32(k) - leave), 0x60 + 2 * k, rd32(ram, kStage) + 1});
    if (during(4, 15))
        print({0x32AB98, u32(leave + 0xA8), 0x80, worth(0)});
    if (during(5, 15))
        print({0x32ABB0, u32(leave + 0xA8), 0x98, worth(1)});
    s32 y = 0x98, way = -1;
    if (during(6, 15)) { // what was taken, each with its item
        const u32 m = sp, size = sp + 0x40;
        y = 0xB4;
        way = 1;
        for (u32 k = 0; k < 3; k++)
            wr32(ram, size + 4 * k, rd32(ram, 0x355F10 + 4 * k));
        wr32(ram, size + 12, 0x3F800000);
        if (step() == 15) {
            const F thirty = F::raw(0x41F00000);
            out(0x1D4DD8, {size, size}, {((thirty - F::raw(ee::from_int(word(ram, kTime)))) / thirty).bits});
        }
        for (s32 i = 0; i < 5 && i <= step() - 6; i++) {
            if (i == 4) { // only if there was one
                if (rd16(ram, blk + 0x1DCE) == 0) {
                    y += 0x1C;
                    way = -way;
                    break;
                }
                if (out(0x197A98) == 14)
                    out(0x1D4DB8, {size, size}, {rd32(ram, 0x355F1C)});
            }
            out(0x1D59D8, {m});
            way = -way;
            out(0x1D69C8, {m, m, size});
            wr32(ram, m + 0x30, 0xC2D40000);
            wr32(ram, m + 0x34, ee::add(ee::mul(ee::from_int(i), 0x42280000), 0xC2580000));
            wr32(ram, m + 0x38, 0x44480000);
            wr32(ram, m + 0x3C, 0x3F800000);
            out(0x2518F8, {m, out(0x216640, {0}), m});
            out(0x23F4A8, {u32(i), m});
            print({0x32ABC8, u32(0x10A - leave), u32(y), rd32(ram, kCount + 4 * u32(i + 2)), worth(u32(i + 2))});
            y += 0x1C;
        }
    }
    if (during(11, 15)) {
        u32 total = 0;
        for (u32 i = 0; i < 7; i++)
            total += worth(i);
        print({0x32ABD8, u32(leave * way + 0xEE), u32(y), total});
    }
    if (step() > 11 && rd32(ram, kStage) < 3)
        print({0x32ABE8, shine(), 0xB4, u32(y + 0x20)});
    if (step() > 15) {
        print({0x32AC08, 3, 0x72, 0x62});
        print({0x32AC08, 7, 0x70, 0x60});
    }
    y = 0x88;
    for (s32 i = 0; i < 4 && i <= step() - 17; i++, y += 0x28) // each stage's own points
        print({0x32AC20, 0xB6, u32(y), u32(i + 1), rd32(ram, kScores + 4 * u32(i)) - (i != 0 ? rd32(ram, kScores + 4 * u32(i - 1)) : 0)});
    if (step() <= 20)
        return 0;
    for (u32 k : {1u, 0u})
        print({0x32AC38, k ? 1u : 7u, 0xE0 + 2 * k, u32(y) + 2 * k, rd32(ram, blk + 0x1780)});
    const s32 rank = s32(out(0x1EA728, {rd32(ram, blk + 0x1780)}));
    if (rank > 0) {
        if (rd32(ram, kShowCode) != 0) {
            out(0x248998, {kCode, 1, 1, u32(y + 0x2A)});
            out(0x248998, {kCode, 4, ~0u, u32(y + 0x28)});
        } else if (rank == 1)
            print({0x32AC50, 1, shine(), 0x142, u32(y + 0x28)});
        else
            print({0x32AC68, 1, shine(), 0x16C, u32(y + 0x28)});
    }
    return rank;
}

} // namespace

void force_clear(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    const u32 blk = out(0x25C020), score = blk + 0x1780;
    const auto pad = [&](u32 words) { return rd32(ram, words + u32(4 * s16(rd16(ram, out(0x25C068) + 0x3C)))); };
    const u32 held = pad(0x356020), pressed = pad(0x356028);
    const s32 step = word(ram, kStep);
    if (step == 0 || step == 25)
        return;
    const s32 rank = clear_page(ram, out, blk, sp);

    const auto go = [&](s32 to, s32 time = 0) {
        wr32(ram, kStep, u32(to));
        wr32(ram, kTime, u32(time));
    };
    const auto wait = [&](s32 last) { // counts one; true when that was the last
        const s32 t = word(ram, kTime);
        wr32(ram, kTime, u32(t + 1));
        return t >= last;
    };
    const auto down = [&] {
        const s32 t = word(ram, kTime) - 1;
        wr32(ram, kTime, u32(t));
        return t <= 0;
    };
    const auto sound = [&](u32 id) { out(0x2248A0, {id, 0, 0x100}); };
    // One unit of bonus i goes to the score; false when there is none left.
    const auto pay = [&](u32 i) {
        const s32 left = word(ram, kLeft + 4 * i);
        if (left <= 0)
            return false;
        if ((left & 1) != 0)
            sound(0x10B7);
        wr32(ram, kLeft + 4 * i, rd32(ram, kLeft + 4 * i) - 1);
        wr32(ram, kCount + 4 * i, rd32(ram, kCount + 4 * i) + 1);
        wr32(ram, score, rd32(ram, score) + rd32(ram, kWorth + 4 * i));
        return true;
    };
    const auto keep = [&] { wr32(ram, kScores + 4 * rd32(ram, kStage), rd32(ram, score)); };
    const bool start = (pressed & kStart) != 0;
    switch (step) {
    case 1:
        if (wait(65))
            go(2, 20);
        out(0x2623B8, {}, {rd32(ram, 0x355F20)});
        break;
    case 2: // the panel comes down
        out(0x2623B8, {}, {ee::mul(ee::from_int(word(ram, kTime)), 0x40A00000)});
        if (down())
            go(3);
        break;
    case 3:
        if (wait(31))
            go(4);
        if (start)
            wr32(ram, kStep, 14);
        break;
    case 4:
        if (pay(0)) {
            const s32 seconds = word(ram, kSeconds) - 60;
            wr32(ram, kSeconds, u32(seconds < 0 ? 0 : seconds));
        } else if (wait(11))
            go(5);
        if (start)
            wr32(ram, kStep, 14);
        break;
    case 5:
        if (pay(1)) {
            const s32 life = s32(out(0x261A28)) - word(ram, rd32(ram, blk + 0x7A8) + 0x6C0) / 100;
            out(0x261A38, {u32(life < 0 ? 0 : life)});
        } else {
            out(0x261A38, {0});
            if (wait(11))
                go(6);
        }
        if (start)
            wr32(ram, kStep, 14);
        break;
    case 6:
    case 7:
    case 8:
    case 9:
    case 10:
        if (!pay(u32(step - 4)) && wait(11))
            go(step + 1);
        if (start)
            wr32(ram, kStep, 14);
        break;
    case 11:
        if (wait(11))
            go(12);
        if (start)
            wr32(ram, kStep, 14);
        break;
    case 12:
        if (!wait(301) && !start)
            break;
        if (rd32(ram, kStage) < 3) {
            go(13, 10);
            out(0x250C78, {13, 0, 0, 0});
            out(0x222F80, {~0u, 10, 0});
        } else
            go(15);
        break;
    case 13:
        if (down()) {
            keep();
            go(25);
        }
        break;
    case 14: // start: all of it at once
        for (u32 i = 0; i < 7; i++) {
            wr32(ram, score, rd32(ram, score) + rd32(ram, kLeft + 4 * i) * rd32(ram, kWorth + 4 * i));
            wr32(ram, kCount + 4 * i, rd32(ram, kCount + 4 * i) + rd32(ram, kLeft + 4 * i));
        }
        wr32(ram, kSeconds, 0);
        out(0x261A38, {0});
        go(12);
        break;
    case 15:
        if (!wait(30))
            break;
        sound(9);
        keep();
        out(0x20C018, {sp + 0x50, u32(s16(rd16(ram, rd32(ram, blk + 0x7A8) + 0x42))), rd32(ram, score)});
        out(0x20BCD0, {sp + 0x50, kCode});
        go(16);
        break;
    case 16:
    case 17:
    case 18:
    case 19:
    case 20:
        if (wait(31)) {
            sound(9);
            go(step + 1);
        }
        if (start)
            wr32(ram, kStep, 23);
        break;
    case 21: { // four buttons together show the code
        constexpr u32 kFour = 0x3090;
        const s32 shown = word(ram, kShowCode);
        if (held == kFour && (pressed & kFour) != 0) {
            if (shown == 1) {
                wr32(ram, kShowCode, 0);
                wr32(ram, kTime, 0);
            } else if (shown == 0 && out(0x197B18) == 1 && rank > 0)
                wr32(ram, kShowCode, 1);
        }
        if (rd32(ram, kShowCode) == 0)
            wr32(ram, kTime, rd32(ram, kTime) + 1);
        if (word(ram, kTime) <= 1800 && !start)
            break;
        go(22, 30);
        out(0x250C78, {0x21, 0, 0, 0});
        out(0x222F80, {~0u, 30, 0});
        break;
    }
    case 22:
        if (down()) {
            go(24, 30);
            out(0x25CED8);
        }
        break;
    case 23: go(21); break;
    case 24:
        out(0x250D40, {0, 0, 0}, {kFull});
        if (down())
            go(25);
        break;
    default: break;
    }
}

// ---------------------------------------------------------------------------------------------------------- the names

void force_dark_draw(std::span<u8> ram, StepCall call, u32 alpha, u32 sp) {
    const Out out{ram, call};
    for (u32 k : {0u, 4u, 8u})
        wr32(ram, sp + k, 0);
    wr32(ram, sp + 12, alpha);
    const u32 to = out(0x251088, {2}); // an uncached address
    constexpr u32 kFrom[6] = {0x32A150, 0x32A160, 0x32A170, 0, 0x32A180, 0x32A190};
    for (u32 i = 0; i < 6; i++)
        for (u32 k = 0; k < 16; k += 4)
            wr32(ram, (to & 0x1FFFFFF) + 0x10 * i + k, rd32(ram, (kFrom[i] ? kFrom[i] : sp) + k));
    out(0x2510A8, {to + 0x60, 2});
}

void force_dark(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kDark = 0x2D8790;
    if (rd32(ram, kDark) != 1)
        return;
    out(0x2515D8, {u32(ee::to_int(rd32(ram, kDark + 4)))});
    if (out(0x1A8F70) == 0) {
        F alpha = F::raw(rd32(ram, kDark + 4)) + F::raw(rd32(ram, kDark + 8));
        if (alpha <= F::raw(0))
            alpha = F::raw(0);
        if (F::raw(kFull) <= alpha)
            alpha = F::raw(kFull);
        wr32(ram, kDark + 4, alpha.bits);
        wr32(ram, kDark + 12, rd32(ram, kDark + 12) + 1);
    }
    if (word(ram, kDark + 16) <= word(ram, kDark + 12))
        wr32(ram, kDark, 0);
}

void force_dark_hold(std::span<u8> ram, u32 alpha, u32 r, u32 g, u32 b) {
    F a = F::raw(alpha);
    if (a < F::raw(0))
        a = F::raw(0);
    if (F::raw(kFull) < a)
        a = F::raw(kFull);
    wr32(ram, 0x2D8790, 1);
    wr32(ram, 0x2D8794, a.bits);
    wr32(ram, 0x2D8798, 0);
    wr32(ram, 0x2D879C, 0);
    wr32(ram, 0x2D87A0, 1);
    ram[0x2D87A4] = u8(r);
    ram[0x2D87A5] = u8(g);
    ram[0x2D87A6] = u8(b);
}

void force_dark_out(std::span<u8> ram, s32 frames, u32 r, u32 g, u32 b) {
    if (frames <= 0)
        return;
    wr32(ram, 0x2D8790, 1);
    wr32(ram, 0x2D8794, kFull);
    wr32(ram, 0x2D8798, ee::neg(ee::div(kFull, ee::from_int(frames))));
    wr32(ram, 0x2D879C, 0);
    wr32(ram, 0x2D87A0, u32(frames));
    ram[0x2D87A4] = u8(r);
    ram[0x2D87A5] = u8(g);
    ram[0x2D87A6] = u8(b);
}

void force_names_words(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const auto line = [&](u32 text, u32 print, u32 y) { out(0x22BAF8, {print, 6, u32((640 - s32(out(0x22C2B0, {6, text}))) / 2), y, 7}); };
    line(0x32A9B0, 0x32A9E0, 0xBE);
    line(0x32AA18, 0x32AA30, 0xD2);
}

s32 force_names_x(std::span<u8> ram, StepCall call, u32 kind, u32 text, u32 font) {
    const auto wide = [&] { return s32(Out{ram, call}(0x22C2B0, {font, text})); };
    switch (kind) {
    case 0: return 0x30;
    case 1: return 0x40;
    case 2: return 0x130;
    case 3: return 0x260 - wide();
    case 4: return (0x280 - wide()) / 2;
    default: return 0;
    }
}

void force_names(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kState = 0x1D83E28, kWait = kState + 4, kList = kState + 8, kEnemy = kState + 12, kPart = kState + 16, kOf = kState + 20, kInStage = kState + 24,
                  kLine = kState + 28, kGap = 0x357520;
    const u32 who = ram[0x2A8C21];
    const bool start = (rd32(ram, 0x356028 + 4 * who) & kStart) != 0;
    if (out(0x2632B0) != 0) {
        out(0x2516C0);
        out(0x264EC0);
    }
    const auto hold = [&] { out(0x251848, {0, 0, 0}, {kFull}); };
    const auto down = [&](u32 to, u32 time) {
        const s32 t = word(ram, kWait) - 1;
        wr32(ram, kWait, u32(t));
        if (t >= 0)
            return false;
        wr32(ram, kState, to);
        wr32(ram, kWait, time);
        return true;
    };
    const auto leave = [&] {
        wr32(ram, kState, 8);
        wr32(ram, kWait, 60);
        out(0x250C78, {0x3F, 0, 0, 0});
        out(0x222F80, {~0u, 60, 0});
    };
    const auto line = [&](u32 kind, u32 text, u32 gap, u32 colour = 7) { out(0x265048, {text, out(0x263408, {kind, text, 6}), 0x1D8, 6, colour, gap}); };
    const auto either = [&](u32 at, u32 none) { const u32 text = rd32(ram, at); return text != 0 ? text : none; };
    const auto put = [&](u32 at, u32 v) { wr32(ram, at, v); };

    switch (rd32(ram, kState)) {
    case 1:
        hold();
        if (word(ram, kWait) - 1 < 0)
            out(0x250CD8, {0x3D, 0, 0, 0});
        down(2, 60);
        break;
    case 2:
        hold();
        out(0x263378);
        down(3, 180);
        break;
    case 3:
        hold();
        out(0x263378);
        if (down(4, 60))
            out(0x250C78, {0x3E, 0, 0, 0});
        break;
    case 4:
        hold();
        out(0x263378);
        down(5, 55);
        break;
    case 5:
        hold();
        if (down(6, 0))
            out(0x251780, {900, 0, 0, 0});
        break;
    case 6: {
        const u32 at = rd32(ram, kLine);
        const s32 kind = s16(rd16(ram, at));
        if (kind == 6) {
            out(0x2650F0);
            put(kState, 7);
            put(kWait, 0);
            break;
        }
        if (kind == 5) { // here come the names
            put(kList, 1);
            put(kLine, at + 12);
            break;
        }
        if (out(0x264BB0) != 0) {
            const u32 results = rd32(ram, 0x3574F8), blank = rd32(ram, 0x357530), nobody = rd32(ram, 0x35752C);
            const u32 of = rd32(ram, kOf), enemy = rd32(ram, kEnemy);
            const auto beaten = [&] { return word(ram, results + 0x8564 + 4 * of); };
            const auto next_stage = [&](u32 gap) {
                put(kPart, 3);
                put(kOf, of + 1);
                if (s32(of + 1) > 3) {
                    put(kPart, 6);
                    line(0, kGap, 0x120);
                } else if (gap != 0)
                    line(0, kGap, gap);
            };
            if (rd32(ram, kList) == 0) {
                const u32 text = rd32(ram, at + 4);
                line(u32(kind), text, u32(s32(s16(rd16(ram, at + 10)))), u32(s32(s16(rd16(ram, at + 8)))));
                put(kLine, rd32(ram, kLine) + 12);
            } else
                switch (rd32(ram, kPart)) {
                case 0:
                    line(4, rd32(ram, 0x2DDCC0 + 4 * of), 0x20);
                    put(kPart, 1);
                    break;
                case 1:
                    line(4, either(results + 0x8434 + 12 * of, blank), 0x18);
                    put(kPart, 2);
                    break;
                case 2:
                    line(4, either(results + 0x8430 + 12 * of, nobody), 0x50);
                    put(kOf, of + 1);
                    if (s32(of + 1) < 4)
                        put(kPart, 0);
                    else {
                        put(kOf, 0);
                        put(kPart, 3);
                    }
                    break;
                case 3:
                    line(4, rd32(ram, 0x2DDCC0 + 4 * of), 0x20);
                    put(kPart, 4);
                    break;
                case 4:
                    if (s32(enemy) < beaten()) {
                        line(0, either(results + 0x7354 + 12 * enemy, 0x357538), 0x14);
                        put(kPart, 5);
                    } else {
                        line(0, blank, 0x20);
                        next_stage(0);
                    }
                    break;
                case 5: {
                    line(1, either(results + 0x7350 + 12 * enemy, nobody), 0x14);
                    put(kEnemy, enemy + 1);
                    const u32 n = rd32(ram, kInStage) + 1;
                    put(kInStage, n);
                    if (n != 0 && s32(n) % 10 == 0)
                        line(0, kGap, 0x30);
                    if (s32(enemy + 1) < beaten())
                        put(kPart, 4);
                    else {
                        put(kInStage, 0);
                        next_stage(0x40);
                    }
                    break;
                }
                case 6:
                    line(4, 0x32AA80, 0x22);
                    put(kPart, 7);
                    break;
                case 7:
                    line(4, out(0x1E2EB0, {u32(s32(s16(rd16(ram, rd32(ram, kFighters + 4 * who) + 0x48))))}), 0x22);
                    put(kList, 0);
                    break;
                default: break;
                }
        }
        if (start)
            leave();
        break;
    }
    case 7: {
        const s32 t = word(ram, kWait);
        put(kWait, u32(t + 1));
        if (t > 7200 || start)
            leave();
        break;
    }
    case 8: {
        const s32 t = word(ram, kWait) - 1;
        put(kWait, u32(t));
        if (t <= 0) {
            put(kState, 9);
            put(kWait, 0);
        }
        break;
    }
    default: break;
    }
}

u32 force_last_enemy(ByteSpan ram) { return rd32(ram, rd32(ram, kForce) + 0x1754); }

namespace {

constexpr u32 kNames = 0x3574F8, kEntries = 0x7350, kBosses = 0x8430, kBossText = 0x8460, kFree = 0x8560, kEnds = 0x8564;

} // namespace

void force_boss_keep(std::span<u8> ram, StepCall call, u32 name, u32 title, u32 kind) {
    const Out out{ram, call};
    const u32 stage = rd32(ram, kStage), names = rd32(ram, kNames), entry = names + kBosses + 12 * stage, own = names + kBossText + 64 * stage;
    const bool has = title != 0 && ram[kind + 0x30] != 0;
    if (has)
        out(0x22B1C0, {own, rd32(ram, title + 4)});
    wr32(ram, entry, has ? own : 0);
    wr32(ram, entry + 4, name);
}

void force_names_keep(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 boss = out(0x25C0B0), name = out(0x1E2EB0, {u32(s32(s16(rd16(ram, boss + 0x48))))});
    out(0x262F50, {name, rd32(ram, boss + 0x144), rd32(ram, boss + 0xC0)});
    const u32 stage = rd32(ram, kStage), names = rd32(ram, kNames), ends = names + kEnds;
    if (stage >= 3)
        return;
    // A text goes to the free place, which grows up to the entries; one that doesn't fit is dropped.
    const auto keep = [&](u32 at, u32 from) {
        const u32 size = out(0x22B330, {rd32(ram, at)}) + 1, to = rd32(ram, names + kFree);
        const bool fits = to + size < names + kEntries;
        if (fits) {
            out(0x22B1C0, {to, from});
            wr32(ram, names + kFree, to + size);
        }
        wr32(ram, at, fits ? to : 0);
    };
    for (s32 i = stage == 0 ? 0 : word(ram, ends + 4 * stage - 4); i < word(ram, ends + 4 * stage); i++) {
        const u32 entry = names + kEntries + 12 * u32(i), second = rd32(ram, entry + 4);
        keep(entry + 4, second != 0 ? second : 0x357520);
        if (const u32 first = rd32(ram, entry); first != 0)
            keep(entry, first);
    }
}

void force_clear_begin(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 force = out(0x25C020);
    out(0x263098);
    const u32 player = rd32(ram, force + 0x7A8);
    const s32 whole = word(ram, player + 0x6C0);
    wr32(ram, kLeft, u32(word(ram, kSeconds) / 60));
    wr32(ram, kStep, 1);
    wr32(ram, kTime, 0);
    if (whole != 0)
        wr32(ram, kLeft + 4, u32(s32(rd32(ram, player + 0x6BC) * 100) / whole));
    for (u32 k = 0; k < 5; k++) // the items taken
        wr32(ram, kLeft + 8 + 4 * k, u32(s32(s16(rd16(ram, force + 0x1DC6 + 2 * k)))));
    for (u32 k = 0; k < 7; k++)
        wr32(ram, kCount + 4 * k, 0);
    out(0x261A38, {rd32(ram, player + 0x6BC)});
    out(0x24CA18);
    out(0x21E890, {0x2CA540, 12, player, player, 0, 0});
}

void force_names_begin(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    wr32(ram, 0x1D83E28, 1);
    wr32(ram, 0x1D83E2C, 0);
    out(0x25CED8);
    out(0x25FE80);
    out(0x222EF0, {18});
}

void force_names_cast(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 force = rd32(ram, kForce);
    // Puts a fighter at a place {x, ?, z, s16 angle at +0xE}; `k` = its five numbers for the angle.
    const auto place = [&](u32 f, u32 at, u32 k, u32 faces) {
        wr32(ram, f + 4, 0);
        for (u32 to : {0u, 0x14u})
            wr32(ram, f + to, rd32(ram, at));
        for (u32 to : {8u, 0x1Cu})
            wr32(ram, f + to, rd32(ram, at + 8));
        const u16 turn = rd16(ram, at + 0xE);
        wr16(ram, f + 0xE, turn);
        wr16(ram, f + 0x7E, turn);
        const F n = F::raw(ee::from_int(s32(s16(turn)))), half = F::raw(rd32(ram, k));
        F angle = (n + n) * half / F::raw(rd32(ram, k + 4));
        if (half < angle)
            angle = angle - F::raw(rd32(ram, k + 8));
        else if (angle < F::raw(rd32(ram, k + 12)))
            angle = angle + F::raw(rd32(ram, k + 16));
        wr32(ram, f + 0x20, angle.bits);
        wr32(ram, f + 0xE00, rd32(ram, f));
        wr32(ram, f + 0xE08, rd32(ram, f + 8));
        const u32 other = out(0x1BB590) == 21 ? out(0x1B9E08, {0}) : rd32(ram, kFighters + (ram[rd32(ram, kFighters) + 0x19D] == faces ? 0 : 4));
        out(0x19A248, {f, other, f + 0xE00, rd32(ram, f + 0x54)});
    };
    wr32(ram, 0x1D83C04, 0x2DC430);
    if (const u32 boss = rd32(ram, force + 0x1754); boss != 0) {
        ram[boss + 0x19B] = 1;
        wr32(ram, force + 0x1758, 1);
        place(boss, 0x2DC430, 0x355EA8, 0);
        out(0x182430, {boss});
        out(0x1833D0, {boss});
        out(0x182B08, {boss});
        wr32(ram, boss + 0x144, 0);
        wr16(ram, force + 0x174E, 0);
    }
    wr32(ram, 0x1D83C4C, 0x2DC420);
    if (const u32 player = rd32(ram, force + 0x7A8); player != 0)
        place(player, 0x2DC420, 0x355EBC, 1);
    for (u32 i = 0; i < 6; i++) { // six soldiers behind
        const u32 one = 0x1D83C90 + 0x44 * i;
        wr32(ram, one + 4, 0x2DC440 + 16 * i);
        wr16(ram, one + 8, 0);
        const F luck = F::raw(out(0x1D4520));
        wr16(ram, one + 0xC, luck < F::raw(rd32(ram, 0x355ED0)) ? 3 : 4);
        wr16(ram, one + 0x10, 100);
        for (u32 k : {0xEu, 0x12u, 0x14u, 0x1Au, 0x1Cu})
            wr16(ram, one + k, 0);
        wr16(ram, one + 0x16, u16(s32(out(0x2A2538)) % 5));
        wr16(ram, one + 0x18, 7);
        if (rd32(ram, force + 0x1AC) == 0)
            continue;
        const u32 node = out(0x25CBD0, {rd32(ram, force + 0x1AC)}), who = rd32(ram, node + 4);
        wr32(ram, node, one + 4);
        wr32(ram, who + 0x144, 0);
        wr32(ram, who + 0x6BC, 0);
        ram[who + 0x19B] = 0;
        wr16(ram, who + 0x27E, 60);
        out(0x25E7A8, {node, rd32(ram, force + 0x1754)});
    }
    for (u32 at : {0x7A8u, 0x1754u}) { // the computer's sides are the ones in the picture
        const u32 f = rd32(ram, force + at);
        ram[f + 0x19B] = ram[f + 0x19D] == 0;
    }
}

} // namespace t4r::fight
