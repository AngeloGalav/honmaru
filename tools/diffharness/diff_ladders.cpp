// Differential tests for the ladder builders (docs/specs/modes.md §5) against the original, on any capture.

#include "state_run.h"

namespace t4r::diff {

namespace {

void prep(std::span<u8> ram, Rng& r) {
    for (u32 a = 0x36C578; a < 0x36C5F8; a += 4)
        wr32(ram, a, r.u32_());
    for (u32 a = 0x2A8C16; a < 0x2A8C3C; a++)
        ram[a] = u8(r.range(0, 255));
    ram[0x2A8BF8 + 0xE] = r.chance(0.05) ? 1 : 0;
    ram[0x2A8BF8 + 0x24] = u8(r.range(1, 8));
    wr32(ram, 0x357D84, u32(r.range(0, 1)));
    wr32(ram, 0x357D88, u32(r.range(0, 1)));
    if (r.chance(0.7)) // which slots are open: at least twelve of the 21
        wr32(ram, 0x35789C, (r.u32_() | 0x555555) & 0x1FFFFF);
    const u32 seed = rd32(ram, 0x304B94); // the C library's rand state
    if (seed > 0x100000 && seed + 0x60 < 0x1F00000)
        wr32(ram, seed + 0x58, r.u32_());
}

} // namespace

DIFF_TEST(ladder_builders, "the arcade, story and Tekken Force ladders 0x1E8950, 0x1E9438, 0x1E9728 with 0x1E76B8, 0x1E73E8, 0x1E7C10 vs t4r::fight") {
    for (u32 addr : {0x1E8950u, 0x1E9438u, 0x1E9728u})
        run_state(ctx, addr, addr == 0x1E9438 ? 230 : 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            prep(ram, r);
            static u32 file = 0;
            do // each character file that has a story, in turn
                file = (file + 1) % 80;
            while (rd32(ram, 0x30E114 + 0x1C * file) >= 23);
            return {0x2A8BF8, file};
        });
    run_state(ctx, 0x1E6E68, 90, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        prep(ram, r);
        const u32 left = 0x1E80000;
        for (u32 i = 0; i < 21; i++) {
            wr32(ram, left + 4 * i, r.chance(0.8) ? i : 0xFFFFFFFF);
            wr32(ram, left + 0x100 + 4 * i, 0);
        }
        return {21, left, left + 0x100, u32(r.range(0, 3))};
    });
}

} // namespace t4r::diff
