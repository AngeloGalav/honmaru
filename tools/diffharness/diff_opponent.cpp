// Differential tests for the opponent choice (core/fight/opponent.cpp) against the originals at
// 0x1B3D18 (pending swap), 0x1B3108 (angle pick), 0x1B2F60 (fallback pick) and 0x25C0C0 (list
// base) — the whole tree runs in the interpreter, real atan2 chain included. Synthetic fighter
// list, records and state object in emulated RAM — no game data. The compared windows cover the
// fighters, the 0x2A9420 list and the globals; the atan2 (0, 0) errno write lands in the disc's
// own state block behind 0x304B94, outside them. Facts only.

#include "harness.h"

#include <vector>

#include "fight/opponent.h"

#include "base/ee_float.h"

namespace t4r::diff {

namespace {
constexpr u32 kRam = 0x358000; // reaches the 0x3577FC pending global
constexpr u32 kBase = 0x11000, kStride = 0xF20;
constexpr u32 kMove = 0x15000, kReact = 0x16000, kState = 0x17000;

void compare_windows(DiffContext& ctx, const std::vector<u8>& orig, const std::vector<u8>& port) {
    const std::pair<u32, u32> win[] = {
        {0x11000, 0x18000}, {0x2A9400, 0x2A9500}, {0x356000, kRam}};
    for (auto [lo, hi] : win)
        for (u32 i = lo; i < hi; i++)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                return;
            }
}

// Four fighters, the 0x2A9420 list, the fn_25C0C0 state object and the ROM float constants the
// pickers read (1500.0 rise limits, 65536/2pi scales). Returns with count in [1, 3].
void setup_scene(Ee& ee, Rng& rng) {
    auto flt = [&] { return u32(rng.range(0, 0xffffffff)); };
    // count >= 1: with count <= 0 the original fallback loops on the caller's a1 (garbage).
    ee.w32(0x3560E0, u32(rng.range(1, 3)));
    ee.w32(0x354F7C, 0x44BB8000); // 1500.0 (dead rise-limit loads — kept at ROM values)
    ee.w32(0x354F84, 0x44BB8000);
    ee.w32(0x354F80, 0x4622F983); // 10430.378 = 65536/2pi (reference scale)
    ee.w32(0x354F88, 0x4622F983); // candidate scale
    ee.w32(0x3560C8, flt());      // fallback initial best value (FLT_MAX in the game)
    // fn_25C0C0 state object: exercise the whole fallback chain.
    ee.w32(0x357468, kState);
    ee.w32(kState + 0x7A4, rng.chance(0.3) ? kState + 0x100 : 0);
    ee.w32(kState + 0x104, kBase);
    ee.w32(kState + 0x1754, rng.chance(0.3) ? kBase : 0);
    // The 0x2A9420 list: entries 0/1 are the candidate-list head, entry 2 the base.
    ee.w32(0x2A9420, kBase + u32(rng.range(0, 3)) * kStride);
    ee.w32(0x2A9424, kBase + u32(rng.range(0, 3)) * kStride);
    ee.w32(0x2A9428, kBase);
    for (u32 k = 0; k < 4; k++) {
        const u32 f = kBase + k * kStride;
        ee.w32(f + 0x4C, rng.chance(0.7) ? u32(rng.range(0, 1)) * 6 : u32(rng.range(2, 9)));
        ee.w8(f + 0x19B, u8(rng.chance(0.6) ? rng.range(1, 0xff) : 0));
        ee.w32(f + 0x6BC, u32(rng.range(-2, 3)));
        ee.w16(f + 0x2E4, u16(rng.chance(0.5) ? rng.range(0, 59) : rng.range(60, 0xffff)));
        // Bias +0x20C and the +0xE04 rise into the gates' boundary bands (1000/1500/2000) —
        // uniform 32-bit floats would almost never land there.
        ee.w32(f + 0x20C, rng.chance(0.4)
                              ? t4r::ee::from_host(float(rng.range(0, 3000)))
                              : flt());
        ee.w32(f + 0xE00, flt());
        ee.w32(f + 0xE04, rng.chance(0.4)
                              ? t4r::ee::from_host(float(rng.range(-2000, 2000)))
                              : flt());
        ee.w32(f + 0xE08, flt());
        ee.w16(f + 0x3E, u16(rng.range(0, 1)));
        ee.w16(f + 0x324, u16(rng.chance(0.3) ? rng.range(0, 3) * 0x1C00 : 0));
        ee.w32(f + 0x334, rng.chance(0.1) && k == 0 ? 0 : kReact);
        ee.w32(f + 0xC0, kMove);
        ee.w32(f + 0x68, kBase + ((k + 1) % 4) * kStride);
    }
    ee.w32(kReact + 0x28, u32(rng.range(0, 0xffffffff)));
    ee.w32(kMove + 0x28, u32(rng.range(0, 0xffffffff)));
}
} // namespace

DIFF_TEST(opponent_pending_swap, "fn_001B3D18 vs t4r::fight::opponent_pending_swap") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        setup_scene(ee, ctx.rng);
        // The pending opponent: often set, sometimes the keep-eligible kind.
        ee.w32(0x3577FC,
               ctx.rng.chance(0.25) ? 0 : kBase + u32(ctx.rng.range(0, 3)) * kStride);
        const u32 g = ee.r32(0x3577FC);
        if (g) {
            ee.w8(g + 0x19B, u8(ctx.rng.chance(0.5) ? ctx.rng.range(1, 0xff) : 0));
            ee.w16(g + 0x27E, u16(ctx.rng.chance(0.5) ? ctx.rng.range(0, 59)
                                                      : ctx.rng.range(60, 0xffff)));
        }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        ee.call(0x001B3D18, {Arg::integer(kBase)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        fight::opponent_pending_swap(std::span<u8>(port), kBase);
        compare_windows(ctx, orig, port);
    }
}

DIFF_TEST(opponent_pick, "fn_001B3108 vs t4r::fight::opponent_pick") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        setup_scene(ee, ctx.rng);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001B3108, {Arg::integer(kBase)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        const u32 got = fight::opponent_pick(ByteSpan(port), kBase);
        ctx.expect_eq(u64(r.v0.lo), u64(got), [&] { return "return"; });
        compare_windows(ctx, orig, port);
    }
}

DIFF_TEST(opponent_fallback_pick, "fn_001B2F60 vs t4r::fight::opponent_fallback_pick") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        setup_scene(ee, ctx.rng);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001B2F60, {Arg::integer(kBase)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        const u32 got = fight::opponent_fallback_pick(ByteSpan(port), kBase);
        ctx.expect_eq(u64(r.v0.lo), u64(got), [&] { return "return"; });
        compare_windows(ctx, orig, port);
    }
}

DIFF_TEST(fighter_list_base, "fn_0025C0C0 vs t4r::fight::fighter_list_base") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        setup_scene(ee, ctx.rng);
        const CallResult r = ee.call(0x0025C0C0, {});
        std::vector<u8> ram(kRam);
        ee.read_bytes(0, ram.data(), kRam);
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(fight::fighter_list_base(ByteSpan(ram))),
                      [&] { return "return"; });
    }
}

} // namespace t4r::diff
