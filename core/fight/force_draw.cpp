// Tekken Force's drawing during a stage (J8.7), ported from docs/specs/tekken_force.md §6.

#include "fight/force_draw.h"

#include <algorithm>
#include <initializer_list>

#include "base/ee_float.h"
#include "fight/camera_view.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kForce = 0x357468, kFighters = 0x2A9420, kPanel = 0x2DCDD0, kParts = 0x2DCDD8;
constexpr u32 kOne = 0x3F800000, kHalf = 0x3F000000;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

F real(ByteSpan ram, u32 at) { return F::raw(rd32(ram, at)); }
F num(s32 v) { return F::raw(ee::from_int(v)); }
s16 half(ByteSpan ram, u32 at) { return s16(rd16(ram, at)); }
s32 word(ByteSpan ram, u32 at) { return s32(rd32(ram, at)); }

void copy(std::span<u8> ram, u32 to, u32 from, u32 bytes) {
    for (u32 k = 0; k < bytes; k += 4)
        wr32(ram, to + k, rd32(ram, from + k));
}

// Whether the labels and the bars are shown: the player is in the fight, and the partner isn't in the move that ends one
// of the last three stages.
bool labels_shown(std::span<u8> ram, const Out& out, u32 blk) {
    if (ram[rd32(ram, blk + 0x7A8) + 0x19B] == 0 || rd32(ram, blk + 0x1DB4) != 0 || out(0x197A78) == 0 || out(0x1BB590) == 0x11 ||
        out(0x1A8F70) != 0)
        return false;
    if (rd32(ram, blk + 0x1758) == 0)
        return true;
    const u32 partner = rd32(ram, blk + 0x1754);
    switch (out(0x197A98)) {
    case 13: return out(0x1A0410, {partner}) == 0;
    case 14: return out(0x1A03E0, {partner}) == 0;
    case 15:
        if (out(0x1A03F8, {partner}) == 0)
            return true;
        if (rd32(ram, rd32(ram, kForce) + 0x1E00) == 0) {
            out(0x222EF0, {12});
            wr32(ram, rd32(ram, kForce) + 0x1E00, 1);
        }
        return false;
    default: return true;
    }
}

// One of those that wait, to the front of their list.
void to_front(std::span<u8> ram, u32 list, u32 at) {
    const u32 next = rd32(ram, at + 0xC), prev = rd32(ram, at + 8);
    wr32(ram, prev != 0 ? prev + 0xC : list, next);
    if (next != 0)
        wr32(ram, next + 8, prev);
    wr32(ram, at + 8, 0);
    const u32 first = rd32(ram, list);
    wr32(ram, at + 0xC, first);
    if (first != 0)
        wr32(ram, first + 8, at);
    wr32(ram, list, at);
}

// The beaten enemies that lie still far away, or for 30 seconds, leave; when none waits, any that lies still.
void beaten_leave(std::span<u8> ram, const Out& out, u32 blk, u32 player) {
    const u32 list = blk + 0x1AC;
    u32 at = rd32(ram, list);
    if (at == 0)
        return;
    u32 before = 0;
    for (u32 next; (next = rd32(ram, at + 0xC)) != 0; at = next)
        before++;
    for (u32 back; at != 0 && before != 0; at = back, before--) {
        const u32 who = rd32(ram, at + 4);
        back = rd32(ram, at + 8);
        if (ram[who + 0x19B] == 0)
            continue;
        if (ram[who + 0x257] != 0 && out(0x263D20) == 0) { // beaten: ten points, written where it stands
            if (const u32 spare = rd32(ram, blk + 0x1B54); spare != 0) {
                const u32 note = out(0x25C668, {spare});
                wr16(ram, note + 0x24, 30);
                wr16(ram, note + 0x26, 10);
                wr16(ram, note + 0x20, 0);
                copy(ram, note + 0x10, who + 0xE00, 16);
            }
            wr32(ram, blk + 0x1780, rd32(ram, blk + 0x1780) + 10);
        }
        if (const u32 time = rd16(ram, at + 0x1C); time < 1800)
            wr16(ram, at + 0x1C, u16(time + 1));
        const u32 body = rd32(ram, who + 0xF0C);
        if (rd32(ram, body) == 0 && rd32(ram, body + 0xC) != 0)
            continue;
        if (F::raw(out(0x1D47A0, {who + 0xE00, player + 0xE00})) > real(ram, 0x355F08) || rd16(ram, at + 0x1C) >= 1800) {
            ram[who + 0x19B] = 0;
            wr16(ram, who + 0x27E, 60);
        } else if (word(ram, blk + 0x1B4) < 9)
            continue;
        to_front(ram, list, at);
    }
}

