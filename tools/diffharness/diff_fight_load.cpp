// Differential tests for mode 4's loading states 4-9 and 11 (docs/specs/fight_states.md §3).

#include "base/ee_float.h"
#include "fight/dispatch.h"
#include "state_run.h"

namespace t4r::diff {

namespace {

constexpr u32 G = 0x2A8BF8;

u32 slot(u32 n) { return 0x2C1148 + 0x54 * n; }

void loaded(std::span<u8> ram, Rng& r, double chance) { // every resource slot, loaded or not
    const bool all = r.chance(chance);
    for (u32 n = 0; n < 0x78; n++)
        wr32(ram, slot(n) + 0x1C, all || r.chance(0.9) ? 3 : u32(r.range(0, 4)));
    wr32(ram, 0x357338, all || r.chance(0.7)); // the stage's models built
    wr32(ram, 0x357274, all || r.chance(0.7));
}

void prep(std::span<u8> ram, Rng& r) {
    wr32(ram, G, u32(r.range(0, 10)));
    wr32(ram, G + 0x20, u32(r.range(-1, 3)));
    ram[G + 0x24] = 8;
    ram[G + 0x27] = u8(r.range(1, 2));
    wr32(ram, G + 0x30, u32(r.range(0, 7)));
    wr32(ram, G + 0x34, u32(r.range(0, 3) == 0 ? 9 : r.range(0, 120)));
    wr32(ram, G + 0x50, u32(r.range(0, 3) == 0 ? r.range(990, 1005) : r.range(0, 120)));
    ram[G + 0x68] = u8(r.range(0, 12));
    wr32(ram, 0x2A8C28, u32(r.range(0, 7)));
    wr32(ram, 0x357884, u32(r.range(0, 4) == 0 ? r.range(1, 3) : r.range(170, 190)));
    wr32(ram, 0x357888, u32(r.range(0, 1)));
    ram[0x2A8BFE] = u8(r.range(0, 1));
    wr16(ram, 0x3578B4, u16(r.chance(0.2) ? r.range(0, 3) : r.range(0, 0x340)));
    for (u32 p = 0; p < 2; p++)
        wr32(ram, 0x356028 + 4 * p, r.chance(0.3) ? 0x800u : r.chance(0.3) ? 0x10u : 0u);
    // The fighters' sets, and the ones the two places already hold.
    const u32 f0 = rd32(ram, 0x2A9420), f1 = rd32(ram, 0x2A9424);
    const u32 a = u32(r.range(0, 4)), b = r.chance(0.3) ? a : u32(r.range(0, 4));
    for (u32 p = 0; p < 2; p++) {
        const u32 f = p == 0 ? f0 : f1, set = p == 0 ? a : b;
        wr16(ram, f + 0x3E, u16(r.chance(0.9) ? p : 2));
        wr16(ram, f + 0x40, u16(set));
        wr32(ram, f + 0x44, set);
        wr16(ram, f + 0x42, u16(r.chance(0.2) ? 0x12 : set));
        wr16(ram, f + 0x48, u16(r.range(0, 74)));
        for (u32 at : {0x1B33A94u, 0x1B33AE4u})
            wr32(ram, at + 4 * p, r.chance(0.4) ? 0xFFFFFFFF : u32(r.range(0, 4)));
        wr32(ram, 0x3569D0 + 4 * p, u32(r.range(0, 1)));
    }
}

void state(DiffContext& ctx, u32 addr, int iters) {
    run_state(ctx, addr, iters, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        prep(ram, r);
        loaded(ram, r, 0.5);
        return {G};
    });
}

} // namespace

DIFF_TEST(load_states_vs, "mode 4's states 4, 5 and 8 (0x1DF248, 0x1DF2B0, 0x1DF720): the VS screen's files vs t4r::fight") {
    state(ctx, 0x1DF248, 60);
    state(ctx, 0x1DF2B0, 60);
    state(ctx, 0x1DF720, 60);
}

DIFF_TEST(load_states_files, "mode 4's state 6 (0x1DF540) and its file requests (0x20B238, 0x20B740) vs t4r::fight") {
    state(ctx, 0x1DF540, 40);
    for (u32 addr : {0x20B238u, 0x20B740u})
        run_state(ctx, addr, 200, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            prep(ram, r);
            return {rd32(ram, 0x2A9420), rd32(ram, 0x2A9424)};
        });
}

