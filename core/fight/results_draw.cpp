// The drawing of the results pages (J8.5), ported from docs/specs/results_screen.md §5.

#include <algorithm>
#include <initializer_list>

#include "base/ee_float.h"
#include "fight/results_screen.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kGame = 0x2A8BF8, kPack = 0x1E3410C, kReady = 0x1E34111;
constexpr u32 kTeam = 0x1D83E58, kNodes = 0x1D83E90; // the team page's nodes, by place in the list at 0x32CA80
constexpr u32 kOne = 0x3F800000;
constexpr s32 kRow = 0x48;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    u32 node(u32 id) const { return (*this)(0x2358F8, {rd32(ram, kPack), id}); }
    u32 team(s32 k) const { return rd32(ram, kNodes + 4 * u32(k)); }
    // A node's own matrix moved by x and y, at `m`.
    void moved(u32 m, u32 node, F x, F y) const {
        (*this)(0x1D5990, {m, node + 0x10});
        wr32(ram, m + 0x30, (F::raw(rd32(ram, m + 0x30)) + x).bits);
        wr32(ram, m + 0x34, (F::raw(rd32(ram, m + 0x34)) + y).bits);
    }
    void lowered(u32 m, u32 node, F y) const {
        (*this)(0x1D5990, {m, node + 0x10});
        wr32(ram, m + 0x34, (F::raw(rd32(ram, m + 0x34)) + y).bits);
    }
};

s32 word(ByteSpan ram, u32 a) { return s32(rd32(ram, a)); }
F num(s32 v) { return ee::int_to_f(v); }
bool in_window(s32 y) { return u32(y + kRow - 1) < 0x120; }
s32 other(s32 v) { return std::min(v, 0x54); } // "random" and what is past it share a picture

} // namespace

void results_draw(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    switch (rd32(ram, kGame)) {
    case 4: out(0x266988); break;
    case 5: out(0x26C758); break;
    case 6: out(0x26D1F0); break;
    default: break;
    }
}

// The nodes shown, a screen lower than the file has them.
static void draw_shown(const Out& out, u32 sp) {
    const std::span<u8> ram = out.ram;
    for (u32 k = 0; k < rd32(ram, rd32(ram, kPack) + 0x28); k++) {
        const u32 at = rd32(ram, kPack) + 0x30 + 4 * k;
        out.lowered(sp, rd32(ram, at), F::raw(0x43E00000));
        if (rd16(ram, rd32(ram, at) + 0x52) == 1)
            out(0x2367E8, {rd32(ram, at), sp});
    }
    wr8(ram, kReady, 0);
}

static bool draw_back(const Out& out) {
    if (out(0x201A88, {0x6C}) == 0 || out.ram[kReady] != 1)
        return false;
    for (u32 part : {0x24CB90u, 0x24CC60u, 0x24CCD0u})
        out(part, {}, {kOne});
    return true;
}

void time_results_draw(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    if (draw_back(out))
        draw_shown(out, sp);
}

void survival_results_draw(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    const u32 pad = ram[kGame + 0x29], person = out(0x1E2FF8, {out(0x1E5070, {pad})});
    const u32 character = out(0x1E2FA0, {out(0x1E5070, {pad})});
    if (!draw_back(out))
        return;
    const bool twin = person == 0xB || person == 0x16 || person == 0x17; // those go by the character
    const u32 picture = out(0x27E000, {twin ? out(0x1E2FC0, {character}) : person});
    out(0x236848, {out.node(0xC81), picture});
    out(0x26C8F0, {rd32(ram, kGame + 0x50)});
    out(0x1D5990, {sp + 0x40, out.node(0x7EE) + 0x10});
    out(0x1D5990, {sp, out.node(0x7DA) + 0x10});
    draw_shown(out, sp);
}

void survival_wins(std::span<u8> ram, StepCall call, u32 wins) {
    const Out out{ram, call};
    if (out(0x201A88, {0x6C}) == 0)
        return;
    const u32 v = std::min(wins, 999u), digit[3] = {v % 100 % 10, v % 100 / 10, v / 100};
    for (u32 k = 0; k < 3; k++) {
        const u32 from = out.node(rd32(ram, 0x310528 + 4 * digit[k]));
        out(0x236848, {out.node(0x7FD + k), from});
    }
    const auto show = [&](u32 id, bool on) { wr16(ram, out.node(id) + 0x52, on); };
    for (u32 id : {0x7FDu, 0x7FEu, 0x7FFu})
        show(id, true);
    show(0x7FC, false);
    show(0x7FF, digit[2] != 0);
    show(0x7FE, digit[2] != 0 || digit[1] != 0);
    struct Place {
        u32 id, x;
    };
    for (const Place p : {Place{0x7F8, 0x43390000}, Place{0x7F9, 0x434A0000}, Place{0x7FA, 0x435A0000}, Place{0x7FB, 0x436F0000},
                          Place{0x7FD, 0x430E0000}, Place{0x7FE, 0x42F00000}, Place{0x7FF, 0x42C40000}})
        wr32(ram, out.node(p.id) + 0x40, p.x);
}

