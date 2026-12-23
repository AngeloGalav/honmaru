// Differential tests for the practice mode (docs/specs/practice.md). Run on practice_mode.

#include "base/ee_float.h"
#include "fight/dispatch.h"
#include "state_run.h"

namespace t4r::diff {

namespace {

constexpr u32 kSet = 0x2AEF78, kOne = 0x2A9420, kTwo = 0x2A9424;

u32 pick(Rng& r, std::initializer_list<u32> v) { return v.begin()[r.range(0, int(v.size()) - 1)]; }
bool practice(DiffContext& ctx) {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return false;
    if (rd32(ByteSpan(state), 0x2A8BF8) != 7) {
        ctx.note("skipped: not a practice state");
        return false;
    }
    return true;
}
u32 a_fighter(ByteSpan ram, Rng& r) { return rd32(ram, r.range(0, 1) ? kTwo : kOne); }

} // namespace

DIFF_TEST(practice_menu, "0x1BE5D0: practice's page of settings, any page, line and buttons vs t4r::fight") {
    if (!practice(ctx))
        return;
    run_state(ctx, 0x1BE5D0, 900, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const u32 page = u32(r.range(0, 2)), one = rd32(ram, kOne), two = rd32(ram, kTwo);
        if (r.chance(0.5))
            std::swap(ram[one + 0x19D], ram[two + 0x19D]);
        wr32(ram, kSet + 0x280, page);
        wr32(ram, kSet + 0x288, u32(r.chance(0.3) ? 0 : r.range(0, page == 0 ? 9 : page == 1 ? 7 : 8)));
        wr32(ram, kSet + 0x28C, u32(r.range(0, 1)));
        wr32(ram, kSet + 0x294, u32(r.range(0, 2)));
        for (u32 k : {0x298u, 0x29Cu, 0x2A0u, 0x2B4u})
            wr32(ram, kSet + k, u32(r.range(0, 1)));
        wr32(ram, kSet + 0x2A8, u32(r.range(0, 50)));
        wr16(ram, kSet + 0x2B0, u16(r.range(0, 50)));
        wr16(ram, kSet + 0x2B2, u16(r.range(0, 50)));
        wr32(ram, kSet + 0x2C8, u32(r.range(0, 2)));
        wr32(ram, kSet + 0x2D0, u32(r.range(0, 13)));
        wr32(ram, kSet + 0x2D4, u32(r.range(0, 10)));
        wr32(ram, kSet + 0x2D8, u32(r.range(0, 4)));
        wr32(ram, 0x356160, u32(r.range(0, 1)));
        wr32(ram, 0x356164, u32(r.range(0, 1)));
        for (u32 side = 0; side < 2; side++) {
            const u32 way = pick(r, {0, 0, 0x1000, 0x4000, 0x8000, 0x8000, 0x2000, 0x2000, 0xA000});
            wr32(ram, 0x356028 + 4 * side, (r.chance(0.7) ? way : 0) | pick(r, {0, 0, 0x10, 0x20, 0x40, 0x80, 0xF0}));
            wr32(ram, 0x356030 + 4 * side, way);
        }
        return {r.chance(0.1) ? 1u : r.chance(0.05) ? 2u : 0u};
    });
}