DIFF_TEST(load_states_wait, "mode 4's states 7, 9 and 11 (0x1DF620, 0x1DF7B8, 0x1DF920) vs t4r::fight") {
    state(ctx, 0x1DF620, 120);
    state(ctx, 0x1DF7B8, 100);
    state(ctx, 0x1DF920, 60);
}

DIFF_TEST(load_stage, "0x202948, 0x240168, 0x233338: the stage's files, asked for and built vs t4r::fight") {
    const auto setup = [](std::span<u8> ram, Rng& r) {
        loaded(ram, r, 0.5);
        const u32 stages[] = {6, 9, 11, 12, 13, 14, 15};
        wr32(ram, 0x357D5C, r.chance(0.6) ? stages[r.range(0, 6)] : u32(r.range(0, 25)));
        wr32(ram, 0x357338, r.chance(0.2));
        wr32(ram, 0x357274, r.chance(0.2));
        wr32(ram, 0x357D38, 4);
        const u32 area = 0x1B3D6C0 + 12 * 2; // the area the builders take from: tight or roomy
        const u32 start = 0x1000000, room = r.chance(0.5) ? 0x200000 : u32(r.range(0, 0x120)) << 12;
        wr32(ram, area + 4, start);
        wr32(ram, area, start + room);
        wr32(ram, area + 8, start + room);
    };
    run_state(ctx, 0x202948, 90, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        setup(ram, r);
        wr32(ram, 0x3569A8, u32(r.range(0, 6)));
        return {};
    });
    for (u32 addr : {0x240168u, 0x233338u})
        run_state(ctx, addr, 60, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            setup(ram, r);
            return {};
        });
}

DIFF_TEST(load_challenger, "0x1BC198, 0x1E8878: a second player joins, the join countdown vs t4r::fight") {
    run_state(ctx, 0x1BC198, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        prep(ram, r);
        wr32(ram, 0x357828, r.chance(0.8)); // someone lost
        for (u32 p = 0; p < 2; p++)
            wr32(ram, 0x357870 + 4 * p, r.chance(0.5)); // asks to join
        return {};
    });
    run_state(ctx, 0x1E8878, 120, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        prep(ram, r);
        return {u32(r.range(0, 1)), u32(r.range(0, 1))};
    });
}

DIFF_TEST(load_small, "0x205E58, 0x205D00, 0x27FC40, 0x1E3080, 0x202850: small loading helpers vs t4r::fight") {
    for (u32 addr : {0x205E58u, 0x205D00u})
        run_state(ctx, addr, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            prep(ram, r);
            wr32(ram, 0x357D38, u32(r.range(3, 8))); // the game mode
            return {u32(r.range(0, 3)), u32(r.range(0, 1))};
        });
    run_state(ctx, 0x27FC40, 60, [](std::span<u8>, Rng& r) -> std::vector<u32> { return {r.u32_() >> r.range(0, 31)}; });
    run_state(ctx, 0x1E3080, 21, [](std::span<u8>, Rng& r) -> std::vector<u32> { return {u32(r.range(0, 20))}; });
    run_state(ctx, 0x202850, 40, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        loaded(ram, r, 0.5);
        return {};
    });
}

