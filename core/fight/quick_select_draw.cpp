// The drawing of the quick character select (J8.5), ported from docs/specs/quick_select.md §4.

#include <algorithm>
#include <initializer_list>

#include "base/ee_float.h"
#include "fight/quick_select.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kGame = 0x2A8BF8, kStride = 0x68, kColors = 0x32DB90, kCells = 0x1E374F0;
constexpr u32 kOne = 0x3F800000, kHalf = 0x3F000000;
constexpr u32 kNamePhase = 0x357C94, kCursorPhase = 0x357C98, kHelpPhase = 0x357C9C;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    u32 node(u32 list, u32 id) const { return (*this)(0x27FBC0, {list, id}); }
    void show(u32 list, u32 id) const { (*this)(0x27FC10, {list, id}); }
    void look(u32 node, u32 like) const { (*this)(0x236848, {node, like}); }
    void color(u32 node, u32 at) const { (*this)(0x2368E8, {node, at}); }
    void draw(u32 node) const { (*this)(0x236EB8, {node}); }
    void draw(u32 node, F fade) const {
        wr32(ram, node + 0x5C, fade.bits);
        draw(node);
    }
    bool records() const { return (*this)(0x1978A0) == 13; } // the mode this screen shares its draw with
    bool open(u32 character, u32 costume) const { return (*this)(0x1E2DA0, {(*this)(0x1E2F50, {character, costume})}) != 0; }
};

s32 word(ByteSpan ram, u32 a) { return s32(rd32(ram, a)); }
F real(ByteSpan ram, u32 a) { return F::raw(rd32(ram, a)); }
F lit(u32 bits) { return F::raw(bits); }
F num(s32 v) { return ee::int_to_f(v); }
// A wave from 0 to 1.
F wave(const Out& out, u32 routine, u32 phase) { return (F::raw(out(routine, {}, {phase})) + lit(kOne)) * lit(kHalf); }
constexpr u32 kSin = 0x297B30, kCos = 0x297988;

s32 row_of(s32 cell) { return (cell >= 0 ? cell : cell + 3) >> 2; }

} // namespace

bool quick_unlocked(std::span<u8> ram, StepCall call, u32 character, u32 k) {
    if (character - 21 < 2)
        return true;
    u32 row = 0x312AC0;
    for (; ram[row] != 22; row += 0x34)
        if (u32(s32(s8(ram[row]))) == character)
            break;
    if (ram[row] == 22)
        return false;
    const u32 part = row + 4 + 12 * k;
    switch (ram[part + 1]) {
    case 0: return Out{ram, call}(0x1E2DA0, {u32(s32(s8(ram[part])))}) != 0;
    case 1: return Out{ram, call}(0x1EC520, {rd32(ram, part + 8)}) != 0;
    case 2: case 3: case 5: return true;
    default: return false;
    }
}

bool quick_all_unlocked(std::span<u8> ram, StepCall call, u32 character) {
    character = character == 19 ? 7 : character == 20 ? 8 : character;
    for (u32 k = 0; k < 4; k++)
        if (Out{ram, call}(0x20F988, {character, k}) == 0)
            return false;
    return true;
}