// The port's (beaten_most): whoever has lain so long leaves, moving, near or in the picture. `first`: who was first before beaten_leave, which counts for the others only.
void beaten_leave_all(std::span<u8> ram, u32 blk, u32 first) {
    constexpr u32 kDown = 181; // frames until a beaten one is on the list (force_enemy_frame)
    const u32 list = blk + 0x1AC, most = beaten_most > kDown ? beaten_most - kDown : 0;
    if (first != 0 && ram[rd32(ram, first + 4) + 0x19B] != 0)
        if (const u32 time = rd16(ram, first + 0x1C); time < 1800)
            wr16(ram, first + 0x1C, u16(time + 1));
    for (u32 at = rd32(ram, list), next; at != 0; at = next) {
        const u32 who = rd32(ram, at + 4);
        next = rd32(ram, at + 0xC);
        if (ram[who + 0x19B] == 0 || rd16(ram, at + 0x1C) < most)
            continue;
        ram[who + 0x19B] = 0;
        wr16(ram, who + 0x27E, 60);
        to_front(ram, list, at);
    }
}

} // namespace

void force_draw(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    const u32 blk = out(0x25C020), player = rd32(ram, blk + 0x7A8), partner = rd32(ram, blk + 0x1754);
    if (out(0x1978A0) == 6)
        return;
    if (out(0x1A8F70) == 0) {
        const u32 first = rd32(ram, blk + 0x1AC);
        beaten_leave(ram, out, blk, player);
        if (beaten_most != 0)
            beaten_leave_all(ram, blk, first);
    }
    if (labels_shown(ram, out, blk)) {
        // Whom the names and the bars tell about: the player's opponent, or one of the two words' instead.
        wr32(ram, blk + 0x1DD0, rd32(ram, player + 0x68));
        for (u32 other : {0x1B2B28u, 0x1B2B20u})
            if (const u32 who = out(other); who != 0)
                wr32(ram, blk + 0x1DD0, who);
        for (u32 at = rd32(ram, blk + 0x1B0); at != 0; at = rd32(ram, at + 0xC)) {
            if (rd16(ram, at + 0x12) == 1 && out(0x263D20) == 0 && out(0x1A8F70) == 0) {
                out(0x2A2A00, {sp, 0x357478, rd16(ram, at + 0x16)});
                out(0x22BAF8, {0x357480, 6});
                out(0x261250, {rd32(ram, at + 4) + 0xE00, sp, 1, 0x80, 0}, {0, 0, 0});
            }
            const u32 who = rd32(ram, at + 4);
            if (who != rd32(ram, blk + 0x1DD0) || ram[who + 0x19B] == 0)
                continue;
            const u32 kind = rd32(ram, at), head = rd32(ram, rd32(ram, who + 0xF0C) + 0x24) + 0xB0;
            const u32 count = rd16(ram, kind + 0x10) == 1 ? rd16(ram, at + 0x16) : ~0u;
            const F near = F::raw(out(0x260968, {who + 0xE00}));
            const F alpha = real(ram, rd32(ram, rd32(ram, at + 4) + 0xF0C) + 0x4C) * F::raw(0x43000000) * near;
            out(0x261D60, {rd32(ram, at + 4), head, kind + 0x1A, count, u32(ee::to_int(alpha))});
        }
        if (rd32(ram, blk + 0x1758) != 0 && ram[partner + 0x19B] != 0 && word(ram, partner + 0x6BC) > 0 && partner == rd32(ram, blk + 0x1DD0)) {
            const u32 head = rd32(ram, rd32(ram, partner + 0xF08) + 0x18C) + 0x2B0;
            out(0x261D60, {partner, head, out(0x1E2E80, {u32(half(ram, partner + 0x48))}), ~0u, 0x80});
        }
        if (const u32 idle = rd32(ram, blk + 0x1DD8); idle > 180 && (idle & 0x10) != 0)
            out(0x22BAF8, {0x32A8F0, 1, 3, half(ram, rd32(ram, blk + 0x7A8) + 0x3C) != 0 ? 0x19Cu : 0xBCu, 0x70});
    }
    for (u32 item = rd32(ram, blk + 0x764); item != 0; item = rd32(ram, item + 8))
        out(0x25D3D8, {item});
    out(0x25C810);
    out(0x261460, {player});
    if (rd32(ram, blk + 0x1758) != 0)
        out(0x261460, {partner});
    out(0x263EE8);
    out(0x263490);
}

