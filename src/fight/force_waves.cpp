// Tekken Force's waves, items and doors (J8.5), ported from docs/specs/tekken_force.md §5.

#include "fight/force_waves.h"

#include <initializer_list>

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kForce = 0x357468, kTime = 0x356064, kFighters = 0x2A9420, kFlow = 0x2A8BF8, kResults = 0x3574F8;
constexpr u32 kOne = 0x3F800000, kHundred = 0x42C80000, kHalf = 0x3F000000;
constexpr u32 kItemHeight = 0x2DC408, kParts = 0x1B21640;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    F real(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const { return F::raw((*this)(addr, a, f)); }
    bool paused() const { return (*this)(0x1A8F70) != 0; }
    bool demo() const { return (*this)(0x263D20) != 0; }
    u32 state() const { return (*this)(0x1BB590); }
};

F real(ByteSpan ram, u32 a) { return F::raw(rd32(ram, a)); }
F lit(u32 bits) { return F::raw(bits); }
void put(std::span<u8> ram, u32 a, F x) { wr32(ram, a, x.bits); }
void copy16(std::span<u8> ram, u32 to, u32 from) {
    for (u32 b = 0; b < 16; b += 4)
        wr32(ram, to + b, rd32(ram, from + b));
}
u32 block(ByteSpan ram) { return rd32(ram, kForce); }
s32 health(ByteSpan ram, u32 who) { return s32(rd32(ram, who + 0x6BC)); }
void bump16(std::span<u8> ram, u32 a, s32 by) { wr16(ram, a, u16(rd16(ram, a) + by)); }
void bump32(std::span<u8> ram, u32 a, s32 by) { wr32(ram, a, u32(s32(rd32(ram, a)) + by)); }

// A move between two double lists of `ram`; `back` is where a node keeps the one before it, the one after follows.
void unlink(std::span<u8> ram, u32 node, u32 back, u32 head) {
    const u32 before = rd32(ram, node + back), after = rd32(ram, node + back + 4);
    wr32(ram, before == 0 ? head : before + back + 4, after);
    if (after != 0)
        wr32(ram, after + back, rd32(ram, node + back));
}
void link_first(std::span<u8> ram, u32 node, u32 back, u32 head) {
    wr32(ram, node + back, 0);
    const u32 first = rd32(ram, head);
    wr32(ram, node + back + 4, first);
    if (first != 0)
        wr32(ram, first + back, node);
    wr32(ram, head, node);
}

// The heading of a place's angle (s16 at +0xE), -pi..pi, with the constants at `k`.
F place_heading(ByteSpan ram, u32 place, u32 k) {
    F turn = ee::int_to_f(s16(s32(s16(rd16(ram, place + 0xE))) % 0xFFFF));
    turn = (turn + turn) * real(ram, k) / real(ram, k + 4);
    if (real(ram, k) < turn)
        turn = turn - real(ram, k + 8);
    else if (turn < real(ram, k + 12))
        turn = turn + real(ram, k + 16);
    return turn;
}

// Turns a time bonus into frames of the clock, 5999 at most.
void add_time(std::span<u8> ram, s32 seconds) {
    s32 time = s32(rd32(ram, kTime)) + seconds * 60;
    if (time >= 6000)
        time = 5999;
    wr32(ram, kTime, u32(time));
}

// How an event compares: 0 equal, 1 and 3 at least, 2 and 4 under, 5 different; others always hold.
bool holds(u32 how, s32 value, s32 with) {
    switch (how) {
    case 0: return value == with;
    case 1:
    case 3: return value >= with;
    case 2:
    case 4: return value < with;
    case 5: return value != with;
    default: return true;
    }
}

void note_hit(const Out& out, u32 blk, u32 who) { // ten points for a hit on one that is down
    if (const u32 free = rd32(out.ram, blk + 0x1B54); free != 0) {
        const u32 note = out(0x25C668, {free});
        wr16(out.ram, note + 0x24, 30);
        wr16(out.ram, note + 0x26, 10);
        wr16(out.ram, note + 0x20, 0);
        copy16(out.ram, note + 0x10, who + 0xE00);
    }
    bump32(out.ram, block(out.ram) + 0x1780, 10);
}

} // namespace

void force_enemy_leave(std::span<u8> ram, u32 enemy) {
    const u32 blk = block(ram);
    unlink(ram, enemy, 8, blk + 0x1B0);
    u32 last = rd32(ram, blk + 0x1AC);
    if (last == 0) {
        wr32(ram, blk + 0x1AC, enemy);
        wr32(ram, enemy + 12, 0);
        wr32(ram, enemy + 8, 0);
        return;
    }
    while (rd32(ram, last + 12) != 0)
        last = rd32(ram, last + 12);
    wr32(ram, enemy + 8, last);
    wr32(ram, enemy + 12, 0);
    wr32(ram, last + 12, enemy);
}

u32 force_enemy_take(std::span<u8> ram, u32 enemy) {
    const u32 blk = block(ram);
    unlink(ram, enemy, 8, blk + 0x1AC);
    link_first(ram, enemy, 8, blk + 0x1B0);
    if (rd32(ram, blk + 0x1B4) == 0)
        wr32(ram, blk + 0x175C, 1);
    bump32(ram, blk + 0x1B4, 1);
    wr16(ram, enemy + 0x12, 0);
    wr16(ram, enemy + 0x14, 0);
    wr16(ram, enemy + 0x18, 0);
    return enemy;
}

u32 force_item_take(std::span<u8> ram, u32 item) {
    const u32 blk = block(ram);
    unlink(ram, item, 4, blk + 0x760);
    link_first(ram, item, 4, blk + 0x764);
    bump32(ram, blk + 0x768, 1);
    wr16(ram, item + 0x80, 0);
    return item;
}

void force_item_free(std::span<u8> ram, u32 item) {
    const u32 blk = block(ram);
    unlink(ram, item, 4, blk + 0x764);
    bump32(ram, blk + 0x768, -1);
    link_first(ram, item, 4, blk + 0x760);
}

u32 force_barrel_take(std::span<u8> ram, u32 barrel) {
    const u32 blk = block(ram);
    unlink(ram, barrel, 8, blk + 0x78C);
    link_first(ram, barrel, 8, blk + 0x790);
    bump32(ram, blk + 0x794, 1);
    return barrel;
}

void force_barrel_free(std::span<u8> ram, u32 barrel) {
    const u32 blk = block(ram);
    unlink(ram, barrel, 8, blk + 0x790);
    bump32(ram, blk + 0x794, -1);
    link_first(ram, barrel, 8, blk + 0x78C);
}

u32 force_note_take(std::span<u8> ram, u32 note) {
    const u32 blk = block(ram);
    unlink(ram, note, 0, blk + 0x1B54);
    link_first(ram, note, 0, blk + 0x1B50);
    return note;
}

