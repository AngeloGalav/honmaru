// Differential tests for the speed-mode scheduler (src/fight/speed.cpp) against the original
// at 0x1B1048, including its LCG (0x2A2538) — the state block is placed inside the compared
// span, the pointer global at 0x304B94 is set up per sample. Synthetic fighters and move
// records — no game data. Facts only.

#include "harness.h"

#include <vector>

#include "fight/speed.h"

namespace t4r::diff {

namespace {
constexpr u32 kCompare = 0x20000; // fighter at 0x11000, move record at 0x15000, rng block at 0x18000
constexpr u32 kRam = 0x305000;    // the buffers must reach the rng pointer global at 0x304B94

void compare_ram(DiffContext& ctx, const std::vector<u8>& orig, const std::vector<u8>& port) {
    for (u32 i = 0; i < kCompare; i++)
        if (orig[i] != port[i]) {
            ctx.expect_eq(u64(orig[i]), u64(port[i]), [&] { return "ram @" + std::to_string(i); });
            return;
        }
}
} // namespace

DIFF_TEST(speed_mode_schedule, "fn_001B1048 vs t4r::fight::speed_mode_schedule") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x11000, rec = 0x15000, rng = 0x18000;
        ee.w32(0x304B94, rng);
        ee.w32(rng + 0x58, u32(ctx.rng.range(0, 0x7fffffff)));
        ee.w32(f + 0x4C, ctx.rng.chance(0.8) ? 0 : u32(ctx.rng.range(1, 9)));
        ee.w32(f + 0xC0, rec);
        ee.w32(rec + 0x28, u32(ctx.rng.range(0, 0xffffffff))); // flags: 0x20 and 0x20000000 bits
        ee.w32(rec + 0x04, u32(ctx.rng.range(0, 0xffffffff))); // bit 0x4 tested here
        const u32 settled[] = {0x3F800000u, 0x40000000u, 0x40400000u, 0x40800000u};
        ee.w32(f + 0xEB4, ctx.rng.chance(0.8)
                                    ? settled[ctx.rng.range(0, 3)]
                                    : u32(ctx.rng.range(0, 0xffffffff)));
        ee.w16(f + 0xEB8, u16(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 0xffff)));
        ee.w16(f + 0xEBA, u16(ctx.rng.range(-5, 5)));
        ee.w16(f + 0x2D2, u16(ctx.rng.range(0, 0xffff)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        ee.call(0x001B1048, {Arg::integer(f)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        fight::speed_mode_schedule(std::span<u8>(port), f);
        compare_ram(ctx, orig, port);
    }
}

} // namespace t4r::diff