u32 force_label(std::span<u8> ram, StepCall call, u32 at, u32 text, u32 font, s32 alpha, u32 side, const u32* shift, u32 sp) {
    const Out out{ram, call};
    out(0x1D5750, {sp, out(0x216640, {0}), at});
    for (u32 k = 0; k < 3; k++)
        wr32(ram, sp + 4 * k, ee::add(rd32(ram, sp + 4 * k), shift[k]));
    out(0x1D5D40, {sp + 0x10, out(0x216658, {0}), sp, 1});
    const s32 x = (word(ram, sp + 0x10) >> 4) - 0x6C0, y = (word(ram, sp + 0x14) >> 4) - 0x720, z = word(ram, sp + 0x18) >> 4;
    const s32 wide = s32(out(0x22C2B0, {font, text}));
    const s32 left = side == 1 ? x - wide : side == 2 ? x - wide / 2 : x, right = side == 1 ? x : left + wide;
    wr32(ram, kPanel + 0x9F8, u32(x));
    if (right < 0 || y < 0 || left > 640 || y > 448 || z < 0 || z > 0xFFFF)
        return 0;
    const u32 seen = u32(std::clamp(alpha, 0, 0x80));
    const s32 aside = over_wide(x) - x;
    wr32(ram, kPanel + 0x9F8, u32(x + aside));
    out(0x22BAF8, {0x32A900, font, seen, u32(left + aside), u32(y - 16), u32(z), text});
    wr32(ram, kPanel + 0xA04, seen);
    wr32(ram, kPanel + 0x9FC, u32(y - 16));
    wr32(ram, kPanel + 0xA00, u32(z));
    return 1;
}

u32 force_near(std::span<u8> ram, StepCall call, u32 at, u32 sp) {
    const Out out{ram, call};
    if (out(0x197A98) != 14 || out(0x2529D8) != 0)
        return kOne;
    out(0x1D5750, {sp, out(0x216640, {0}), at});
    const F near = (real(ram, 0x355F04) - real(ram, sp + 8)) / F::raw(0x457A0000);
    return near < F::raw(0) ? 0 : near > F::raw(kOne) ? kOne : near.bits;
}

void force_name(std::span<u8> ram, StepCall call, u32 at, u32 name, s32 count, u32 alpha, u32 sp) {
    const Out out{ram, call};
    if (name == 0)
        return;
    out(0x22BAF8, {0x3574D0, 7});
    const bool second = ram[rd32(ram, kFighters) + 0x19D] != 0;
    if (out(0x261250, {at, name, 6, alpha, second}, {second ? 0xC3480000 : 0x43480000, 0xC2C80000, 0xC3960000}) == 0 || count < 0)
        return;
    u32 x = rd32(ram, kPanel + 0x9F8);
    out(0x2A2A00, {sp, 0x3574D8, u32(count)});
    if (ram[rd32(ram, kFighters + 4) + 0x19D] == 0)
        x -= out(0x22C2B0, {6, sp});
    out(0x22BAF8, {0x32A910, x, rd32(ram, kPanel + 0x9FC) - 14, 6, rd32(ram, kPanel + 0xA00), rd32(ram, kPanel + 0xA04), u32(count)});
}

