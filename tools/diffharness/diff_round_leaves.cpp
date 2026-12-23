// Differential tests for ten small table ports that had no test of their own: the round helpers
// round_move_done (0x1989C0), round_health_percent (0x1BB5A8), round_result_code (0x1BB5E8),
// round_tie_break (0x1BBC08), round_state3 (0x1BC808), round_match_over (0x1BE540) and
// round_time_totals (0x26ACA8) (core/fight/round.cpp, docs/specs/round_flow.md); record_block
// (0x2000A0, core/fight/rig.cpp); rig_list_append (0x20E1E8, core/fight/frame.cpp); and
// sdk::rand_pick (0x20E038, core/sdk/rand.cpp). Synthetic fighters and globals, no game data.
// Each test compares v0 (where the routine returns one) and the words of every region the
// routine or its callees read or write. Facts only.

#include "harness.h"

#include <utility>
#include <vector>

#include "fight/frame.h"
#include "fight/rig.h"
#include "fight/round.h"
#include "sdk/rand.h"

namespace t4r::diff {

namespace {

constexpr u32 kSnap = 0x360000;               // the RAM the ports get: covers every address below
// The synthetic records sit below .text (0x180080), which the interpreter write-protects.
constexpr u32 kF0 = 0x100000, kStride = 0xF20; // the two fighters, laid out like the 0x2A9420 array
constexpr u32 kF1 = kF0 + kStride;
constexpr u32 kMoveRec = 0x110000;             // the fighters' move records (+0xC0)
constexpr u32 kRandState = 0x140000;           // where the test points the rand_lcg pointer 0x304B94

using Region = std::pair<u32, u32>; // [begin, end)

const std::vector<Region> kRegions = {
    {kF0, kF1 + kStride},   // both fighters
    {kMoveRec, kMoveRec + 0x40},
    {0x11FFC0, 0x120100},   // the rig list (rig_list_append)
    {0x130000, 0x130100},   // the block directory (record_block)
    {0x2A8B00, 0x2A9500},   // the mode globals 0x2A8BF8..0x2A8C30, the fighter pointer 0x2A9420
    {0x304B80, 0x304BA0},   // the rand_lcg state pointer
    {kRandState, kRandState + 0x80},
    {0x356000, 0x358000},   // the round globals
};

std::vector<u8> snapshot(Ee& ee) {
    std::vector<u8> ram(kSnap);
    ee.read_bytes(0, ram.data(), ram.size());
    return ram;
}

void compare(DiffContext& ctx, Ee& ee, const std::vector<u8>& ours) {
    for (const auto& [lo, hi] : kRegions)
        for (u32 a = lo; a < hi; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ours), a), [&] { return "word @" + hex32(a); });
}

s32 srange(Rng& r, s32 lo, s32 hi) { return s32(r.range(lo, hi)); }

// The common fighter setup: the fighter array pointer, move records, frames and the +0x272 flags.
void seed_fighters(Ee& ee, Rng& r) {
    ee.w32(0x2A9420, kF0);
    for (const u32 f : {kF0, kF1}) {
        ee.w32(f + 0xC0, kMoveRec + (f == kF0 ? 0 : 0x20));
        ee.w16(f + 0x94, u16(srange(r, -3, 70)));
        ee.w8(f + 0x272, u8(r.chance(0.3) ? r.range(1, 255) : 0));
        ee.w16(f + 0x8E, u16(srange(r, -2, 6)));
    }
    ee.w8(kMoveRec + 0x1C, u8(r.range(0, 70)));
    ee.w8(kMoveRec + 0x20 + 0x1C, u8(r.range(0, 70)));
}

} // namespace

DIFF_TEST(round_move_done, "fn_001989C0 vs t4r::fight::round_move_done") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        seed_fighters(ee, ctx.rng);
        const u32 f = ctx.rng.chance(0.5) ? kF0 : kF1;
        auto ours = snapshot(ee);
        const auto res = ee.call(0x001989C0, {Arg::ptr(f)});
        const u32 v = fight::round_move_done(ByteSpan(ours), f);
        ctx.expect_eq(u64(s64(res.v0_s32())), u64(s64(s32(v))), [&] { return "v0"; });
        ctx.sample();
        compare(ctx, ee, ours);
    }
}

