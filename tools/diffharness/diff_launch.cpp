// Differential test for the launch arc (core/fight/launch.cpp) against the original at 0x1B1550.
// Synthetic fighters, records, reaction blocks and stage cells — no game data. Facts only
// (docs/specs/move_setup.md "fn @ 0x1B1550").

#include "harness.h"

#include <vector>

#include "base/ee_float.h"
#include "fight/launch.h"

namespace t4r::diff {

DIFF_TEST(fight_launch_arc, "fn_001B1550 vs t4r::fight::launch_arc") {
    ctx.iterations = std::max(ctx.iterations, 3000);
    constexpr u32 kFull = 0x358000, kScene = 0x1B3D710;
    constexpr u32 f = 0x11000, recA = 0x14000, recB = 0x14100, blk = 0x15000, sub = 0x15100,
                  cell = 0x16000;
    int same = 0, nofloor = 0, deflt = 0;
    std::vector<u8> base(kFull), orig(kFull);
    std::vector<u8> port(0x2000000); // the floor query reads the scene object at 0x1B3D710
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto fl = [&](float v) { return t4r::ee::from_host(v); };
        auto rnd = [&] { return u32(r.range(0, 0xFFFFFFFF)); };
        if (r.chance(0.2))
            for (u32 i = 0; i < 6; i++) {
                ee.w16(0x30A690 + 2 * i, u16(r.range(0, 1000)));
                ee.w16(0x30A6A0 + 2 * i, u16(r.chance(0.3) ? 0 : r.range(1, 80)));
            }
        ee.w16(f + 0x15A, u16(r.chance(0.3) ? 1 : r.range(-3, 12)));
        ee.w16(f + 0x286, u16(r.range(-20, 40)));
        ee.w32(f + 0x690, u32(r.range(-400, 400)));
        ee.wf(f + 0x644, r.uniform(-300, 300));
        ee.w16(f + 0x158, u16(r.range(0, 5)));
        const float x = r.uniform(-500, 500), z = r.uniform(-500, 500);
        ee.wf(f + 0xE00, x);
        ee.wf(f + 0xE04, r.chance(0.05) ? r.uniform(-3e9f, 3e9f) : r.uniform(-100, 900));
        ee.wf(f + 0xE08, z);
        ee.w32(f + 0xC8, rnd());
        ee.w32(f + 0xC0, recA);
        const bool sm = r.chance(0.4);
        same += sm;
        ee.w32(f + 0x334, sm ? recA : recB);
        ee.w32(recA, rnd());
        ee.w32(recB, rnd());
        ee.w8(recA + 0x1C, u8(r.range(1, 80)));
        ee.w8(recB + 0x1C, u8(r.range(1, 80)));
        ee.w16(f + 0x94, u16(r.range(0, 90)));
        const bool d = r.chance(0.4);
        deflt += d;
        ee.w16(f + 0x32C, d ? 0 : u16(r.range(1, 0xFFFF)));
        ee.w16(f + 0x7C, u16(r.range(0, 0xFFFF)));
        ee.w16(f + 0x7E, u16(r.range(0, 0xFFFF)));
        ee.w32(f + 0x338, blk);
        for (u32 b = 0; b < 0x50; b += 4)
            ee.w32(blk + b, rnd());
        ee.w32(blk, sub);
        for (u32 b = 0; b < 0x10; b += 4)
            ee.w32(sub + b, rnd());
        // The stage: one cell with one square polygon around the fighter (or none, or off).
        ee.w32(0x356C08, r.chance(0.05) ? 1u : 0u);
        if (r.chance(0.8)) {
            ee.w32(kScene + 0x1C, cell);
            ee.wf(cell + 0x00, x);
            ee.wf(cell + 0x08, z);
            ee.wf(cell + 0x0C, 1e6f);
            ee.w32(cell + 0x14, 1);
            ee.w32(cell + 0x1C, 0);
            const u32 p = cell + 0x20;
            ee.wf(p + 0x10, r.uniform(-0.3f, 0.3f));
            ee.wf(p + 0x14, 1.0f);
            ee.wf(p + 0x18, r.uniform(-0.3f, 0.3f));
            ee.w32(p + 0x1C, 4);
            const float s = r.uniform(10, 300), y = r.uniform(-200, 400);
            const float vx[4] = {x - s, x + s, x + s, x - s}, vz[4] = {z - s, z - s, z + s, z + s};
            for (u32 k = 0; k < 4; k++) {
                ee.wf(p + 0x20 + 16 * k, vx[k]);
                ee.wf(p + 0x24 + 16 * k, y);
                ee.wf(p + 0x28 + 16 * k, vz[k]);
            }
        } else {
            ee.w32(kScene + 0x1C, 0);
            nofloor++;
        }
        (void)fl;
        ee.read_bytes(0, base.data(), kFull);
        ee.call(0x001B1550, {Arg::integer(f)});
        ee.read_bytes(0, orig.data(), kFull);
        std::copy(base.begin(), base.end(), port.begin());
        ee.read_bytes(kScene, port.data() + kScene, 0x20);
        fight::launch_arc(port, f);
        ctx.sample();
        for (u32 b = 0; b < kFull; b++)
            if (orig[b] != port[b]) {
                ctx.expect_eq(u64(orig[b]), u64(port[b]), [&] { return "ram byte @" + std::to_string(b); });
                break;
            }
    }
    ctx.note("same record " + std::to_string(same) + ", no floor " + std::to_string(nofloor) +
             ", default block " + std::to_string(deflt));
}

} // namespace t4r::diff
