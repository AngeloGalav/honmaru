// Differential tests: the SDK libm acosf port (src/sdk/acos.cpp) against the originals —
// the wrapper 0x297CA8 and the kernel 0x298228 (docs/specs/sdk_libm.md). Finite inputs in
// [-1, 1] (everything the quaternion slerp can hand over after its clamp) plus the exact
// band edges. The wrapper's NaN/domain-error handler paths are not ported and not generated.

#include "harness.h"

#include <bit>

#include "sdk/acos.h"

namespace t4r::diff {

namespace {

// A float bit pattern in [-1, 1] from one of the bands the kernel branches on, random sign.
u32 acos_arg(Rng& rng) {
    s64 mag;
    switch (rng.range(0, 7)) {
    case 0: // exactly +-1 and its neighbours
        mag = 0x3F800000 - rng.range(0, 3);
        break;
    case 1: // the 0.5 band edge (0x3EFFFFFF / 0x3F000000) and neighbours
        mag = 0x3EFFFFFF + rng.range(-1, 2);
        break;
    case 2: // the 2^-122 tiny cutoff and neighbours
        mag = 0x23000000 + rng.range(-2, 2);
        break;
    case 3: // zero and subnormals
        mag = rng.range(0, 0x7FFFFF);
        break;
    case 4: // small band, uniform values in [0, 0.5]
        mag = std::bit_cast<s32>(float(rng.range(0, 500000)) / 1e6f);
        break;
    case 5: // large band, uniform values in [0.5, 1]
        mag = std::bit_cast<s32>(float(rng.range(500000, 1000000)) / 1e6f);
        break;
    case 6: // any magnitude below 1.0
        mag = rng.range(0, 0x3F7FFFFF);
        break;
    default: // the exact thresholds and round-number values
        mag = rng.range(0, 5) == 0
            ? rng.range(0, 0x3F7FFFFF)
            : std::bit_cast<s32>(float(rng.range(-1000000, 1000000)) / 1e6f);
        break;
    }
    u32 bits = u32(mag) & 0x7FFFFFFFu;
    return bits | (u32(rng.range(0, 1)) << 31);
}

} // namespace

DIFF_TEST(sdk_ieee754_acosf, "fn_00298228 vs t4r::sdk::ieee754_acosf") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        const u32 x = acos_arg(ctx.rng);
        ctx.ee.reset();
        ctx.ee.call(0x00298228, {Arg::fbits(x)});
        const u32 ours = sdk::ieee754_acosf(x);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours), [&] { return "acos(" + hexf(x) + ")"; });
    }
}

DIFF_TEST(sdk_acosf, "fn_00297CA8 vs t4r::sdk::acosf") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        const u32 x = acos_arg(ctx.rng);
        ctx.ee.reset();
        ctx.ee.call(0x00297CA8, {Arg::fbits(x)});
        const u32 ours = sdk::acosf(x);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours), [&] { return "acosf(" + hexf(x) + ")"; });
    }
}

} // namespace t4r::diff
