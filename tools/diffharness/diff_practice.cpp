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

} // namespace t4r::diff
