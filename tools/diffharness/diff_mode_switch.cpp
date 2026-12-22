// Differential tests for the loop tail's mode switch (docs/specs/loader.md §7) against the original, on any
// capture (T4R_FIGHT_STATE; run on the front-end ones: title, main menu, options, select).

#include "state_run.h"

#include "fight/dispatch.h"

namespace t4r::diff {

namespace {

constexpr u32 kMode = 0x357D38, kKind = 0x2A8BF8;
constexpr u32 kScratch = 0x1E80000; // free RAM past the .bss, inside the compared range

// A random mode and game kind, the areas, flags and buffers scrambled so that every store shows.
void shake(std::span<u8> ram, Rng& r) {
    wr32(ram, kMode, u32(r.range(0, 14)));
    wr32(ram, kKind, u32(r.range(0, 12)));
    for (u32 a = 0x1B213C0; a < 0x1B213C0 + 4 * 0x9F; a += 4)
        wr32(ram, a, r.u32_());
    for (u32 a = 0x1B3D6C0; a < 0x1B3D6C0 + 12 * 6; a += 4)
        wr32(ram, a, r.u32_());
    for (u32 i = 0; i < 120; i++)
        wr32(ram, 0x1CC9060 + 4 * i, 0);
    for (u32 a : {0x3569A0u, 0x3569A4u, 0x3569A8u, 0x356BFCu, 0x356C00u, 0x3579E8u, 0x3579ECu})
        wr32(ram, a, r.u32_());
}

} // namespace

DIFF_TEST(mode_release, "the release and buffer routines of the mode switch (0x2046F0 ... 0x205390) vs t4r::fight") {
    for (u32 addr : {0x202400u, 0x2028B8u, 0x202B28u, 0x204738u, 0x2047A8u, 0x2047F8u, 0x204818u, 0x204868u, 0x2048A8u,
                     0x2048E0u, 0x204930u, 0x2050C0u, 0x205390u, 0x202940u, 0x215548u, 0x215558u})
        run_state(ctx, addr, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            shake(ram, r);
            return {};
        });
    for (u32 addr : {0x2024A0u, 0x202620u, 0x215568u})
        run_state(ctx, addr, 20, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            shake(ram, r);
            return {u32(r.range(0, 1))};
        });
    run_state(ctx, 0x2046F0, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r);
        for (u32 i = 0; i < 0x9F; i++)
            if (r.chance(0.3))
                ram[0x312220 + i] = u8(r.u32_());
        return {u32(r.range(0, 255))};
    });
    for (u32 addr : {0x204D08u, 0x204E28u})
        run_state(ctx, addr, 20, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            shake(ram, r);
            return {r.u32_()};
        });
}

DIFF_TEST(mode_areas, "the allocator areas by mode and kind 0x204388 / 0x204480 / 0x204510 / 0x2045F0 / 0x204698 / 0x213F60 vs t4r::fight") {
    run_state(ctx, 0x204388, 250, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r);
        return {kScratch, u32(r.range(0, 1)), u32(r.range(0, 12))};
    });
    for (u32 addr : {0x204480u, 0x204510u, 0x2045F0u, 0x204698u})
        run_state(ctx, addr, 250, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            shake(ram, r);
            return {kScratch, u32(r.range(0, 12))};
        });
    run_state(ctx, 0x213F60, 20, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r);
        return {u32(r.range(0, 5)), r.u32_(), r.u32_()};
    });
}