DIFF_TEST(practice_moves, "the recorded moves of practice: 0x19B710, 0x19BAC8, 0x19D398, 0x1AA440, 0x1AC228, 0x1AC7E8, 0x1AD3xx to 0x1AD7E0 vs t4r::fight") {
    if (!practice(ctx))
        return;
    const auto noise = [](std::span<u8> ram, Rng& r, u32 at, u32 n) {
        for (u32 k = 0; k < n; k += 4)
            wr32(ram, at + k, r.u32_());
    };
    for (u32 addr : {0x19B710u, 0x19BAC8u})
        run_state(ctx, addr, 12, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            noise(ram, r, rd32(ram, 0x3577BC), 0x2000);
            noise(ram, r, rd32(ram, 0x3577C0), 0x460);
            noise(ram, r, rd32(ram, 0x3577C4), 0x2800);
            return {u32(r.range(0, 11))};
        });
    run_state(ctx, 0x1AC228, 24, [](std::span<u8> ram, Rng& r) -> std::vector<u32> { return {a_fighter(ram, r), u32(r.range(0, 5))}; });
    for (u32 addr : {0x1AC7E8u, 0x1AC8F8u, 0x1AD570u, 0x1AD778u})
        run_state(ctx, addr, 4, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            noise(ram, r, kSet, 0x330);
            noise(ram, r, 0x2AF5A8, 0x24);
            return {};
        });
    for (u32 addr : {0x1AD3E0u, 0x1AD368u})
        run_state(ctx, addr, 20, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            const double full = r.uniform(0.02, 1);
            for (u32 k = 0; k < 0xC0; k++)
                wr32(ram, 0x2AF2A0 + 4 * k, r.chance(full) ? u32(r.range(1, 60000)) : 0);
            wr32(ram, 0x2AF2A0, 7);
            return {};
        });
    for (u32 addr : {0x1AD470u, 0x1AD538u, 0x19AAF8u, 0x19AB20u})
        run_state(ctx, addr, 8, [](std::span<u8> ram, Rng& r) -> std::vector<u32> { return {a_fighter(ram, r), u32(r.range(0, 9))}; });
    for (u32 addr : {0x1AD670u, 0x1AD6E0u})
        run_state(ctx, addr, 12, [](std::span<u8> ram, Rng& r) -> std::vector<u32> { return {a_fighter(ram, r), u32(r.range(-4, 9)), 0x30A3E8}; });
    run_state(ctx, 0x1AD6C0, 2, [](std::span<u8> ram, Rng& r) -> std::vector<u32> { return {a_fighter(ram, r), 0x30A3E8}; });
    run_state(ctx, 0x1AD7E0, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        wr32(ram, 0x2AF5BC, u32(r.range(0, 1)));
        wr32(ram, 0x2AF5C0, u32(r.range(0, 1)));
        for (u32 at : {kOne, kTwo})
            if (r.chance(0.3))
                wr16(ram, rd32(ram, at) + 0x42, 0x12);
        for (u32 k = 0; k < 2; k++)
            wr32(ram, 0x356028 + 4 * k, r.chance(0.5) ? 0x800 : 0);
        return {};
    });
    run_state(ctx, 0x1AA440, 40, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        constexpr u32 kState = 0x1EFF000;
        const u32 who = a_fighter(ram, r), moves = rd32(ram, who + 0x54);
        wr16(ram, kState + 0x32, r.chance(0.5) ? 9 : 1);
        wr16(ram, kState + 0x28, u16(r.range(0, 40)));
        wr32(ram, 0x2AF14C, u32(r.range(0, 2)));
        noise(ram, r, 0x2AF0C8, 0x78);
        (void)moves;
        return {who, kState, u32(r.range(0, 6))};
    });
    run_state(ctx, 0x19D398, 20, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        constexpr u32 kCommand = 0x1EFF000, kPads = 0x1EFF100;
        const u32 who = a_fighter(ram, r), n = u32(r.range(0, 12));
        wr32(ram, who + 0xD80, kCommand);
        wr32(ram, kCommand + 4, u32(r.range(0, 12))), wr32(ram, kCommand + 8, n), wr32(ram, kCommand + 12, kPads);
        for (u32 k = 0; k < 12; k++)
            wr32(ram, kPads + 4 * k, r.chance(0.1) ? r.u32_() : 0x10000 * u32(r.range(0, 9)));
        return {who};
    });
}

