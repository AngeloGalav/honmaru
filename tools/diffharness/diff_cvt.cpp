// Differential tests: the SDK float-to-integer conversion port (src/sdk/cvt.cpp) against
// the original 0x29F110 (facts in docs/specs/ai.md). The function only touches its stack
// frame, so the return value is the whole contract.

#include "harness.h"

#include "sdk/cvt.h"

namespace t4r::diff {

DIFF_TEST(sdk_fptoui_sat, "fn_0029F110 vs t4r::sdk::fptoui_sat") {
    ctx.iterations = 1;
    ctx.ee.reset();
    Ee& ee = ctx.ee;
    std::vector<u32> pats;
    // Every exponent with the mantissa corners and both signs, then randoms.
    static constexpr u32 kMants[] = {0u, 1u, 0x100000u, 0x7FFFFFu, 0x400000u};
    for (u32 exp = 0; exp < 256; exp++)
        for (u32 m : kMants)
            for (u32 s : {0u, 1u})
                pats.push_back((s << 31) | (exp << 23) | m);
    for (int i = 0; i < 200; i++)
        pats.push_back(u32(ctx.rng.range(0, 0x7FFFFFFF)) | u32(ctx.rng.range(0, 1)) << 31);
    for (u32 bits : pats) {
        const CallResult r = ee.call(0x0029F110, {Arg::fbits(bits)});
        ctx.sample();
        ctx.expect_eq(u32(r.v0.lo), sdk::fptoui_sat(bits),
                      [&] { return "bits=" + std::to_string(bits); });
    }
}

} // namespace t4r::diff
