// Differential test for the reaction position follow (core/fight/follow.cpp) against the
// original at 0x1A0DE0. Synthetic fighters and keyframe tables — no game data. Facts only.

#include "harness.h"

#include <vector>

#include "base/ee_float.h"
#include "fight/follow.h"

namespace t4r::diff {

DIFF_TEST(fight_reaction_follow, "fn_001A0DE0 vs t4r::fight::reaction_follow") {
    ctx.iterations = std::min(ctx.iterations, 300);
    // Reaches the globals speed_smooth (0x357830, 0x355DA4..) and keyframe_sample (0x355AEC)
    // read; the port's frame sits at 0x30000, outside the compared span (the original keeps
    // its frame on its own stack near 0x1FFFF00, also outside).
    constexpr u32 kRam = 0x358000, kCompare = 0x30000, kFill = 0x22000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x11000, src = 0x20000, frame = 0x30000;
        const u32 ctxA = 0x12000, ctxB = 0x12100, other = 0x13000, rec = 0x15000;
        auto flt = [&] { return u32(ctx.rng.range(0, 0xffffffff)); };
        auto small = [&](double lo, double hi) {
            return ctx.rng.chance(0.4) ? t4r::ee::from_host(float(ctx.rng.uniform(lo, hi)))
                                       : flt();
        };
        for (u32 i = 0; i < kFill; i += 4)
            ee.w32(i, flt());
        // Keyframe table: keep the group bitstream starts in reach (as in the keyframe tests).
        ee.w16(src + 0x116, u16(ctx.rng.range(0x80, 0x280)));
        ee.w16(src + 0x118, u16(ctx.rng.range(0x80, 0x280)));
        ee.w32(0x355AEC, 0x3727C5AC); // 1e-5
        // speed_smooth inputs (as in the speed tests).
        const u32 blend_set[] = {4, 5, 6, 8, 9, 0xE, 0xF, 0x10, 0x12, 0x13, 0x14};
        ee.w32(0x357830, ctx.rng.chance(0.6) ? blend_set[ctx.rng.range(0, 10)]
                                             : u32(ctx.rng.range(0, 32)));
        ee.w32(0x2A9420, ctxA);
        ee.w32(0x2A9424, ctxB);
        ee.w32(0x355DA4, 0x3F4CCCCD);
        ee.w32(0x355DA8, 0x3E4CCCCD);
        ee.w32(0x355DAC, 0x3E4CCCCD);
        ee.w32(0x355DB0, 0x3F4CCCCD);
        ee.w32(0x355DB4, 0x3F923333);
        for (u32 c : {ctxA, ctxB}) {
            ee.w32(c + 0xDB0, small(-100, 100));
            ee.w16(c + 0x42, u16(ctx.rng.chance(0.3) ? 0xB : ctx.rng.range(0, 0xffff)));
        }
        ee.w32(other + 0xDB0, small(-100, 100));
        ee.w16(f + 0x3C, u16(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 0xffff)));
        ee.w16(f + 0x14C,
               u16(ctx.rng.chance(0.3) ? 0 : ctx.rng.chance(0.5) ? ctx.rng.range(-30000, -1)
                                                                 : ctx.rng.range(1, 30000)));
        ee.w32(f + 0x64, other);
        ee.w32(f + 0xA4, small(40, 80));
        ee.w32(f + 0xDB0, small(-100, 100));
        ee.w32(f + 0xDB4, flt());
        ee.w32(f + 0xDB8, small(-100, 100));
        ee.w32(f + 0xDBC, small(-100, 100));
        ee.w32(f + 0xDC0, u32(ctx.rng.range(0, 12)));
        ee.w32(f + 0xC0, rec);
        ee.w16(rec + 0x14,
               u16(ctx.rng.chance(0.4) ? (ctx.rng.chance(0.5) ? 0x562C : 0x562E)
                                       : ctx.rng.range(0, 0xffff)));
        // Follow inputs: mode mostly in {0, 6}, sometimes a fallback value.
        ee.w32(f + 0x4C, ctx.rng.chance(0.7) ? (ctx.rng.chance(0.5) ? 0u : 6u)
                                             : u32(ctx.rng.range(0, 10)));
        ee.w32(0x2DFBBC, ctx.rng.chance(0.6)
                                ? (ctx.rng.chance(0.5) ? 0x2DFC44u : 0x2DFC84u)
                                : flt());
        const u16 facing =
            ctx.rng.chance(0.5) ? u16(ctx.rng.range(-180, 180)) : u16(ctx.rng.range(0, 0xffff));
        ee.w16(f + 0xE, facing);
        // Blend: often an integer frame, sometimes fractional, sometimes 0.
        const float blend = ctx.rng.chance(0.3)
                                ? 0.0f
                                : (ctx.rng.chance(0.5) ? float(ctx.rng.range(-3, 20))
                                                       : float(ctx.rng.range(-30, 200)) / 16.0f);
        const u32 t = t4r::ee::from_host(blend);
        const u32 flag = ctx.rng.chance(0.8) ? u32(ctx.rng.range(0, 1)) : 2u;
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        ee.call(0x001A0DE0,
                {Arg::ptr(f), Arg::ptr(src), Arg::integer(flag), Arg::fbits(t)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        fight::reaction_follow(port, f, src, flag, t, frame);
        for (u32 i = 0; i < kCompare; i++)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                return;
            }
    }
}