DIFF_TEST(practice_chain, "0x1ACFF0: practice's count of the hits in a row, any moment of a hit vs t4r::fight") {
    if (!practice(ctx))
        return;
    run_state(ctx, 0x1ACFF0, 700, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const bool turned = r.chance(0.5);
        const u32 by = rd32(ram, turned ? kTwo : kOne), on = rd32(ram, turned ? kOne : kTwo);
        for (u32 f : {by, on}) {
            for (u32 k : {0x177u, 0x256u, 0x257u, 0x258u, 0x25Fu, 0x279u, 0x27Au})
                ram[f + k] = r.chance(0.35);
            ram[f + 0x178] = u8(r.chance(0.5) ? 3 : r.range(0, 5));
            wr16(ram, f + 0x14C, u16(r.range(-2, 2)));
            wr16(ram, f + 0x29A, u16(r.range(0, 1) * r.range(1, 40)));
            wr32(ram, rd32(ram, f + 0xC0) + 0x28, r.u32_() & r.u32_());
        }
        if (r.chance(0.5)) // one of the moves that end a chain
            wr32(ram, on + 0xC0, fight::hook_call(ram, 0x1A0250, {on, pick(r, {0x8001, 0x8002, 0x8004, 0x8007, 0x8009, 0x800A})}));
        if (r.chance(0.5))
            wr16(ram, by + 0x15C, rd16(ram, rd32(ram, by + 0xC0) + 0x10));
        wr32(ram, 0x2AF26C, u32(r.range(90, 99)));
        wr32(ram, 0x2AF270, u32(r.range(0, 1)));
        wr32(ram, 0x2AF274, u32(r.range(0, 1)));
        return {by, on};
    });
}