void force_item_draw(std::span<u8> ram, StepCall call, u32 item, u32 sp) {
    const Out out{ram, call};
    const auto kind = [&] { return rd16(ram, rd32(ram, item) + 8); };
    if (rd16(ram, item + 0x80) == 0) { // it turns; at the end of its time it blinks
        if (out(0x1A8F70) == 0)
            out(0x1D5C60, {item + 0x10, item + 0x10}, {rd32(ram, 0x355E34)});
        if (const u32 time = rd16(ram, item + 0x82); time < 0x79 && (time & 1) == 0)
            return;
        copy(ram, item + 0x40, item + 0x60, 16);
        if (kind() == 4 && out(0x197A98) == 14) { // smaller in the third stage
            for (u32 k = 0; k < 3; k++)
                out(0x1D4DB8, {sp + 0x10 * k, item + 0x10 + 0x10 * k}, {rd32(ram, 0x355E38)});
            copy(ram, sp + 0x30, item + 0x40, 16);
            out(0x23F4A8, {4, sp});
        } else
            out(0x23F4A8, {kind(), item + 0x10});
    } else if (rd16(ram, item + 0x80) == 1) { // taken: its word
        if (out(0x1A8F70) != 0 || out(0x2611A0, {sp + 0x40, sp + 0x44, item + 0x60}) == 0)
            return;
        const u32 x = rd32(ram, sp + 0x40), y = rd32(ram, sp + 0x44), time = rd16(ram, item + 0x82);
        if (kind() == 3)
            out(0x22BAF8, {0x32A730, x - 0x2A, y, 1, time >> 1 & 7});
        else if (kind() == 4)
            out(0x22BAF8, {0x32A740, x, y, 1, time >> 1 & 7});
        else if (kind() < 3) {
            out(0x22BAF8, {0x32A708, x - 0x22, y, 6, (time & 4) != 0 ? 7u : 10u});
            const u32 life = rd16(ram, rd32(ram, item) + 10);
            out(0x22BAF8, {0x32A720, x - (life < 10 ? 14 : 21), 1, 2, life});
        }
    }
}

u32 force_on_screen(std::span<u8> ram, StepCall call, u32 x, u32 y, u32 at, u32 sp) {
    const Out out{ram, call};
    out(0x1D5D40, {sp, out(0x216670, {0}), at, 1});
    wr32(ram, x, u32((word(ram, sp) >> 4) - 0x6C0));
    const s32 down = (word(ram, sp + 4) >> 4) - 0x720, z = word(ram, sp + 8);
    wr32(ram, y, u32(down));
    const s32 across = word(ram, x);
    wr32(ram, x, u32(over_wide(across)));
    return across >= 0 && down >= 0 && across <= 640 && down <= 448 && z >= 0 && z <= 0xFFFF;
}

void force_notes_draw(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    u32 note = rd32(ram, rd32(ram, kForce) + 0x1B50);
    if (out(0x1A8F70) != 0)
        return;
    u32 bonus = 0; // the side with a time bonus
    for (; note != 0; note = rd32(ram, note + 4)) {
        const u32 kind = rd16(ram, note + 0x20), value = rd16(ram, note + 0x26);
        if (kind == 0) {
            if (out(0x2611A0, {sp, sp + 4, note + 0x10}) != 0)
                out(0x22BAF8, {0x32A6A0, rd32(ram, sp), rd32(ram, sp + 4), 1, 6, value});
        } else if (kind < 3) { // seconds, that come in from the side and leave
            bonus = kind;
            const s32 time = rd16(ram, note + 0x24), way = kind == 1 ? 20 : -20;
            s32 x = ee::to_int(rd32(ram, note + 0x10));
            if (time > 0x37)
                x += (time - 0x37) * way;
            if (time < 13)
                x += (13 - time) * way;
            const u32 y = u32(ee::to_int(rd32(ram, note + 0x14)));
            out(0x22BAF8, {0x32A6B0, 1, u32(x), y, 7, value});
            out(0x22BAF8, {kind == 1 ? 0x32A6C8u : 0x32A6D8u, u32(x + 2), y + 2, 3, value});
        }
    }
    if (bonus != 0) {
        const u32 x = bonus == 2 ? 0x30 : 0x1D4;
        out(0x22BAF8, {0x32A6F0, x | 2, 0x52, 3});
        out(0x22BAF8, {0x32A6F0, x, 0x50, 7});
    }
}

void force_shadow(std::span<u8> ram, StepCall call, u32 f, u32 sp) {
    const Out out{ram, call};
    const u32 floor = out(0x186C68, {u32(half(ram, f + 0x3C))});
    wr32(ram, sp, u32(ee::to_int(rd32(ram, f + 0xE00))));
    wr32(ram, sp + 8, u32(ee::to_int(rd32(ram, f + 0xE08))));
    wr32(ram, sp + 4, u32(ee::to_int(real(ram, floor + 4) + F::raw(0x42C80000))));
    for (u32 k : {0x10u, 0x12u, 0x14u})
        wr16(ram, sp + k, 0);
    wr32(ram, sp + 0x18, 0);
    out(0x23C178, {0x38, sp});
}

