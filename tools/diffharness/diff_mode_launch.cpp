// Differential tests for the launch of a mode and the character select's set-up (docs/specs/menus.md §10)
// against the original, on a front-end capture (T4R_FIGHT_STATE).

#include "base/ee_float.h"
#include "state_run.h"

namespace t4r::diff {

namespace {

void scramble(std::span<u8> ram, Rng& r, u32 from, u32 to) {
    for (u32 a = from; a < to; a += 4)
        wr32(ram, a, r.u32_());
}

// The words the launch reads and writes; the sound queue points at its buffer.
void prep(std::span<u8> ram, Rng& r) {
    scramble(ram, r, 0x2A8BFC, 0x2A8D50);
    for (u32 a = 0x36C2B8; a < 0x36C2C0; a++)
        ram[a] = u8(r.range(0, 6));
    ram[0x36C2BC] = u8(r.range(0, 1));
    ram[0x36C2BD] = u8(r.range(0, 1));
    scramble(ram, r, 0x36C578, 0x36C5A0);
    scramble(ram, r, 0x36C140, 0x36C150);
    for (u32 a : {0x356080u, 0x356084u, 0x357860u, 0x357864u, 0x357828u, 0x357D60u, 0x357D64u, 0x357D6Cu, 0x357878u,
                  0x357938u, 0x39AEC8u, 0x357F74u})
        wr32(ram, a, r.u32_());
    wr32(ram, 0x357D70, u32(r.range(0, 8)));
    wr32(ram, 0x2AC868, r.chance(0.2) ? 1 : 0);
    wr32(ram, 0x357A00, 0x1CCA040);
    wr32(ram, 0x356EFC, u32(r.range(0, 1)));
    wr32(ram, 0x35697C, u32(r.range(0, 4)));
    wr32(ram, 0x357D38, u32(r.range(0, 7)));
    wr32(ram, 0x1CCAA04, r.u32_());
}

void loaded_or_not(std::span<u8> ram, Rng& r) {
    for (u32 s = 0; s < 120; s++)
        wr32(ram, 0x2C1148 + 0x54 * s + 0x1C, r.chance(0.9) ? 3 : u32(r.range(0, 4)));
}

} // namespace

DIFF_TEST(mode_launch, "the launch 0x1DD7F8 for every kind, its ladder 0x1E7240 and step script 0x1DE808, and what the menu lets go of (0x1DE768, 0x1FE5B8) vs t4r::fight") {
    run_state(ctx, 0x1DD7F8, 220, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        prep(ram, r);
        static u32 turn = 0;
        return {turn++ % 12, u32(r.range(0, 3))};
    });
    run_state(ctx, 0x1E7240, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        prep(ram, r);
        return {u32(r.range(0, 8))};
    });
    run_state(ctx, 0x1DE808, 40, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        prep(ram, r);
        return {0x2A8BF8, u32(r.range(0, 0x16)), u32(r.range(0, 12))};
    });
    for (u32 addr : {0x1DE768u, 0x1FE5B8u, 0x1DDE48u, 0x1FBAA8u})
        run_state(ctx, addr, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            prep(ram, r);
            wr32(ram, 0x2A8BF8, u32(r.range(0, 10)));
            return {};
        });
    for (u32 addr : {0x1DE6A8u, 0x1E4EE8u, 0x1972A0u, 0x1E4D70u})
        run_state(ctx, addr, 12, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            prep(ram, r);
            return {u32(r.range(0, 1))};
        });
}