DIFF_TEST(mode_film, "the film object's resets 0x2674B0 / 0x267690 / 0x268400 / 0x2686A0 / 0x267988 / 0x268C20 ... 0x268D30 and the picture memory 0x214548 / 0x214610 vs t4r::fight") {
    // A film object, a film and up to five tracks in free RAM, all scrambled; the object's virtual table real.
    constexpr u32 kObj = kScratch, kFilm = kScratch + 0x400, kTracks = kScratch + 0x800;
    auto world = [](std::span<u8> ram, Rng& r) {
        for (u32 a = kScratch; a < kScratch + 0x1000; a += 4)
            wr32(ram, a, r.u32_());
        wr32(ram, kObj, kFilm);
        wr32(ram, kObj + 0x30, 0x32CDB8);
        for (u32 a = 0x3575A8; a < 0x3575C8; a += 4)
            wr32(ram, a, r.u32_());
        for (u32 a = 0x1B3D7A8; a < 0x1B3D7E8; a += 4) // the picture memory table, so that a skipped layout shows
            wr32(ram, a, r.u32_());
    };
    const auto run = [&](u32 addr, int iters, auto args) {
        run_state(ctx, addr, iters, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            world(ram, r);
            return args(r);
        });
    };
    run(0x268D30, 40, [](Rng& r) { return std::vector<u32>{kTracks, r.u32_(), r.u32_()}; });
    run(0x2674B0, 40, [](Rng& r) { return std::vector<u32>{kTracks, r.u32_(), r.u32_()}; });
    for (u32 addr : {0x268CD8u, 0x268D08u})
        run(addr, 20, [](Rng&) { return std::vector<u32>{kTracks}; });
    run(0x268C80, 20, [](Rng&) { return std::vector<u32>{kFilm}; });
    run(0x268C20, 20, [](Rng&) { return std::vector<u32>{kObj}; });
    run(0x267690, 60, [](Rng& r) {
        return std::vector<u32>{kFilm, kTracks, u32(r.range(-1, 5)), r.u32_() & 0xFFFFFF, u32(r.range(-70000, 70000))};
    });
    run(0x267988, 20, [](Rng&) { return std::vector<u32>{kObj + 8, kObj}; });
    run(0x2686A0, 20, [](Rng&) { return std::vector<u32>{kObj}; });
    run(0x268400, 20, [](Rng&) { return std::vector<u32>{kObj, kFilm}; });
    run(0x214548, 40, [](Rng& r) { return std::vector<u32>{u32(r.range(0, 6))}; });
    run(0x214610, 60, [](Rng& r) { return std::vector<u32>{u32(r.range(0, 15))}; });
}

DIFF_TEST(mode_switch, "fn_001978D0 (the loop tail's mode and sub-state switch) and fn_00205B48 (its resources) vs t4r::fight") {
    run_state(ctx, 0x205B48, 150, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r);
        const u32 now = u32(r.range(0, 0xE));
        wr32(ram, 0x2A8BF8, u32(r.range(0, 11)));
        wr32(ram, kMode, now);
        return {now, r.chance(0.4) ? 4 : u32(r.range(0, 13))};
    });
    for (u32 before = 0; before < 15; before++) // the film's buffers, by the mode left
        run_state(ctx, 0x205408, 1, [before](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            shake(ram, r);
            return {before};
        });
    run_state(ctx, 0x196F60, 20, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r);
        for (u32 f : {rd32(ram, 0x2A9420), rd32(ram, 0x2A9424)})
            if (f && f < 0x1F00000)
                ram[f + 0x19B] = u8(r.u32_());
        return {u32(r.range(0, 14))};
    });
    // Between the front end's modes, and the sub-state alone, as the loop calls it.
    run_state(ctx, 0x1978D0, 300, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r);
        static const u32 kNew[] = {0xE, 0xE, 0xE, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0xA, 0xB, 0xC, 0xD};
        wr32(ram, kMode + 4, kNew[r.range(0, 16)]);
        wr32(ram, kMode + 0x10, r.chance(0.3) ? 0x1F : r.chance(0.5) ? u32(r.range(15, 18)) : u32(r.range(0, 0x1E)));
        wr32(ram, kMode + 0x58, r.u32_());
        for (u32 o : {0x4u, 0x14u, 0x18u, 0x1Cu, 0x20u, 0x28u, 0x2Cu}) // the film object's mode, to see it re-entered
            wr32(ram, 0x2DFBB8 + o, r.u32_());
        if (r.chance(0.3))
            wr32(ram, kMode, 4);
        return {};
    });
}

} // namespace t4r::diff