// ---------------------------------------------------------------------------------------------------------- the panel

void force_panel_shift(std::span<u8> ram, StepCall call, u32 x, u32 y, u32 sp) {
    const Out out{ram, call};
    const auto part = [&](u32 node, bool whole) {
        out(0x1D5990, {sp, node + 0x10});
        wr32(ram, sp + 0x30, ee::add(rd32(ram, sp + 0x30), x));
        wr32(ram, sp + 0x34, ee::add(rd32(ram, sp + 0x34), y));
        if (whole)
            wr32(ram, node + 0x5C, kOne);
        out(0x2367E8, {node, sp});
    };
    if (rd32(ram, kPanel + 0x990) != 0)
        part(rd32(ram, kPanel + 0x994), false);
    if (rd32(ram, kPanel + 0x928) != 0)
        for (u32 i = 0; i < 4; i++)
            part(rd32(ram, kPanel + 0x92C + 4 * i), true);
}

void force_bar_edge(std::span<u8> ram, u32 x, u32 s, u32 corner, u32 from) {
    const u32 y = rd32(ram, from + 0x14), z = rd32(ram, from + 0x18), w = rd32(ram, from + 0x1C), at = rd32(ram, corner);
    wr32(ram, at + 0x10, ee::add(rd32(ram, from + 0x10), x));
    wr32(ram, at + 0x14, y);
    wr32(ram, at + 0x18, z);
    wr32(ram, at + 0x1C, w);
    const u32 to = rd32(ram, corner), t = rd32(ram, from + 0x24);
    wr32(ram, to + 0x30, ee::add(rd32(ram, from + 0x20), s));
    wr32(ram, to + 0x34, t);
    wr32(ram, to + 0x38, kOne);
    wr32(ram, to + 0x3C, 0);
}

void force_bar(std::span<u8> ram, StepCall call, u32 value, u32 whole, u32 least, u32 alpha, u32 part, u32 bar, u32 sp) {
    const Out out{ram, call};
    const F wide = real(ram, 0x2DD2C0 + 4 * bar), picture = real(ram, 0x2DD2D8 + 4 * bar);
    F v = F::raw(value), all = F::raw(whole), scale = F::raw(least), x, s;
    if (all <= v && !(all < scale)) {
        x = -wide;
        s = -picture;
    } else {
        if (all <= v)
            v = all;
        else {
            if (v <= F::raw(0))
                return;
            if (scale < all)
                scale = all;
        }
        x = -v * wide / scale;
        s = -v * picture / scale;
    }
    const u32 shape = 0x2DCE40 + 0xC0 * bar;
    out(0x261B88, {shape + 0x90, shape + 0x60}, {x.bits, s.bits});
    out(0x261B88, {shape, shape + 0x30}, {x.bits, s.bits});
    for (u32 k : {0u, 4u, 8u})
        wr32(ram, sp + k, kHalf);
    wr32(ram, sp + 12, alpha);
    out(0x2368E8, {part, sp});
    out(0x236EB8, {part});
}

void force_bars_over(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 blk = out(0x25C020), partner = rd32(ram, blk + 0x1754);
    if (!labels_shown(ram, out, blk))
        return;
    for (u32 at = rd32(ram, blk + 0x1B0); at != 0; at = rd32(ram, at + 0xC)) {
        const u32 who = rd32(ram, at + 4);
        const bool told = who == rd32(ram, blk + 0x1DD0) && ram[who + 0x19B] != 0;
        if (!told && ram[who + 0x176] == 0)
            continue;
        const F near = F::raw(out(0x260968, {who + 0xE00}));
        const u32 f = rd32(ram, at + 4), body = rd32(ram, f + 0xF0C);
        const F alpha = real(ram, body + 0x4C) * near * F::raw(told ? kHalf : 0x3E800000);
        out(0x261E88, {rd32(ram, body + 0x24) + 0xB0, f}, {alpha.bits});
    }
    const bool told = partner == rd32(ram, blk + 0x1DD0);
    if (told || ram[partner + 0x176] != 0)
        out(0x261E88, {rd32(ram, rd32(ram, partner + 0xF08) + 0x18C) + 0x2B0, partner}, {told ? kHalf : 0x3E800000});
}