namespace {

// Two fighters at any moment of a hit, a stance or a fall.
void shake_fighters(std::span<u8> ram, Rng& r) {
    const u32 one = rd32(ram, kOne), two = rd32(ram, kTwo);
    if (r.chance(0.5))
        std::swap(ram[one + 0x19D], ram[two + 0x19D]);
    for (u32 f : {one, two}) {
        for (u32 k : {0x177u, 0x256u, 0x257u, 0x258u, 0x25Au, 0x25Fu, 0x279u, 0x27Au, 0x261u})
            ram[f + k] = r.chance(0.3);
        for (u32 k = 0; k < 6; k++)
            ram[f + 0x280 + k] = r.chance(0.1);
        ram[f + 0x178] = u8(r.chance(0.5) ? 3 : r.range(0, 5));
        ram[f + 0x196] = u8(r.chance(0.6) ? 0 : r.range(0, 5));
        wr16(ram, f + 0x14C, u16(r.range(-1, 1)));
        wr16(ram, f + 0x29A, u16(r.range(0, 1) * r.range(-40, 40)));
        wr16(ram, f + 0x298, u16(r.range(1, 40)));
        wr16(ram, f + 0x32E, u16(r.chance(0.3)));
        wr16(ram, f + 0x9C, u16(r.range(0, 2)));
        wr16(ram, f + 0x82, u16(r.chance(0.5) ? 0 : 0x3000));
        wr32(ram, f + 0x6BC, u32(r.range(-10, 170)));
        wr32(ram, f + 0xC8, r.u32_() & r.u32_());
        wr32(ram, f + 0x20C, ee::from_host(float(r.uniform(0, 5000))));
        wr16(ram, f + 0x154, u16(r.range(0, 31)));
        if (r.chance(0.6)) // one of the moves the routines know
            wr32(ram, f + 0xC0, fight::hook_call(ram, 0x1A0250, {f, u32(r.range(0x8001, 0x800E))}));
        const u32 move = rd32(ram, f + 0xC0);
        wr32(ram, move + 0x28, r.u32_() & r.u32_());
        ram[move + 0x30] = u8(r.chance(0.3) ? 0 : r.range(1, 20));
        ram[move + 0x31] = u8(r.range(5, 25));
        wr16(ram, f + 0x94, u16(r.range(0, 25)));
        if (r.chance(0.2))
            wr16(ram, move + 0x14, u16(pick(r, {0x250B, 0x2565, 0x61CC})));
        if (r.chance(0.5))
            wr16(ram, f + 0x15C, rd16(ram, move + 0x10));
    }
}

void shake_settings(std::span<u8> ram, Rng& r) {
    const auto put = [&](u32 k, s32 low, s32 high) { wr32(ram, kSet + k, u32(r.range(low, high))); };
    wr32(ram, kSet + 0x280, r.chance(0.7) ? 0 : u32(r.range(1, 2)));
    wr32(ram, kSet + 0x284, r.chance(0.1)), wr32(ram, kSet + 0x290, r.chance(0.1));
    put(0x294, 0, 2), put(0x2A0, 0, 1), put(0x2A4, 0, 1), put(0x2A8, 0, 1), put(0x2AC, 0, 90), put(0x2B4, 0, 1), put(0x2BC, 0, 1), put(0x2C8, 0, 3);
    wr32(ram, kSet + 0x2C0, r.chance(0.4) ? ~0u : u32(r.range(0, 3)));
    put(0x2C4, 0, 1), put(0x2CC, 40, 80), put(0x2DC, 0, 3), put(0x2E0, 0, 1010), put(0x2E4, 0, 1), put(0x2E8, 0, 99), put(0x2EC, 0, 180), put(0x2F0, 0, 999);
    put(0x2F4, 0, 2), put(0x300, 0, 2), put(0x304, 0, 2), put(0x308, 0, 90), put(0x30C, 0, 90), put(0x318, 0, 100010), put(0x31C, 0, 100010), put(0x320, 0, 1);
    wr32(ram, kSet + 0x310, r.chance(0.5) ? 0 : ee::from_host(float(r.uniform(0.2, 2))));
    wr32(ram, kSet + 0x314, r.chance(0.5) ? 0x42C80000 : ee::from_host(float(r.uniform(20, 200))));
    put(0x62C, -1, 3), put(0x630, -1, 2), put(0x650, 0, 1);
    wr16(ram, kSet + 0x2B0, u16(r.range(0, 3)));
    wr16(ram, kSet + 0x2B2, u16(r.chance(0.7) ? 0 : pick(r, {1, 0xBF, 0xA1, 0x83, 0x40})));
    for (u32 k = 0; k < 0xC0; k++)
        wr32(ram, kSet + 0x328 + 4 * k, 0);
    const u32 dummy = rd32(ram, ram[rd32(ram, kOne) + 0x19D] ? kOne : kTwo), moves = rd32(ram, rd32(ram, dummy + 0x54) + 0x154);
    const auto a_move = [&] { // one that can be shown
        u32 at = 0;
        do
            at = moves + 0x38 * u32(r.range(0, 40));
        while (s16(rd16(ram, at + 0x2A)) <= 0 || s16(rd16(ram, at + 0x28)) < 0);
        return at;
    };
    if (r.chance(0.7)) // some marked moves, and the one that plays
        for (u32 k = 0; k < 3; k++)
            wr32(ram, kSet + 0x328 + 4 * k, a_move());
    wr32(ram, kSet + 0x628, a_move());
    for (u32 side = 0; side < 2; side++) {
        const u32 keys = pick(r, {0, 0x100, 0x120, 0x140, 0x180, 0x160, 0x800});
        wr32(ram, 0x356020 + 4 * side, keys);
        wr32(ram, 0x356028 + 4 * side, r.chance(0.8) ? keys : 0);
    }
    wr32(ram, 0x35601C, u32(r.chance(0.9) ? r.range(2, 1900) : 1));
    wr32(ram, 0x1CD07A0, 0x1CD07A8);
}

} // namespace

DIFF_TEST(practice_hits, "0x1AC928: what practice counts of the hits, any moment vs t4r::fight") {
    if (!practice(ctx))
        return;
    run_state(ctx, 0x1AC928, 1500, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake_fighters(ram, r);
        shake_settings(ram, r);
        const bool turned = r.chance(0.5);
        return {rd32(ram, turned ? kTwo : kOne), rd32(ram, turned ? kOne : kTwo)};
    });
}

