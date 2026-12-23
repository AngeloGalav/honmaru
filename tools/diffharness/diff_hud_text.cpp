// Differential tests for the fight HUD's driver and text side (core/fight/hud_text.cpp,
// docs/specs/hud.md §5), on the user's save states (T4R_FIGHT_STATE). The printer and its draw pass
// run inside (the port's text goes through the ported printer, the original's through its own), so
// the compared RAM includes the text queue and the GS packets the draw pass builds.

#include "harness.h"
#include "state_run.h"

#include <vector>

namespace t4r::diff {

namespace {

constexpr u32 kGame = 0x2A8BF8, kFighters = 0x2A9420;

u32 pick(Rng& r, std::initializer_list<u32> v) { return v.begin()[r.range(0, s32(v.size()) - 1)]; }

// Everything the top line, the percentages and the credit line read (hud.md §5).
void random_hud(std::span<u8> ram, Rng& r) {
    if (r.chance(0.7))
        wr32(ram, kGame, u32(r.range(0, 11)));
    if (r.chance(0.8))
        wr32(ram, 0x357D44, pick(r, {0xC, 0xD, 0xE, 0xF, 0x10, 0x13}));
    wr32(ram, 0x2AC868, r.chance(0.5) ? 0u : 1u); // 0x19AAA8 returns it
    if (r.chance(0.6)) // bit 0 gates 0x1BE4B0(0), the time-out percentages' third test
        wr32(ram, 0x357838, rd32(ram, 0x357838) ^ 1u);
    wr32(ram, 0x357D58, r.chance(0.85) ? 1u : 0u);
    wr32(ram, 0x357D8C, r.chance(0.85) ? 1u : 0u);
    if (r.chance(0.3))
        wr32(ram, 0x3580AC, r.chance(0.7) ? 0u : 1u), wr32(ram, 0x3580A0, r.chance(0.7) ? 0u : 1u);
    if (r.chance(0.5))
        wr32(ram, 0x356018, u32(r.next()) & 0xFF);
    for (u32 s = 0; s < 2; s++) {
        if (r.chance(0.5))
            wr32(ram, 0x357D84 + 4 * s, r.chance(0.5) ? 1u : 0u);
        if (r.chance(0.5)) { // the credit slots (0x221580)
            wr32(ram, 0x1CC9C80 + 0x14 * s, r.chance(0.6) ? 0x30u : u32(r.range(0, 0x40)));
            wr32(ram, 0x1CC9C84 + 0x14 * s, u32(r.range(-1, 9)));
        }
        const u32 f = rd32(ram, kFighters + 4 * s);
        if (r.chance(0.6))
            wr16(ram, f + 0x6C8, u16(r.chance(0.3) ? 50 : r.range(0, 100)));
        if (r.chance(0.7))
            wr32(ram, f + 0x4C, r.chance(0.6) ? 0u : 1u);
        if (r.chance(0.7))
            ram[f + 0x19D] = u8(r.chance(0.5) ? 0 : 1);
    }
    if (r.chance(0.5))
        wr32(ram, 0x357828, r.chance(0.5) ? 0u : 1u);
    if (r.chance(0.4))
        ram[0x3564B8] = u8(r.range(0, 2)), ram[0x357890] = u8(r.chance(0.5) ? 0xD : r.range(0, 0x10));
    if (r.chance(0.3))
        wr32(ram, 0x2DFBBC, pick(r, {0x2DFC44, 0x2DFC84, 0x2DFC04}));
    if (r.chance(0.5))
        wr32(ram, 0x356710, u32(r.next()) & 0x7F);
    if (r.chance(0.5))
        wr32(ram, 0x357864, pick(r, {0, 1, 2, 9, 10, 99, 100, 999, 1000, u32(r.range(0, 2000))}));
    if (r.chance(0.5))
        wr32(ram, 0x357D60, r.chance(0.5) ? 0u : 1u);
    // The game record's top-line fields.
    if (r.chance(0.6)) {
        ram[kGame + 0x24] = u8(r.range(0, 10));
        ram[kGame + 0x26] = u8(r.range(0, 2));
        ram[kGame + 0x27] = u8(r.range(0, 3));
        ram[kGame + 0x29] = u8(r.range(0, 2));
        ram[kGame + 0x2C] = u8(r.range(0, 1));
        ram[kGame + 0x2E] = u8(r.range(0, 2));
        wr32(ram, kGame + 0x30, u32(r.range(0, 10)));
        wr32(ram, kGame + 0x38, u32(r.range(0, 200000)));
        wr32(ram, kGame + 0x40, u32(r.chance(0.2) ? 360000 + r.range(-100, 100) : r.range(0, 200000)));
        wr32(ram, kGame + 0x4C, u32(r.range(-1, 23)));
        wr32(ram, kGame + 0x50, pick(r, {0, 1, 2, 9, 10, 99, 100, 999, 1000, 0xFFFFFFFFu,
                                          u32(r.range(0, 1200))}));
    }
    if (r.chance(0.3))
        wr32(ram, 0x3568A4, u32(r.chance(0.5) ? 0x30 - r.range(0, 3) : r.range(0, 0x30)));
    else
        wr32(ram, 0x3568A4, 0);
    if (r.chance(0.5)) // the printer's end state
        wr16(ram, 0x357A48, u16(r.range(0, 600))), wr16(ram, 0x357A4A, u16(r.range(0, 440)));
}

u32 x_of(Rng& r) { return u32(r.chance(0.5) ? (r.chance(0.5) ? 0x8C : 0x1E0) : r.range(-40, 700)); }

} // namespace

DIFF_TEST(hud_driver, "fn_001EB758 vs t4r::fight::hud_driver (save state)") {
    run_state(ctx, 0x1EB758, 100, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_hud(ram, r);
        if (r.chance(0.7)) // the kinds the driver fills sprites for
            wr32(ram, kGame, pick(r, {0, 2, 4, 5, 6, 8, 9}));
        return {};
    });
}