void force_bar_over(std::span<u8> ram, StepCall call, u32 alpha, u32 at, u32 f, u32 sp) {
    const Out out{ram, call};
    const u32 m = sp + 0x10, place = sp + 0x40, whole = 0x4B480000;
    const bool second = ram[rd32(ram, kFighters) + 0x19D] != 0;
    wr32(ram, sp, second ? 0x40800000 : 0xC0800000);
    wr32(ram, sp + 4, 0xC1000000);
    wr32(ram, sp + 8, 0);
    wr32(ram, sp + 12, kOne);
    out(0x1D59D8, {m});
    out(0x1D69C8, {m, m, sp});
    out(0x1D5750, {place, out(0x216640, {0}), at});
    wr32(ram, place, ee::add(rd32(ram, place), second ? 0xC35C0000 : 0x435C0000));
    wr32(ram, place + 8, ee::sub(rd32(ram, place + 8), 0x43960000));
    const u32 lost = rd32(ram, kPanel + 0x20), life = rd32(ram, kPanel + 0x24);
    for (s32 i = 3; i >= 0; i--) {
        const u32 pair = kPanel + 0x55C + 0x20 * rd16(ram, f + 0x3E) + 8 * u32(i);
        if (rd32(ram, pair + 4) == 0)
            continue;
        out(0x1D5990, {lost + 0x10, m});
        const F left = num(word(ram, pair + 4));
        out(0x261BF0, {lost, 4}, {ee::from_int(word(ram, pair)), ee::from_int(word(ram, f + 0x6C0)), whole, ((left + left) * F::raw(alpha) / F::raw(0x41F00000)).bits});
        if (out(0x1A8F70) == 0)
            wr32(ram, pair + 4, rd32(ram, pair + 4) - 1);
    }
    out(0x1D5990, {life + 0x10, m});
    out(0x261BF0, {life, 5}, {ee::from_int(word(ram, f + 0x6BC)), ee::from_int(word(ram, f + 0x6C0)), whole, alpha});
}

void force_bar_lost(std::span<u8> ram, u32 who, u32 before) {
    const u32 next = 0x2DD52C + 4 * who;
    const s32 i = word(ram, next);
    const u32 pair = 0x2DD32C + 0x20 * who + 8 * u32(i);
    wr32(ram, pair, before);
    wr32(ram, pair + 4, 30);
    wr32(ram, next, u32((i + 1) % 4));
}

