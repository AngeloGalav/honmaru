// Differential test: the SDK libm atan chain port (core/sdk/atan2.cpp) against the originals —
// the atan2f wrapper 0x297EA8 and atanf 0x2976E0 (docs/specs/sdk_libm.md). Random bit patterns
// plus the specials the routines branch on (zeros, infinities, NaN, the reduction thresholds);
// only the returned float bits are compared — the wrapper's errno write on (0, 0) is not
// ported, so RAM is not compared here. Facts only.

#include "harness.h"

#include <vector>

#include "sdk/atan2.h"

namespace t4r::diff {

namespace {
// A float bit pattern: mostly uniform random, with a healthy share of the specials and of the
// exact threshold values the routines compare their bit patterns against.
u32 float_bits(Rng& rng) {
    static const u32 kSpecial[] = {
        0x00000000u, 0x80000000u, 0x3f800000u, 0xbf800000u, 0x7f800000u, 0xff800000u, 0x7fc00000u,
        0x7ff00001u, 0xffc00000u, 0x3f490fdau, 0xc0490fdau, 0x3edfffffu, 0x3ee00000u, 0x3f2fffffu,
        0x3f300000u, 0x3f97ffffu, 0x3f980000u, 0x401bffffu, 0x401c0000u, 0x30ffffffu, 0x31000000u,
        0x507fffffu, 0x50800000u, 0x7f7fffffu, 0x00800000u, 0x00000001u, 0x4016cbe4u, 0x3fc90fdcu};
    switch (rng.range(0, 9)) {
    case 0:
        return kSpecial[size_t(rng.range(0, int(sizeof(kSpecial) / sizeof(kSpecial[0])) - 1))];
    case 1: // small exponents: values around 1, where the reductions switch
        return (u32(rng.range(0, 1)) << 31) | u32(0x70 + rng.range(0, 0x16)) << 23 |
               u32(rng.range(0, 0x7fffff));
    default:
        return u32(rng.range(0, 0xffffffff));
    }
}
} // namespace

DIFF_TEST(sdk_atan2, "fn_00297EA8 vs t4r::sdk::atan2f") {
    for (int it = 0; it < ctx.iterations; ++it) {
        u32 y = float_bits(ctx.rng), x = float_bits(ctx.rng);
        ctx.ee.reset();
        ctx.ee.call(0x00297EA8, {Arg::fbits(y), Arg::fbits(x)});
        u32 orig = ctx.ee.fpr[0];
        u32 ours = sdk::atan2f(y, x);
        ctx.expect_eq(orig, ours,
                      [&] { return "atan2(" + hexf(y) + ", " + hexf(x) + ")"; });
    }
}

DIFF_TEST(sdk_atanf, "fn_002976E0 vs t4r::sdk::atanf") {
    for (int it = 0; it < ctx.iterations; ++it) {
        u32 x = float_bits(ctx.rng);
        ctx.ee.reset();
        ctx.ee.call(0x002976E0, {Arg::fbits(x)});
        u32 orig = ctx.ee.fpr[0];
        u32 ours = sdk::atanf(x);
        ctx.expect_eq(orig, ours, [&] { return "atan(" + hexf(x) + ")"; });
    }
}

} // namespace t4r::diff