void force_note_free(std::span<u8> ram, u32 note) {
    const u32 blk = block(ram);
    unlink(ram, note, 0, blk + 0x1B50);
    link_first(ram, note, 0, blk + 0x1B54);
}

u32 force_if_wave(std::span<u8> ram, u32 test, u32 flag) {
    const u32 blk = block(ram);
    if (s32(rd16(ram, test + 4)) < s32(rd32(ram, blk + 0x1B4)) || s32(rd32(ram, blk + 0x798)) < s32(rd16(ram, test + 6)))
        wr32(ram, flag, 0);
    return rd32(ram, flag);
}

u32 force_if_beaten(std::span<u8> ram, u32 test, u32 flag) {
    if (!holds(rd16(ram, test + 4), s32(rd32(ram, block(ram) + 0x79C)), rd16(ram, test + 6)))
        wr32(ram, flag, 0);
    return rd32(ram, flag);
}

u32 force_if_time(std::span<u8> ram, u32 test, u32 flag) {
    if (!holds(rd16(ram, test + 4), s32(rd32(ram, kTime)), rd16(ram, test + 6)))
        wr32(ram, flag, 0);
    return rd32(ram, flag);
}

u32 force_if_counter(std::span<u8> ram, u32 test, u32 flag) {
    const u32 counter = block(ram) + 0x1DBC + 2 * (rd16(ram, test + 4) % 5u);
    if (!holds(rd16(ram, test + 6), s16(rd16(ram, counter)), s16(rd16(ram, test + 8))))
        wr32(ram, flag, 0);
    return rd32(ram, flag);
}

u32 force_if_enemy(std::span<u8> ram, u32 test, u32 flag) {
    const u32 blk = block(ram);
    u32 enemy = rd32(ram, blk + 0x1B0);
    while (enemy != 0 && rd16(ram, rd32(ram, enemy) + 6) != rd16(ram, test + 6))
        enemy = rd32(ram, enemy + 12);
    bool good = enemy != 0;
    if (good) {
        const u32 who = rd32(ram, enemy + 4);
        switch (rd16(ram, test + 4)) {
        case 0: good = rd16(ram, enemy + 0x12) != 0 && rd16(ram, enemy + 0x14) < 2 && rd16(ram, enemy + 0x16) != 0; break;
        case 1:
            good = ram[who + 0x257] != 0;
            if (good)
                copy16(ram, blk + 0x1760, who + 0xE00);
            break;
        case 2: good = ram[who + 0x19B] != 0; break;
        default: good = false;
        }
        good = good && holds(rd16(ram, test + 10), rd16(ram, enemy + 0x18), rd16(ram, test + 8));
    }
    if (!good)
        wr32(ram, flag, 0);
    return rd32(ram, flag);
}

u32 force_if_partner(std::span<u8> ram, u32 test, u32 flag) {
    const u32 blk = block(ram);
    bool good = rd32(ram, blk + 0x1758) != 0;
    if (good) {
        const u32 who = rd32(ram, blk + 0x1738), what = rd16(ram, test + 4);
        switch (what) {
        case 0: good = health(ram, who) < 1 && rd16(ram, who + 0x27E) < 2; break;
        case 1: good = ram[who + 0x257] != 0; break;
        case 2: good = ram[who + 0x19B] != 0; break;
        default: good = false;
        }
        if (good && what < 2)
            copy16(ram, blk + 0x1760, who + 0xE00);
        good = good && holds(rd16(ram, test + 10), rd16(ram, blk + 0x174C), rd16(ram, test + 8));
    }
    if (!good)
        wr32(ram, flag, 0);
    return rd32(ram, flag);
}

u32 stage_parts(ByteSpan ram) { return s32(rd32(ram, kParts) - (kParts + 4)) >> 3 == 0 ? 0 : kParts; }

u32 stage_part_find(ByteSpan ram, u32 list, u32 id) {
    u32 low = 0, high = u32(s32(rd32(ram, list) - 4 - list) >> 3);
    while (low < high) {
        const u32 middle = (low + high) >> 1, item = list + 4 + 8 * middle;
        const s32 side = s32(s16(id)) - s32(s16(rd16(ram, rd32(ram, item) + 0x48)));
        if (side == 0)
            return item;
        (side < 0 ? high : low) = side < 0 ? middle : middle + 1;
    }
    return 0;
}

u32 binary_search(std::span<u8> ram, StepCall call, u32 key, u32 first, u32 count, u32 size, u32 compare) {
    const Out out{ram, call};
    u32 low = 0, high = count;
    if (size == 0)
        return 0;
    while (low < high) {
        const u32 middle = (low + high) >> 1, item = first + size * middle;
        const s32 side = s32(out(compare, {key, item}));
        if (side == 0)
            return item;
        (side < 0 ? high : low) = side < 0 ? middle : middle + 1;
    }
    return 0;
}

u32 force_if_door(std::span<u8> ram, StepCall call, u32 test, u32 flag) {
    const Out out{ram, call};
    const u32 list = out(0x2062F0);
    const u32 part = list == 0 ? 0 : out(0x206408, {list, rd16(ram, test + 8)});
    if (part == 0 || rd32(ram, rd32(ram, rd32(ram, rd32(ram, part) + 0x58) + 0x6C) + 0x14) != 0)
        wr32(ram, flag, 0);
    return rd32(ram, flag);
}

void cpu_level_set(std::span<u8> ram, StepCall call, u32 who, s32 level) {
    const Out out{ram, call};
    const u32 slot = rd16(ram, who + 0x3E), to = 0x361060 + 0x480 * (slot > 16 ? 16 : slot);
    if (level > 7)
        level = 7;
    wr32(ram, 0x356178, to);
    if (out.state() == 0x13)
        level = 7;
    const bool low = level >= 0 && level < 3, first = out(0x197B18) == 0;
    const u32 from = (low ? (first ? 0x2B2698u : 0x2B3958u) : (first ? 0x2B2A58u : 0x2B3D18u)) + u32(level) * 0x78;
    for (u32 b = 0; b < 0x78; b += 4)
        wr32(ram, to + 0x334 + b, rd32(ram, from + b));
    wr32(ram, to + 0x3C8, u32(level));
    wr32(ram, to + 0x3C4, low ? 0 : 1);
    const s32 a = s16(rd16(ram, to + 0x36C)), b = s16(rd16(ram, to + 0x370));
    wr32(ram, to + 0x254, u32(a < b ? b : a));
}

void fighter_first_move(std::span<u8> ram, StepCall call, u32 who, u32 rival, u32 at, u32 move) {
    const Out out{ram, call};
    for (u32 to : {0x58u, 0xB8u, 0x54u})
        wr32(ram, who + to, move);
    constexpr u32 kTo[8] = {0xEBC, 0xEC0, 0xEAC, 0xEB0, 0xED4, 0xED8, 0xEE4, 0xEE8};
    for (u32 k = 0; k < 8; k++)
        wr32(ram, who + kTo[k], rd32(ram, move + 0x17C + 4 * k));
    copy16(ram, who + 0xE00, at);
    out(0x199E08, {who, rival, 0x13});
    out(0x1A25A8, {who, rival});
}

