// Differential test: the SDK libm sqrtf port (core/sdk/sqrt.cpp) against the original
// __ieee754_sqrtf at 0x299310 (docs/specs/sdk_libm.md). Random bit patterns aimed at every
// band: exact squares, subnormals, negatives, inf/NaN, and the exponent-parity split.

#include "harness.h"

#include <bit>

#include "sdk/sqrt.h"

namespace t4r::diff {

namespace {

u32 sqrt_arg(Rng& rng) {
    switch (rng.range(0, 7)) {
    case 0: // small integers and their squares (exact roots)
        return std::bit_cast<u32>(float(rng.range(0, 4096)));
    case 1: // exact squares of k/64 (exact in binary)
        return std::bit_cast<u32>(float(rng.range(0, 4096)) / 4096.f *
                                  (float(rng.range(0, 4096)) / 4096.f));
    case 2: // subnormals and the smallest normals
        return u32(rng.range(0, 0x1000000));
    case 3: // negatives (and -0)
        return u32(rng.range(1, 0x3F800000)) | 0x80000000u;
    case 4: // inf / NaN
        return 0x7F800000u | u32(rng.range(0, 0x7FFFFF));
    case 5: // near 1 (the round-to-odd boundary region)
        return 0x3F800000u + u32(rng.range(-64, 64));
    case 6: // wide magnitude range
        return u32(rng.range(0, 0x5F000000));
    default: // any finite magnitude
        return u32(rng.range(0, 0x7F7FFFFF));
    }
}

} // namespace

DIFF_TEST(sdk_ieee754_sqrtf, "fn_00299310 vs t4r::sdk::ieee754_sqrtf") {
    ctx.iterations = std::min(ctx.iterations, 4000);
    for (int it = 0; it < ctx.iterations; ++it) {
        const u32 x = sqrt_arg(ctx.rng);
        ctx.ee.reset();
        ctx.ee.call(0x00299310, {Arg::fbits(x)});
        const u32 ours = sdk::ieee754_sqrtf(x);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours), [&] { return "sqrt(" + hexf(x) + ")"; });
    }
}

} // namespace t4r::diff
