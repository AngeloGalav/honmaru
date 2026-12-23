// Differential tests for the matrix-to-quaternion conversion (core/fight/yaw.cpp) against the
// original at 0x252FE0. Synthetic matrices (random bit patterns, so NaN/Inf/denormals ride the
// sqrt and the compares too) — no game data. Facts only.

#include "harness.h"

#include <vector>

#include "fight/yaw.h"

namespace t4r::diff {
DIFF_TEST(quat_from_matrix, "fn_00252FE0 vs t4r::fight::quat_from_matrix") {
    constexpr u32 kM = 0x11000, kO = 0x11100;  // the matrix rows and the four-word output
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 off = 0; off < 0x30; off += 4)
            ee.w32(kM + off, u32(r.range(0, 0xFFFFFFFF)));  // random bit patterns
        if (r.chance(0.5))  // sometimes an identity diagonal, to lean on the ties
            for (const u32 off : {0u, 0x14u, 0x28u}) ee.w32(kM + off, 0x3F800000u);
        std::vector<u8> port(0x12000);
        ee.read_bytes(0, port.data(), 0x12000);
        ee.call(0x00252FE0, {Arg::integer(kO), Arg::integer(kM)});
        fight::quat_from_matrix(port, kO, kM);
        ctx.sample();
        for (u32 a = 0; a < 0x12000; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a),
                          [&] { return "word @" + hex32(a); });
    }
}
}  // namespace t4r::diff
