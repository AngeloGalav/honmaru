// Differential tests: the SDK libm asinf port (core/sdk/asin.cpp) against the originals —
// the wrapper 0x297DA8 and the kernel 0x298658 (docs/specs/sdk_libm.md). Finite inputs in
// [-1, 1] (everything the head aim can hand over after its clamp) plus the exact band edges
// (1, 0.5, 0.975, the 2^-28 tiny cutoff). The wrapper's NaN/domain-error handler paths are
// exercised by the sdk_asinf_errno test, which also compares the errno word.

#include "harness.h"

#include <bit>

#include "sdk/asin.h"

namespace t4r::diff {

namespace {

// A float bit pattern in [-1, 1] from one of the bands the kernel branches on, random sign.
u32 asin_arg(Rng& rng) {
    s64 mag;
    switch (rng.range(0, 8)) {
    case 0: // exactly +-1 and its neighbours
        mag = 0x3F800000 - rng.range(0, 3);
        break;
    case 1: // the 0.5 band edge (0x3EFFFFFF / 0x3F000000) and neighbours
        mag = 0x3EFFFFFF + rng.range(-1, 2);
        break;
    case 2: // the 0.975 band edge (0x3F799999) and neighbours
        mag = 0x3F799999 + rng.range(-2, 3);
        break;
    case 3: // the 2^-28 tiny cutoff (0x31FFFFFF) and neighbours
        mag = 0x31FFFFFF + rng.range(-2, 2);
        break;
    case 4: // zero and subnormals
        mag = rng.range(0, 0x7FFFFF);
        break;
    case 5: // small band, uniform values in [0, 0.5]
        mag = std::bit_cast<s32>(float(rng.range(0, 500000)) / 1e6f);
        break;
    case 6: // middle band, uniform values in [0.5, 0.975]
        mag = std::bit_cast<s32>(float(rng.range(500000, 975000)) / 1e6f);
        break;
    case 7: // large band, uniform values in [0.975, 1]
        mag = std::bit_cast<s32>(float(rng.range(975000, 1000000)) / 1e6f);
        break;
    default: // any magnitude below 1.0
        mag = rng.range(0, 0x3F7FFFFF);
        break;
    }
    u32 bits = u32(mag) & 0x7FFFFFFFu;
    return bits | (u32(rng.range(0, 1)) << 31);
}

} // namespace

DIFF_TEST(sdk_ieee754_asinf, "fn_00298658 vs t4r::sdk::ieee754_asinf") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        const u32 x = asin_arg(ctx.rng);
        ctx.ee.reset();
        ctx.ee.call(0x00298658, {Arg::fbits(x)});
        const u32 ours = sdk::ieee754_asinf(x);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours), [&] { return "asin(" + hexf(x) + ")"; });
    }
}

DIFF_TEST(sdk_asinf, "fn_00297DA8 vs t4r::sdk::asinf") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        const u32 x = asin_arg(ctx.rng);
        ctx.ee.reset();
        ctx.ee.call(0x00297DA8, {Arg::fbits(x)});
        const u32 ours = sdk::asinf(x);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours), [&] { return "asinf(" + hexf(x) + ")"; });
    }
}

// The wrapper with its error path (asinf_errno): every bit pattern class, |x| > 1, Inf and NaN
// patterns included, comparing f0 and the errno word.
DIFF_TEST(sdk_asinf_errno, "fn_00297DA8 vs t4r::sdk::asinf_errno (error path)") {
    ctx.iterations = std::min(ctx.iterations, 3000);
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        u32 x;
        switch (r.range(0, 4)) {
        case 0: x = asin_arg(r); break;
        case 1: x = u32(0x3F800000 + r.range(1, 0x7FFFFF)); break;                 // just above 1
        case 2: x = u32(r.range(0x3F800001, 0x7FFFFFFF)); break;                     // above 1 up to the max pattern
        case 3: x = r.chance(0.5) ? 0x7F800000u : u32(0x7F800001 + r.range(0, 0x7FFFFE)); break; // Inf / NaN
        default: x = u32(r.next()); break;
        }
        if (r.chance(0.5)) x ^= 0x80000000u;
        ctx.ee.reset();
        std::span<u8> ram(ctx.ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        const u32 errno_at = rd32(ram, 0x304B94);
        wr32(ram, errno_at, 0);
        std::vector<u8> mine(ram.begin(), ram.begin() + 0x400000);
        ctx.ee.call(0x00297DA8, {Arg::fbits(x)});
        const u32 ours = sdk::asinf_errno(std::span<u8>(mine), x);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours), [&] { return "asinf(" + hexf(x) + ")"; });
        ctx.expect_eq(u64(rd32(ram, errno_at)), u64(rd32(std::span<u8>(mine), errno_at)), [&] { return "errno, asinf(" + hexf(x) + ")"; });
    }
}

} // namespace t4r::diff
