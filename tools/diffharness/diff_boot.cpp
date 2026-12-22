// Differential tests for the game's start (docs/specs/boot.md) against the original, on any capture
// (T4R_FIGHT_STATE). Each routine starts from scrambled words, so that every store shows.

#include "state_run.h"

#include <bit>

namespace t4r::diff {

namespace {

void scramble(std::span<u8> ram, Rng& r, u32 from, u32 to) {
    for (u32 a = from; a < to; a += 4)
        wr32(ram, a, r.u32_());
}

// Everything the start resets, except what it reads: the program's tables and pointers.
void scramble_all(std::span<u8> ram, Rng& r) {
    scramble(ram, r, 0x2A9420, 0x2A95B0);
    scramble(ram, r, 0x356020, 0x356054);
    scramble(ram, r, 0x3580A0, 0x3580D4);
    scramble(ram, r, 0x36C2B8, 0x36F000);
    scramble(ram, r, 0x1B2151C, 0x1B21640);
    scramble(ram, r, 0x1B33A94, 0x1B33B0C);
    scramble(ram, r, 0x1CCA8F8, 0x1CCA948);
    scramble(ram, r, 0x1CC9930, 0x1CC9978);
    scramble(ram, r, 0x1D40E80, 0x1D40E9C);
    scramble(ram, r, 0x2CCE70, 0x2CCF18);
    scramble(ram, r, 0x35B240, 0x35B240 + 20 * 0x300);
    for (u32 a : {0x357418u, 0x35786Cu, 0x3577A4u, 0x3577A8u, 0x3577ACu, 0x3577B0u, 0x3577B4u, 0x2AC868u, 0x357938u,
                  0x39AEC8u, 0x36C288u, 0x36C28Cu, 0x36C290u, 0x357BF0u, 0x357BF4u, 0x3578B0u, 0x35789Cu, 0x3565F4u,
                  0x356C20u, 0x1CD07A0u, 0x1CD07A4u, 0x357D3Cu, 0x357D48u, 0x357D84u, 0x357D88u, 0x357D5Cu,
                  0x2C6E88u, 0x2C6E8Cu, 0x2C6E94u, 0x2C6E98u, 0x1B34CC4u, 0x1B34CFCu, 0x1CCAF1Cu, 0x1CCAF20u,
                  0x1CCAF24u, 0x1CCAF28u})
        wr32(ram, a, r.u32_());
}

std::vector<u32> plain(std::span<u8> ram, Rng& r) {
    scramble_all(ram, r);
    return {};
}

} // namespace

DIFF_TEST(boot_resets, "the start's resets (0x198A68, 0x1977B8, 0x1A8F30, 0x205A48 ...) vs t4r::fight") {
    for (u32 addr : {0x198A68u, 0x1B2280u, 0x1977B8u, 0x20B028u, 0x20B668u, 0x1A8F30u, 0x1E9F08u, 0x251030u, 0x250FE8u,
                     0x205A48u, 0x1E6F80u, 0x224FE8u, 0x225480u, 0x1E4EB8u, 0x1EF130u, 0x205F70u, 0x205F90u})
        run_state(ctx, addr, 8, plain);
    run_state(ctx, 0x22C7F0, 20, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        plain(ram, r);
        return {0x1CD07A0, r.u32_()};
    });
    run_state(ctx, 0x224DB0, 60, [](std::span<u8>, Rng& r) -> std::vector<u32> {
        return {u32(r.range(-1, 6)), u32(r.range(0, 3))};
    });
}

DIFF_TEST(boot_names, "roster names and files 0x1E2EE0 / 0x1E2F50, the name copy 0x22B258, the rankings 0x1E9F30 vs t4r::fight") {
    run_state(ctx, 0x1E2EE0, 40, [](std::span<u8>, Rng& r) -> std::vector<u32> { return {u32(r.range(0, 20))}; });
    run_state(ctx, 0x1E2F50, 60, [](std::span<u8>, Rng& r) -> std::vector<u32> {
        return {u32(r.range(-1, 24) < 0 ? 0 : r.range(0, 24)), u32(r.range(0, 1))};
    });
    run_state(ctx, 0x22B258, 200, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        // Text of plain, two-byte and zero bytes, copied with short limits.
        for (u32 i = 0; i < 32; i++) {
            ram[0x1E80000 + i] = r.chance(0.15) ? 0 : r.chance(0.4) ? u8(0x80 | r.u32_()) : u8(0x20 + r.range(0, 90));
            ram[0x1E80100 + i] = u8(r.u32_());
        }
        return {0x1E80100, 0x1E80000, u32(r.range(0, 20))};
    });
    run_state(ctx, 0x1E9F30, 4, plain);
}