DIFF_TEST(mode_select_setup, "the character select's requests, checks and draw state (0x1F7410, 0x1F74D8, 0x1F7670, 0x225348, 0x2253C8, 0x225418, 0x222EF0, 0x1F6B88 ...) vs t4r::fight") {
    for (u32 addr : {0x1F7410u, 0x1F74D8u, 0x1F7670u, 0x221DD0u, 0x26BD18u, 0x24F0A0u})
        run_state(ctx, addr, 16, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            prep(ram, r);
            loaded_or_not(ram, r);
            scramble(ram, r, 0x3568B8, 0x3568D8);
            scramble(ram, r, 0x1CC9D30, 0x1CC9F30);
            scramble(ram, r, 0x1E33D40, 0x1E33D40 + 9 * 0x68);
            wr32(ram, 0x357AFC, u32(r.range(0, 2)));
            return {};
        });
    for (u32 addr : {0x225348u, 0x2253C8u, 0x225418u})
        run_state(ctx, addr, 36, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            prep(ram, r);
            loaded_or_not(ram, r);
            for (u32 b = 0, slot = 0; b < 0x80 && slot < 3; b++) { // the announcer's banks count as loaded
                const u32 d = 0x31B190 + 16 * b, lo = rd16(ram, d + 0xA), n = 0x118 + slot;
                if (n < lo || n >= lo + rd16(ram, d + 0xC))
                    continue;
                wr32(ram, 0x1CCA86C + 16 * slot, b);
                wr32(ram, 0x1CCA86C + 16 * slot++ + 8, 0);
                b = u32(-1);
            }
            return {u32(r.range(0, 11))};
        });
    for (u32 addr : {0x222EF0u, 0x2025C0u})
        run_state(ctx, addr, 12, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            prep(ram, r);
            loaded_or_not(ram, r);
            return {u32(r.range(0, 1))};
        });
    run_state(ctx, 0x1F6B88, 6, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        scramble(ram, r, 0x396F70, 0x39A920);
        scramble(ram, r, 0x3578F4, 0x357910);
        wr32(ram, 0x3568D8, r.u32_());
        return {};
    });
    run_state_f(ctx, 0x1F22C8, 100, [](std::span<u8>, Rng& r) {
        return StateArgs{{0x1E80000}, {ee::from_host(r.uniform(-500, 500)), ee::from_host(r.uniform(-500, 500))}};
    });
}

DIFF_TEST(mode_select_stream, "the select's fighter file stream and panel pictures (0x202598, 0x2025E0, 0x202608, 0x1F7A70, 0x1DECD8, 0x1E30E0, 0x224B58) vs t4r::fight") {
    for (u32 addr : {0x202598u, 0x2025E0u, 0x202608u, 0x224B58u, 0x1DECD8u, 0x1E30E0u, 0x1F7A70u})
        run_state(ctx, addr, 40, [addr](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            prep(ram, r);
            for (u32 s = 20; s < 46; s++) {
                const u32 S = 0x2C1148 + 0x54 * s;
                wr32(ram, S + 0x1C, r.chance(0.8) ? 3 : u32(r.range(0, 4)));
                wr32(ram, S + 0x48, r.chance(0.95) ? 0 : 1);
            }
            wr32(ram, 0x3568D4, 0);
            for (u32 p = 0; p < 2; p++) {
                wr32(ram, 0x357D84 + 4 * p, u32(r.range(0, 1)));
                wr32(ram, 0x3569A0 + 4 * p, 0);
            }
            return {addr == 0x1DECD8 ? 0x2A8BF8u : u32(r.range(0, 1))};
        });
}

DIFF_TEST(mode_fighter_pump, "the fighter files' pump 0x202638 with 0x202510, 0x2024E8 and 0x202470 vs t4r::fight") {
    run_state(ctx, 0x202638, 120, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        prep(ram, r);
        const bool ready = r.chance(0.4);
        for (u32 s = 7; s < 46; s++)
            wr32(ram, 0x2C1148 + 0x54 * s + 0x1C, ready || r.chance(0.7) ? 3 : u32(r.range(0, 4)));
        for (u32 p = 0; p < 2; p++) {
            wr32(ram, 0x3569A0 + 4 * p, u32(r.range(0, 3)));
            wr16(ram, rd32(ram, 0x2A9420 + 4 * p) + 0x3E, u16(r.range(0, 1)));
            wr16(ram, rd32(ram, 0x2A9420 + 4 * p) + 0x48, u16(r.range(0, 30)));
        }
        if (r.chance(0.5))
            wr32(ram, 0x357D38, 6);
        return {};
    });
}

DIFF_TEST(mode_select_pictures, "the select's picture tables 0x1F7538 / 0x24F220 / 0x1DD110 vs t4r::fight (character_select capture)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    if (rd32(state, 0x357D38) != 6) {
        ctx.note("skipped: needs the character_select capture (its picture files are loaded)");
        return;
    }
    run_state(ctx, 0x1F7538, 12, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        wr32(ram, 0x357AFC, r.chance(0.8) ? 1 : 2);
        scramble(ram, r, 0x3568B8, 0x3568D4);
        for (auto [file, n] : {std::pair<u32, u32>{0x7A, 15}, {0x7F, 24}, {0x85, 27}, {0x88, 40}}) {
            const u32 at = rd32(ram, 0x1B213C0 + 4 * file);
            scramble(ram, r, at, at + 0x20 * n);
        }
        if (r.chance(0.3)) // one record with another count
            wr32(ram, rd32(ram, 0x1B213C0 + 4 * 0x84), 3);
        return {};
    });
}

} // namespace t4r::diff
