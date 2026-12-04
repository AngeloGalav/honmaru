// Differential tests for the speed-mode scheduler (src/fight/speed.cpp) against the original
// at 0x1B1048, including its LCG (0x2A2538) — the state block is placed inside the compared
// span, the pointer global at 0x304B94 is set up per sample. Synthetic fighters and move
// records — no game data. Facts only.

#include "harness.h"

#include <vector>

#include "base/ee_float.h"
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

DIFF_TEST(speed_smooth, "fn_00182820 vs t4r::fight::speed_smooth") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    constexpr u32 kRam2 = 0x358000; // reaches the game-state global 0x357830
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x11000, ctxA = 0x12000, ctxB = 0x12100, other = 0x13000, rec = 0x15000;
        auto flt = [&] { return u32(ctx.rng.range(0, 0xffffffff)); };
        auto small = [&](double lo, double hi) {
            return ctx.rng.chance(0.4) ? t4r::ee::from_host(float(ctx.rng.uniform(lo, hi)))
                                       : flt();
        };
        // Game state: often inside the blend set {4,5,6,8,9,0xE..0x10,0x12..0x14}.
        const u32 blend_set[] = {4, 5, 6, 8, 9, 0xE, 0xF, 0x10, 0x12, 0x13, 0x14};
        ee.w32(0x357830, ctx.rng.chance(0.6) ? blend_set[ctx.rng.range(0, 10)]
                                             : u32(ctx.rng.range(0, 32)));
        ee.w32(0x2A9420, ctxA);
        ee.w32(0x2A9424, ctxB);
        // The blend weights and 1.15 at their ROM values.
        ee.w32(0x355DA4, 0x3F4CCCCD);
        ee.w32(0x355DA8, 0x3E4CCCCD);
        ee.w32(0x355DAC, 0x3E4CCCCD);
        ee.w32(0x355DB0, 0x3F4CCCCD);
        ee.w32(0x355DB4, 0x3F923333);
        for (u32 c : {ctxA, ctxB}) {
            ee.w32(c + 0xDB0, small(-100, 100));
            ee.w16(c + 0x42, u16(ctx.rng.chance(0.3) ? 0xB : ctx.rng.range(0, 0xffff)));
        }
        ee.w32(other + 0xDB0, small(-100, 100));
        ee.w16(f + 0x3C, u16(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 0xffff)));
        ee.w16(f + 0x14C,
               u16(ctx.rng.chance(0.3) ? 0 : ctx.rng.chance(0.5) ? ctx.rng.range(-30000, -1)
                                                                 : ctx.rng.range(1, 30000)));
        ee.w32(f + 0x64, other);
        ee.w32(f + 0xA4, small(40, 80));
        ee.w32(f + 0xDB0, small(-100, 100));
        ee.w32(f + 0xDB4, flt());
        ee.w32(f + 0xDB8, small(-100, 100));
        ee.w32(f + 0xDBC, small(-100, 100));
        ee.w32(f + 0xDC0, u32(ctx.rng.range(0, 12)));
        ee.w32(f + 0xC0, rec);
        ee.w16(rec + 0x14,
               u16(ctx.rng.chance(0.4) ? (ctx.rng.chance(0.5) ? 0x562C : 0x562E)
                                       : ctx.rng.range(0, 0xffff)));
        std::vector<u8> base(kRam2);
        ee.read_bytes(0, base.data(), kRam2);
        ee.call(0x00182820, {Arg::integer(f)});
        std::vector<u8> orig(kRam2);
        ee.read_bytes(0, orig.data(), kRam2);
        std::vector<u8> port = base;
        ctx.sample();
        fight::speed_smooth(std::span<u8>(port), f);
        const std::pair<u32, u32> win[] = {
            {0x11000, 0x16000}, {0x2A9400, 0x2A9500}, {0x355D00, 0x355DC0}, {0x357800, 0x357900}};
        for (auto [lo, hi] : win)
            for (u32 i = lo; i < hi; i++)
                if (orig[i] != port[i]) {
                    ctx.expect_eq(u64(orig[i]), u64(port[i]),
                                  [&] { return "ram @" + std::to_string(i); });
                    return;
                }
    }
}

} // namespace t4r::diff