DIFF_TEST(boot_options, "the options at the start 0x1E1E88 / 0x1E1F10 / 0x1E2570 / 0x1E2CC0 / 0x1E1F98 vs t4r::fight") {
    const auto options = [](std::span<u8> ram, Rng& r) {
        for (u32 a = 0x36C2B8; a < 0x36C340; a++)
            ram[a] = u8(r.range(0, 7)); // values the setters take
        scramble(ram, r, 0x2A8F70, 0x2A8FF0);
        for (u32 s = 0; s < 21; s++)
            wr16(ram, 0x2BA626 + 12 * s, u16(r.u32_()));
        for (u32 k = 0; k < 26; k++)
            ram[0x36C318 + k] = u8(r.range(0, 3)); // unlocks
        wr32(ram, 0x35789C, r.u32_());
        wr32(ram, 0x3565F4, r.u32_());
    };
    run_state(ctx, 0x1E1E88, 8, plain);
    run_state(ctx, 0x1E1F10, 60, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        options(ram, r);
        return {0x2B9DF0 + 0x18 * u32(r.range(0, 14))};
    });
    run_state(ctx, 0x1E2570, 40, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        options(ram, r);
        return {u32(r.range(0, 1)), u32(r.range(0, 1))};
    });
    for (u32 addr : {0x1E2CC0u, 0x1E1F98u})
        run_state(ctx, addr, 20, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            options(ram, r);
            return {};
        });
}

DIFF_TEST(boot_camera, "the camera record's start 0x21F440 and its angle order 0x218460 vs t4r::fight") {
    run_state(ctx, 0x21F440, 10, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        plain(ram, r);
        ram[0x2A8C21] = u8(r.range(0, 1));
        wr32(ram, 0x356C40, u32(r.range(0, 1)));
        return {0x2CA540};
    });
    run_state(ctx, 0x218460, 200, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const u32 k = u32(r.range(0, 1)), c = 0x1CC9930 + 0x48 * k;
        wr32(ram, 0x356C40, k);
        ram[0x2A8C21] = u8(r.range(0, 1));
        wr32(ram, c, u32(r.range(0, 1)));
        const float a = float(r.range(-90, 90)), b = r.chance(0.2) ? a : float(r.range(-90, 90));
        wr32(ram, c + 4, std::bit_cast<u32>(a));
        wr32(ram, c + 8, std::bit_cast<u32>(b));
        return {};
    });
}

DIFF_TEST(boot_loads, "the resident resources' requests and checks 0x229248 / 0x228EB8 / 0x202BD8 / 0x202C70 / 0x2291A8 / 0x229058 vs t4r::fight") {
    for (u32 addr : {0x229248u, 0x228EB8u, 0x202BD8u})
        run_state(ctx, addr, 8, plain);
    for (u32 addr : {0x202C70u, 0x2291A8u, 0x229058u})
        run_state(ctx, addr, 120, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            // Mostly all loaded, now and then one slot that is not.
            for (u32 s = 0; s < 120; s++)
                wr32(ram, 0x2C1148 + 0x54 * s + 0x1C, 3);
            if (r.chance(0.8))
                wr32(ram, 0x2C1148 + 0x54 * u32(r.range(0x39, 0x5F)) + 0x1C, u32(r.range(0, 4)));
            return {};
        });
}

DIFF_TEST(boot_steps, "the start's two halves 0x229A48 and 0x229B90 vs t4r::fight") {
    for (u32 addr : {0x229A48u, 0x229B90u})
        run_state(ctx, addr, 5, plain);
}

DIFF_TEST(boot_static_init, "the static constructors in the list 0x2A8BB4 (0x1FE098 ... 0x27C2F0) vs t4r::fight") {
    for (u32 addr : {0x1FE098u, 0x209208u, 0x23D420u, 0x248960u, 0x24D090u, 0x269678u, 0x26D4B0u, 0x26FF40u, 0x273650u,
                     0x279748u, 0x27C2F0u})
        run_state(ctx, addr, 4, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            for (auto [from, to] : {std::pair<u32, u32>{0x1B21700, 0x1B21780}, {0x1CDAF80, 0x1CDB240}, {0x1CE50C0, 0x1CE5E40},
                                    {0x2DFBE0, 0x2E0090}, {0x1E33D20, 0x1E34940}, {0x1E36C60, 0x1E36CC0}, {0x357930, 0x357940}})
                scramble(ram, r, from, to);
            return {};
        });
}

} // namespace t4r::diff