void quick_draw_grid(std::span<u8> ram, StepCall call, u32 list, u32 sp) {
    const Out out{ram, call};
    const u32 one = out(0x1E4FD8), two = one + kStride;
    const auto at = [&](u32 p, u32 cell) { return rd32(ram, p) == cell; };
    const auto state = [&](u32 p) { return ram[p + 0x20]; };
    for (u32 id = 100; id < 120; id++)
        out.show(list, id);
    for (u32 cell = 0; cell < 20; cell++) {
        const u32 look = kCells + 12 * cell; // 0 dark, 1 plain, 2 under a cursor, 3 just opened
        const u32 who = rd16(ram, out(0x1E30B8, {cell}));
        u32 picture = 0x80, mark = 0;
        if (who < 21) {
            picture = out(0x27DFD0, {out(0x1E2FC0, {who})});
            if (picture == 0x97)
                picture = 0x7C;
            if (!out.open(who, 0)) {
                mark = 0x96;
            } else if (who == 15) {
                const bool other = out.open(15, 2);
                picture = 0x7C;
                if (!other)
                    mark = 0x97;
            }
        }
        const u32 node = out.node(list, picture);
        out.look(node, mark != 0 ? out.node(list, mark) : node);
        const auto under = [&] {
            if (picture != 0x80)
                wr32(ram, look, 2);
        };
        if (out.records()) {
            if (out(0x20FAF8) == 0) {
                wr32(ram, look, 0);
            } else {
                wr32(ram, look, out(0x20FA60, {who}) != 0);
                if (at(one, cell) && state(one) == 3)
                    under();
            }
        } else if (rd32(ram, look) != 3) {
            if (out(0x1F22B0, {cell}) != 0) {
                wr32(ram, look, 3);
                wr32(ram, look + 4, 60);
                wr32(ram, look + 8, 0);
            } else {
                wr32(ram, look, 1);
                if (rd32(ram, kGame) != 4 || picture == 0x80) {
                    const auto on = [&](u32 p) { return at(p, cell) && (state(p) == 3 || state(p) == 10); };
                    if (on(one) || on(two))
                        under();
                } else { // a team's member may be taken already: dark for that team
                    const auto on = [&](u32 p) { return at(p, cell) && state(p) == 2; };
                    const auto taken = [&](u32 p) { return out(0x27E4B8, {p, who}) != 0; };
                    for (u32 k = 0; k < 2; k++) {
                        const u32 p = k == 0 ? one : two, rival = k == 0 ? two : one;
                        if (!on(p))
                            continue;
                        if (!taken(p)) {
                            wr32(ram, look, 2);
                            continue;
                        }
                        wr32(ram, look, 0);
                        if (on(rival) && !taken(rival))
                            wr32(ram, look, 2);
                    }
                }
            }
        }
        if (rd32(ram, look) == 3) {
            const F light = wave(out, kCos, rd32(ram, look + 8)) * lit(kHalf) + lit(kHalf);
            for (u32 k = 0; k < 3; k++)
                wr32(ram, sp + 4 * k, light.bits);
            wr32(ram, sp + 12, kHalf);
            out.color(node, sp);
            wr32(ram, look + 8, (real(ram, look + 8) + real(ram, 0x355F80)).bits);
            const s32 left = word(ram, look + 4) - 1;
            wr32(ram, look + 4, u32(left));
            if (left < 1)
                wr32(ram, look, 1);
        } else {
            out.color(node, kColors + 16 * rd32(ram, look));
        }
        out.draw(node);
    }
}

void quick_draw_players(std::span<u8> ram, StepCall call, u32 base, u32 players) {
    const Out out{ram, call};
    const bool records = out.records();
    wr32(ram, kNamePhase, (real(ram, kNamePhase) + real(ram, 0x355F84)).bits);
    u32 color = kColors + 0x10;
    if (records) {
        if (rd32(ram, players + 8) == 22)
            return;
        if (out(0x20FAF8) == 0)
            color = kColors;
    }
    const auto list = [&] { return rd32(ram, base + 0x14); };
    for (u32 k = 0; k < (records ? 1u : 2u); k++) {
        const u32 p = players + kStride * k, state = ram[p + 0x20], mode = rd32(ram, kGame);
        const bool second = k != 0 || records;
        u32 picture = 0, name = 0, person = 0;
        bool named = true, frame = false, face = false;
        if (records && rd32(ram, p + 8) == 21) {
            picture = 0x80, name = ~0u, named = false;
        } else {
            const u32 who = rd16(ram, out(0x1E30B8, {rd32(ram, p)}));
            person = out(0x1E2FC0, {who == 21 ? rd32(ram, p + 8) : who});
        }
        const auto pictures = [&] {
            picture = out(0x27DFD0, {person});
            name = out(0x27DFE8, {person});
            frame = face = true;
        };
        const auto twin = [&] { // Jin's and his other self's share a cell
            if (picture == 0x97 && out.open(15, 2))
                picture = 0x7C, name = 0x112;
        };
        const auto wearing = [&](u32 file) {
            person = out(0x1E2FF8, {file});
            pictures();
        };
        switch (state) {
        case 1: frame = true; break;
        case 2:
            picture = out(0x27DFD0, {person});
            if (out(0x27E4B8, {p, rd32(ram, p + 8)}) != 0)
                color = kColors; // and stays for the second player
            name = out(0x27DFE8, {person});
            frame = face = true;
            twin();
            break;
        case 3:
            if (!records || rd32(ram, p + 8) != 21)
                pictures();
            frame = face = true;
            twin();
            break;
        case 10: pictures(); twin(); break;
        case 4: case 5: case 6: case 7: case 8: case 14: case 15: wearing(rd32(ram, p + 0x10)); break;
        case 11: // the one of the last fight
            if (ram[kGame + 0xE] == 1)
                wearing(u32(s32(s16(rd16(ram, rd32(ram, 0x2A9420 + 4 * k) + 0x48)))));
            break;
        case 13:
            wearing(rd32(ram, p + 0x10));
            if (!records && mode == 4)
                named = false;
            else if (!records && (mode == 5 || mode == 6 || mode == 9))
                named = frame = face = false;
            break;
        default: break;
        }
        const bool team = mode == 4 && !records;
        if (frame && team) {
            for (s32 m = 0; m < word(ram, p + 0x34); m++) {
                const u32 node = out.node(list(), (k == 0 ? 0xD3 : 0xDD) + u32(m));
                const bool next = ram[p + 0x20] == 2 && m == word(ram, p + 0x38);
                out.draw(node, next ? wave(out, kSin, rd32(ram, kNamePhase)) + lit(kOne) : lit(kOne));
            }
        } else if (frame) {
            out.show(list(), second ? 0xCA : 0xC8);
        }
        if (!face)
            continue;
        if (team) {
            for (s32 m = 0; m < word(ram, p + 0x34); m++) {
                const u32 node = out.node(list(), (k == 0 ? 0xE7 : 0xF1) + u32(m));
                const s32 member = word(ram, p + 0x40 + 4 * u32(m));
                if (member < 0 && ram[p + 0x20] != 13)
                    continue;
                out.look(node, out.node(list(), member < 0 ? 0x96 : out(0x27DFD0, {out(0x1E2FF8, {u32(member)})})));
                out.draw(node);
            }
        } else {
            const u32 node = out.node(list(), second ? 0xCB : 0xC9);
            out.look(node, out.node(list(), picture));
            out.color(node, color);
            out.draw(node);
        }
        if (named) {
            const u32 node = out.node(list(), second ? 0x105 : 0x104);
            out.look(node, name == 0x10E ? node : out.node(list(), name));
            out.color(node, color);
            out.draw(node);
        }
    }
}

