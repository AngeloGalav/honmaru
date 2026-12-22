// Tekken Force's start: the script's links, the lists, the panel (J8.7), ported from docs/specs/tekken_force.md §5.

#include "fight/force_setup.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

constexpr u32 kForce = 0x357468, kFighters = 0x2A9420, kResults = 0x3574F8, kStage = 0x2A8C28;
constexpr u32 kOne = 0x3F800000;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

// The place with this id among the stage's: 16 bytes each, 0 when there is none.
u32 find_place(ByteSpan ram, u32 places, u16 id) {
    const u32 count = rd16(ram, places + 6);
    for (u32 i = 0; i < count; i++)
        if (const u32 place = places + 0xC10 + 0x10 * i; rd16(ram, place + 0xC) == id)
            return place;
    return 0;
}

// A node in front of a list. `back` is its link to the one before, the next word the one after.
void put_first(std::span<u8> ram, u32 node, u32 back, u32 head) {
    wr32(ram, node + back, 0);
    const u32 first = rd32(ram, head);
    wr32(ram, node + back + 4, first);
    if (first != 0)
        wr32(ram, first + back, node);
    wr32(ram, head, node);
}

} // namespace

void force_open(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 blk = out(0x205CE8, {0x97});
    wr32(ram, kForce, blk);
    const u32 one = rd32(ram, kFighters), two = rd32(ram, kFighters + 4);
    const bool second = ram[one + 0x19D] != 0; // who plays
    wr32(ram, blk + 0x7A8, second ? two : one);
    wr32(ram, blk + 0x1754, second ? one : two);
    wr32(ram, blk + 0x1780, 0);
    // The stages' results (0x262D70), then the words of the drawing (0x263D48).
    const u32 all = out(0x205CE8, {0x97}), results = all + 0x1E10;
    wr32(ram, kResults, results);
    wr32(ram, all + 0xA370, results);
    for (u32 i = 0; i < 4; i++) {
        wr32(ram, all + 0xA374 + 4 * i, 0);
        wr32(ram, all + 0xA244 + 12 * i, 0);
        wr16(ram, results + 0x8438 + 12 * i, 0);
        wr32(ram, all + 0xA240 + 12 * i, 0);
    }
    for (u32 i = 0; i < 4; i++)
        wr32(ram, 0x2DDF70 + 4 * i, 0);
}

void force_script_links(std::span<u8> ram, StepCall call, u32 zones) {
    const u32 blk = Out{ram, call}(0x25C020);
    for (u32 zone = zones; zone != 0; zone = rd32(ram, zone)) {
        wr32(ram, zone + 4, 0);
        const u32 places = rd32(ram, blk + 8);
        for (u32 i = 0; i < rd16(ram, places + 4); i++) // its area
            if (rd32(ram, places + 0x30 * i + 0x30) == rd16(ram, zone + 0xC)) {
                wr32(ram, zone + 4, places + 0x30 * i + 0x10);
                break;
            }
        for (u32 event = rd32(ram, zone + 8); event != 0; event = rd32(ram, event)) {
            wr16(ram, event + 14, rd16(ram, event + 12));
            for (u32 act = rd32(ram, event + 8); act != 0; act = rd32(ram, act)) {
                const u32 kind = rd16(ram, act + 0x40);
                if (kind == 0 || (kind > 4 && kind != 8 && kind != 9))
                    continue;
                if (kind == 3) { // where the partner comes in
                    wr32(ram, blk + 0x1734, act + 4);
                    wr32(ram, blk + 0x177C, kOne);
                    for (u32 k = 0; k < 12; k += 4)
                        wr32(ram, blk + 0x1770 + k, 0);
                }
                const u32 place = find_place(ram, rd32(ram, blk + 8), rd16(ram, act + 8));
                wr32(ram, act + 4, place);
                if (kind == 1 && place != 0) { // a goal: a way point, once
                    const s32 n = s32(rd32(ram, blk + 0x1D5C));
                    if (n > 0x7F)
                        continue;
                    bool known = false;
                    for (s32 i = 0; i < n && !known; i++)
                        known = rd16(ram, rd32(ram, blk + 0x1B5C + 4 * u32(i)) + 0xC) == rd16(ram, place + 0xC);
                    if (!known) {
                        wr32(ram, blk + 0x1B5C + 4 * u32(n), place);
                        wr32(ram, blk + 0x1D5C, u32(n + 1));
                    }
                } else if (kind == 3 && place != 0) {
                    for (u32 k = 0; k < 12; k += 4)
                        wr32(ram, blk + 0x1770 + k, rd32(ram, place + k));
                } else if (kind == 4) {
                    if (rd16(ram, act + 0xC) > 4)
                        wr16(ram, act + 0xC, 0);
                } else if (kind == 9) {
                    wr32(ram, blk + 0x1DDC, place);
                }
            }
        }
    }
}

