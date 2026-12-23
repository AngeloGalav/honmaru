// Differential tests for the fight HUD's fill (core/fight/hud_fill.cpp, docs/specs/hud.md §3), on the
// user's save states (T4R_FIGHT_STATE).

#include <algorithm>
#include "harness.h"
#include "state_run.h"

#include <vector>

#include "ps2float.h"

namespace t4r::diff {

namespace {

constexpr u32 kGame = 0x2A8BF8, kFighters = 0x2A9420;
constexpr u32 kScratch = 0x1EF0000; // free RAM below the compared limit, for argument blocks
// The game kinds the HUD branches on (hud.md §3), plus a few others.
constexpr u32 kKinds[] = {0, 1, 2, 4, 5, 6, 7, 8, 9, 10};

u32 fb(float v) { return ps2f::from_host(v); }

u32 pick_kind(Rng& r, u32 orig) { return r.chance(0.3) ? orig : kKinds[r.range(0, 9)]; }

// List counts: empty (the drawer's reset), the capture's, or at the limits.
void random_counts(std::span<u8> ram, Rng& r) {
    const u32 at[3] = {0x3568A4, 0x3568A8, 0x3568AC}, max[3] = {0x30, 8, 0x84};
    for (u32 i = 0; i < 3; i++) {
        const double p = r.uniform(0, 1);
        if (p < 0.6)
            wr32(ram, at[i], 0);
        else if (p < 0.8)
            wr32(ram, at[i], max[i] - u32(r.range(0, 2)));
        else if (p < 0.9)
            wr32(ram, at[i], u32(r.range(0, s32(max[i]))));
    }
}

// The gates: active, pad 2, demo/TEKKEN FORCE main mode, pause, practice clock, replay, rounds.
void random_gates(std::span<u8> ram, Rng& r) {
    wr32(ram, 0x357D58, r.chance(0.9) ? 1u : 0u);
    wr32(ram, 0x357D8C, r.chance(0.9) ? 1u : 0u);
    if (r.chance(0.3))
        wr32(ram, 0x3580AC, r.chance(0.5) ? 1u : 0u), wr32(ram, 0x3580A0, r.chance(0.5) ? 1u : 0u);
    if (r.chance(0.3))
        wr32(ram, 0x2AF140, r.chance(0.5) ? 1u : 0u);
    if (r.chance(0.3))
        wr32(ram, 0x2AC868, r.chance(0.5) ? 1u : 0u);
    if (r.chance(0.3))
        wr32(ram, 0x357D74, u32(r.range(0, 5)));
    if (r.chance(0.3))
        wr32(ram, 0x356080, r.chance(0.5) ? 1u : 0u);
    if (r.chance(0.5))
        wr32(ram, 0x356064, u32(r.range(-200, 7000)));
    if (r.chance(0.3))
        wr32(ram, 0x35601C, u32(r.range(0, 3000)));
}

// Trail slots: free, state 1 or 2 with timers around their edges, alpha near 0.
void random_trail(std::span<u8> ram, Rng& r) {
    for (u32 i = 0; i < 0x80; i++) {
        const u32 s = 0x392EB0 + 0x80 * i;
        if (!r.chance(i < 6 ? 0.8 : 0.05))
            continue;
        wr32(ram, s + 4, u32(r.range(0, 3)));
        wr32(ram, s + 8, u32(r.range(-1, 3)));
        wr32(ram, s + 0x70, r.chance(0.15) ? (r.chance(0.5) ? 0u : 0x80000000u) : fb(r.uniform(-0.05f, 1.0f)));
        for (u32 q = 0x10; q < 0x70; q += 4)
            wr32(ram, s + q, u32(r.range(0, 0x8000)));
    }
}

// Pip records: states 0..3, timers near 1, phases around the end value, wins/counts.
void random_pips(std::span<u8> ram, Rng& r) {
    for (u32 side = 0; side < 2; side++) {
        const u32 P = 0x392E70 + 0x1C * side;
        if (!r.chance(0.8))
            continue;
        wr32(ram, P, u32(r.range(0, 3)));
        wr32(ram, P + 4, u32(r.range(0, 3)));
        wr32(ram, P + 8, u32(r.range(0, 4)));
        wr32(ram, P + 0xC, r.chance(0.5) ? 1u : 0u);
        wr32(ram, P + 0x10, u32(r.range(200, 420))), wr32(ram, P + 0x14, u32(r.range(50, 64)));
        wr32(ram, P + 0x18, fb(r.uniform(0.7f, 3.3f)));
        if (r.chance(0.2)) // exactly at the end phase (with the pause on, it stays there)
            wr32(ram, P + 0x18, rd32(ram, 0x355170));
        const u32 f = rd32(ram, kFighters + 4 * side);
        wr16(ram, f + 0x8E, u16(r.range(0, 4)));
        ram[kGame + 13 * side + 0x75] = u8(r.range(0, 5));
        ram[kGame + 13 * side + 0x75 + 13] = u8(r.range(0, 5));
    }
}

// Health, max, the shown percentage and last frame's, the character file.
void random_health(std::span<u8> ram, Rng& r) {
    for (u32 side = 0; side < 2; side++) {
        const u32 f = rd32(ram, kFighters + 4 * side);
        const s32 m = r.chance(0.7) ? s32(rd32(ram, f + 0x6C0)) : s32(r.range(1, 20000000));
        wr32(ram, f + 0x6C0, u32(m));
        const double p = r.uniform(0, 1);
        s32 h = p < 0.1 ? m : p < 0.2 ? 0 : p < 0.25 ? -s32(r.range(1, 1000)) : p < 0.3 ? m + 5
                                                                                 : s32(r.range(1, std::max(m, 1))); // m ≤ 0 in a capture with no fighters
        wr32(ram, f + 0x6BC, u32(h));
        wr16(ram, f + 0x6C8, u16(r.range(0, 100)));
        wr32(ram, 0x3578E8 + 4 * side, u32(r.range(0, 100)));
        if (r.chance(0.3))
            wr16(ram, f + 0x48, u16(r.range(-2, 0x75)));
    }
}

} // namespace

DIFF_TEST(hud_sprite_push, "fn_001F0468 vs t4r::fight::hud_sprite_push (save state)") {
    run_state(ctx, 0x1F0468, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_counts(ram, r);
        wr32(ram, kScratch, fb(r.uniform(0, 2)));
        return {u32(r.range(0, 0x15)), u32(r.range(0, 0x3F)), u32(r.range(0, 0x2800)), u32(r.range(0, 0x1C00)),
                0x0FFFFFF0, u32(r.range(0, 0x200)), u32(r.range(0, 0x200))};
    });
}