void quick_draw_cursors(std::span<u8> ram, StepCall call, u32 list, u32 sp) {
    const Out out{ram, call};
    const u32 players = out(0x1E4FD8);
    const bool records = out.records();
    if (records && word(ram, players + 8) < 0)
        return;
    for (u32 k = 0; k < (records ? 1u : 2u); k++) {
        if (k == 0)
            wr32(ram, kCursorPhase, (real(ram, kCursorPhase) + real(ram, 0x355F88)).bits);
        const u32 angle = 0x2E3550 + 16 * k, p = players + kStride * k;
        wr32(ram, angle + 8, out(0x24F148, {}, {(real(ram, angle + 8) + real(ram, 0x355F8C)).bits}));
        const u32 state = ram[p + 0x20];
        if (state != 2 && state != 3 && state != 10)
            continue;
        const u32 node = out.node(list, state == 10 ? 0xA4 : k == 0 ? 0xA0 : 0xA2);
        const s32 cell = word(ram, p), row = row_of(cell);
        const F x = num(cell - 4 * row) * lit(0x42600000) + lit(0xC2A80000), down = num(row) * lit(0x42640000); // 56 and 57 apart
        wr32(ram, node + 0x44, (lit(0x42D40000) - down).bits);
        wr32(ram, node + 0x40, x.bits);
        out(0x1D59D8, {sp});
        out(0x1D5A20, {sp, sp, angle});
        for (u32 b = 0; b < 16; b += 4)
            wr32(ram, sp + 0x30 + b, rd32(ram, node + 0x40 + b));
        out(0x1D5990, {node + 0x10, sp});
        for (u32 b = 0; b < 64; b += 4) // a square of 80
            wr32(ram, sp + 0x40 + b, rd32(ram, 0x32DA50 + b));
        for (s32 c = 0; c < word(ram, node + 0x60); c++) { // its corners go in and out
            u32 corner = rd32(ram, node + 0x68);
            for (s32 n = c; n > 0; n--)
                corner += rd32(ram, corner + 4) * 16 + 0x30;
            const F in = wave(out, kSin, rd32(ram, kCursorPhase)) * lit(0x41000000);
            const u32 at = sp + 0x40 + 16 * u32(c);
            for (u32 b : {0u, 4u}) {
                const F v = real(ram, at + b);
                wr32(ram, at + b, (v + (v < F() ? in : -in)).bits);
            }
            for (u32 b = 0; b < 16; b += 4)
                wr32(ram, corner + 0x10 + b, rd32(ram, at + b));
        }
        out.draw(node);
        if (records)
            continue;
        const u32 whose = out.node(list, state == 10 ? 0xA5 : k == 0 ? 0xA1 : 0xA3);
        wr32(ram, whose + 0x40, x.bits);
        wr32(ram, whose + 0x44, (lit(k == 0 ? 0x43060000 : 0x429A0000) - down).bits);
        wr32(ram, whose + 0x48, 0xC3780000);
        out.draw(whose);
    }
}