DIFF_TEST(fight_reaction_snap, "fn_001A1188 vs t4r::fight::reaction_snap") {
    ctx.iterations = std::min(ctx.iterations, 300);
    constexpr u32 kRam = 0x358000, kCompare = 0x30000, kFill = 0x22000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x11000, other = 0x13000, rec2 = 0x16000, src = 0x20000, frame = 0x30000;
        const u32 ctxA = 0x12000, ctxB = 0x12100, opp = 0x13800, rec = 0x15000;
        auto flt = [&] { return u32(ctx.rng.range(0, 0xffffffff)); };
        auto small = [&](double lo, double hi) {
            return ctx.rng.chance(0.4) ? t4r::ee::from_host(float(ctx.rng.uniform(lo, hi)))
                                       : flt();
        };
        for (u32 i = 0; i < kFill; i += 4)
            ee.w32(i, flt());
        ee.w16(src + 0x116, u16(ctx.rng.range(0x80, 0x280)));
        ee.w16(src + 0x118, u16(ctx.rng.range(0x80, 0x280)));
        ee.w32(0x355AEC, 0x3727C5AC); // 1e-5
        // speed_smooth inputs (as in the speed tests).
        const u32 blend_set[] = {4, 5, 6, 8, 9, 0xE, 0xF, 0x10, 0x12, 0x13, 0x14};
        ee.w32(0x357830, ctx.rng.chance(0.6) ? blend_set[ctx.rng.range(0, 10)]
                                             : u32(ctx.rng.range(0, 32)));
        ee.w32(0x2A9420, ctxA);
        ee.w32(0x2A9424, ctxB);
        ee.w32(0x355DA4, 0x3F4CCCCD);
        ee.w32(0x355DA8, 0x3E4CCCCD);
        ee.w32(0x355DAC, 0x3E4CCCCD);
        ee.w32(0x355DB0, 0x3F4CCCCD);
        ee.w32(0x355DB4, 0x3F923333);
        for (u32 c : {ctxA, ctxB}) {
            ee.w32(c + 0xDB0, small(-100, 100));
            ee.w16(c + 0x42, u16(ctx.rng.chance(0.3) ? 0xB : ctx.rng.range(0, 0xffff)));
        }
        ee.w32(opp + 0xDB0, small(-100, 100));
        ee.w16(f + 0x3C, u16(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 0xffff)));
        ee.w16(f + 0x14C,
               u16(ctx.rng.chance(0.3) ? 0 : ctx.rng.chance(0.5) ? ctx.rng.range(-30000, -1)
                                                                 : ctx.rng.range(1, 30000)));
        ee.w32(f + 0x64, opp);
        ee.w32(f + 0xA4, small(40, 80));
        ee.w32(f + 0xDB0, small(-100, 100));
        ee.w32(f + 0xDB4, flt());
        ee.w32(f + 0xDB8, small(-100, 100));
        ee.w32(f + 0xDBC, small(-100, 100));
        ee.w32(f + 0xDC0, u32(ctx.rng.range(0, 12)));
        ee.w32(f + 0xC0, rec);
        ee.w16(rec + 0x14,
               u16(ctx.rng.chance(0.4) ? (ctx.rng.chance(0.5) ? 0x562C : 0x562E)
                                       : ctx.rng.range(0, 0xffff)));
        // Snap inputs: mode mostly in {0, 6}, flag mostly 0 (the live path).
        ee.w32(f + 0x4C, ctx.rng.chance(0.7) ? (ctx.rng.chance(0.5) ? 0u : 6u)
                                             : u32(ctx.rng.range(0, 10)));
        ee.w32(f + 0x334, rec2);
        ee.w32(rec2 + 0x00, src);
        ee.w32(0x2DFBBC, ctx.rng.chance(0.6)
                                ? (ctx.rng.chance(0.5) ? 0x2DFC44u : 0x2DFC84u)
                                : flt());
        const u16 facing =
            ctx.rng.chance(0.5) ? u16(ctx.rng.range(-180, 180)) : u16(ctx.rng.range(0, 0xffff));
        ee.w16(other + 0xE, facing);
        const u32 flag = ctx.rng.chance(0.7) ? 0u : u32(ctx.rng.range(1, 0x80));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        ee.call(0x001A1188, {Arg::ptr(f), Arg::ptr(other), Arg::integer(flag)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        fight::reaction_snap(port, f, other, flag, frame);
        for (u32 i = 0; i < kCompare; i++)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                return;
            }
    }
}

} // namespace t4r::diff