DIFF_TEST(dummy_buttons, "0x19E7C8: the buttons practice gives the dummy, every kind vs t4r::fight") {
    if (!practice(ctx))
        return;
    run_state(ctx, 0x19E7C8, 1500, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake_fighters(ram, r);
        const u32 who = a_fighter(ram, r);
        wr32(ram, who + 0x68, r.chance(0.5) ? who : 0);
        wr16(ram, 0x1EFF000, 0x1111), wr16(ram, 0x1EFF002, 0x2222);
        wr32(ram, 0x35601C, 100 + u32(r.range(0, 1)));
        wr32(ram, 0x2AF144, 0);
        fight::hook_call(ram, 0x1AA2D8, {u32(100 - fight::hook_call(ram, 0x1AA348, {}))});
        return {who, u32(r.range(0, 28)), 0x1EFF000, 0x1EFF002};
    });
}

DIFF_TEST(practice_frame, "0x1AD968: practice's work in a frame, the recorder and the marked moves vs t4r::fight") {
    if (!practice(ctx))
        return;
    run_state(ctx, 0x1AC5B0, 6, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake_settings(ram, r);
        return {};
    });
    run_state(ctx, 0x1AD968, 700, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake_fighters(ram, r);
        shake_settings(ram, r);
        return {};
    });
}

DIFF_TEST(practice_card, "practice's saved moves: 0x19D068, 0x19C580, 0x232018, 0x231FA8 and the names vs t4r::fight") {
    if (!practice(ctx))
        return;
    const auto file = [](std::span<u8> ram, Rng& r) {
        for (u32 k = 0; k < 3; k++) {
            const u32 at = 0x1AAB780 + 0x1C50 * k;
            for (u32 i = 0; i < 24; i++)
                ram[at + i] = i < 9 ? u8('a' + r.range(0, 25)) : 0;
            const u32 n = r.chance(0.3) ? 0 : u32(r.range(1, 60));
            wr16(ram, at + 0x26, u16(n));
            for (u32 i = 0; i < n; i++)
                wr32(ram, at + 0x2C + 4 * i, r.u32_());
        }
    };
    run_state(ctx, 0x19D068, 60, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        file(ram, r);
        for (u32 at : {0x3577A8u, 0x3577ACu, 0x3577B0u, 0x3577B4u})
            wr32(ram, at, u32(r.range(0, 1)));
        ram[0x1CD58C0] = u8(r.chance(0.2)), ram[0x1CD58C1] = u8(r.chance(0.3)), ram[0x1CD58C2] = u8(r.range(0, 2));
        if (r.chance(0.3))
            ram[a_fighter(ram, r) + 0x19D] = u8(r.range(0, 2));
        if (r.chance(0.3))
            wr16(ram, a_fighter(ram, r) + 0x42, 0x12);
        return {};
    });
    for (u32 addr : {0x232018u, 0x231FA8u})
        run_state(ctx, addr, 8, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            ram[0x1CD58C0] = u8(r.chance(0.2));
            return {0x1AAB780, 0x54F0, u32(r.range(0, 22)), 0, u32(r.range(0, 1))};
        });
    run_state(ctx, 0x19C580, 24, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        ram[0x1CD58C0] = 0;
        ram[0x357A08] = 1; // a clock that can't be read: the other name is the app's to give
        const u32 who = a_fighter(ram, r), entries = rd32(ram, 0x3577C0), takes = rd32(ram, 0x3577BC);
        for (u32 set = 0; set < 7; set++)
            for (u32 side = 0; side < 2; side++) {
                wr32(ram, entries + 0x70 * set + 0x10 * side + 0x50, u32(r.range(0, 90)));
                wr32(ram, entries + 0x70 * set + 0x10 * side + 0x54, takes + 0xB9A0 * set + 0x5CD0 * side);
            }
        for (u32 k = 0; k < 3; k++)
            wr16(ram, fight::hook_call(ram, 0x1AD470, {who, k}) + 0x28, u16(r.range(0, 2) - 1));
        return {who};
    });
}