void team_results_draw(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    if (rd32(ram, kTeam) == 0)
        return;
    const auto camera = [&] { out(0x235610, {sp, out(0x248170)}); };
    out(0x1D5990, {sp, out(0x248160)});
    camera();
    out(0x24CCD0, {}, {kOne});
    out(0x24CC60, {}, {kOne});
    wr32(ram, sp + 0x34, (F::raw(rd32(ram, sp + 0x34)) - F::raw(0x43E00000)).bits); // the page is a screen lower
    camera();
    out(0x236EB8, {out.team(0)});
    out(0x266620, {kGame + 0x69, rd32(ram, kTeam + 0x14), 0});
    out(0x266620, {kGame + 0x76, rd32(ram, kTeam + 0x18), 1});
    out(0x2667B0);
    out(0x2661A8, {kGame + 0x69, rd32(ram, kTeam + 0xC)});
}

void team_node(std::span<u8> ram, StepCall call, u32 node, u32 matrix, u32 color) {
    const Out out{ram, call};
    out(0x2368E8, {node, 0x32CB50 + 0x10 * color});
    out(0x2367E8, {node, matrix});
    out(0x2368E8, {node, 0x32CB50});
}

void team_members(std::span<u8> ram, StepCall call, u32 team, s32 beaten, u32 second) {
    const Out out{ram, call};
    const s32 side = second != 0 ? 0x1A : 0;
    for (s32 k = 0; k < 8; k++) {
        const u32 who = u32(other(ram[team + u32(k)]));
        if (k >= ram[team + 12])
            continue;
        const u32 frame = out.team(side + k + 0x2D), face = out.team(side + k + 0x36), over = out.team(side + k + 0x3F);
        const bool out_of_it = k < beaten;
        out(0x265BF8, {frame, frame + 0x10, out_of_it ? 4u : 0u});
        out(0x265C58, {face, who, face + 0x10, out_of_it ? 3u : 0u});
        out(0x265BF8, {over, over + 0x10, out_of_it ? 2u : k == beaten ? 1u : 0u});
    }
}

void team_scores(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const auto two = [&](u32 at, s32 digits, s32 ones, u32 color) {
        out(0x265BF8, {out.team(word(ram, at) % 10 + digits), out.team(ones) + 0x10, color});
        out(0x265BF8, {out.team(word(ram, at) / 10 + digits), out.team(ones + 1) + 0x10, color});
    };
    two(kTeam + 0x1C, 0x23, 1, 7);
    two(kTeam + 0x20, 0x23, 3, 8);
    out(0x265BF8, {out.team(5), out.team(5) + 0x10, 9});
    two(kTeam + 0x10, 0x19, 6, 9);
}

void team_rows(std::span<u8> ram, StepCall call, u32 teams, s32 now, u32 sp) {
    const Out out{ram, call};
    out(0x248180, {0, 0x27F, 0x58, 0x127});
    const s32 many = ram[kGame + 0x68], rows = std::min(now + 1, many);
    s32 mine = 0, yours = 0;                  // who fights, by team
    u32 mine_before = 0, yours_before = 0;    // the row above's results
    for (s32 row = 0; row < rows; row++) {
        const u32 who[2] = {u32(other(ram[teams + u32(mine)])), u32(other(ram[teams + 13 + u32(yours)]))};
        u32 left = 0, right = 0; // 1 won, 2 lost, 3 both out
        switch (rd16(ram, kGame + 0x48 + 2 * u32(row))) {
        case 1: left = 1, right = 2, yours++; break;
        case 2: left = 2, right = 1, mine++; break;
        case 3: left = right = 3, mine++, yours++; break;
        default: break;
        }
        s32 apart = 0;
        if (row == now) { // the two of the next fight come in from the sides
            left = right = 0;
            apart = rd32(ram, kTeam) == 3 ? (20 - word(ram, kTeam + 4)) * 0xF9 / 20 : 0xF9;
        }
        const s32 y = (now - row) * kRow - (0x30 - word(ram, kTeam + 8)) * kRow / 0x30 + word(ram, kTeam + 0x2C) * kRow +
                      word(ram, kTeam + 0x30) + word(ram, kTeam + 0x34) * kRow / 0x30;
        if (in_window(y)) { // the fight's number
            const u32 bar = out.team(0x16);
            out.lowered(sp, bar, num(y));
            out(0x2367E8, {bar, sp});
            out.lowered(sp, out.team(0x17), num(y));
            out(0x265BF8, {out.team((row + 1) % 10 + 0x19), sp, 10});
            out.lowered(sp, out.team(0x18), num(y));
            out(0x265BF8, {out.team((row + 1) / 10 + 0x19), sp, 10});
        }
        out(0x265FB0, {u32(-apart), u32(y), who[0], left, mine_before, 0});
        out(0x265FB0, {u32(apart), u32(y), who[1], right, yours_before, 1});
        // Who won the row above stays in it.
        const bool stays[2] = {row == now && mine_before == 1, row == now && yours_before == 1};
        mine_before = left;
        yours_before = right;
        u32 whole[2] = {1, 1};
        if (row < now && row < many - 1) {
            if (left == 1)
                left = 4, whole[0] = row != now - 1;
            if (right == 1)
                right = 4, whole[1] = row != now - 1;
        }
        out(0x265D28, {stays[0] ? 0 : u32(-apart), stays[0] ? 0 : u32(y), who[0], left, 0, whole[0]});
        out(0x265D28, {stays[1] ? 0 : u32(apart), stays[1] ? 0 : u32(y), who[1], right, 1, whole[1]});
    }
    out(0x248180, {0, 0x280, 0, 0x1C0});
}

