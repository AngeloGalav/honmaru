// Differential tests for the fighter view probe (core/fight/view.cpp) against the originals at
// 0x200F40, 0x201130 and 0x1B9E50. Synthetic view volumes, matrices and fighters — no game data.
// Facts only (docs/specs/view_probe.md).

#include "harness.h"

#include <vector>

#include "base/ee_float.h"
#include "fight/view.h"

namespace t4r::diff {

namespace {
constexpr u32 kFull = 0x358000, kView = 0x2C66A0, kMatrix = 0x1CC9800, kFrame = 0x30000;

void gen_view(Ee& ee, Rng& r) {
    ee.wf(kView + 0x1D0, r.uniform(-500, 500));
    // Side planes: unit-ish normals facing inward (negative x / y components after the mirror).
    for (u32 pl : {0x150u, 0x180u}) {
        ee.wf(kView + pl + 0, r.uniform(-1, 0.2f));
        ee.wf(kView + pl + 4, r.uniform(-1, 0.2f));
        ee.wf(kView + pl + 8, r.uniform(0, 1));
    }
}

void gen_matrix(Ee& ee, Rng& r) {
    for (u32 i = 0; i < 16; i++)
        ee.wf(kMatrix + 4 * i, i % 5 == 0 ? r.uniform(0.5f, 1.5f) : r.uniform(-0.5f, 0.5f));
    for (u32 i = 0; i < 3; i++)
        ee.wf(kMatrix + 0x30 + 4 * i, r.uniform(-3000, 3000));
}

bool compare(DiffContext& ctx, const std::vector<u8>& orig, const std::vector<u8>& port) {
    for (u32 b = 0; b < kFull; b++) {
        if (b >= kFrame && b < kFrame + 0x20)
            continue; // the port's scratch frame (the original keeps it on its stack)
        if (orig[b] != port[b]) {
            ctx.expect_eq(u64(orig[b]), u64(port[b]), [&] { return "ram byte @" + std::to_string(b); });
            return false;
        }
    }
    return true;
}
} // namespace

DIFF_TEST(fight_view_sphere_test, "fn_00200F40/00201130 vs t4r::fight::view_sphere_test/view_point_test") {
    ctx.iterations = std::max(ctx.iterations, 4000);
    int res[3] = {0, 0, 0};
    std::vector<u8> port(0x2000000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        gen_view(ee, r);
        gen_matrix(ee, r);
        const u32 pt = 0x20000;
        ee.wf(pt + 0, r.uniform(-3000, 3000));
        ee.wf(pt + 4, r.uniform(-3000, 3000));
        ee.wf(pt + 8, r.uniform(-1000, 3000));
        ee.wf(pt + 12, r.uniform(0, 2000));
        const bool transform = r.chance(0.5);
        std::fill(port.begin(), port.end(), u8(0));
        ee.read_bytes(0, port.data(), kFull);
        ee.read_bytes(kMatrix, port.data() + kMatrix, 0x40);
        const u32 radius = ee.r32(pt + 12);
        const u64 orig = transform ? ee.call(0x00201130, {Arg::integer(pt), Arg::integer(kMatrix)}).v0.lo
                                   : ee.call(0x00200F40, {Arg::integer(pt), Arg::fbits(radius)}).v0.lo;
        const u32 ours = transform ? fight::view_point_test(port, pt, kMatrix, kFrame)
                                   : fight::view_sphere_test(port, pt, radius);
        res[std::min<u64>(orig, 2)]++;
        ctx.expect_eq(orig, ours, [&] { return transform ? "transform" : "sphere"; });
    }
    ctx.note("outside/inside/crossing " + std::to_string(res[0]) + "/" + std::to_string(res[1]) + "/" +
             std::to_string(res[2]));
}

DIFF_TEST(fight_view_probe, "fn_001B9E50 vs t4r::fight::fighter_view_probe") {
    ctx.iterations = std::max(ctx.iterations, 4000);
    int ones = 0;
    std::vector<u8> base(kFull), orig(kFull), port(0x2000000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        gen_view(ee, r);
        gen_matrix(ee, r);
        const u32 f = 0x11000, st = 0x1E000, rec = 0x14000;
        ee.w32(f + 0x4C, r.chance(0.3) ? 6u : r.chance(0.3) ? 5u : u32(r.range(0, 9)));
        ee.w32(f + 0x6BC, u32(r.chance(0.5) ? 0 : r.range(-5, 165)));
        ee.w32(f + 0xC0, rec);
        const u16 id = u16(r.range(0, 3));
        ee.w16(f + 0x15C, id);
        ee.w16(rec + 0x10, r.chance(0.7) ? id : u16(r.range(0, 3)));
        ee.w8(f + 0x19B, u8(r.range(0, 1)));
        ee.w8(f + 0x191, u8(r.range(0, 1)));
        ee.w16(f + 0x3E, u16(r.range(0, 40)));
        ee.w32(f + 0x50, r.chance(0.5) ? 0xFu : u32(r.range(0, 20)));
        ee.wf(f + 0x00, r.uniform(-3000, 3000));
        ee.wf(f + 0x04, r.uniform(-2000, 500));
        ee.wf(f + 0x08, r.uniform(-1000, 3000));
        ee.w32(f + 0xF0C, st);
        ee.w32(st + 0x00, u32(r.range(0, 7)));
        ee.w16(st + 0x14, u16(r.chance(0.3) ? 1 : r.range(0, 3)));
        ee.wf(st + 0x58, r.uniform(-300, 300));
        ee.w32(0x3560F0, r.chance(0.9) ? 1u : 0u);
        ee.w32(0x357784, r.chance(0.9) ? 0u : 1u);
        ee.w32(0x357D5C, r.chance(0.5) ? 8u : u32(r.range(0, 10)));
        ee.w32(0x2A8BF8, r.chance(0.3) ? 9u : u32(r.range(0, 12)));
        ee.w32(0x357D38, r.chance(0.5) ? 4u : u32(r.range(0, 8)));
        ee.read_bytes(0, base.data(), kFull);
        const u64 o = ee.call(0x001B9E50, {Arg::integer(f)}).v0.lo;
        ee.read_bytes(0, orig.data(), kFull);
        std::copy(base.begin(), base.end(), port.begin());
        ee.read_bytes(kMatrix, port.data() + kMatrix, 0x40);
        const u32 ours = fight::fighter_view_probe(port, f, kFrame);
        ones += o == 1;
        ctx.expect_eq(o, ours, [&] { return "return"; });
        compare(ctx, orig, std::vector<u8>(port.begin(), port.begin() + kFull));
    }
    ctx.note("returned 1 in " + std::to_string(ones));
}

} // namespace t4r::diff