DIFF_TEST(practice_leaves, "practice's small routines and its file of objects 0x24D1E8, the figure's swap 0x20DE20 vs t4r::fight") {
    if (!practice(ctx))
        return;
    run_state(ctx, 0x24D1E8, 2, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const u32 list = rd32(ram, 0x357AEC);
        if (r.chance(0.3))
            return {0};
        for (u32 k = 0, id = 0xD0; k < rd32(ram, list + 0x28); k++, id += u32(r.range(1, 2))) // every kind of number
            wr32(ram, rd32(ram, list + 0x30 + 4 * k) + 0x54, id > 0x137 ? 1000 : id);
        return {list};
    });
    for (u32 addr : {0x1AA370u, 0x1AEC00u})
        run_state(ctx, addr, 4, [](std::span<u8> ram, Rng& r) -> std::vector<u32> { return {a_fighter(ram, r)}; });
    run_state(ctx, 0x1C2BD0, 6, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        for (u32 k = 0; k < 2; k++)
            wr16(ram, rd32(ram, kOne) + 0xF20 * k + 0x320, u16(r.range(-2, 60)));
        return {};
    });
    run_state(ctx, 0x1AC3A8, 30, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        wr16(ram, kSet + 0x2B0, u16(r.range(0, 2)));
        wr32(ram, kSet + 0x2AC, r.chance(0.3));
        return {pick(r, {0, 0x100, 0x20, 0x2000})};
    });
    for (u32 addr : {0x1E9EA8u, 0x1E9EC8u})
        run_state(ctx, addr, 6, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            wr32(ram, 0x36C2B8 + 0x58, r.u32_());
            return {};
        });
    run_state(ctx, 0x20DE20, 24, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const u32 side = u32(r.range(0, 1)), f = rd32(ram, kOne + 4 * side), other = rd32(ram, rd32(ram, kOne + 4 * (side ^ 1)) + 0xF08);
        const u32 spare = 0x1E80000, joints = 0x1E80400;
        std::memcpy(ram.data() + spare, ram.data() + other, 0x400);
        wr32(ram, spare + 0x18C, joints);
        wr32(ram, 0x2C7A20, u32(r.range(0, 1)));
        wr32(ram, 0x2C7A24, r.chance(0.7) ? ~0u : side);
        wr32(ram, 0x2C7A28, r.chance(0.2) ? ~0u : side);
        wr32(ram, 0x2C7A2C, rd32(ram, f + 0xF08));
        wr32(ram, 0x2C7A34, spare);
        if (r.chance(0.4))
            wr32(ram, rd32(ram, f + 0xF08) + 0x170, 99);
        return {};
    });
}


namespace {

bool training(DiffContext& ctx) {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return false;
    if (rd32(ByteSpan(state), 0x2A8BF8) == 8)
        return true;
    ctx.note("skipped: not a training state");
    return false;
}

// Any step of any course, any time, the last blow done or another.
void shake_training(std::span<u8> ram, Rng& r) {
    const u32 self = rd32(ram, kOne), file = rd32(ram, self + 0x54), chain = rd32(ram, file + 0x13C), courses = rd32(ram, file + 0x16C);
    const u32 course = u32(r.range(0, int(rd32(ram, file + 0x170)) - 1)), start = rd16(ram, courses + 4 * course);
    u32 count = 0;
    while (rd16(ram, chain + 2 * (start + count)) != 0)
        count++;
    const u32 step = start + (r.chance(0.4) ? count - 1 : u32(r.range(0, int(count))));
    wr32(ram, 0x2B61E0, course);
    wr32(ram, 0x2B61E4, step);
    wr32(ram, 0x2B61EC, u32(r.chance(0.1) ? 0x57F39 : r.chance(0.2) ? r.range(140, 160) : r.range(0, 30000)));
    wr32(ram, 0x2B61F4, r.chance(0.1));
    wr16(ram, self + 0x2D4, r.chance(0.3) ? 0xFFFF : r.chance(0.7) ? rd16(ram, chain + 2 * step) : u16(r.range(1, 60)));
    ram[self + 0x273] = u8(r.range(0, 5)), ram[self + 0x276] = u8(r.range(0, 5));
    for (u32 k = 0; k < 16; k++) // the table of times
        wr32(ram, 0x36E9A0 + 0x30 * (k / 4) + 12 * (k % 4), u32(r.range(100, 30000)));
    wr32(ram, 0x1CD07A0, 0x1CD07A8);
}

} // namespace

