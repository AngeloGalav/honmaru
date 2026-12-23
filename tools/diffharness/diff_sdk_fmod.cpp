// Differential tests for the SDK fmodf core (0x298CE0), its wrapper (0x297FD0) and the angle wrap
// (0x251940) (core/sdk/fmod.cpp, docs/specs/libm.md). Inputs: game-range angles and periods, plus
// raw bit patterns (denormals, zeros, infinities, NaNs, huge ratios). Compared bit for bit.

#include "harness.h"

#include <vector>

#include "ps2float.h"
#include "sdk/fmod.h"

namespace t4r::diff {

namespace {

u32 any_float(Rng& r) {
    switch (r.range(0, 7)) {
    case 0: return r.u32_();                                         // anything
    case 1: return r.u32_() & 0x807FFFFFu;                           // denormal or zero
    case 2: return (r.u32_() & 0x80000000u) | 0x7F800000u | (r.chance(0.5) ? 0 : r.u32_() & 0x7FFFFF);
    case 3: return ps2f::from_host(float(r.range(-20000, 20000)) / 100.0f);
    case 4: return ps2f::from_host(float(r.range(-1000000, 1000000)));
    case 5: return r.chance(0.5) ? 0u : 0x80000000u;
    default: return ps2f::from_host(float(r.range(-700, 700)) / 100.0f);
    }
}

std::vector<u8> snap(Ee& ee) {
    std::vector<u8> ram(0x360000);
    ee.read_bytes(0, ram.data(), ram.size());
    return ram;
}

} // namespace

DIFF_TEST(sdk_fmodf_raw, "fn_00298CE0 vs t4r::sdk::fmodf_raw") {
    ctx.iterations = std::min(ctx.iterations, 20000);
    ctx.ee.reset();
    const std::vector<u8> ram = snap(ctx.ee);
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        const u32 x = any_float(r), y = r.chance(0.3) ? ps2f::from_host(6.2831855f) : any_float(r);
        const CallResult o = ctx.ee.call(0x00298CE0, {Arg::fbits(x), Arg::fbits(y)});
        ctx.sample();
        ctx.expect_eq(u64(o.f0), u64(sdk::fmodf_raw(ram, x, y)),
                      [&] { return "x=" + hex32(x) + " y=" + hex32(y); });
    }
}

DIFF_TEST(sdk_fmodf, "fn_00297FD0 vs t4r::sdk::fmodf") {
    ctx.iterations = std::min(ctx.iterations, 5000);
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        const u32 x = any_float(r), y = r.chance(0.3) ? ps2f::from_host(6.2831855f) : any_float(r);
        ctx.ee.reset();
        static const s32 kLib[] = {-1, 0, 1, 2};
        ctx.ee.w32(0x353D2C, u32(kLib[r.range(0, 3)]));
        const std::vector<u8> ram = snap(ctx.ee);
        const auto ours = sdk::fmodf(ram, x, y);
        if (!ours)
            continue; // the matherr path: not ported
        const CallResult o = ctx.ee.call(0x00297FD0, {Arg::fbits(x), Arg::fbits(y)});
        ctx.sample();
        ctx.expect_eq(u64(o.f0), u64(*ours), [&] { return "x=" + hex32(x) + " y=" + hex32(y); });
    }
}

DIFF_TEST(angle_wrap_pi, "fn_00251940 vs t4r::sdk::angle_wrap_pi") {
    ctx.iterations = std::min(ctx.iterations, 10000);
    ctx.ee.reset();
    const std::vector<u8> ram = snap(ctx.ee);
    for (int it = 0; it < ctx.iterations; ++it) {
        const u32 a = any_float(ctx.rng);
        const auto ours = sdk::angle_wrap_pi(ram, a);
        if (!ours)
            continue;
        const CallResult o = ctx.ee.call(0x00251940, {Arg::fbits(a)});
        ctx.sample();
        ctx.expect_eq(u64(o.f0), u64(*ours), [&] { return "a=" + hex32(a); });
    }
}

} // namespace t4r::diff