void fighter_stand_at(std::span<u8> ram, StepCall call, u32 who, u32 at) {
    const Out out{ram, call};
    const F turn = ee::int_to_f(s16(-s32(rd16(ram, who + 0xE)))) * real(ram, 0x355DD0);
    const u32 move = rd32(ram, who + 0xBC);
    out(0x1847D0, {rd32(ram, move), rd32(ram, rd32(ram, who + 0xF0C) + 0x2C), who, move},
        {ee::int_to_f(s16(rd16(ram, who + 0xA0)) - 1).bits});
    const u32 rig = rd32(ram, who + 0xF0C), root = rd32(ram, rig + 0x2C), hip = root + 0x10;
    const auto cos = [&] { return out.real(0x297988, {}, {turn.bits}); };
    const auto sin = [&] { return out.real(0x297B30, {}, {turn.bits}); };
    wr32(ram, who, rd32(ram, at));
    wr32(ram, who + 4, 0);
    wr32(ram, who + 8, rd32(ram, at + 8));
    F x = real(ram, who) + real(ram, root) * cos();
    x = x + real(ram, root + 8) * sin();
    put(ram, who + 0x14, x);
    put(ram, who + 0x18, real(ram, who + 4) + real(ram, root + 4));
    F z = real(ram, who + 8) + real(ram, root) * sin();
    z = z - real(ram, root + 8) * cos();
    put(ram, who + 0x1C, z);
    x = real(ram, who + 0x14) + real(ram, hip) * cos();
    x = x + real(ram, hip + 8) * sin();
    put(ram, who + 0xE00, x);
    z = real(ram, who + 0x1C) + real(ram, hip) * sin();
    z = z - real(ram, hip + 8) * cos();
    put(ram, who + 0xE08, z);
    const F floor = out.real(0x189D18, {who + 0xE00});
    put(ram, rig + 0x58, real(ram, at + 4) + floor);
    put(ram, who + 0xE04, real(ram, who + 0x18) + real(ram, hip + 4) + real(ram, rig + 0x58));
    out(0x199D88, {who});
}

u32 sound_play_grouped(std::span<u8> ram, StepCall call, u32 id, u32 a, u32 b) {
    const Out out{ram, call};
    s32 group = -1;
    switch (id & 0xFFFF) {
    case 0x10A6: group = 5; break;
    case 0x10A7: group = 4; break;
    case 0x110C: group = 9; break;
    case 0x110D: group = 10; break;
    case 0x110E: group = 11; break;
    case 0x110F: group = 12; break;
    case 0x1110: group = 7; break;
    case 0x1111: group = 8; break;
    default: break;
    }
    if (group < 0 || out(0x2254F8, {u32(group)}) == 0)
        return 0;
    return out(0x224758, {id & 0xFFFF, a, b, 0}, {kOne, kOne});
}

void force_note_time(std::span<u8> ram, StepCall call, u32 seconds, u32 sp) {
    const Out out{ram, call};
    const u32 free = rd32(ram, block(ram) + 0x1B54);
    if (free == 0)
        return;
    const u32 note = out(0x25C668, {free}), blk = block(ram), many = rd32(ram, blk + 0x1B58);
    wr16(ram, note + 0x26, u16(seconds));
    wr16(ram, note + 0x24, 0x40);
    wr32(ram, blk + 0x1B58, many + 1);
    put(ram, note + 0x14, ee::int_to_f(s32((many & 7) * 20 + 100)));
    wr16(ram, note + 0x22, rd16(ram, blk + 0x1B58));
    if (rd16(ram, rd32(ram, blk + 0x7A8) + 0x3C) != 0) { // the second port's, on the left
        wr32(ram, note + 0x10, 0x42400000);
        wr16(ram, note + 0x20, 2);
        return;
    }
    wr16(ram, note + 0x20, 1);
    out(0x2A2A00, {sp, 0x32A838, rd16(ram, note + 0x26)});
    put(ram, note + 0x10, ee::int_to_f(0x260 - s32(out(0x22C2B0, {1, sp}))));
}

void force_notes_frame(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 blk = out(0x25C020);
    for (u32 note = rd32(ram, blk + 0x1B50), next; note != 0; note = next) {
        next = rd32(ram, note + 4);
        const u32 kind = rd16(ram, note + 0x20);
        if (kind > 2)
            continue;
        if (kind == 0) // points rise from where they were won
            put(ram, note + 0x14, real(ram, note + 0x14) + lit(0x41A00000));
        bump16(ram, note + 0x24, -1);
        if (rd16(ram, note + 0x24) != 0)
            continue;
        if (kind != 0 && rd16(ram, note + 0x22) >= rd32(ram, blk + 0x1B58))
            wr32(ram, blk + 0x1B58, 0);
        out(0x25C610, {note});
    }
    if (s16(rd16(ram, blk + 0x1DE0)) <= 0)
        return;
    bump16(ram, blk + 0x1DE0, -1);
    const s32 left = s16(rd16(ram, blk + 0x1DE0));
    if (left < 12) {
        bump16(ram, blk + 0x1DE4, -20);
    } else {
        bump16(ram, blk + 0x1DE4, 20);
        if (s16(rd16(ram, blk + 0x1DE4)) > 0) {
            wr16(ram, blk + 0x1DE4, 0);
            bump16(ram, blk + 0x1DE6, -8);
            if (s16(rd16(ram, blk + 0x1DE6)) < 0)
                wr16(ram, blk + 0x1DE6, 0);
        }
    }
    if (left <= 0)
        wr16(ram, blk + 0x1DE2, 0);
}

void force_beaten(std::span<u8> ram, StepCall call, u32 name, u32 move, u32 kind) {
    const Out out{ram, call};
    const auto many = [&] { return rd32(ram, kResults) + 0x8564 + 4 * rd32(ram, kFlow + 0x30); };
    if (s32(rd32(ram, many())) >= 0x169 || out(0x2632B0) != 0 || out.demo())
        return;
    const u32 to = rd32(ram, kResults) + 0x7350 + 12 * rd32(ram, many());
    wr32(ram, to, move != 0 ? rd32(ram, move + 4) : 0);
    wr32(ram, to + 4, name);
    wr16(ram, to + 8, u16(kind));
    bump32(ram, many(), 1);
}

void force_last_move(std::span<u8> ram, StepCall call, u32 move) {
    const Out out{ram, call};
    if (out(0x2632B0) != 0 || move == 0)
        return;
    const auto text = [&] { return rd32(ram, kResults) + 0x8460 + 64 * rd32(ram, kFlow + 0x30); };
    const u32 to = rd32(ram, kResults) + 0x8430 + 12 * rd32(ram, kFlow + 0x30);
    out(0x22B1C0, {text(), rd32(ram, move + 4)});
    wr32(ram, to, text());
}