void force_script_check(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 blk = out(0x25C020);
    if (out(0x25C028) == 0)
        return;
    bool good = true;
    if (rd32(ram, rd32(ram, blk)) != kOne) { // another version of the stage's data: no script
        good = false;
        const u32 script = rd32(ram, blk + 4);
        wr32(ram, script, 0);
        wr32(ram, script + 4, 0);
        wr16(ram, script + 8, 0);
    }
    const u32 places = rd32(ram, blk + 8);
    if (const u32 version = rd16(ram, places); version != 1 && version != 2) {
        good = false;
        wr16(ram, places + 4, 0);
        wr16(ram, places + 6, 0);
    }
    wr16(ram, places, 2);
    if (!good)
        return;
    const u32 own = rd32(ram, kForce); // 0x25DA70
    wr32(ram, own + 0x1DDC, 0);
    wr32(ram, own + 0x1D5C, 0);
    out(0x25D6E0, {rd32(ram, rd32(ram, own + 4))});
    out(0x25D6E0, {rd32(ram, rd32(ram, own + 4) + 4)});
}

void force_marker_open(std::span<u8> ram, u32 m, u32 move) {
    wr16(ram, m + 0x3E, 0x10);
    wr32(ram, m + 0x4C, 8);
    wr32(ram, m + 0x6C0, 100);
    wr16(ram, m + 0x27E, 60);
    wr32(ram, m + 0xC0, move);
    wr32(ram, m + 0x6BC, 0);
    ram[m + 0x19B] = 0;
    ram[m + 0x254] = 0;
    const u32 first = rd32(ram, kFighters), stand = rd32(ram, first + 0x54);
    wr32(ram, m + 0x60, first);
    wr32(ram, m + 0x68, first);
    ram[m + 0x188] = 1;
    ram[m + 0x27C] = 0;
    for (u32 k : {0xB8u, 0x5Cu, 0x58u})
        wr32(ram, m + k, stand);
    wr16(ram, m + 0x2D0, 0);
    wr16(ram, m + 0x14C, 0);
    ram[m + 0x193] = 0;
}

void force_panel_open(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kPanel = 0x2DCDD0, kParts = 0x2DCDD8;
    const u32 list = rd32(ram, 0x357370);
    wr32(ram, kPanel + 4, list);
    wr32(ram, kPanel, 1);
    for (u32 i = 0; i < 24; i++) {
        const u32 part = out(0x2358F8, {list, rd32(ram, 0x32A940 + 4 * i)});
        wr32(ram, kParts + 4 * i, part);
        if (part == 0)
            wr32(ram, kPanel, 0);
    }
    if (rd32(ram, kPanel) == 0)
        return;
    const auto part = [&](u32 i) { return rd32(ram, kParts + 4 * i); };
    // Player 2: the bars go to the other side, once.
    if (ram[rd32(ram, kFighters + 4) + 0x19D] == 0 && ee::compare(rd32(ram, part(10) + 0x40), 0) < 0) {
        for (u32 i = 10; i < 17; i++)
            wr32(ram, part(i) + 0x40, ee::add(rd32(ram, part(i) + 0x40), 0x43C80000));
        for (u32 i : {8u, 9u})
            wr32(ram, part(i) + 0x40, rd32(ram, part(i) + 0x40) ^ 0x80000000);
        for (u32 i : {8u, 9u})
            out(0x1D4DB8, {part(i) + 0x10, part(i) + 0x10}, {0xBF800000});
    }
    wr32(ram, part(6) + 0x58, 1);
    wr32(ram, part(7) + 0x58, 1);
    for (u32 i = 0; i < 6; i++)
        out(0x1D5990, {0x2DD570 + 0x40 * (5 - i), part(11 + i) + 0x10});
    // Each bar's four corners, whole (0x261A60, 0x261A48).
    constexpr u32 kBars[6] = {1, 2, 4, 5, 6, 7};
    for (u32 bar = 0; bar < 6; bar++) {
        const u32 shape = rd32(ram, part(kBars[bar]) + 0x68), to = 0x2DCE40 + 0xC0 * bar;
        if (bar >= 4) {
            const u32 by = shape + 0x50;
            for (u32 k : {0xD0u, 0x90u, 0x10u, 0x50u})
                out(0x1D4D58, {shape + k, shape + k, by});
        }
        for (u32 c = 0; c < 4; c++) {
            const u32 from = shape + 0x40 * c, at = to + 0x30 * c;
            wr32(ram, at, from);
            for (u32 k = 0; k < 16; k += 4) {
                wr32(ram, at + 0x10 + k, rd32(ram, from + 0x10 + k));
                wr32(ram, at + 0x20 + k, rd32(ram, from + 0x30 + k));
            }
        }
        wr32(ram, 0x2DD2C0 + 4 * bar, ee::sub(rd32(ram, to + 0x40), rd32(ram, to + 0x10)));
        wr32(ram, 0x2DD2D8 + 4 * bar, ee::sub(rd32(ram, to + 0x50), rd32(ram, to + 0x20)));
    }
    for (u32 i = 0; i < 15; i++) {
        wr32(ram, 0x2DD2F0 + 4 * i, 0);
        for (u32 k = 0; k < 32; k += 4)
            wr32(ram, 0x2DD32C + 0x20 * i + k, 0);
        wr32(ram, 0x2DD52C + 4 * i, 0);
    }
}

