// Differential tests for the main menu's setup and preloader (docs/specs/menus.md §2.2) against the original,
// on the front-end captures (T4R_FIGHT_STATE).

#include "state_run.h"

#include "base/ee_float.h"
#include "fight/dispatch.h"

namespace t4r::diff {

namespace {

constexpr u32 kScratch = 0x1E80000; // free RAM past the .bss, inside the compared range

// The state the group reads and writes, scrambled; slots mostly loaded; modes of the front end.
void shake(std::span<u8> ram, Rng& r) {
    static const u32 kModes[] = {1, 2, 2, 2, 3, 5, 6, 0, 4, 7};
    wr32(ram, 0x357D38, kModes[r.range(0, 9)]);
    const bool most = r.chance(0.6);
    for (u32 i = 0; i < 120; i++) {
        const u32 S = 0x2C1148 + 0x54 * i;
        wr32(ram, S + 0x1C, most && r.chance(0.97) ? 3 : u32(r.range(0, 4)));
        for (u32 o : {0xCu, 0x14u, 0x34u})
            wr32(ram, S + o, r.u32_());
        wr32(ram, 0x1CC9060 + 4 * i, 0);
    }
    for (u32 a : {0x2AE62Cu, 0x2AE630u, 0x2AE634u, 0x2AE63Cu, 0x2AF20Cu, 0x2AF210u, 0x2AF214u, 0x2AF218u, 0x2AF248u,
                  0x2AF24Cu, 0x2AF250u, 0x356010u, 0x35689Cu, 0x3568A0u, 0x35697Cu, 0x357724u, 0x3573D8u, 0x357D68u,
                  0x357AFCu, 0x3579D0u, 0x3579D4u, 0x1CCAFA4u, 0x2A8C0Cu, 0x2A8C10u})
        wr32(ram, a, r.u32_());
    for (u32 a = 0x1E36CE0; a < 0x1E37500; a += 4) // panels, timers, notice
        wr32(ram, a, r.u32_());
    for (u32 a = 0x1CE5D20; a < 0x1CE5DC0; a += 4)
        wr32(ram, a, r.u32_());
    for (u32 a = 0x1CE6610; a < 0x1CE6628; a += 4)
        wr32(ram, a, r.u32_());
    for (u32 a = 0x1E346D4; a < 0x1E346E4; a += 4)
        wr32(ram, a, r.u32_());
    for (u32 a : {0x36C2B8u, 0x36C2EEu, 0x36C2EFu, 0x36C2F0u})
        ram[a] = r.chance(0.5) ? 0 : u8(r.range(1, 255));
    ram[0x36C2B8 + 0x75] = u8(r.range(0, 1)); // the THEATER entry's unlock byte
    wr32(ram, 0x36C288, u32(r.range(0, 9)));  // the cursor
    if (r.chance(0.5))                        // the players' files match the last ones
        for (u32 i = 0; i < 2; i++)
            wr16(ram, 0x2AE634 + 2 * i, rd16(ram, rd32(ram, 0x2A9420 + 4 * i) + 0x40));
}

} // namespace

DIFF_TEST(menu_preload, "the menu's preloader 0x1E0630 / 0x1E0690 and its requests and checks (0x213C30 ... 0x1FE498) vs t4r::fight") {
    for (u32 addr : {0x213C30u, 0x213C58u, 0x213C78u, 0x27DC28u, 0x27DC68u, 0x27DCD0u, 0x27D7E0u, 0x1F0258u, 0x1F02A0u,
                     0x1F0340u, 0x1E0680u})
        run_state(ctx, addr, 16, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            shake(ram, r);
            return {};
        });
    for (u32 addr : {0x1FE3C8u, 0x1FE498u, 0x1EC558u})
        run_state(ctx, addr, 50, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            shake(ram, r);
            // The unlock word 0x1EC558 tests, all nine bits set half the time.
            for (u32 a = 0x36C2B8 + 0x50; a <= 0x36C2B8 + 0x50; a += 4)
                wr32(ram, a, r.chance(0.5) ? r.u32_() | 0x1FF : r.u32_());
            return {};
        });
    // The whole list, from any of its steps; every check passes often enough to run several.
    const auto list = [](Rng& r) { return (r.chance(0.5) ? 0x30D600u : 0x30D408u) + 8 * u32(r.range(0, 6)); };
    run_state(ctx, 0x1E0630, 60, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r);
        return {list(r)};
    });
    run_state(ctx, 0x1E0690, 60, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r);
        wr32(ram, 0x3564C0, list(r));
        return {};
    });
}

DIFF_TEST(menu_setup, "the main menu's setup 0x1E0968 / 0x27CD50 / 0x27CE18 ... 0x27CFE0 / 0x1E2138, its resets and the fades 0x250CD8 / 0x250D40 vs t4r::fight") {
    for (u32 addr : {0x27CD50u, 0x27CE18u, 0x27CE88u, 0x27CEC8u, 0x27CF38u, 0x27CF78u, 0x27CFD0u, 0x27CFE0u, 0x27D888u,
                     0x1E21A0u, 0x1E2208u, 0x1E2218u, 0x1E2228u, 0x1E2238u, 0x1AAA40u, 0x1AC580u, 0x1BE528u, 0x24CDD8u,
                     0x24F080u})
        run_state(ctx, addr, 16, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            shake(ram, r);
            return {};
        });
    run_state(ctx, 0x1E0968, 30, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r);
        return {kScratch};
    });
    for (u32 addr : {0x1E0688u, 0x2702A0u, 0x270088u, 0x272990u, 0x197660u, 0x197B08u, 0x22A030u, 0x205FC0u})
        run_state(ctx, addr, 16, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            shake(ram, r);
            return {r.chance(0.5) ? u32(r.range(0, 6)) : r.u32_()};
        });
    u32 choice = 0; // every choice around the clamp, made already or not
    run_state(ctx, 0x1E2138, 24, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r);
        ram[0x36C2EE] = choice >= 16 ? 1 : 0;
        const u32 c = choice++;
        return {c % 8 == 7 ? r.u32_() : c % 8};
    });
    run_state(ctx, 0x272988, 6, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r);
        return {r.u32_(), kScratch};
    });
    run_state(ctx, 0x1AAED0, 40, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r);
        return {u32(r.range(0, 1))};
    });
    run_state(ctx, 0x24A690, 30, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r);
        return {u32(r.range(0, 1)), u32(r.range(0, 1))};
    });
    run_state(ctx, 0x250CD8, 40, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r);
        return {u32(r.range(0, 200)), r.u32_(), r.u32_(), r.u32_()};
    });
    run_state_f(ctx, 0x250D40, 40, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake(ram, r);
        return {{r.u32_(), r.u32_(), r.u32_()}, {ee::from_host(r.uniform(-60.f, 220.f))}};
    });
}

} // namespace t4r::diff
