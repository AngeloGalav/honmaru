#include "fight/dist_update.h"

#include "base/ee_float.h"
#include "fight/demo.h"     // demo_active, demo_fighter
#include "fight/fighters.h" // fighter_count, fighter_at
#include "fight/frame.h"    // flow_state
#include "fight/vec4.h"
#include "sdk/atan2.h"
#include "sdk/vu0.h"

namespace t4r::fight {
namespace {

constexpr u32 kP0 = 0x2A9420, kP1 = 0x2A9424;
constexpr u32 kDistGlobal = 0x356060; // the pair's ground distance (§2.2)
constexpr u32 kMidpoint = 0x358090;   // the arena midpoint vec4 (x, 0, z, 1) (§2.3b)
constexpr u32 kFltMax = 0x3560A4;     // the "no distance" sentinel (§2.6)
constexpr u32 kFarDist = 0x354CE4;    // 5487.784: the "far apart" threshold (§2.3)
constexpr u32 kWrap0 = 0x354CE8;      // π, 2π, −π, 2π for p0; +0x10 holds p1's copy (§2.3a)
constexpr u32 kStride = 0xF20;

constexpr u32 kOne = 0x3F800000, kHalf = 0x3F000000;
constexpr u32 kSnap = 0x45680000;     // 3712.0: the midpoint-ring radius (§2.3a)
constexpr u32 kDemoDist = 0x45E80000; // 7424.0 (§2.5)
constexpr u32 kStanceCut = 0x42200000; // 40.0 per fighter at stance 0xB (§2.4)

// The ground distance of §1: two subs, two muls, one add, one sqrt, in the original's order.
u32 dist_xy(u32 ax, u32 az, u32 bx, u32 bz) {
    const u32 dx = ee::sub(ax, bx), dz = ee::sub(az, bz);
    return ee::sqrt(ee::add(ee::mul(dx, dx), ee::mul(dz, dz)));
}
u32 ground_dist(std::span<u8> ram, u32 a, u32 b) {
    return dist_xy(rd32(ram, a), rd32(ram, a + 8), rd32(ram, b), rd32(ram, b + 8));
}

// The §2.3a snap: when f sits more than 3712 from the midpoint C, move it to C + 3712·(c, 0, −s)
// where θ = wrap(−atan2(f − C)) and (s, c) = vu0_sincos(θ). The original builds the 0x1D6918
// matrix on the stack, patches its fourth row with C (the 0x1D5000 copy) and multiplies
// (3712, 0, 0, 1) through it (0x1D5750); the same ee:: ops on local values give the same bits.
void snap_to_ring(std::span<u8> ram, u32 f, u32 wrap) {
    const u32 px = rd32(ram, f + 0xE00), pz = rd32(ram, f + 0xE08);
    const u32 cx = rd32(ram, kMidpoint), cz = rd32(ram, kMidpoint + 8);
    if (!(ee::compare(kSnap, dist_xy(px, pz, cx, cz)) < 0)) // 3712 < dist?
        return;
    u32 th = ee::neg(sdk::atan2f(ee::sub(pz, cz), ee::sub(px, cx)));
    if (ee::compare(rd32(ram, wrap + 0), th) < 0) // π < θ
        th = ee::sub(th, rd32(ram, wrap + 4));
    else if (ee::compare(th, rd32(ram, wrap + 8)) < 0) // θ < −π
        th = ee::add(th, rd32(ram, wrap + 12));
    const auto [s, c] = sdk::vu0_sincos(th);
    const vec::Mat m = {vec::V4{{ee::add(0, c), 0, ee::sub(0, s), 0}},
                        vec::V4{{0, kOne, 0, 0}},
                        vec::V4{{ee::add(0, s), 0, ee::add(0, c), 0}},
                        vec::V4{{cx, rd32(ram, kMidpoint + 4), cz, kOne}}};
    const vec::V4 r = vec::vec_mat(m, vec::V4{{kSnap, 0, 0, kOne}});
    // The 0x1D4D38 quad subtract: the position is read as a quad at (pos & ~15), like lqc2.
    const vec::V4 pos = vec::load(ByteSpan(ram), (f + 0xE00) & ~15u);
    vec::V4 d;
    for (u32 l = 0; l < 4; l++)
        d.v[l] = ee::sub(r.v[l], pos.v[l]);
    wr32(ram, f + 0xE00, ee::add(rd32(ram, f + 0xE00), d.v[0]));
    wr32(ram, f + 0xE08, ee::add(rd32(ram, f + 0xE08), d.v[2]));
    wr32(ram, f + 0x00, ee::add(rd32(ram, f + 0x00), d.v[0]));
    wr32(ram, f + 0x08, ee::add(rd32(ram, f + 0x08), d.v[2]));
}

} // namespace

bool dist_update(std::span<u8> ram) {
    const u32 p0 = phys(rd32(ram, kP0)), p1 = phys(rd32(ram, kP1));
    const u32 base = phys(fighter_at(ram, 0));
    const u32 n = fighter_count(ram);
    // Pointers outside main RAM trap in the original: decline so the caller runs it.
    const auto fits = [&](u64 a, u64 len) { return a + len <= ram.size(); };
    if (!fits(p0, 0xE10) || !fits(p1, 0xE10))
        return false;
    if (n && !fits(u64(base) + u64(kStride) * (n - 1), 0xE10))
        return false;
    const bool demo = demo_active(ram);
    const u32 q = demo && rd8(ram, p0 + 0x19D) ? p1 : p0; // the demo block's fighter (§2.5)
    const u32 o = demo ? phys(rd32(ram, q + 0x68)) : 0;
    if (demo && !fits(o, 0xE10))
        return false;

    // §2.1-2: the pair distance, always published (the store is a branch delay slot).
    const u32 d01 = ground_dist(ram, p0 + 0xE00, p1 + 0xE00);
    wr32(ram, kDistGlobal, d01);

    // §2.3: the state gate {4,5,6,14,15,16}, then snap or midpoint.
    const u32 s = flow_state(ram);
    if (s - 4u < 3u || s == 0xE || s == 0xF || s == 0x10) {
        if (ee::compare(rd32(ram, kFarDist), d01) < 0 && !demo) {
            snap_to_ring(ram, p0, kWrap0);
            snap_to_ring(ram, p1, kWrap0 + 0x10);
        } else {
            wr32(ram, kMidpoint + 0, ee::mul(ee::add(rd32(ram, p0 + 0xE00), rd32(ram, p1 + 0xE00)), kHalf));
            wr32(ram, kMidpoint + 4, 0);
            wr32(ram, kMidpoint + 8, ee::mul(ee::add(rd32(ram, p0 + 0xE08), rd32(ram, p1 + 0xE08)), kHalf));
            wr32(ram, kMidpoint + 12, kOne);
        }
    }

    // §2.4: the stance-discounted distance, clamped at zero.
    u32 cnt = 0;
    for (const u32 f : {p0, p1})
        if ((s16(rd16(ram, f + 0x42)) ^ 0xB) == 0)
            cnt++;
    u32 adj = ee::sub(d01, ee::mul(ee::from_int(s32(cnt)), kStanceCut));
    if (ee::compare(adj, 0) < 0)
        adj = 0;
    wr32(ram, p0 + 0x20C, d01);
    wr32(ram, p1 + 0x20C, d01);
    wr32(ram, p0 + 0x1C4, adj);
    wr32(ram, p0 + 0x1C8, adj);
    wr32(ram, p1 + 0x1C4, adj);
    wr32(ram, p1 + 0x1C8, adj);

    // §2.5: the demo fighter's own distance and its distance to every fighter.
    if (demo) {
        u32 d = ground_dist(ram, q + 0xE00, o + 0xE00);
        if (demo_fighter(ram, o))
            d = kDemoDist;
        wr32(ram, q + 0x20C, d);
        for (u32 i = 0; i < n; i++)
            wr32(ram, q + 0x1CC + 4 * i, ground_dist(ram, q + 0xE00, base + kStride * i + 0xE00));
    }

    // §2.6: every fighter's distances to the tracked pair. demo_active() and the sentinel are
    // loop-invariant (the original reloads them per iteration).
    const u32 fltmax = rd32(ram, kFltMax);
    const bool swap = demo && rd8(ram, p1 + 0x19D) == 0;
    for (u32 i = 0; i < n; i++) {
        const u32 g = base + kStride * i;
        const u32 d0 = ground_dist(ram, p0 + 0xE00, g + 0xE00);
        wr32(ram, g + 0x20C, d0);
        wr32(ram, g + 0x1C4, d0);
        const u32 d1 = ground_dist(ram, p1 + 0xE00, g + 0xE00);
        wr32(ram, g + 0x210, d1);
        wr32(ram, g + 0x1C8, fltmax);
        if (swap) { // the pad fighter reads the p1 distances instead
            wr32(ram, g + 0x1C4, fltmax);
            wr32(ram, g + 0x210, d0);
            wr32(ram, g + 0x1C8, d1);
            wr32(ram, g + 0x20C, d1);
        }
    }
    return true;
}

} // namespace t4r::fight