DIFF_TEST(round_health_percent, "fn_001BB5A8 vs t4r::fight::round_health_percent") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        seed_fighters(ee, r);
        // The game's health and maximum (+0x6BC / +0x6C0): the maximum is never 0, so the
        // division by zero (EE-defined, C++-undefined) stays out of the domain.
        for (const u32 f : {kF0, kF1}) {
            ee.w32(f + 0x6BC, u32(r.chance(0.1) ? srange(r, -100000, 100000) : srange(r, -20, 400)));
            ee.w32(f + 0x6C0, u32(srange(r, 1, 400)));
        }
        auto ours = snapshot(ee);
        ee.call(0x001BB5A8, {});
        fight::round_health_percent(ours);
        ctx.sample();
        compare(ctx, ee, ours);
    }
}

DIFF_TEST(round_result_code, "fn_001BB5E8 vs t4r::fight::round_result_code") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        ee.w32(0x357838, u32(r.chance(0.8) ? r.range(0, 0x1F) : r.range(0, 0xFFFFFFFF)));
        auto ours = snapshot(ee);
        const auto res = ee.call(0x001BB5E8, {});
        const u32 v = fight::round_result_code(ByteSpan(ours));
        ctx.expect_eq(u64(s64(res.v0_s32())), u64(s64(s32(v))), [&] { return "v0"; });
        ctx.sample();
        compare(ctx, ee, ours);
    }
}

DIFF_TEST(round_tie_break, "fn_001BBC08 vs t4r::fight::round_tie_break") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        ee.w8(0x2A8C20, u8(r.chance(0.8) ? r.range(0, 5) : r.range(0, 255)));
        ee.w32(0x357D60, u32(r.chance(0.5) ? r.range(0, 2) : r.range(0, 0xFFFFFFFF)));
        auto ours = snapshot(ee);
        const auto res = ee.call(0x001BBC08, {});
        const u32 v = fight::round_tie_break(ByteSpan(ours));
        ctx.expect_eq(u64(s64(res.v0_s32())), u64(s64(s32(v))), [&] { return "v0"; });
        ctx.sample();
        compare(ctx, ee, ours);
    }
}

DIFF_TEST(round_state3, "fn_001BC808 vs t4r::fight::round_state3") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        seed_fighters(ee, r);
        for (const u32 a : {0x35606Cu, 0x356074u, 0x357834u, 0x357D48u, 0x357D58u})
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        const bool swap = r.chance(0.5);
        const u32 a = swap ? kF1 : kF0, b = swap ? kF0 : kF1;
        auto ours = snapshot(ee);
        ee.call(0x001BC808, {Arg::ptr(a), Arg::ptr(b)});
        fight::round_state3(ours, a, b);
        ctx.sample();
        compare(ctx, ee, ours);
    }
}

DIFF_TEST(round_match_over, "fn_001BE540 vs t4r::fight::round_match_over") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        seed_fighters(ee, r);
        // The round counter 0x356078 against the round limit 0x357D78, the rounds won (+0x8E,
        // signed halfwords compared unsigned) against the rounds to win 0x357D74.
        ee.w32(0x356078, u32(srange(r, 0, 8)));
        ee.w32(0x357D78, u32(r.chance(0.9) ? srange(r, 0, 8) : srange(r, -3, -1)));
        ee.w32(0x357D74, u32(r.chance(0.9) ? srange(r, 0, 5) : srange(r, -3, -1)));
        const bool swap = r.chance(0.5);
        const u32 a = swap ? kF1 : kF0, b = swap ? kF0 : kF1;
        auto ours = snapshot(ee);
        const auto res = ee.call(0x001BE540, {Arg::ptr(a), Arg::ptr(b)});
        const u32 v = fight::round_match_over(ByteSpan(ours), a, b);
        ctx.expect_eq(u64(s64(res.v0_s32())), u64(s64(s32(v))), [&] { return "v0"; });
        ctx.sample();
        compare(ctx, ee, ours);
    }
}