DIFF_TEST(hud_plate_push, "fn_001F0A80 vs t4r::fight::hud_plate_push (save state)") {
    run_state(ctx, 0x1F0A80, 40, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_counts(ram, r);
        return {u32(r.range(0, 0x1A)), 1, u32(r.range(0, 0x2800)), 0x390, 0x0FFFFFF0, 0x100, 0x100};
    });
}

DIFF_TEST(hud_quad_push, "fn_001F0538 vs t4r::fight::hud_quad_push (save state)") {
    run_state(ctx, 0x1F0538, 40, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_counts(ram, r);
        for (u32 q = 0; q < 0x60; q += 4)
            wr32(ram, kScratch + q, u32(r.range(0, 0x7FFFFFFF)));
        return {u32(r.range(0, 8)), u32(r.range(0, 7)), kScratch, kScratch + 0x40 + 4 * u32(r.range(0, 1))};
    });
}

DIFF_TEST(hud_timer_digits, "fn_001F0700 vs t4r::fight::hud_timer_digits (save state)") {
    run_state(ctx, 0x1F0700, 120, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_counts(ram, r);
        random_gates(ram, r);
        wr32(ram, kGame, pick_kind(r, rd32(ram, kGame)));
        const double p = r.uniform(0, 1);
        const s32 t = p < 0.2 ? s32(r.range(-20, 0)) : p < 0.4 ? s32(r.range(95, 130)) : s32(r.range(0, 99));
        return {0x1300, u32(r.range(0x200, 0x1A00)), 0x0FFFFFF0, u32(t)};
    });
}

DIFF_TEST(hud_trail, "fn_001F1260 / fn_001F13E8 vs the trail ports (save state)") {
    run_state(ctx, 0x1F13E8, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_counts(ram, r);
        random_gates(ram, r);
        random_trail(ram, r);
        return {};
    });
    run_state(ctx, 0x1F1260, 40, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_trail(ram, r);
        if (r.chance(0.1))
            for (u32 i = 0; i < 0x80; i++)
                wr32(ram, 0x392EB0 + 0x80 * i + 4, 1); // all taken
        for (u32 q = 0; q < 0x60; q += 4)
            wr32(ram, kScratch + q, u32(r.range(0, 0x7FFFFFFF)));
        return {u32(r.range(0, 1)), kScratch, kScratch + 0x40};
    });
}

DIFF_TEST(hud_pips, "fn_001F0F78 / fn_001F0B50 vs the pip ports (save state)") {
    run_state(ctx, 0x1F0F78, 120, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_counts(ram, r);
        random_gates(ram, r);
        random_pips(ram, r);
        wr32(ram, kGame, r.chance(0.4) ? 4u : pick_kind(r, rd32(ram, kGame)));
        return {};
    });
    run_state(ctx, 0x1F0F50, 10, [](std::span<u8>, Rng& r) -> std::vector<u32> {
        return {u32(r.range(0, 3))};
    });
}

DIFF_TEST(hud_fill, "fn_001F1628 vs t4r::fight::hud_fill (save state)") {
    run_state(ctx, 0x1F1628, 120, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_counts(ram, r);
        random_gates(ram, r);
        random_trail(ram, r);
        random_pips(ram, r);
        random_health(ram, r);
        wr32(ram, 0x3568B0, r.chance(0.85) ? 0u : u32(r.range(1, 3)));
        wr32(ram, kGame, pick_kind(r, rd32(ram, kGame)));
        return {};
    });
}

} // namespace t4r::diff