DIFF_TEST(training_frame, "0x1D3F90: training's work in a frame, its commands and its table of times (0x24E618) vs t4r::fight") {
    if (!training(ctx))
        return;
    run_state(ctx, 0x1D3F90, 400, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake_training(ram, r);
        return {};
    });
}

DIFF_TEST(training_leaves, "training's table and code: 0x24E618, 0x1EA4C0, 0x20C198, 0x1D3E40 vs t4r::fight") {
    if (!training(ctx))
        return;
    run_state(ctx, 0x24E618, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake_training(ram, r);
        for (u32 k = 0; k < 16; k++)
            for (u32 b = 0; b < 3; b++)
                ram[0x36E998 + 0x30 * (k / 4) + 12 * (k % 4) + b] = r.chance(0.1) ? 0 : u8(r.range(0x20, 0x5F));
        const u32 frames = u32(r.range(100, 30000));
        wr32(ram, 0x1EFF000, frames), wr32(ram, 0x1EFF004, frames / 3600), wr32(ram, 0x1EFF008, frames / 60 % 60), wr32(ram, 0x1EFF00C, frames % 60 * 100 / 60);
        return {rd32(ram, kOne), 0x1EFF000, 0x2B61F8};
    });
    run_state(ctx, 0x1EA4C0, 40, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake_training(ram, r);
        return {u32(r.range(0, 30)), u32(r.range(50, 35000))};
    });
    run_state(ctx, 0x20C198, 20, [](std::span<u8>, Rng& r) -> std::vector<u32> { return {0x1EFF000, u32(r.range(0, 19)), u32(r.range(0, 995999))}; });
    run_state(ctx, 0x1D3E40, 6, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        wr16(ram, rd32(ram, kOne) + 0x40, u16(r.range(0x10, 0x14)));
        return {rd32(ram, kOne)};
    });
}

DIFF_TEST(training_name, "training's results: the frame 0x24EC90, the name's entry 0x1FBE98 and the growing mark 0x24DE80 vs t4r::fight") {
    if (!training(ctx))
        return;
    const auto naming = [](std::span<u8> ram, Rng& r) {
        const u32 self = rd32(ram, kOne), code = 0x1EFF000;
        wr32(ram, code, 100), wr32(ram, code + 4, 0), wr32(ram, code + 8, 1), wr32(ram, code + 12, 66);
        for (u32 k = 0; k < 4; k++)
            wr32(ram, 0x36E9A0 + 0x30 * rd16(ram, self + 0x42) + 12 * k, u32(r.range(60, 200))); // now and then a new record
        fight::hook_call(ram, 0x24E618, {self, code, 0x2B61F8});
        wr32(ram, 0x3573FC, u32(r.chance(0.9) ? 12 : r.range(0, 11)));
        const u32 at = u32(r.range(0, 2));
        wr32(ram, 0x357940, at);
        for (u32 k = 0; k < 3; k++)
            ram[0x357948 + k] = u8(k <= at ? r.range(0, 0x35) : r.chance(0.5) ? 0x35 : 0xFF);
        wr32(ram, 0x35794C, r.chance(0.1)), wr32(ram, 0x357950, r.chance(0.7));
        for (u32 k = 0; k < 2; k++) {
            wr32(ram, 0x356028 + 4 * k, pick(r, {0, 0, 0x10, 0x40}));
            wr32(ram, 0x356030 + 4 * k, pick(r, {0, 0x2000, 0x8000, 0xA000}));
        }
        wr32(ram, 0x1CE65E8, r.chance(0.1) ? 0 : u32(r.range(1, 0xE10)));
        wr32(ram, 0x1CE6600, u32(r.range(-1, 2)));
        wr32(ram, 0x1CD07A0, 0x1CD07A8);
    };
    run_state(ctx, 0x24EC90, 200, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        naming(ram, r);
        return {};
    });
    run_state(ctx, 0x1FBE98, 200, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        naming(ram, r);
        return {u32(r.range(0, 1)), u32(r.range(0, 19)), 0x1CE65E8, 0x1EFF100};
    });
    run_state(ctx, 0x24DE80, 200, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        constexpr u32 o = 0x1EFF000;
        for (u32 k = 0x30; k < 0x90; k += 4)
            wr32(ram, o + k, ee::from_host(float(r.uniform(-3, 3))));
        wr32(ram, o + 0x18, 1), wr16(ram, o + 0x1C, r.chance(0.9));
        wr32(ram, o + 0x50, u32(r.range(0, 4))), wr32(ram, o + 0x58, r.chance(0.7) ? pick(r, {0, 1, 2, 39, 40}) : u32(r.range(0, 70)));
        wr32(ram, o + 0x5C, u32(r.range(-1, 60)));
        return {o};
    });
}