void force_start(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 blk = out(0x25C020);
    if (out(0x25C028) == 0)
        return;
    out(0x25DBE8);
    u32 who = out(0x1B9E08, {0});
    const s32 others = s32(out(0x1B9DF8));
    wr32(ram, blk + 0x798, 0);
    wr32(ram, blk + 0x176C, kOne);
    for (u32 k : {0x79Cu, 0x1760u, 0x1764u, 0x1768u, 0x1ACu, 0x1B0u, 0x1B4u, 0x78Cu, 0x790u, 0x794u})
        wr32(ram, blk + k, 0);
    // The others: 13 enemies wait in a list, one barrel in its own.
    u32 enemies = 0, barrels = 0;
    for (s32 i = 0; i < others; i++, who += 0xF20) {
        const u32 body = rd32(ram, who + 0xF0C);
        const u16 what = rd16(ram, body + 0x14);
        if (what == 0) {
            ram[who + 0x19B] = 0;
            wr16(ram, who + 0x27E, 60);
            wr32(ram, who + 0x6BC, 0);
            if (enemies < 13) {
                const u32 away = rd32(ram, 0x355E3C), node = blk + 0x20 * enemies + 0xC;
                wr32(ram, who + 4, away);
                wr32(ram, who + 0xE04, away);
                wr32(ram, body + 0x58, 0);
                wr32(ram, who + 0x4C, 6);
                ram[who + 0x19D] = 4;
                wr16(ram, node + 0x10, 1);
                wr16(ram, node + 0x12, 1);
                wr16(ram, node + 0x14, 0);
                wr32(ram, node + 4, who);
                put_first(ram, node, 8, blk + 0x1AC);
            }
            enemies++;
        } else if (what == 1) {
            if (barrels < 1) {
                const u32 node = blk + 0x20 * barrels + 0x76C;
                wr16(ram, node + 0x10, 3);
                wr16(ram, node + 0x12, 1);
                wr16(ram, node + 0x14, 0);
                wr32(ram, node + 4, who);
                put_first(ram, node, 8, blk + 0x790);
                const u32 own = rd32(ram, kForce);
                wr32(ram, own + 0x794, rd32(ram, own + 0x794) + 1);
            }
            barrels++;
        }
    }
    for (u32 k : {0x760u, 0x764u, 0x768u})
        wr32(ram, blk + k, 0);
    for (u32 i = 0; i < 10; i++) { // the items
        const u32 item = blk + 0x1C0 + 0x90 * i;
        wr16(ram, item + 0x80, 2);
        wr16(ram, item + 0x82, 0);
        put_first(ram, item, 4, blk + 0x760);
    }
    for (u32 i = 0; i < 5; i++)
        wr16(ram, blk + 0x1DC6 + 2 * i, 0);
    wr32(ram, blk + 0x1B54, 0);
    wr32(ram, blk + 0x1B50, 0);
    for (u32 i = 0; i < 20; i++) { // the notes
        const u32 note = blk + 0x1790 + 0x30 * i;
        wr16(ram, note + 0x24, 0);
        put_first(ram, note, 0, blk + 0x1B54);
    }
    wr16(ram, blk + 0x1DE4, 0xF0);
    wr32(ram, blk + 0x1B58, 0);
    for (u32 k : {0x1DE0u, 0x1DE2u, 0x1DE6u})
        wr16(ram, blk + k, 0);
    const u32 partner = rd32(ram, blk + 0x1754);
    ram[partner + 0x19B] = 0;
    wr32(ram, blk + 0x1758, 0);
    wr16(ram, blk + 0x1748, 0);
    wr16(ram, blk + 0x174C, 0);
    wr16(ram, blk + 0x1744, 2);
    wr16(ram, blk + 0x1746, 1);
    wr32(ram, blk + 0x1738, partner);
    wr32(ram, blk + 0x1774, out(0x189D18, {blk + 0x1770}));
    // The goal and the marker.
    const u32 marker = blk + 0x7E0;
    wr32(ram, blk + 0x7BC, kOne);
    wr32(ram, blk + 0x7A4, blk + 0x7C0);
    for (u32 k = 0; k < 12; k += 4)
        wr32(ram, blk + 0x7B0 + k, 0);
    wr16(ram, blk + 0x7D0, 0);
    wr32(ram, blk + 0x7C4, marker);
    wr32(ram, rd32(ram, blk + 0x7A8) + 0x68, marker);
    wr32(ram, blk + 0x1DD0, rd32(ram, blk + 0x1754));
    force_marker_open(ram, rd32(ram, kForce) + 0x7E0, rd32(ram, kForce) + 0x1700);
    wr32(ram, 0x2DDF20, 0); // 0x263DD0
    wr32(ram, 0x2DDF80, 0);
    // The stage's score starts from the last one's (0x262DF8).
    const u32 results = rd32(ram, kResults) + 0x8564, stage = rd32(ram, kStage);
    wr32(ram, results + 4 * stage, stage == 0 ? 0 : rd32(ram, results + 4 * (stage - 1)));
    out(0x264C30); // 0x2632D8
    out(0x264CA8, {}, {0x3FC00000});
    wr32(ram, 0x1D83E44, 0x32AB20);
    for (u32 k = 0; k < 28; k += 4)
        wr32(ram, 0x1D83E28 + k, 0);
    out(0x2529D0, {0});
    for (u32 k : {0x1DB0u, 0x1DB4u, 0x1DD4u, 0x1DD8u, 0x1E00u})
        wr32(ram, blk + k, 0);
    for (u32 i = 0; i < 5; i++)
        wr16(ram, blk + 0x1DBC + 2 * i, 0);
    for (u32 i = 0; i < 4; i++)
        wr16(ram, blk + 0x1DEA + 4 * i, 0);
    out(0x262118);
    if (out(0x197A28) != 0x12) // the script's first event
        if (const u32 zone = rd32(ram, rd32(ram, blk + 4)); zone != 0)
            out(0x25ECC0, {rd32(ram, zone + 8)});
    // The goal starts 1000 ahead of the player.
    const u32 player = rd32(ram, blk + 0x7A8);
    const auto angle = [&](u32 constants) {
        const u32 turn = (0u - rd16(ram, player + 0x7E)) & 0xFFFF;
        return turn > 0x7FFF ? ee::mul(ee::from_int(s32(turn) - 0x10000), rd32(ram, constants + 4)) : ee::mul(ee::from_int(s32(turn)), rd32(ram, constants));
    };
    const u32 s = out(0x297B30, {}, {angle(0x355E40)}), c = out(0x297988, {}, {angle(0x355E48)});
    wr32(ram, blk + 0x7B4, 0);
    wr32(ram, blk + 0x7B0, ee::add(ee::mul(s, 0xC47A0000), rd32(ram, player + 0xE00)));
    wr32(ram, blk + 0x7BC, kOne);
    wr32(ram, blk + 0x7B8, ee::add(ee::mul(c, 0x447A0000), rd32(ram, player + 0xE08)));
    const u32 heading = ee::mul(ee::from_int(s16(rd16(ram, player + 0x7E))), rd32(ram, 0x355E50));
    wr32(ram, blk + 0x1DF8, heading);
    wr32(ram, blk + 0x1DFC, heading);
}

} // namespace t4r::fight