void force_panel_draw(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    const bool stopped = out(0x1A8F70) != 0;
    const u32 blk = out(0x25C020);
    if (out(0x197A28) != 13 || out(0x25C028) == 0 || out(0x2632B0) != 0 || rd32(ram, kPanel) == 0 || out(0x197A78) == 0 || out(0x1A8F70) != 0)
        return;
    const auto part = [&](u32 i) { return rd32(ram, kParts + 4 * i); };
    const auto digit = [&](s32 v) { return part(u32(v + 11)); };
    const u32 camera = out(0x248160);
    out(0x235610, {camera, out(0x248170)});
    if (out(0x263D20) != 0)
        out(0x262518, {}, {0, rd32(ram, kPanel + 0x9F4)});
    out(0x236EB8, {part(10)});
    s32 score = word(ram, blk + 0x1780);
    for (u32 i = 0; i < 6; i++, score /= 10)
        out(0x2367E8, {digit(score % 10), 0x2DD570 + 0x40 * i});
    // The seconds as pieces: one kind for tens, one for units.
    const u32 tens = part(8), units = part(9);
    out(0x1D5990, {sp, tens + 0x10});
    copy(ram, sp + 0x40, sp + 0x30, 16);
    const F way = F::raw(ram[rd32(ram, kFighters + 4) + 0x19D] != 0 ? kOne : 0xBF800000);
    const auto back = [&](u32 step) { wr32(ram, sp + 0x30, (real(ram, sp + 0x30) - way * F::raw(step)).bits); };
    for (s32 n = word(ram, blk + 0x79C) / 10; n > 0; n--) {
        out(0x2367E8, {tens, sp});
        back(0x41800000);
    }
    wr32(ram, sp + 0x30, (real(ram, sp + 0x30) + way * F::raw(0x40800000)).bits);
    wr32(ram, sp + 0x34, rd32(ram, units + 0x44));
    for (s32 n = word(ram, blk + 0x79C) % 10; n > 0; n--) {
        out(0x2367E8, {units, sp});
        back(0x41400000);
    }
    out(0x236EB8, {part(0)});
    out(0x236EB8, {part(3)});
    // Each side's bar: the life just lost, that fades, then the life left. The side the player doesn't have shows the opponent.
    const auto shown = [&](u32 side) {
        const u32 f = rd32(ram, kFighters + 4 * side);
        return ram[f + 0x19D] != 0 ? rd32(ram, blk + 0x1DD0) : f;
    };
    for (u32 side = 0; side < 2; side++) {
        const u32 f = shown(side), node = part(1 + 3 * side);
        for (s32 i = 3; i >= 0; i--) {
            const u32 pair = kPanel + 0x55C + 0x20 * rd16(ram, f + 0x3E) + 8 * u32(i);
            if (rd32(ram, pair + 4) == 0)
                continue;
            const u32 all = ee::from_int(word(ram, f + 0x6C0));
            out(0x261BF0, {node, 2 * side}, {ee::from_int(word(ram, pair)), all, all, ee::div(ee::from_int(word(ram, pair + 4)), 0x41F00000)});
            if (!stopped)
                wr32(ram, pair + 4, rd32(ram, pair + 4) - 1);
        }
    }
    for (u32 side = 0; side < 2; side++) {
        const bool other = ram[rd32(ram, kFighters + 4 * side) + 0x19D] != 0;
        const u32 f = shown(side);
        s32 life = word(ram, f + 0x6BC);
        if (!other && out(0x263D20) != 0)
            life = word(ram, kPanel + 0x920);
        const u32 all = ee::from_int(word(ram, f + 0x6C0));
        out(0x261BF0, {part(2 + 3 * side), 1 + 2 * side}, {ee::from_int(life), all, all, kHalf});
    }
    if (half(ram, blk + 0x1DE0) > 0) { // the hits in a row
        const u32 light = sp + 0x50, dark = sp + 0x40, colour = sp + 0x60;
        copy(ram, dark, 0x32A920, 16);
        copy(ram, light, 0x32A930, 16);
        const s32 hits = std::min<s32>(half(ram, blk + 0x1DE2), 99);
        out(0x1D4ED8, {colour, light, dark}, {(num(half(ram, blk + 0x1DE6)) * F::raw(0x3C000000)).bits});
        for (u32 i = 0; i < 3; i++) {
            const u32 node = part(21 + i);
            out(0x2368E8, {node, colour});
            out(0x1D5990, {sp, node + 0x10});
            F in = num(half(ram, blk + 0x1DE4));
            if (ram[rd32(ram, kFighters) + 0x19D] != 0)
                in = F::raw(i == 0 ? 0x43E40000 : 0x43E20000) - in;
            wr32(ram, sp + 0x30, (real(ram, sp + 0x30) + in).bits);
            if (i != 0)
                out(0x236848, {node, digit(i == 1 ? hits % 10 : hits / 10)});
            out(0x2367E8, {node, sp});
        }
    }
    out(0x1D59D8, {sp});
    out(0x235610, {sp, out(0x216658, {0})});
    out(0x260F88);
    // Who lost life since the last picture.
    const auto watch = [&](u32 f, u32 who) {
        const u32 known = kPanel + 0x520 + 4 * who;
        if (word(ram, known) - word(ram, f + 0x6BC) > 0)
            out(0x2620B0, {who, rd32(ram, known)});
        wr32(ram, known, rd32(ram, f + 0x6BC));
    };
    if (out(0x263D20) == 0)
        for (u32 i : {1u, 0u})
            watch(rd32(ram, kFighters + 4 * i), i);
    u32 f = out(0x1B9E08, {0});
    for (u32 i = 0; i < 13; i++, f += 0xF20)
        if (ram[f + 0x19B] != 0)
            watch(f, rd16(ram, f + 0x3E));
}

} // namespace t4r::fight