DIFF_TEST(hud_top_line, "fn_001EB5A8 vs t4r::fight::hud_top_line (save state)") {
    run_state(ctx, 0x1EB5A8, 150, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_hud(ram, r);
        return {kGame};
    });
}

DIFF_TEST(hud_top_case, "fn_001EB188 vs t4r::fight::hud_top_case (save state)") {
    run_state(ctx, 0x1EB188, 200, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_hud(ram, r);
        return {kGame, u32(r.range(0, 1)), u32(r.range(0, 16)), x_of(r)};
    });
}

DIFF_TEST(hud_codes, "fn_001EB400/498/4D8/560/578/590, 1DFFF0 vs the hud_code_* ports (save state)") {
    static const u32 kAddr[] = {0x1EB400, 0x1EB498, 0x1EB4D8, 0x1EB560, 0x1EB578, 0x1EB590, 0x1DFFF0};
    for (u32 a : kAddr)
        run_state(ctx, a, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            random_hud(ram, r);
            return {kGame, u32(r.range(0, 2))};
        });
}

DIFF_TEST(hud_timeout_pct, "fn_001EADD8 vs t4r::fight::hud_timeout_pct (save state)") {
    run_state(ctx, 0x1EADD8, 120, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_hud(ram, r);
        if (r.chance(0.5))
            wr32(ram, kGame, pick(r, {0, 9}));
        return {};
    });
}

DIFF_TEST(hud_credit, "fn_001E9B80/1E9AE0/1E9D18/1E9C98 vs the hud_credit ports (save state)") {
    run_state(ctx, 0x1E9B80, 100, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_hud(ram, r);
        return {u32(r.range(0, 1)), x_of(r), 4, u32(r.range(0, 24))};
    });
    run_state(ctx, 0x1E9AE0, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_hud(ram, r);
        return {u32(r.range(0, 1)), u32(r.range(0, 1)), x_of(r), 4, u32(r.range(0, 24))};
    });
    run_state(ctx, 0x1E9D18, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_hud(ram, r);
        return {u32(r.range(0, 1)), x_of(r), 4, u32(r.range(0, 24))};
    });
    run_state(ctx, 0x1E9C98, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_hud(ram, r);
        return {u32(r.range(0, 4)), r.chance(0.5) ? 0x30F480u : 0x30F508u, x_of(r), 4, u32(r.range(0, 24))};
    });
}

DIFF_TEST(hud_labels, "fn_001EAEA0/1EAF10/1EB130/1EB068 vs the hud label ports (save state)") {
    run_state(ctx, 0x1EAEA0, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_hud(ram, r);
        return {pick(r, {0x30F610, 0x30F620, 0x30F650, 0x3567C0}), u32(r.range(0, 24)), x_of(r), 4};
    });
    run_state(ctx, 0x1EAF10, 100, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_hud(ram, r);
        return {kGame, x_of(r), 4, u32(r.range(0, 24))};
    });
    run_state(ctx, 0x1EB130, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_hud(ram, r);
        return {u32(r.range(-2, 25)), x_of(r), 4};
    });
    run_state(ctx, 0x1EB068, 80, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_hud(ram, r);
        return {pick(r, {0, 1, 2, 9, 10, 99, 100, 999, 1000, 0xFFFFFFFFu, u32(r.range(-5, 1200))}),
                x_of(r), 4};
    });
}

DIFF_TEST(hud_win_counter, "fn_001F2100/1F0940 vs t4r::fight::hud_win_counter/hud_digits (save state)") {
    run_state(ctx, 0x1F2100, 100, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_hud(ram, r);
        return {x_of(r), u32(r.range(0, 448)),
                pick(r, {0, 1, 2, 9, 10, 99, 100, 999, 1000, 0xFFFFFFFFu, u32(r.range(-5, 1200))})};
    });
    run_state(ctx, 0x1F0940, 100, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_hud(ram, r);
        return {x_of(r) << 4, u32(r.range(0, 448)) << 4, 0x0FFFFFF0u,
                pick(r, {0, 1, 5, 9, 10, 55, 99, 100, 512, 999, 1000, 0x80000000u, u32(r.range(-5, 1200))})};
    });
}

} // namespace t4r::diff