void quick_draw_help(std::span<u8> ram, StepCall call, u32 base, u32 players) {
    const Out out{ram, call};
    const auto list = [&] { return rd32(ram, base + 0x14); };
    const F light = wave(out, kSin, rd32(ram, kHelpPhase));
    wr32(ram, kHelpPhase, (real(ram, kHelpPhase) + real(ram, 0x355F90)).bits);
    for (u32 k = 0; k < 2; k++) {
        const u32 p = players + kStride * k;
        const auto line = [&](u32 id) { return out.node(list(), id + (k != 0 ? 20 : 0)); }; // the second player's are 20 further
        const auto says = [&](u32 node, u32 like, F fade) {
            out.look(node, out.node(list(), like));
            out.draw(node, fade);
        };
        switch (ram[p + 0x20]) {
        case 1: { // how many
            u32 node = out.node(list(), k != 0 ? 0x4BA : 0x4B0);
            const s32 many = word(ram, p + 0x34);
            out.look(node, many == 8 ? node : out.node(list(), u32(many) + 0x4F6));
            out.draw(node, light);
            node = line(0x12C);
            says(node, 0x4B1, light);
            if (many >= 2)
                out.draw(out.node(list(), k != 0 ? 0x4BC : 0x4B2), light);
            node = line(0x12D);
            says(node, 0x4B3, light);
            break;
        }
        case 2: {
            u32 node = line(0x12C);
            const u32 who = rd16(ram, out(0x1E30B8, {rd32(ram, p)}));
            if (who != 21 && out(0x27E4B8, {p, who}) != 0) { // taken
                says(node, 0x131, lit(kOne));
                break;
            }
            for (u32 id : {0x12Cu, 0x12Du}) {
                if (id != 0x12C)
                    node = line(id);
                out.look(node, node);
                out.draw(node, light);
            }
            break;
        }
        case 3:
        case 10: {
            const u32 node = line(0x12C);
            out.look(node, node);
            out.draw(node, light);
            out.draw(line(0x12D), light);
            break;
        }
        case 4: says(line(0x12C), 0x130, light); break;
        case 5: case 6: case 7: case 8: says(line(0x12C), 0x12E, light); break;
        case 14: says(line(0x12C), 0x12F, lit(kOne)); break;
        default: break;
        }
    }
}

void quick_draw_stage(std::span<u8> ram, StepCall call, u32 base, u32 players) {
    const Out out{ram, call};
    const u32 shown = out(0x1E5220);
    if (shown == 0)
        return;
    const u32 side = out(0x1E5200);
    bool random = false;
    s32 stage;
    if (shown == 2) {
        stage = s32(out(0x197A98));
    } else {
        const u32 stages = out(0x1E51C0);
        const s32 last = s32(out(0x1E51A0)) - 1;
        s32 at = std::min(std::max(s32(out(0x1E50D0)), 0), last);
        random = at >= last;
        if (random)
            at = s32(out(0x1E51E0));
        stage = word(ram, stages + 4 * u32(at));
    }
    stage = std::clamp(stage, 0, 16);
    const u32 picture = out(0x1E50F0);
    const auto list = [&] { return rd32(ram, base + 0x14); };
    const u32 first = side != 0 ? 0x1A4 : 0x190;
    out.show(list(), first);
    out.show(list(), first + 1);
    if (ram[players + kStride * side + 0x20] != 14)
        out.show(list(), first + 2);
    u32 node = out.node(list(), first + 3);
    out.look(node, stage == 0 ? node : out.node(list(), rd32(ram, 0x32DBD0 + 4 * u32(stage))));
    out.draw(node);
    if (random || s32(out(0x1E9EE8, {u32(stage)})) < 2)
        return;
    node = out.node(list(), first + 4);
    out.look(node, picture == 0 ? node : out.node(list(), picture + 0x1CD));
    out.draw(node);
}

void quick_draw_number(std::span<u8> ram, StepCall call, u32 list, s32 value, u32 first, u32 digits, bool lead, s32 many) {
    const Out out{ram, call};
    s32 rest = value;
    for (s32 k = 0;; k++) {
        const s32 digit = rest % 10;
        const u32 node = out.node(list, first + u32(k));
        if (digit != 0) {
            out.look(node, out.node(list, digits + u32(digit)));
            out.draw(node);
        } else if (!lead || k == 0 || value >= word(ram, 0x32DC20 + 4 * u32(k + 1))) {
            out.look(node, node);
            out.draw(node);
        }
        rest /= 10;
        if (lead ? rest < 1 : k + 1 >= many)
            return;
    }
}

