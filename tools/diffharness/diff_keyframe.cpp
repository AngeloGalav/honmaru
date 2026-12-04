// Differential tests for the keyframe family (src/fight/keyframe.cpp) against the originals —
// the shared callees of the position-follow and yaw steps. Synthetic buffers and fighters in
// emulated RAM — no game data. Facts only.

#include "harness.h"

#include <vector>

#include "fight/keyframe.h"

#include "base/ee_float.h"
#include "sdk/modf.h"

namespace t4r::diff {

namespace {
constexpr u32 kRam = 0x40000;
} // namespace

DIFF_TEST(keyframe_scale, "fn_00182CC8 vs t4r::fight::keyframe_scale") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 buf = 0x1000, f = 0x2000;
        auto flt = [&] { return u32(ctx.rng.range(0, 0xffffffff)); };
        for (u32 i = 0; i < 0x1C; i += 4)
            ee.w32(buf + i, flt());
        ee.w32(f + 0x100, flt());
        ee.w32(f + 0xDB4, flt());
        ee.w32(f + 0xDB8, flt());
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        ee.call(0x00182CC8, {Arg::integer(buf), Arg::integer(f)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        fight::keyframe_scale(port, buf, f);
        for (u32 i = buf; i < buf + 0x1C; i++)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                return;
            }
    }
}

DIFF_TEST(keyframe_row_decode, "fn_00184508 vs t4r::fight::keyframe_row_decode") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    constexpr u32 kBig = 0x40000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 src = 0x20000, dst = 0x1000;
        // Random everything: the decoder must match on garbage bitstreams too.
        for (u32 i = 0; i < kBig; i += 4)
            ee.w32(i, u32(ctx.rng.range(0, 0xffffffff)));
        // Keep the group-0/1 bitstream starts inside the compared neighbourhood so the linked
        // control-word walk (low 9 bits, <= 511 words per hop) cannot leave RAM.
        ee.w16(src + 0x116, u16(ctx.rng.range(0x80, 0x280)));
        ee.w16(src + 0x118, u16(ctx.rng.range(0x80, 0x280)));
        const u32 count = ctx.rng.chance(0.7) ? 6 : 9;
        const u32 rows[] = {0, 1, 2, 3, 5, 7, 16, 17, 20, 32};
        const s32 row = s32(rows[ctx.rng.range(0, 9)]);
        std::vector<u8> base(kBig);
        ee.read_bytes(0, base.data(), kBig);
        ee.call(0x00184508, {Arg::integer(src), Arg::integer(dst), Arg::integer(u32(row)),
                             Arg::integer(count)});
        std::vector<u8> orig(kBig);
        ee.read_bytes(0, orig.data(), kBig);
        std::vector<u8> port = base;
        ctx.sample();
        fight::keyframe_row_decode(port, src, dst, row, s32(count));
        for (u32 i = dst; i < dst + 0x40; i++)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                return;
            }
    }
}

DIFF_TEST(sdk_modff, "fn_00297A90 vs t4r::sdk::modff") {
    ctx.iterations = std::min(ctx.iterations, 3000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        // Bias into the interesting exponent bands: |x| < 1, split range, >= 2^23.
        u32 x;
        switch (ctx.rng.range(0, 3)) {
        case 0: x = t4r::ee::from_host(float(ctx.rng.range(-1000000, 1000000)) / 8.0f); break;
        case 1: x = t4r::ee::from_host(float(ctx.rng.range(0, 3000000000u)) / 1000.0f); break;
        case 2: x = u32(ctx.rng.range(0, 0xffffffff)); break;
        default: x = t4r::ee::from_host(float(ctx.rng.range(-100, 100))); break;
        }
        const CallResult r = ee.call(0x00297A90, {Arg::ptr(0x1000), Arg::fbits(x)});
        const auto [frac, ip] = t4r::sdk::modff(x);
        ctx.expect_eq(u64(r.f0), u64(frac), [&] { return "fraction"; });
        ctx.expect_eq(u64(ee.r32(0x1000)), u64(ip), [&] { return "integer"; });
    }
}

DIFF_TEST(keyframe_sample, "fn_001847D0 vs t4r::fight::keyframe_sample") {
    ctx.iterations = std::min(ctx.iterations, 500);
    // The span must reach the float global 0x355AEC; only the low region is randomized.
    constexpr u32 kRam = 0x356000, kFill = 0x22000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 src = 0x20000, out = 0x1000, f = 0x3000;
        for (u32 i = 0; i < kFill; i += 4)
            ee.w32(i, u32(ctx.rng.range(0, 0xffffffff)));
        ee.w16(src + 0x116, u16(ctx.rng.range(0x80, 0x280)));
        ee.w16(src + 0x118, u16(ctx.rng.range(0x80, 0x280)));
        ee.w32(0x355AEC, 0x3727C5AC); // 1e-5
        // Gate inputs: mode often in [1,7], state often one of the two live pointers.
        ee.w32(f + 0x4C, ctx.rng.chance(0.7) ? u32(ctx.rng.range(1, 7)) : u32(ctx.rng.range(0, 9)));
        ee.w32(0x2DFBBC, ctx.rng.chance(0.6)
                                ? (ctx.rng.chance(0.5) ? 0x2DFC44u : 0x2DFC84u)
                                : u32(ctx.rng.range(0, 0xffffffff)));
        // Blend: mix integers (frac 0 -> direct) with fractional frames.
        const float blend = ctx.rng.chance(0.4)
                                ? float(ctx.rng.range(-3, 20))
                                : float(ctx.rng.range(-30, 200)) / 16.0f;
        const u32 blend_bits = t4r::ee::from_host(blend);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        ee.call(0x001847D0,
                {Arg::ptr(src), Arg::ptr(out), Arg::ptr(f), Arg::fbits(blend_bits)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        fight::keyframe_sample(port, src, out, f, blend_bits);
        const std::pair<u32, u32> win[] = {{out, out + 0x18},
                                           {0x2D96A0, 0x2D96B0},
                                           {0x2D9CA0, 0x2D9CB0}};
        for (auto [lo, hi] : win)
            for (u32 i = lo; i < hi; i++)
                if (orig[i] != port[i]) {
                    ctx.expect_eq(u64(orig[i]), u64(port[i]),
                                  [&] { return "ram @" + std::to_string(i); });
                    return;
                }
    }
}

} // namespace t4r::diff
