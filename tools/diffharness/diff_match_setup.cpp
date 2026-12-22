// Differential tests for mode 4's first states: the next fight of every game kind (docs/specs/fight_states.md).

#include "fight/dispatch.h"
#include "state_run.h"

namespace t4r::diff {

namespace {

constexpr u32 G = 0x2A8BF8;

u32 story_file(std::span<const u8> ram, Rng& r) { // a character file that has a story
    for (;;)
        if (const u32 f = u32(r.range(0, 75)); rd32(ram, 0x30E114 + 0x1C * f) < 23)
            return f;
}

void prep(std::span<u8> ram, Rng& r, u32 kind) {
    wr32(ram, rd32(ram, 0x304B94) + 0x58, r.u32_()); // rand
    if (r.chance(0.7)) { // a save's progress, counted by the game's own routine
        for (u32 s = 0; s < 21; s++)
            ram[0x36C2B8 + 0x60 + s] = u8((1u << r.range(0, 4)) - 1); // costumes open in order
        fight::dispatch(ram, 0x1E2CC0, nullptr, 0);
    }
    wr32(ram, G, kind);
    ram[G + 0xE] = r.chance(0.4) ? 1 : 0;
    ram[G + 0x24] = 8;
    const u32 human = u32(r.range(0, 1));
    const u32 players = r.chance(0.3) ? 2 : 1;
    ram[G + 0x27] = u8(players);
    ram[G + 0x29] = u8(human);
    ram[G + 0x2A] = u8(human ^ 1);
    for (u32 p = 0; p < 2; p++) {
        wr32(ram, 0x357D84 + 4 * p, players == 2 || p == human);
        wr32(ram, 0x3578A0 + 4 * p, story_file(ram, r));
        wr32(ram, 0x3578A8 + 4 * p, u32(r.range(0, 2)));
        ram[rd32(ram, 0x2A9420 + 4 * p) + 0x19B] = 7;
    }
    wr32(ram, G + 0x30, u32(r.range(0, 7)));
    wr32(ram, G + 0x4C, r.u32_());
    ram[0x357878] = u8(r.range(0, 1));
    if (ram[G + 0xE] != 0) // a ladder is running
        for (u32 i = 0; i < 9; i++) {
            wr32(ram, 0x36C578 + 4 * i, u32(r.range(0, 28)));
            wr32(ram, 0x36C5A0 + 8 * i, u32(r.range(0, 18)));
            wr32(ram, 0x36C5A4 + 8 * i, u32(r.range(0, 1)));
            ram[0x36C5E8 + i] = r.chance(0.5) ? 0xFF : u8(1 + r.range(0, 2));
        }
    if (kind == 4) {
        ram[G + 0x68] = u8(r.range(0, 8));
        for (u32 i = 0; i < 26; i++)
            wr32(ram, G + 0xEC + 4 * i, u32(r.range(0, 4)));
        for (u32 i = 0; i < 4; i++)
            wr32(ram, G + 0xDC + 4 * i, r.chance(0.5) ? 26 : u32(r.range(0, 9)));
        wr32(ram, G + 0xD8, u32(r.range(0, 3)));
        for (u32 i = 0; i < 21; i++)
            wr32(ram, G + 0x84 + 4 * i, u32(r.range(0, 3)));
        for (u32 p = 0; p < 2; p++) {
            const u32 side = G + 0x69 + 13 * p, size = u32(r.range(1, 8));
            for (u32 i = 0; i < 8; i++)
                ram[side + i] = r.chance(0.2) ? 0xFF : u8(story_file(ram, r));
            ram[side + 8] = r.chance(0.5) ? 0xFF : 0;
            ram[side + 9] = u8(r.range(0, s32(size) - 1));
            ram[side + 0xA] = u8(r.range(0, s32(size)));
            for (u32 i = 0; i < ram[side + 0xA]; i++)
                ram[side + i] = u8(story_file(ram, r));
            ram[side + 0xC] = u8(size);
        }
    }
    if (kind == 6) {
        wr32(ram, G + 0x50, u32(r.range(0, 40)));
        wr32(ram, G + 0x30, u32(r.range(0, 12)));
        for (u32 i = 0; i < 21; i++)
            wr32(ram, G + 0x68 + 4 * i, u32(r.range(0, 6)));
        for (u32 i = 0; i < 26; i++)
            wr32(ram, G + 0xD0 + 4 * i, u32(r.range(0, 5)));
        for (u32 i = 0; i < 4; i++) {
            wr32(ram, G + 0x58 + 4 * i, r.chance(0.5) ? 21 : u32(r.range(0, 18)));
            wr32(ram, G + 0xC0 + 4 * i, r.chance(0.5) ? 26 : u32(r.range(0, 9)));
        }
        wr32(ram, G + 0x54, u32(r.range(0, 3)));
        wr32(ram, G + 0xBC, u32(r.range(0, 3)));
        for (u32 s = 0; s < 21; s++)
            for (u32 i = 0; i < 20; i++)
                wr32(ram, 0x36D7D0 + 0xF0 * s + 12 * i, 38 - 2 * i);
    }
    for (u32 s = 0; s < 19; s++) // each character's use
        for (u32 k = 0; k < 16; k += 4)
            wr32(ram, 0x36EE28 + 0x34 + 0x10 * s + k, u32(r.range(0, 50)));
    if (kind == 1) // the demos' lists, sometimes empty
        for (u32 a : {0x36C520u, 0x36C4B8u})
            for (u32 i = 0; i < (a == 0x36C520 ? 21u : 26u); i++)
                wr32(ram, a + 4 * i, r.chance(0.8) || (a == 0x36C520 && i >= 19) ? 0xFFFFFFFF : i);
    wr32(ram, 0x2AC868, r.chance(0.1) ? 1 : 0); // a replay
    for (u32 k = 0; k < 10; k += 2)
        wr16(ram, 0x357DC0 + 0x1C0 + k, u16(r.range(0, 15)));
}

} // namespace

namespace {

void next_fight(DiffContext& ctx, u32 kind, int iters) { // state 1, 0x1DED90
    run_state(ctx, 0x1DED90, iters, [kind](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        prep(ram, r, kind);
        return {G};
    });
}

} // namespace

DIFF_TEST(match_next, "mode 4's state 1 (0x1DED90) in Arcade, attract, VS, Time Attack, Practice, 8, Tekken Force, 10 vs t4r::fight") {
    for (u32 kind : {0u, 1u, 3u, 5u, 7u, 8u, 9u, 10u})
        next_fight(ctx, kind, 40);
}
DIFF_TEST(match_next_story, "mode 4's state 1 (0x1DED90) in Story vs t4r::fight") { next_fight(ctx, 2, 110); }
DIFF_TEST(match_next_team, "mode 4's state 1 (0x1DED90) in Team Battle vs t4r::fight") { next_fight(ctx, 4, 110); }
DIFF_TEST(match_next_survival, "mode 4's state 1 (0x1DED90) in Survival vs t4r::fight") { next_fight(ctx, 6, 110); }

DIFF_TEST(match_states, "mode 4's states 0, 2 and 3 (0x1DECA0, 0x1DEFE8, 0x1DF1E8) vs t4r::fight") {
    run_state(ctx, 0x1DECA0, 6, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        prep(ram, r, 0);
        return {G};
    });
    run_state(ctx, 0x1DEFE8, 150, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const u32 kinds[] = {0, 2, 5, 9, 4};
        prep(ram, r, kinds[r.range(0, 4)]);
        if (r.chance(0.5)) { // the eighth fight against slot 13
            wr32(ram, G + 0x30, 7);
            wr32(ram, 0x36C5A0 + 8 * 7, r.chance(0.8) ? 13 : 9);
            wr32(ram, 0x36C5A4 + 8 * 7, 0);
        }
        for (u32 p = 0; p < 2; p++)
            wr16(ram, rd32(ram, 0x2A9420 + 4 * p) + 0x48, r.chance(0.4) ? u16(r.range(0x3C, 0x3D)) : u16(r.range(0, 76)));
        ram[0x2A8C21] = u8(r.range(0, 1));
        return {G};
    });
    run_state(ctx, 0x1DF1E8, 30, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        prep(ram, r, 0);
        wr32(ram, 0x357A00, 0x1CCA040);
        wr32(ram, 0x356270, 0x36C140 + 2 * u32(r.range(0, 5)));
        for (u32 i = 0; i < 12; i++)
            ram[0x36C140 + i] = u8(r.range(0, 0x1E));
        return {G};
    });
}

} // namespace t4r::diff