DIFF_TEST(round_time_totals, "fn_0026ACA8 vs t4r::fight::round_time_totals") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        ee.w32(0x2A8BF8, u32(r.chance(0.6) ? 6 : r.range(0, 9)));
        ee.w32(0x2A8C30, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(0x3575D8, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(0x3575DC, u32(r.range(0, 0xFFFFFFFF)));
        auto ours = snapshot(ee);
        ee.call(0x0026ACA8, {});
        fight::round_time_totals(ours);
        ctx.sample();
        compare(ctx, ee, ours);
    }
}

DIFF_TEST(record_block, "fn_002000A0 vs t4r::fight::record_block") {
    ctx.iterations = std::min(ctx.iterations, 500);
    constexpr u32 kData = 0x130000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        // The block directory: u32 count, then {offset, size} per block (sizes sometimes <= 0).
        ee.w32(kData, u32(srange(r, 0, 8)));
        for (u32 k = 0; k < 12; ++k) {
            ee.w32(kData + 4 + 8 * k, u32(r.range(0, 0x10000)));
            ee.w32(kData + 8 + 8 * k, u32(r.chance(0.7) ? srange(r, 1, 0x1000) : srange(r, -5, 0)));
        }
        const u32 i = u32(srange(r, 0, 6)), base = u32(srange(r, 0, 5));
        auto ours = snapshot(ee);
        const auto res = ee.call(0x002000A0, {Arg::integer(s64(i)), Arg::integer(s64(base)), Arg::ptr(kData)});
        const u32 v = fight::record_block(ByteSpan(ours), i, base, kData);
        ctx.expect_eq(u64(s64(res.v0_s32())), u64(s64(s32(v))), [&] { return "v0"; });
        ctx.sample();
        compare(ctx, ee, ours);
    }
}

DIFF_TEST(rig_list_append, "fn_0020E1E8 vs t4r::fight::rig_list_append") {
    ctx.iterations = std::min(ctx.iterations, 500);
    constexpr u32 kList = 0x120000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 o = 0; o < 0x80; o += 4)
            ee.w32(kList + o, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(kList + 0x80, u32(srange(r, -2, 16)));  // capacity (signed compare)
        ee.w32(kList + 0x84, u32(srange(r, -2, 16)));  // count
        const u32 v = u32(r.range(0, 0xFFFFFFFF));
        auto ours = snapshot(ee);
        ee.call(0x0020E1E8, {Arg::ptr(kList), Arg::integer(s64(s32(v)))});
        fight::rig_list_append(ours, kList, v);
        ctx.sample();
        compare(ctx, ee, ours);
    }
}

DIFF_TEST(sdk_rand_pick, "fn_0020E038 vs t4r::sdk::rand_pick") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        ee.w32(0x304B94, kRandState);
        ee.w32(kRandState + 0x58, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(0x3569D8, u32(r.range(0, 0xFFFFFFFF)));
        s32 n;
        switch (r.range(0, 3)) {
        case 0: n = srange(r, 0, 16); break;
        case 1: n = srange(r, 0, 0x10000); break;
        case 2: n = srange(r, -0x10000, -1); break;
        default: n = s32(u32(r.range(0, 0xFFFFFFFF))); break;
        }
        auto ours = snapshot(ee);
        const auto res = ee.call(0x0020E038, {Arg::integer(s64(n))});
        const s32 v = sdk::rand_pick(ours, n);
        ctx.expect_eq(u64(s64(res.v0_s32())), u64(s64(v)), [&] { return "n=" + std::to_string(n); });
        ctx.sample();
        compare(ctx, ee, ours);
    }
}

} // namespace t4r::diff