void quick_draw_handicap(std::span<u8> ram, StepCall call, u32 players) {
    const Out out{ram, call};
    const u32 base = out(0x27FBB0);
    const auto list = [&] { return rd32(ram, base + 0x14); };
    for (u32 k = 0; k < 2; k++) {
        const u32 p = players + kStride * k, state = ram[p + 0x20], to = k != 0 ? 20 : 0;
        if ((state < 4 || state > 8) && state != 14)
            continue;
        out.show(list(), 0x3E8 + to);
        out.show(list(), 0x3EA + to);
        const u32 bar = out.node(list(), 0x3E9 + to), first = rd32(ram, bar + 0x68);
        const u32 end = first + rd32(ram, first + 4) * 16 + 0x30; // its right side: 136 pixels are 150
        const s32 part = word(ram, p + 0x60);
        wr32(ram, end + 0x10, (lit(0x42880000) - (lit(0x43160000) - num(part)) * lit(0x43080000) / lit(0x43160000)).bits);
        wr32(ram, end + 0x14, 0x40E00000);
        wr32(ram, end + 0x18, 0);
        wr32(ram, end + 0x1C, kOne);
        wr32(ram, end + 0x30, u32(0x880 - (150 - part) * 0x880 / 150));
        for (u32 b = 0x34; b < 0x40; b += 4)
            wr32(ram, end + b, 0);
        out.draw(bar);
        out(0x27FC98, {list(), rd32(ram, p + 0x60), 0x3EB + to, 0x424, 1, 3});
        out.show(list(), 0x3EE + to);
    }
    const auto wins = [&](u32 at) { return u32(rd16(ram, at) % 100); };
    out(0x27FC98, {list(), wins(kGame + 0x44), 0x410, 0x42E, 0, 2});
    out(0x27FC98, {list(), wins(kGame + 0x48), 0x412, 0x42E, 0, 2});
    out.show(list(), 0x414);
    out(0x27FC98, {list(), wins(kGame + 0x4C), 0x415, 0x424, 0, 2});
}

void quick_draw_team_size(std::span<u8> ram, StepCall call, u32 base, u32 players, u32 sp) {
    const Out out{ram, call};
    const auto list = [&] { return rd32(ram, base + 0x14); };
    for (u32 b = 0; b < 32; b += 4)
        wr32(ram, sp + b, rd32(ram, 0x32D9F0 + b));
    for (u32 k = 0; k < 2; k++) {
        const u32 p = players + kStride * k, to = k != 0 ? 20 : 0;
        if (ram[p + 0x20] != 1)
            continue;
        for (u32 id : {0x4ECu, 0x4EDu, 0x4EEu})
            out.show(list(), id + to);
        const s32 many = word(ram, p + 0x34);
        for (s32 n = 0; n < 8; n++) {
            const u32 node = out.node(list(), 0x4F7 + to + u32(n));
            out.color(node, n == many - 1 ? sp : sp + 0x10);
            out.draw(node);
        }
    }
}

void quick_select_draw(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 base = out(0x27FBB0);
    const bool records = out.records();
    u32 show_players = 1, show_cursors = 1;
    if (records) {
        show_players = out(0x20FAE8);
        show_cursors = out(0x20FAF0);
    }
    const u32 players = out(0x1E4FD8), sel = out(0x1E4FE8);
    const bool ready = records || (out(0x201A88, {0x6C}) != 0 && out(0x2154F0, {0x6C}) == 0);
    if (rd32(ram, base + 0xC) != 0 || !ready)
        return;
    const auto list = [&] { return rd32(ram, base + 0x14); };
    const u32 view = out(0x248160), proj = out(0x248170);
    out(0x235610, {view, proj});
    if (!records) {
        out(0x24CC60, {}, {kOne});
        const u32 title = out.node(list(), 5);
        if (rd32(ram, kGame) == 5)
            out.look(title, out.node(list(), 9));
        out(0x24CDE8, {title, 0}, {kOne});
        out(0x1F21B8);
    }
    out(0x27E520, {list()});
    if (show_players != 0)
        out(0x27E900, {base, players, sel});
    if (show_cursors != 0)
        out(0x27EFC0, {list()});
    if (records)
        return;
    out(0x27F3F8, {base, players, sel});
    out(0x27F788, {base, players, sel});
    if (rd32(ram, kGame) == 3)
        out(0x27E0C8, {players, sel});
    if (rd32(ram, kGame) == 4)
        out(0x27E340, {base, players, sel});
    out(0x1F22A8);
}

} // namespace t4r::fight
