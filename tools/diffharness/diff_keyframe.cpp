// Differential tests for the keyframe family (src/fight/keyframe.cpp) against the originals —
// the shared callees of the position-follow and yaw steps. Synthetic buffers and fighters in
// emulated RAM — no game data. Facts only.

#include "harness.h"

#include <vector>

#include "fight/keyframe.h"

namespace t4r::diff {

namespace {
constexpr u32 kRam = 0x40000;
} // namespace

DIFF_TEST(keyframe_scale, "fn_00182CC8 vs t4r::fight::keyframe_scale") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 buf = 0x1000, f = 0x2000;
        auto flt = [&] { return u32(ctx.rng.range(0, 0xffffffff)); };
        for (u32 i = 0; i < 0x1C; i += 4)
            ee.w32(buf + i, flt());
        ee.w32(f + 0x100, flt());
        ee.w32(f + 0xDB4, flt());
        ee.w32(f + 0xDB8, flt());
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        ee.call(0x00182CC8, {Arg::integer(buf), Arg::integer(f)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        fight::keyframe_scale(port, buf, f);
        for (u32 i = buf; i < buf + 0x1C; i++)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                return;
            }
    }
}

} // namespace t4r::diff