void force_enemy_enter(std::span<u8> ram, StepCall call, u32 enemy, u32 player, u32 sp) {
    const Out out{ram, call};
    const u32 blk = block(ram), source = rd32(ram, enemy), place = rd32(ram, source), who = rd32(ram, enemy + 4);
    const F near = lit(0x44480000); // 800
    for (u32 b = 0; b < 12; b += 4)
        wr32(ram, sp + b, rd32(ram, place + b));
    wr32(ram, sp + 12, kOne);
    bool room = !(out.real(0x1D4800, {sp, rd32(ram, blk + 0x7A8) + 0xE00}) < near);
    for (u32 one = rd32(ram, blk + 0x1B0); one != 0; one = rd32(ram, one + 12)) { // the first other one that stands, no further
        const u32 other = rd32(ram, one + 4);
        if (ram[other + 0x19B] == 0 || rd16(ram, other + 0x27E) >= 60 || one == enemy)
            continue;
        if (out.real(0x1D4800, {who + 0xE00, other + 0xE00}) < near)
            room = false;
        break;
    }
    if (!room && out(0x2632B0) == 0)
        return; // someone stands there: try again next frame
    const auto fill = [&] {
        wr32(ram, who + 0x6C0, u32(rd16(ram, source + 0xC)) << 16);
        wr32(ram, who + 0x6BC, u32(rd16(ram, source + 0xC)) << 16);
    };
    const auto turn = [&](u32 constants) {
        wr16(ram, who + 0xE, rd16(ram, place + 0xE));
        wr16(ram, who + 0x7E, rd16(ram, place + 0xE));
        put(ram, who + 0x20, place_heading(ram, place, constants));
    };
    fill();
    ram[who + 0x19B] = 1;
    turn(0x355E54);
    out(0x259E00, {who, sp});
    u32 rival = player;
    if (out.state() == 0x15) {
        rival = rd32(ram, kFighters);
        if (ram[rival + 0x19D] != 0)
            rival = rd32(ram, kFighters + 4);
    }
    const s32 moves = s32(out(0x1B9E28)), pick = rd16(ram, source + 0xA) + 3;
    const u32 move = out(0x1B9E30, {moves != 0 ? u32(pick % moves) : u32(pick)});
    out(0x19A248, {who, rival, who + 0xE00, move});
    turn(0x355E68);
    out(0x259EC0, {who, sp});
    s32 level = rd16(ram, source + 0x14);
    switch (out(0x197B18)) { // the difficulty
    case 0: level -= 2; break;
    case 1: break;
    case 2: level += 1; break;
    case 3: level += 2; break;
    default: level += 3; break;
    }
    out(0x1D3948, {who, u32(level < 0 ? 0 : level > 7 ? 7 : level)});
    fill();
    wr16(ram, enemy + 0x16, rd16(ram, source + 0xE));
    wr16(ram, enemy + 0x1E, rd16(ram, source + 0x18));
    out(0x25B148, {who, rd16(ram, source + 8)});
    out(0x197EC0, {who});
    out(0x25A080, {who});
    ram[who + 0x19B] = 1;
    wr16(ram, enemy + 0x1A, 0);
    wr16(ram, enemy + 0x18, 0);
}

void force_enemy_frame(std::span<u8> ram, StepCall call, u32 enemy) {
    const Out out{ram, call};
    const u32 who = rd32(ram, enemy + 4), source = rd32(ram, enemy), blk = block(ram);
    if (ram[who + 0x19B] == 0) { // not out yet
        bump16(ram, enemy + 0x18, 1);
        if (rd16(ram, enemy + 0x18) >= rd16(ram, source + 0x16))
            out(0x25E7A8, {enemy, rd32(ram, blk + 0x7A8)});
        return;
    }
    const u32 state = rd16(ram, enemy + 0x12);
    if (state == 0 && health(ram, who) > 0) {
        bump16(ram, enemy + 0x18, 1);
        bump16(ram, enemy + 0x14, 1);
        const u32 worth = rd16(ram, enemy + 0x16); // a leader is worth less by the frame, down to a tenth
        if (rd16(ram, source + 0x10) == 1 && rd16(ram, source + 0xE) / 10u < worth && worth >= 2)
            wr16(ram, enemy + 0x16, u16(worth - 1));
    } else if (state == 0) { // beaten
        wr16(ram, enemy + 0x14, 0);
        wr16(ram, enemy + 0x12, 1);
        wr16(ram, enemy + 0x1A, 0);
        bump32(ram, blk + 0x1B4, -1);
        wr32(ram, blk + 0x798, 0);
        bump32(ram, blk + 0x79C, 1);
        copy16(ram, blk + 0x1760, who + 0xE00);
        if (!out.demo())
            bump32(ram, blk + 0x1780, rd16(ram, enemy + 0x16));
        const s32 seconds = s16(rd16(ram, enemy + 0x1E));
        if (seconds > 0 && !out.demo()) {
            add_time(ram, seconds);
            out(0x25EBB8, {u32(seconds)});
        }
    } else if (state == 1) { // down: three seconds, then back among the waiting
        const u32 player = rd32(ram, blk + 0x7A8);
        if (rd32(ram, who + 0x144) == 0) {
            const u16 hit = u16(rd16(ram, enemy + 0x1A) | ram[player + 0x260]);
            wr16(ram, enemy + 0x1A, hit);
            if (hit == 0 && rd32(ram, player + 0x140) != 0)
                wr32(ram, who + 0x144, rd32(ram, player + 0x140));
        }
        if (ram[who + 0x257] != 0 && !out.demo())
            note_hit(out, blk, who);
        bump16(ram, enemy + 0x14, 1);
        if (rd16(ram, enemy + 0x14) >= 0xB5) {
            out(0x262E48, {source + 0x1A, rd32(ram, who + 0x144), rd16(ram, source + 8)});
            out(0x25CB48, {enemy});
            wr16(ram, enemy + 0x1C, 0);
        }
    }
}

void line_plane_drop(std::span<u8> ram, u32 to, u32 normal, u32 on, u32 from) {
    const F nx = real(ram, normal), ny = real(ram, normal + 4), nz = real(ram, normal + 8);
    const auto against = [&](u32 p) { return -(nx * real(ram, p)) - ny * real(ram, p + 4) - nz * real(ram, p + 8); };
    const F square = nx * nx + ny * ny + nz * nz;
    const F by = against(from) - against(on);
    const F x = by * nx / square + real(ram, from);
    put(ram, to, x);
    put(ram, to + 4, by * real(ram, normal + 4) / square + real(ram, from + 4));
    const F z = by * real(ram, normal + 8), last = real(ram, from + 8);
    wr32(ram, to + 12, kOne);
    put(ram, to + 8, z / square + last);
}

