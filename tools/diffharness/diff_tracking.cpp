// Differential tests for the turning and tracking leaves of the per-frame movement routine
// (core/fight/tracking.cpp) against the original. Synthetic states, no game data. Facts only
// (docs/specs/juggle_walls.md §6.1).

#include "harness.h"

#include <vector>

#include "base/ee_float.h"
#include "fight/tracking.h"

namespace t4r::diff {

namespace {

constexpr u32 kF = 0x2A95B0, kO = 0x2AA4D0, kRec = 0x50000, kLen = 0xF20;

// A 16-bit value biased toward the edges that the leaves branch on.
u32 angle16(Rng& r) {
    switch (r.range(0, 5)) {
    case 0: return u32(r.range(-3, 3)) & 0xFFFF;
    case 1: return u32(0x8000 + r.range(-3, 3)) & 0xFFFF;
    case 2: return u32(r.range(-0xA00, 0xA00)) & 0xFFFF;
    default: return u32(r.range(0, 0xFFFF));
    }
}

// Limits are passed sign-extended, as the callers (lh/sra) do: the leaves compare 64-bit registers.
u32 as32(s32 v) { return u32(v); }

// Sets the fighter fields the leaves read, mirrored in ram.
void random_fighter(Ee& ee, Rng& r) {
    ee.w32(kF + 0xC0, kRec);
    ee.w8(kRec + 0x30, u8(r.range(0, 60)));
    ee.w8(kRec + 0x1D, u8(r.chance(0.2) ? 0 : r.range(0, 60)));
    ee.w16(kF + 0x94, u16(r.chance(0.1) ? r.range(0xFFF0, 0xFFFF) : r.range(0, 70)));
    ee.w16(kF + 0x7C, u16(angle16(r)));
    ee.w16(kF + 0x7E, u16(angle16(r)));
    ee.w16(kF + 0x8C, u16(angle16(r)));
    ee.w16(kF + 0x0E, u16(r.range(0, 0xFFFF)));
    ee.w16(kF + 0x9A, u16(r.range(0, 14)));
    ee.w8(kF + 0x261, r.chance(0.2) ? 1 : 0);
    ee.w8(kF + 0x25F, r.chance(0.3) ? 1 : 0);
    ee.w8(kF + 0x17D, r.chance(0.2) ? 0 : 1);
    ee.w8(kF + 0x171, u8(r.chance(0.6) ? 14 : r.range(0, 25)));
    ee.w32(kF + 0xC8, u32(r.range(0, 0xFFFF)));
    ee.w8(kF + 0x182, u8(r.range(0, 46)));
    ee.w16(kO + 0x2C6, u16(r.chance(0.3) ? 0 : r.range(1, 3)));
    auto f = [](float v) { return t4r::ee::from_host(v); };
    const float s = r.chance(0.1) ? 0.0f : r.uniform(-300, 300);
    ee.w32(kF + 0x6C, f(r.chance(0.1) ? 0.0f : r.uniform(-300, 300)));
    ee.w32(kF + 0x74, f(r.chance(0.05) ? -0.0f : s));
}

void compare_fighter(DiffContext& ctx, Ee& ee, const std::vector<u8>& ram) {
    for (u32 k = 0; k < kLen; k += 4) {
        const u32 o = ee.r32(kF + k), m = rd32(ram, kF + k);
        if (o != m) {
            ctx.expect_eq(u64(o), u64(m), [&] {
                char t[32];
                snprintf(t, sizeof t, "fighter +0x%X", k);
                return std::string(t);
            });
            return;
        }
    }
}

void snapshot(Ee& ee, std::vector<u8>& ram) {
    std::fill(ram.begin(), ram.end(), u8(0));
    for (auto [at, len] : {std::pair<u32, u32>{kF, kLen}, {kO, kLen}, {kRec, 0x40}})
        ee.read_bytes(at, ram.data() + at, len);
}

} // namespace

DIFF_TEST(fight_turn_leaves, "fn_001AECD8/1AED10/1AEDD0 vs t4r::fight::turn_*") {
    ctx.iterations = std::max(ctx.iterations, 20000);
    Rng& r = ctx.rng;
    for (int it = 0; it < ctx.iterations; ++it) {
        Ee& ee = ctx.ee;
        const u32 a = r.chance(0.2) ? u32(r.range(0, 0x7FFFFFFF)) * 2 + u32(r.range(0, 1)) : angle16(r);
        const u32 b = angle16(r);
        const s32 lim = r.chance(0.3) ? s32(r.range(0, 0x1000)) : s32(r.range(-10, 0x9000));
        const s32 near = s32(s16(a)) + (r.chance(0.5) ? 0 : s32(r.range(-2, 2)));
        const s32 lim1 = r.chance(0.3) ? (near < 0 ? -near : near) : lim;
        ctx.expect_eq(u32(ee.call(0x1AECD8, {Arg::integer(a), Arg::integer(lim1)}).v0.lo),
                      as32(fight::turn_clamp(s32(a), lim1)), [] { return std::string("turn_clamp"); });
        const s32 ab = (s16(a) < 0 ? -s16(a) : s16(a)) + (s16(b) < 0 ? -s16(b) : s16(b));
        const s32 lim2 = r.chance(0.3) ? ab + s32(r.range(-1, 1)) : lim;
        ctx.expect_eq(u32(ee.call(0x1AED10, {Arg::integer(a), Arg::integer(b), Arg::integer(lim2)}).v0.lo),
                      as32(fight::turn_overshoot(s32(a), s32(b), lim2)), [] { return std::string("turn_overshoot"); });
        const s32 dv = r.chance(0.05) ? 0 : s32(r.range(-40, 40));
        ctx.expect_eq(u32(ee.call(0x1AEDD0, {Arg::integer(a), Arg::integer(b), Arg::integer(dv)}).v0.lo),
                      as32(fight::turn_toward(s32(a), s32(b), dv)), [] { return std::string("turn_toward"); });
    }
}

DIFF_TEST(fight_track_leaves, "fn_001AED68/1AEE98/1AEF40/1AF090 vs t4r::fight::track_*") {
    ctx.iterations = std::max(ctx.iterations, 8000);
    std::vector<u8> ram(0x2000000);
    Rng& r = ctx.rng;
    int started = 0, overshoot = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        random_fighter(ee, r);
        snapshot(ee, ram);
        switch (it % 4) {
        case 0:
            ctx.expect_eq(u32(ee.call(0x1AED68, {Arg::integer(kF)}).v0.lo),
                          as32(fight::track_back_angle(ram, kF)), [] { return std::string("track_back_angle"); });
            break;
        case 1: {
            const u32 o = u32(ee.call(0x1AEE98, {Arg::integer(kF), Arg::integer(kO)}).v0.lo);
            ctx.expect_eq(o, fight::track_start(ram, kF, kO), [] { return std::string("track_start"); });
            started += o != 0;
            break;
        }
        case 2: {
            const s32 lim = r.chance(0.5) ? 0x5B0 : s32(r.range(-0x800, 0x2000));
            const s32 lim2 = r.chance(0.5) ? 0x7FFF : s32(r.range(0, 0x9000));
            const u32 flag = u32(r.range(0, 1));
            ee.call(0x1AEF40, {Arg::integer(kF), Arg::integer(lim), Arg::integer(lim2), Arg::integer(flag)});
            fight::track_step(ram, kF, lim, lim2, flag);
            overshoot += ee.r8(kF + 0x182) == 7;
            break;
        }
        default:
            ee.call(0x1AF090, {Arg::integer(kF)});
            fight::move_state_flag(ram, kF);
        }
        compare_fighter(ctx, ee, ram);
    }
    ctx.note("tracking started " + std::to_string(started) + ", overshoot " + std::to_string(overshoot));
}

} // namespace t4r::diff
