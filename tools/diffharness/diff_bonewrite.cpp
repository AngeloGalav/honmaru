// Differential tests for the bone halfquat writer (core/fight/frame.cpp) against the original at
// 0x26A018, including its callees quat_from_matrix (0x252FE0) and half_float_encode4 (0x269EB8).
// Synthetic bone matrix table and records — no game data. Facts only.

#include "harness.h"

#include <vector>

#include "fight/frame.h"

namespace t4r::diff {
DIFF_TEST(bone_matrices_to_halfquats,
          "fn_0026A018 vs t4r::fight::bone_matrices_to_halfquats") {
    ctx.iterations = std::min(ctx.iterations, 200);
    constexpr u32 kRec = 0x11000, kF = 0x300000, kTab = 0x301000, kMat = 0x302000,
                  kSp = 0x303000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        ee.w32(kF + 0xF08, kTab);                // lw(f+0xF08) -> the table
        ee.w32(kTab + 0x18C, kMat);              // lw(table+0x18C) -> the matrices
        ee.w16(kF + 0x3C, u16(r.range(0, 3)));   // the character id
        for (u32 i = 0; i < 0x16; ++i)           // the 22 bone matrices, stride 0x90
            for (u32 off = 0; off < 0x30; off += 4)
                ee.w32(kMat + 0x90 * i + off, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x304000);
        ee.read_bytes(0, base.data(), base.size());
        const auto res = ee.call(0x0026A018, {Arg::integer(kRec), Arg::integer(kF)});
        std::vector<u8> port = base;
        fight::bone_matrices_to_halfquats(port, kRec, kF, kSp);
        ctx.expect_eq(u64(s64(res.v0_s32())), 0ull, [&] { return "v0"; });
        ctx.sample();
        for (u32 a = kRec; a < kRec + 0x1000; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word @0x" + hex32(a); });
    }
}
}  // namespace t4r::diff