DIFF_TEST(crowd, "0x221B58, 0x221C70: the crowd on a long move's blow and at the round's end vs t4r::fight") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    for (u32 addr : {0x221B58u, 0x221C70u})
        run_state(ctx, addr, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            constexpr u32 sound = 0x1EFF000, crowd = 0x1CC9CB0;
            for (u32 k = 0; k < 2; k++) {
                const u32 f = rd32(ram, kOne + 4 * k);
                wr32(ram, crowd + 0x10 + 4 * k, f);
                ram[f + 0x258] = r.chance(0.3), ram[f + 0x26D] = u8(r.range(0, 6)), wr16(ram, f + 0x164, u16(r.range(18, 26)));
            }
            wr32(ram, crowd + 4, r.chance(0.1)), wr32(ram, sound + 0x30, r.chance(0.1)), wr16(ram, sound + 4, u16(r.range(0, 3)));
            wr32(ram, 0x357838, u32(r.range(0, 3)));
            return {sound};
        });
}

DIFF_TEST(command_window, "0x24A750: the commands to do, with the part being done lit, any moves and any scroll vs t4r::fight") {
    if (!training(ctx) && !practice(ctx))
        return;
    run_state(ctx, 0x24A750, 500, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        constexpr u32 kList = 0x1EFF000, w = 0x1CE5DC0;
        const u32 who = a_fighter(ram, r), file = rd32(ram, who + 0x54), all = rd32(ram, file + 0x154), many = rd32(ram, file + 0x158);
        const u32 n = u32(r.chance(0.5) ? r.range(1, 3) : r.range(1, 12));
        for (u32 k = 0; k < n; k++)
            wr32(ram, kList + 4 * k, all + 0x38 * u32(r.range(0, int(many) - 1)));
        ram[who + 0x273] = u8(r.range(0, 14)), ram[who + 0x276] = u8(r.range(0, 14));
        wr32(ram, w, u32(r.range(0, int(n) - 1))), wr32(ram, w + 4, u32(r.range(0, int(n) - 1)));
        const u32 step = u32(r.range(0, 4));
        wr32(ram, w + 0xC, step), wr32(ram, w + 0x10, r.chance(0.4) ? step : r.chance(0.5) ? 0 : 4), wr32(ram, w + 0x20, 4);
        wr32(ram, w + 0x3C, r.chance(0.5) ? who : 0);
        wr32(ram, 0x356020 + 4 * rd16(ram, who + 0x3C), r.chance(0.5) ? 4 : 0);
        wr32(ram, 0x1CD07A0, 0x1CD07A8);
        return {who, kList, n, u32(r.range(0, 1))};
    });
}

} // namespace t4r::diff