u32 force_item_wall(std::span<u8> ram, StepCall call, u32 at, u32 last, u32 speed, u32 sp, F radius) {
    const Out out{ram, call};
    const u32 found = 0x2C5600, query = sp + 0x10, middle = sp + 0x90, here = sp + 0xD0, there = sp + 0xE0, hit = sp + 0x100;
    const u32 quad = sp + 0x110, wide = sp + 0x150, in = sp + 0x190, gap = sp + 0x1A0, face = sp + 0x1B0, way = sp + 0x1D0;
    const u32 edge = sp + 0x1E0, by = sp + 0x1F0, spot = sp + 0xF0;
    const F half = lit(kHalf);
    u32 touched = 0;
    out(0x1D59D8, {middle});
    copy16(ram, middle + 0x30, at);
    wr32(ram, middle + 0x34, kHundred);
    out(0x1D5990, {query, middle});
    put(ram, query + 0x40, radius);
    wr32(ram, query + 0x70, 2); // a ball
    out(0x1952B0, {0, query});
    for (u32 item = found; item != rd32(ram, found + 0x7F8); item += 8) {
        const u32 body = rd32(ram, item), kind = rd32(ram, body + 0x40);
        if (kind != 3 && kind != 9)
            continue;
        const u32 quads = rd32(ram, body + 0x44) + (kind == 3 ? 0x10 : 0);
        if (quads == 0)
            continue;
        const s32 many = s32(rd32(ram, quads));
        for (s32 k = 0; k < many; k++) {
            const u32 wall = quads + 0x10 + 0x50 * u32(k);
            if (ee::abs(real(ram, wall + 4) - real(ram, wall + 0x24)) < lit(kHundred))
                continue; // lies flat
            copy16(ram, here, at);
            copy16(ram, there, last);
            wr32(ram, here + 4, kHundred);
            wr32(ram, there + 4, kHundred);
            put(ram, face, -real(ram, wall + 0x40));
            wr32(ram, face + 4, 0);
            put(ram, face + 8, -real(ram, wall + 0x48));
            wr32(ram, face + 12, kOne);
            out(0x1D4E90, {face, face});
            out(0x1D4DD8, {in, face}, {(-radius).bits});
            wr32(ram, in + 12, 0);
            out(0x1D4CF8, {quad, wall, in}); // the wall, a radius nearer
            const auto side = [&](u32 point) {
                out(0x1D4D38, {gap, quad, point});
                wr32(ram, gap + 4, 0);
                return out.real(0x1D4F78, {face, gap});
            };
            const F now = side(here), before = side(there);
            if (!(now * before <= F()) || !(now <= F()))
                continue;
            for (u32 c = 1; c < 4; c++)
                out(0x1D4CF8, {quad + 16 * c, wall + 16 * c, in});
            out(0x1D4D38, {way, there, here});
            wr32(ram, way + 12, kOne);
            out(0x1D4E90, {way, way});
            if (ee::abs(out.real(0x1D4F78, {face, way})) < real(ram, 0x355F0C))
                out(0x1B74D0, {hit, quad, face, here});
            else
                out(0x1B7678, {hit, face, quad, there, here});
            F most_x = real(ram, 0x3574CC), most_z = most_x, least_x = real(ram, 0x3574C8), least_z = least_x;
            for (u32 c = 0; c < 4; c++) {
                const F x = real(ram, wall + 16 * c), z = real(ram, wall + 16 * c + 8);
                most_x = most_x < x ? x : most_x;
                least_x = x < least_x ? x : least_x;
                most_z = most_z < z ? z : most_z;
                least_z = z < least_z ? z : least_z;
            }
            const F x = (most_x + least_x) * half, z = (most_z + least_z) * half;
            for (u32 c = 0; c < 4; c++) { // and a radius wider
                put(ram, edge, real(ram, wall + 16 * c) - x);
                wr32(ram, edge + 4, 0);
                put(ram, edge + 8, real(ram, wall + 16 * c + 8) - z);
                wr32(ram, edge + 12, kOne);
                out(0x1D4E90, {edge, edge});
                out(0x1D4DD8, {edge, edge}, {radius.bits});
                out(0x1D4CF8, {wide + 16 * c, quad + 16 * c, edge});
            }
            if (out(0x1B74F8, {wide, face, hit}) == 0)
                continue;
            out(0x1D4D58, {hit, hit, face});
            touched = 1;
            copy16(ram, here, hit);
            copy16(ram, spot, hit);
            out(0x1D4D58, {by, at, spot});
            put(ram, speed, real(ram, speed) + real(ram, by));
            put(ram, speed + 8, real(ram, speed + 8) + real(ram, by + 8));
            wr32(ram, at, rd32(ram, spot));
            wr32(ram, at + 8, rd32(ram, spot + 8));
        }
    }
    return touched;
}

void force_item_frame(std::span<u8> ram, StepCall call, u32 item, u32 player) {
    const Out out{ram, call};
    const u32 source = rd32(ram, item), kind = rd16(ram, source + 8), state = rd16(ram, item + 0x80);
    const u32 at = item + 0x60, speed = item + 0x50;
    const auto tick = [&] {
        bump16(ram, item + 0x82, -1);
        if (rd16(ram, item + 0x82) == 0)
            out(0x25CF78, {item});
    };
    if (state == 1) { // taken: it rises
        put(ram, at + 4, real(ram, at + 4) + lit(0x41A00000));
        tick();
        return;
    }
    if (state != 0)
        return;
    const F radius = real(ram, kItemHeight + 4 * kind);
    const F floor = out.real(0x189D18, {at}) + radius;
    const F fall = real(ram, speed + 4);
    if (real(ram, at + 4) < floor) {
        put(ram, at + 4, floor);
        if (real(ram, 0x355E20) < fall)
            wr32(ram, speed + 4, 0);
        else
            put(ram, speed + 4, ee::abs(fall) * real(ram, 0x355E24));
    } else {
        put(ram, speed + 4, fall + real(ram, 0x355E28));
    }
    const F slow = real(ram, 0x355E2C);
    put(ram, speed + 8, real(ram, speed + 8) * slow);
    put(ram, speed, real(ram, speed) * slow);
    out(0x1D4CF8, {at, at, speed});
    if (out(0x2614D8, {at, item + 0x70, speed}, {radius.bits}) != 0) {
        wr32(ram, speed, 0);
        wr32(ram, speed + 8, 0);
    }
    const F x = real(ram, at) - real(ram, player + 0xE00), z = real(ram, at + 8) - real(ram, player + 0xE08);
    if (x * x + z * z < real(ram, 0x355E30) && health(ram, player) > 0 && !out.demo() && out(0x197A28) != 0x13 && kind <= 4) {
        const auto take = [&] {
            wr16(ram, item + 0x80, 1);
            wr16(ram, item + 0x82, 60);
        };
        const u32 taken = block(ram) + 0x1DC6 + 2 * kind;
        if (kind < 3) { // food
            const u32 worth = rd16(ram, source + 0xA);
            bump32(ram, player + 0x6BC, s32(worth << 16));
            bump32(ram, block(ram) + 0x1780, s32(worth));
            if (s32(rd32(ram, player + 0x6C0)) < health(ram, player))
                wr32(ram, player + 0x6BC, rd32(ram, player + 0x6C0));
            bump16(ram, taken, 1);
            take();
            if (kind != 2)
                out(0x2248D0, {0x10A7, 0, 0x100});
            else
                out(0x2248A0, {0x10D3, 0, 0x100});
        } else {
            take();
            if (!out.demo())
                bump16(ram, taken, 1);
            if (kind == 3) {
                wr32(ram, block(ram) + 0x1DB8, 1);
                out(0x2248D0, {0x10A6, 0, 0x10F});
            } else {
                out(0x2248A0, {0x1115, 0, 0x100});
            }
        }
    }
    tick();
}