void team_row_name(std::span<u8> ram, StepCall call, s32 x, s32 y, u32 who, u32 result, u32 before, u32 second, u32 sp) {
    const Out out{ram, call};
    const s32 side = second != 0 ? 6 : 0;
    if (!in_window(y))
        return;
    if (before != 1) {
        const u32 plate = out.team(side + 8);
        out.moved(sp, plate, num(x), num(y));
        out(0x2367E8, {plate, sp});
    }
    const u32 name = out.team(side + 10);
    out.moved(sp, name, num(x), num(y));
    out(0x265CC0, {name, who, sp, 0});
    out.moved(sp, out.team(side + 11), num(x), num(y));
    if (result >= 1 && result <= 3)
        out(0x265BF8, {out.team(result == 1 ? 0x14 : result == 2 ? 0x15 : 5), sp, second + 5});
}

void team_row_face(std::span<u8> ram, StepCall call, s32 x, s32 y, u32 who, u32 result, u32 second, u32 whole, u32 sp) {
    const Out out{ram, call};
    const s32 side = second != 0 ? 6 : 0;
    if (!in_window(y))
        return;
    if (result == 4) { // it goes on in the row below: the frame, stretched
        const u32 frame = out.team(side + 9), corners = rd32(ram, frame + 0x68);
        out.moved(sp, frame, num(x), num(y));
        for (u32 k = 0; k < 4; k++)
            for (u32 b = 0; b < 16; b += 4)
                wr32(ram, sp + 0x40 + 0x10 * k + b, rd32(ram, corners + 0x10 + 0x40 * k + b));
        const F top = F::raw(rd32(ram, sp + 0x44)), bottom = F::raw(rd32(ram, sp + 0x74));
        const F more = (bottom - top) * (whole != 0 ? F::raw(0x42900000) : num(y)) * F::raw(0x3C800000);
        wr32(ram, sp + 0x74, (bottom - more).bits);
        wr32(ram, sp + 0x64, (F::raw(rd32(ram, sp + 0x64)) - more).bits);
        const auto put = [&](u32 corner, u32 from) {
            for (u32 b = 0; b < 16; b += 4)
                wr32(ram, corners + 0x10 + 0x40 * corner + b, rd32(ram, sp + 0x40 + 0x10 * from + b));
        };
        put(0, 3);
        put(1, 2);
        out(0x2367E8, {frame, sp});
        put(0, 0);
        put(1, 1);
        return;
    }
    const bool lost = result == 2 || result == 3;
    const u32 frame = out.team(side + 9);
    out.moved(sp, frame, num(x), num(y));
    out(0x2367E8, {frame, sp});
    const u32 back = out.team(side + 13);
    out.moved(sp, back, num(x), num(y));
    out(0x265BF8, {back, sp, lost ? 4u : 0u});
    const u32 face = out.team(side + 12);
    out.moved(sp, face, num(x), num(y));
    out(0x265C58, {face, who, sp, lost ? 3u : 0u});
}

void page_darken(std::span<u8> ram, StepCall call, u32 level) {
    const Out out{ram, call};
    constexpr u32 kColor = 0x2D71A0, kFrom = 0x2D71B0, kTo = 0x2D71C0;
    out(0x2320E0, {2, 0});
    out(0x1D6F80, {0x30003});
    out(0x1D6F10, {0x44});
    wr32(ram, kFrom, 0x6BF8);
    wr32(ram, kColor + 12, u32(ee::to_int(F::raw(level) * F::raw(0x42980000))));
    wr32(ram, kTo, 0x6FF8);
    for (u32 k = 0; k < 10; k++) { // strips of 64 pixels
        out(0x1D9568, {kFrom, kTo, kColor});
        const u32 to = rd32(ram, kTo);
        wr32(ram, kFrom, to);
        wr32(ram, kTo, to + 0x400);
    }
    out(0x1D6DF8);
}

} // namespace t4r::fight
