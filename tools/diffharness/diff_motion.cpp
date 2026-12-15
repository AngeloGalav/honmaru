// Differential tests for the root-motion step's routines (src/fight/motion.cpp,
// docs/specs/root_motion.md). Each port runs as its table entry through fight::dispatch, at the
// interpreter's own stack depth, so the callees it reaches by address run as their ports.
// Synthetic objects, no game data.

#include "harness.h"

#include <cmath>
#include <vector>

#include "fight/dispatch.h"
#include "fight/motion.h"
#include "ps2float.h"

namespace t4r::diff {

namespace {

constexpr u32 kObj = 0x100000;
constexpr u32 kSnap = 0x2000000;

u32 unit(Rng& r) { return ps2f::from_host(float(r.range(-1000, 1000)) / 1000.0f); }

// A unit quaternion (x, y, z, w) at a.
void quat(Ee& ee, Rng& r, u32 a) {
    float q[4], n = 0;
    for (float& v : q) {
        v = float(r.range(-1000, 1000)) / 1000.0f;
        n += v * v;
    }
    n = n > 0 ? std::sqrt(n) : 1.0f;
    for (u32 i = 0; i < 4; i++)
        ee.w32(a + 4 * i, ps2f::from_host(n > 0 ? q[i] / n : (i == 3 ? 1.0f : 0.0f)));
}

fight::Ret no_outside(std::span<u8>, u32 addr, const u32*, u32, const u32*, u32, u32) {
    throw std::runtime_error("unported callee " + hex32(addr));
}

std::vector<u8> snap(Ee& ee) {
    std::vector<u8> ram(kSnap);
    ee.read_bytes(0, ram.data(), ram.size());
    return ram;
}

} // namespace

DIFF_TEST(motion_relevel, "fn_00185168 vs t4r::fight::motion_relevel") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0; a < 0x30; a += 4)
            ee.w32(kObj + a, unit(r));
        for (u32 q : {0x30u, 0x40u, 0x50u})
            quat(ee, r, kObj + q);
        if (r.chance(0.2)) // a near-level rotation: |m11| under the threshold
            for (u32 i = 0; i < 4; i++)
                ee.w32(kObj + 0x30 + 4 * i, ps2f::from_host(i == 0 ? 0.7071f : i == 3 ? 0.7071f : 0.0f));
        const u32 mode = r.chance(0.2) ? 1u : u32(r.range(0, 3));
        std::vector<u8> ours = snap(ee);
        const CallResult o = ee.call(0x00185168, {Arg::ptr(kObj), Arg::integer(mode)});
        fight::dispatch_set_outside(no_outside);
        fight::dispatch_set_sp(Ee::kStackTop);
        const u32 a[2] = {kObj, mode};
        const fight::Ret p = fight::dispatch(ours, 0x185168, a, 2);
        ctx.sample();
        ctx.expect_eq(u64(o.v0.lo & 0xFFFFFFFF), u64(p.v0 & 0xFFFFFFFF), [&] { return "return"; });
        for (u32 x = kObj; x < kObj + 0x60; x += 4)
            ctx.expect_eq(u64(ee.r32(x)), u64(rd32(ByteSpan(ours), x)), [&] { return "obj @" + hex32(x); });
    }
}

} // namespace t4r::diff