namespace {

u32 find_part(const Out& out, u32 id) {
    const u32 list = out(0x2062F0);
    return list == 0 ? 0 : out(0x206408, {list, id});
}

void door_sound(const Out& out) {
    if (rd32(out.ram, block(out.ram) + 0x1DD4) < 3) // as the stage comes on, silent
        return;
    const u32 stage = out(0x197A98);
    if (stage == 12)
        out(0x2248D0, {0x110C, 0, 0x10F});
    else if (stage == 14 || stage == 15)
        out(0x2248D0, {0x110D, 0, 0x10F});
}

void door_to(const Out& out, u32 id, u8 from, u8 to) {
    const u32 part = find_part(out, id);
    if (part == 0)
        return;
    const u32 door = rd32(out.ram, part);
    if (out.ram[door + 0x5D] == from)
        door_sound(out);
    out.ram[door + 0x5D] = to;
}

// Puts a fighter of the player's side (the player, the partner) on a place, in its first stance.
void put_side(const Out& out, u32 who, u32 place, u32 constants) {
    const auto ram = out.ram;
    wr32(ram, who, rd32(ram, place));
    wr32(ram, who + 4, 0);
    wr32(ram, who + 0x14, rd32(ram, place));
    wr32(ram, who + 8, rd32(ram, place + 8));
    wr32(ram, who + 0x1C, rd32(ram, place + 8));
    wr16(ram, who + 0xE, rd16(ram, place + 0xE));
    wr16(ram, who + 0x7E, rd16(ram, place + 0xE));
    put(ram, who + 0x20, place_heading(ram, place, constants));
    wr32(ram, who + 0xE00, rd32(ram, who));
    wr32(ram, who + 0xE08, rd32(ram, who + 8));
}

void item_drop(const Out& out, u32 act) {
    const auto ram = out.ram;
    const u32 blk = block(ram);
    if (rd32(ram, blk + 0x760) == 0 || (rd16(ram, act + 10) == 0 && rd32(ram, act + 4) == 0))
        return;
    const u32 item = out(0x25CFE0, {rd32(ram, blk + 0x760)}), at = item + 0x60, speed = item + 0x50;
    const F hundred = lit(kHundred), half = lit(kHalf), some = lit(0x42960000), least = lit(0x41C80000);
    const auto chance = [&] { return out.real(0x1D4520); };
    wr32(ram, item, act + 4);
    out(0x1D59D8, {item + 0x10});
    const u32 kind = rd16(ram, act + 4 + 8);
    if (rd16(ram, act + 10) == 0) { // on its place
        const u32 place = rd32(ram, act + 4);
        wr32(ram, at, rd32(ram, place));
        wr32(ram, at + 8, rd32(ram, place + 8));
        const F floor = out.real(0x189D18, {at});
        for (u32 b = 0; b < 16; b += 4)
            wr32(ram, speed + b, 0);
        put(ram, at + 4, real(ram, place + 4) + floor + real(ram, kItemHeight + 4 * kind));
        copy16(ram, item + 0x70, at);
    } else { // where the last enemy fell
        const u32 player = rd32(ram, blk + 0x7A8);
        for (u32 b = 0; b < 12; b += 4)
            wr32(ram, at + b, rd32(ram, blk + 0x1760 + b));
        copy16(ram, item + 0x70, player + 0xE00);
        if (rd16(ram, act + 0x12) == 1) { // any way
            const auto either = [&] {
                const F c = chance() - half;
                return (c + c) * hundred;
            };
            put(ram, speed, either());
            put(ram, speed + 4, chance() * hundred);
            put(ram, speed + 8, either());
        } else { // to the player
            out(0x1D4D38, {speed, player + 0xE00, at});
            wr32(ram, speed + 4, 0);
            out(0x1D4E90, {speed, speed});
            const F x = chance() * some + least;
            put(ram, speed, real(ram, speed) * x);
            put(ram, speed + 4, chance() * hundred);
            const F z = chance() * some + least;
            put(ram, speed + 8, real(ram, speed + 8) * z);
        }
        wr32(ram, speed + 12, 0);
    }
    wr32(ram, at + 12, kOne);
    if (real(ram, at + 4) < F())
        wr32(ram, at + 4, 0);
    wr16(ram, item + 0x82, rd16(ram, act + 0x10));
    if (kind == 1 || kind == 2)
        out(0x2248D0, {kind == 1 ? 0x1111u : 0x1110u, 0, 0x10F});
}

void enemy_call(const Out& out, u32 act) {
    const auto ram = out.ram;
    const u32 blk = block(ram);
    if (rd32(ram, blk + 0x1AC) == 0) // nobody waits: one that is down makes room
        for (u32 enemy = rd32(ram, blk + 0x1B0); enemy != 0; enemy = rd32(ram, enemy + 12)) {
            const u32 who = rd32(ram, enemy + 4), source = rd32(ram, enemy);
            if (health(ram, who) > 0 || ram[who + 0x19B] == 0)
                continue;
            out(0x262E48, {source + 0x1A, rd32(ram, who + 0x144), rd16(ram, source + 8)});
            out(0x25CB48, {enemy});
            wr16(ram, enemy + 0x1C, 0);
            break;
        }
    if (rd32(ram, blk + 0x1AC) == 0 || rd32(ram, act + 4) == 0)
        return;
    const u32 enemy = out(0x25CBD0, {rd32(ram, blk + 0x1AC)}), who = rd32(ram, enemy + 4);
    wr32(ram, enemy, act + 4);
    wr32(ram, who + 0x144, 0);
    wr32(ram, who + 0x6BC, 0);
    ram[who + 0x19B] = 0;
    wr16(ram, who + 0x27E, 60);
    if (rd16(ram, act + 0x1A) == 0)
        out(0x25E7A8, {enemy, rd32(ram, block(ram) + 0x7A8)});
}

void partner_enter(const Out& out, u32 act) {
    const auto ram = out.ram;
    const u32 blk = block(ram), who = rd32(ram, blk + 0x1754), place = rd32(ram, act + 4);
    if (who == 0 || place == 0)
        return;
    ram[who + 0x19B] = 1;
    wr32(ram, blk + 0x1758, 1);
    put_side(out, who, place, 0x355E7C);
    u32 rival;
    if (out.state() == 0x15)
        rival = out(0x1B9E08, {0});
    else
        rival = rd32(ram, ram[rd32(ram, kFighters) + 0x19D] != 0 ? kFighters + 4 : kFighters);
    out(0x19A248, {who, rival, who + 0xE00, rd32(ram, who + 0x54)});
    out(0x182430, {who});
    out(0x1833D0, {who});
    out(0x182B08, {who});
    wr32(ram, who + 0x144, 0);
    wr16(ram, block(ram) + 0x174E, 0);
}

void player_place(const Out& out, u32 act) {
    const auto ram = out.ram;
    const u32 who = rd32(ram, block(ram) + 0x7A8), place = rd32(ram, act + 4);
    if (who == 0 || place == 0)
        return;
    put_side(out, who, place, 0x355E90);
    u32 rival;
    if (out.state() == 0x15)
        rival = out(0x1B9E08, {0});
    else
        rival = rd32(ram, ram[rd32(ram, kFighters) + 0x19D] == 1 ? kFighters : kFighters + 4);
    out(0x19A248, {who, rival, who + 0xE00, rd32(ram, who + 0x54)});
}

void enemy_give_up(std::span<u8> ram, u32 enemy) {
    wr32(ram, rd32(ram, enemy + 4) + 0x6BC, 0);
    wr16(ram, enemy + 0x16, 0);
    wr16(ram, enemy + 0x1E, 0);
}

void event_act(const Out& out, u32 act) {
    const auto ram = out.ram;
    const u32 blk = block(ram), n = rd16(ram, act + 4), m = rd16(ram, act + 6);
    const auto part_word = [&](u32 at, u8 to) {
        if (const u32 part = find_part(out, n); part != 0)
            ram[rd32(ram, rd32(ram, rd32(ram, part) + 0x58) + 0x6C) + at] = to;
    };
    const auto enemies = [&](auto&& each) {
        for (u32 enemy = rd32(ram, blk + 0x1B0); enemy != 0; enemy = rd32(ram, enemy + 12))
            each(enemy);
    };
    switch (rd16(ram, act + 0x40)) {
    case 1: { // the next goal
        const u32 to = out(0x25C020), place = rd32(ram, act + 4);
        wr32(ram, to + 0x7B4, 0);
        wr32(ram, to + 0x7B0, rd32(ram, place));
        wr32(ram, to + 0x7BC, kOne);
        wr32(ram, to + 0x7B8, rd32(ram, place + 8));
        break;
    }
    case 2: enemy_call(out, act); break;
    case 3: partner_enter(out, act); break;
    case 4:
        if (out.state() != 0x13)
            item_drop(out, act);
        break;
    case 5: door_to(out, n, 3, 0); break;
    case 6: // at once, or later
        if (m == 0) {
            door_to(out, n, 2, 1);
            break;
        }
        for (u32 slot = blk + 0x1DE8; slot < blk + 0x1DF8; slot += 4)
            if (rd16(ram, slot + 2) == 0) {
                wr16(ram, slot + 2, u16(m + 1));
                wr16(ram, slot, u16(n));
                break;
            }
        break;
    case 8: // a barrel
        if (rd32(ram, blk + 0x78C) != 0 && rd32(ram, act + 4) != 0) {
            const u32 barrel = out(0x25D670, {rd32(ram, blk + 0x78C)}), who = rd32(ram, barrel + 4);
            wr32(ram, barrel, act + 4);
            out(0x189D18, {who + 0xE00});
            out(0x197EC0, {who});
            out(0x25A080, {who});
            ram[who + 0x19B] = 1;
        }
        break;
    case 9: player_place(out, act); break;
    case 10: // the clock
        if (m == 0) {
            wr32(ram, kTime, n * 60);
        } else if (m == 1) {
            add_time(ram, s32(n));
            out(0x25EBB8, {n});
        }
        break;
    case 11: part_word(0x1E, 1); break;
    case 12:
        part_word(0x1D, 0);
        if (out(0x197A98) == 13)
            wr32(ram, blk + 0x1DD8, 1);
        break;
    case 13:
        if (const u32 barrel = rd32(ram, blk + 0x790); barrel != 0 && rd16(ram, barrel + 0x12) == 0) {
            ram[rd32(ram, barrel + 4) + 0x19B] = 0;
            wr16(ram, barrel + 0x12, 1);
            out(0x25D608, {barrel});
        }
        break;
    case 14: out(0x2529D0, {1}); break;
    case 15:
        enemies([&](u32 enemy) {
            if (rd16(ram, rd32(ram, enemy) + 6) == n)
                enemy_give_up(ram, enemy);
        });
        break;
    case 16: wr16(ram, blk + 0x1DBC + 2 * (n % 5), u16(m)); break;
    case 17: wr32(ram, blk + 0x1DB0, n == 0 ? 0xFFFFFFFFu : n); break;
    case 18: wr32(ram, blk + 0x1DB0, 0); break;
    case 19:
        enemies([&](u32 enemy) {
            if (health(ram, rd32(ram, enemy + 4)) > 0)
                enemy_give_up(ram, enemy);
        });
        break;
    case 20: part_word(0x1D, 1); break;
    case 22: wr32(ram, blk + 0x1DB4, n == 0 ? 0xFFFFFFFFu : n); break;
    case 23: wr32(ram, blk + 0x1DB4, 0); break;
    case 24:
        if (const u32 part = find_part(out, n); part != 0)
            ram[rd32(ram, part) + 0x5C] |= 2;
        break;
    default: break;
    }
}

} // namespace