namespace {

void vs_screen(std::span<u8> ram, Rng& r, u32 kind) { // any moment of the VS screen
    prep(ram, r);
    wr32(ram, G, kind);
    wr32(ram, 0x357920, r.chance(0.1) ? 2 : 0); // the last frame still waits
    wr32(ram, 0x357924, r.chance(0.2) ? 0x7F0000 : u32(r.range(0, 0x7F)) << 16 | u32(r.range(0, 0xFF)));
    const u32 starts[] = {0, 1, 0x1F, 0x3D, 0x46, 0x51, 0x56, 0x60};
    wr32(ram, 0x357928, r.chance(0.6) ? starts[r.range(0, 7)] : u32(r.range(0, 0x70)));
    for (u32 c = 0; c < 4; c++) // the lists' lengths, now and then full
        wr32(ram, 0x3568E8 + 4 * c, r.chance(0.8) ? 0 : u32(r.range(5, 32)));
    const auto phase = [&] { return ee::from_host(float(r.uniform(-4, 4))); };
    for (u32 i = 0; i < 13; i++) {
        const u32 p = 0x39A920 + 0x30 * i;
        wr16(ram, p + 0x28, u16(r.range(0, 4)));
        wr16(ram, p + 0x2A, u16(r.range(0, 3)));
        wr32(ram, p + 0x2C, phase());
        for (u32 k = 0; k < 0x1C; k += 4)
            wr32(ram, p + k, u32(r.range(0, k == 0 ? 11 : 0x2000)));
    }
    for (u32 i = 0; i < 2; i++) {
        const u32 p = 0x39AC40 + 0x100 * i;
        wr16(ram, p + 0xF0, u16(r.range(0, 6)));
        wr16(ram, p + 0xF2, u16(r.range(0, 8)));
        wr16(ram, p + 0xF4, u16(r.range(0, 3)));
        wr32(ram, p + 0xF8, phase());
        wr32(ram, p + 0xFC, phase());
        wr16(ram, rd32(ram, 0x2A9420 + 4 * i) + 0x48, u16(r.range(0, 74)));
    }
    wr32(ram, 0x35791C, phase());
    fight::dispatch(ram, 0x205928, nullptr, 0); // the screen's buffers
    const u32 file[1] = {0x6C}; // the panels' pictures: textures of any size
    const u32 pictures = u32(fight::dispatch(ram, 0x205CE8, file, 1).v0);
    for (u32 i = 0; i < 3; i++) {
        const u32 tex = 0x1EF0000 + 0x40 * i;
        wr32(ram, pictures + 0x20 * i + 0x18, tex);
        wr32(ram, tex + 0x18, r.u32_());
        wr32(ram, tex + 0x1C, r.u32_());
    }
    for (u32 i = 0; i < 16; i++)
        wr16(ram, 0x2A8C40 + 2 * i, u16(r.range(0, 3)));
    for (u32 s = 0; s < 2; s++) {
        const u32 side = 0x2A8C61 + 13 * s;
        for (u32 i = 0; i < 8; i++)
            ram[side + i] = u8(r.range(0, 74));
        ram[side + 9] = u8(r.range(0, 7));
        ram[side + 0xA] = u8(r.range(0, 8));
        ram[side + 0xC] = u8(r.range(0, 8));
    }
}

} // namespace

namespace {

void vs_frames(DiffContext& ctx, u32 kind) {
    run_state(ctx, 0x1F9DE8, 150, [kind](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        vs_screen(ram, r, kind);
        return {};
    });
}

} // namespace

DIFF_TEST(vs_screen, "the VS screen's frame (0x1F9DE8): every part, panel and list vs t4r::fight") { vs_frames(ctx, 0); }
DIFF_TEST(vs_screen_team, "the VS screen's frame (0x1F9DE8) in Team Battle vs t4r::fight") { vs_frames(ctx, 4); }
DIFF_TEST(vs_screen_force, "the VS screen's frame (0x1F9DE8) in Tekken Force vs t4r::fight") { vs_frames(ctx, 9); }

DIFF_TEST(fade_step, "0x250DA8: a frame of the screen fade (its drawing 0x250AC0 left out) vs t4r::fight") {
    run_state(ctx, 0x250DA8, 120, [&ctx](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        ctx.ee.hle(0x250AC0, [](Ee&) {}, "fade_draw"); // it waits for the DMA
        const u32 B = 0x1CE6610, n = u32(r.range(1, 20));
        wr32(ram, B, r.chance(0.8));
        wr32(ram, B + 4, ee::from_host(float(r.uniform(0, 128))));
        wr32(ram, B + 8, ee::from_host(float(r.uniform(-40, 40))));
        wr32(ram, B + 0xC, u32(r.range(0, 20)));
        wr32(ram, B + 0x10, n);
        return {};
    });
}

DIFF_TEST(vs_heading, "the VS screen's heading and frame (0x1DF300) for every game kind vs t4r::fight") {
    for (u32 kind = 0; kind <= 10; kind++)
        run_state(ctx, 0x1DF300, 15, [kind](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            vs_screen(ram, r, kind);
            return {G};
        });
}

} // namespace t4r::diff
