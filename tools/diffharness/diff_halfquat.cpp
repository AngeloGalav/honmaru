// Differential tests for the halfquat record writer (core/fight/frame.cpp) against the original
// at 0x26A0B0, including its callees quat_from_matrix (0x252FE0) and half_float_encode4
// (0x269EB8). Synthetic matrices (random bit patterns, so NaN/Inf ride the quaternion math and
// the half-float encode) — no game data. Facts only.

#include "harness.h"

#include <vector>

#include "fight/frame.h"

namespace t4r::diff {
DIFF_TEST(mat_to_halfquat_rec, "fn_0026A0B0 vs t4r::fight::mat_to_halfquat_rec") {
    constexpr u32 kM = 0x11000, kO = 0x12000, kSp = 0x13000;  // matrix, record, port scratch
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 off = 0; off < 0x3C; off += 4)
            ee.w32(kM + off, u32(r.range(0, 0xFFFFFFFF)));  // random bit patterns
        if (r.chance(0.5))  // sometimes an identity diagonal, to lean on the ties
            for (const u32 off : {0u, 0x14u, 0x28u}) ee.w32(kM + off, 0x3F800000u);
        std::vector<u8> base(0x14000);
        ee.read_bytes(0, base.data(), base.size());
        const auto res = ee.call(0x0026A0B0, {Arg::integer(kO), Arg::integer(kM)});
        std::vector<u8> port = base;
        const u32 ours = fight::mat_to_halfquat_rec(port, kO, kM, kSp);
        ctx.expect_eq(u64(s64(res.v0_s32())), u64(s64(s32(ours))), [&] { return "v0"; });
        ctx.sample();
        for (u32 a = kM; a < kM + 0x3C; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word @" + hex32(a); });
        for (u32 a = kO; a < kO + 0x14; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word @" + hex32(a); });
    }
}

DIFF_TEST(fighter_root_mat_to_records,
          "fn_0026A1C8 vs t4r::fight::fighter_root_mat_to_records") {
    constexpr u32 kRec = 0x11000, kF = 0x20000, kSp = 0x30000;  // records, fighter, scratch
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        ee.w16(kF + 0x3C, u16(r.range(0, 7)));  // the character id
        for (u32 off = 0; off < 0x3C; off += 4)  // the root matrix at f+0xDD0
            ee.w32(kF + 0xDD0 + off, u32(r.range(0, 0xFFFFFFFF)));
        if (r.chance(0.5))
            for (const u32 off : {0u, 0x14u, 0x28u}) ee.w32(kF + 0xDD0 + off, 0x3F800000u);
        std::vector<u8> base(0x31000);
        ee.read_bytes(0, base.data(), base.size());
        const auto res = ee.call(0x0026A1C8, {Arg::integer(kRec), Arg::integer(kF)});
        std::vector<u8> port = base;
        const u32 ours = fight::fighter_root_mat_to_records(port, kRec, kF, kSp);
        ctx.expect_eq(u64(s64(res.v0_s32())), u64(s64(s32(ours))), [&] { return "v0"; });
        ctx.sample();
        for (u32 a = kRec; a < kRec + 0x100; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word @" + hex32(a); });
        for (u32 a = kF + 0xDD0; a < kF + 0xE0C; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word @" + hex32(a); });
    }
}
}  // namespace t4r::diff