void force_event(std::span<u8> ram, StepCall call, u32 event, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kTests[8] = {0, 0x25E208, 0x25E240, 0x25E328, 0x25E490, 0x25E548, 0x25E5B8, 0x25E678};
    const u32 flag = sp + 0x10;
    wr32(ram, flag, 1);
    if (out.state() == 0x13 || out(0x2632B0) != 0)
        return;
    for (; event != 0; event = rd32(ram, event)) {
        wr32(ram, flag, rd16(ram, event + 14) == 0 && rd16(ram, event + 12) != 0 ? 0 : 1); // used up
        for (u32 test = rd32(ram, event + 4); test != 0; test = rd32(ram, test))
            if (const u32 kind = rd16(ram, test + 12); kind >= 1 && kind <= 7)
                out(kTests[kind], {test, flag});
        if (rd32(ram, flag) == 0)
            continue;
        if (rd16(ram, event + 14) != 0)
            bump16(ram, event + 14, -1);
        for (u32 act = rd32(ram, event + 8); act != 0; act = rd32(ram, act))
            event_act(out, act);
    }
}

void force_frame(std::span<u8> ram, StepCall call, u32 player, u32 sp) {
    const Out out{ram, call};
    const u32 blk = out(0x25C020), nearest = blk + 0x7A4, least = blk + 0x7A0;
    wr32(ram, block(ram) + 0x1DB8, 0);
    if (out(0x1978A0) == 6)
        return;
    wr32(ram, nearest, rd32(ram, blk + 0x1758) != 0 ? blk + 0x1734 : blk + 0x7C0);
    wr32(ram, least, rd32(ram, 0x357470));
    const auto nearer = [&](u32 who, u32 entry) {
        const F far = out.real(0x1D47A0, {player + 0xE00, who + 0xE00});
        if (far < real(ram, least)) {
            wr32(ram, nearest, entry);
            put(ram, least, far);
        }
    };
    if (!out.paused())
        for (u32 enemy = rd32(ram, blk + 0x1B0), next; enemy != 0; enemy = next) {
            next = rd32(ram, enemy + 12);
            out(0x25CC60, {enemy});
            if (rd16(ram, enemy + 0x12) == 0)
                nearer(rd32(ram, enemy + 4), enemy);
        }
    const u32 partner = rd32(ram, blk + 0x1754);
    if (rd32(ram, blk + 0x1758) == 0) { // the partner waits beside the player
        const s32 turn = u16(-s32(s16(rd16(ram, player + 0x7E))));
        const auto angle = [&](u32 k) { return ee::int_to_f(turn > 0x7FFF ? turn - 0x10000 : turn) * real(ram, turn > 0x7FFF ? k + 4 : k); };
        const F across = real(ram, 0x32A8D0), along = real(ram, 0x32A8D8);
        const F sin = out.real(0x297B30, {}, {angle(0x355ED4).bits});
        const F cos = out.real(0x297988, {}, {angle(0x355EDC).bits});
        const u32 floor_at = out(0x1897B8, {u32(s32(s16(rd16(ram, partner + 0x3C))))});
        const u32 bones = rd32(ram, rd32(ram, player + 0xF08) + 0x18C);
        const F x = across * cos - along * sin + real(ram, bones + 0x2B0);
        const F z = across * sin + along * cos + real(ram, bones + 0x2B8);
        put(ram, partner, x);
        put(ram, partner + 0xE00, x);
        put(ram, partner + 8, z);
        put(ram, partner + 0xE08, z);
        const F floor = out.real(0x189D18, {partner + 0xE00});
        put(ram, floor_at, floor);
        put(ram, partner + 0xE04, floor + real(ram, 0x355EE4));
        copy16(ram, rd32(ram, rd32(ram, partner + 0xF08) + 0x18C) + 0x220, partner + 0xE00);
    } else if (health(ram, partner) > 0) {
        nearer(partner, blk + 0x1734);
        if (!out.paused())
            bump16(ram, blk + 0x174C, 1);
    } else {
        const u32 self = rd32(ram, blk + 0x7A8);
        wr16(ram, blk + 0x174E, u16(rd16(ram, blk + 0x174E) | ram[self + 0x260]));
        const u32 move = rd32(ram, self + 0x140);
        if (rd16(ram, blk + 0x174E) == 0 && move != 0 && ram[rd32(ram, self + 0xC0) + 0x30] != 0)
            out(0x262FF8, {move});
    }
    if (!out.paused()) {
        for (u32 item = rd32(ram, blk + 0x764), next; item != 0; item = next) {
            next = rd32(ram, item + 8);
            out(0x25D050, {item, player});
        }
        out(0x25C6C8);
    }
    const bool stopped = out.paused();
    wr32(ram, blk + 0x175C, 0);
    if (!stopped) {
        if (const u32 mode = out(0x197A28); mode != 0x12 && mode != 0x13)
            for (u32 zone = rd32(ram, rd32(ram, blk + 4) + 4); zone != 0; zone = rd32(ram, zone)) {
                const u32 box = rd32(ram, zone + 4), gap = sp + 0x60, turned = sp + 0x20;
                if (box == 0)
                    continue;
                for (u32 b = 0; b < 12; b += 4)
                    put(ram, gap + b, real(ram, player + 0xE00 + b) - real(ram, box + b));
                wr32(ram, gap + 12, rd32(ram, player + 0xE0C));
                out(0x1D6918, {turned}, {rd32(ram, box + 0x1C)});
                out(0x1D5750, {gap, turned, gap});
                if (ee::abs(real(ram, gap)) < real(ram, box + 0x10) && ee::abs(real(ram, gap + 8)) < real(ram, box + 0x18))
                    out(0x25ECC0, {rd32(ram, zone + 8)});
            }
        for (u32 slot = blk + 0x1DE8; slot < blk + 0x1DF8; slot += 4) {
            if (rd16(ram, slot + 2) == 0)
                continue;
            bump16(ram, slot + 2, -1);
            if (rd16(ram, slot + 2) != 1)
                continue;
            door_to(out, rd16(ram, slot), 2, 1);
            wr16(ram, slot + 2, 0);
        }
        if (out.state() != 0x11) {
            bump32(ram, blk + 0x798, 1);
            bump32(ram, blk + 0x1DD4, 1);
        }
        for (u32 at : {0x1DB0u, 0x1DB4u})
            if (s32(rd32(ram, blk + at)) > 0)
                bump32(ram, blk + at, -1);
        // The arrow to the goal turns after it.
        const u32 want = blk + 0x1DF8, shown = blk + 0x1DFC;
        out(0x1D4D38, {sp, blk + 0x7B0, rd32(ram, blk + 0x7A8) + 0xE00});
        const F way = out.real(0x297EA8, {}, {rd32(ram, sp), rd32(ram, sp + 8)});
        put(ram, want, way);
        if (rd32(ram, blk + 0x1DD4) < 2)
            put(ram, shown, way);
        F by = real(ram, want) - real(ram, shown);
        if (real(ram, 0x355EE8) < by)
            by = by - real(ram, 0x355EEC);
        else if (by < real(ram, 0x355EF0))
            by = by + real(ram, 0x355EF4);
        if (real(ram, 0x355EF8) < by)
            by = real(ram, 0x355EF8);
        if (by < real(ram, 0x355EFC))
            by = real(ram, 0x355EFC);
        put(ram, shown, out.real(0x251940, {}, {(real(ram, shown) + by).bits}));
        if (rd32(ram, blk + 0x1DD8) != 0) { // stage 13's way out
            copy16(ram, sp, 0x32A8E0);
            if (out.real(0x1D4800, {rd32(ram, blk + 0x7A8) + 0xE00, sp}) < real(ram, 0x355F00))
                bump32(ram, blk + 0x1DD8, 1);
            if (const u32 part = find_part(out, 100);
                part != 0 && rd32(ram, rd32(ram, rd32(ram, rd32(ram, part) + 0x58) + 0x6C) + 0x14) == 0)
                wr32(ram, blk + 0x1DD8, 0);
        }
    }
    if (rd32(ram, blk + 0x1780) > 999999)
        wr32(ram, blk + 0x1780, 999999);
}

} // namespace t4r::fight
