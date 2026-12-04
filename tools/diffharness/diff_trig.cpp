// Differential tests: the SDK libm sinf/cosf family port (src/sdk/trig.cpp) against the
// originals — cosf 0x297988, sinf 0x297B30, the range reducer 0x298F30 and the kernels
// 0x299448 / 0x299EF0 (docs/specs/sdk_libm.md). Random bit patterns aimed at every band the
// reducer branches on. The Payne-Hanek band (finite |x| > 201.060546875) is not ported and is
// not generated here. Facts only.

#include "harness.h"

#include <bit>

#include "sdk/trig.h"

namespace t4r::diff {

namespace {

// A float bit pattern in one of the bands the reducer dispatches on, random sign.
u32 trig_arg(Rng& rng) {
    u32 mag;
    switch (rng.range(0, 9)) {
    case 0: // tiny: at/below the kernel's 2^-28 cutoff and just above
        mag = u32(rng.range(0, 0x65)) << 23 | u32(rng.range(0, 0x7fffff));
        break;
    case 1: // |x| <= pi/4 (the wrappers' direct-kernel band)
        mag = std::bit_cast<u32>(float(rng.range(0, 785398)) / 1e6f);
        break;
    case 2: // pi/4 < |x| <= 3pi/4 (n = 1)
        mag = std::bit_cast<u32>(0.7854f + float(rng.range(0, 15707)) / 1e4f);
        break;
    case 3: // 3pi/4 < |x| <= ~49 (small n, table path)
        mag = std::bit_cast<u32>(2.357f + float(rng.range(0, 46600)) / 1e3f);
        break;
    case 4: // ~49 < |x| <= 201.06 (n >= 32, correction chain)
        mag = std::bit_cast<u32>(49.1f + float(rng.range(0, 15190)) / 1e2f);
        break;
    case 5: { // top 24 bits exactly n*pi/2's (the table-match path)
        const int n = rng.range(2, 31);
        const u32 top = std::bit_cast<u32>(float(n * 1.5707963267948966)) & 0xFFFFFF00u;
        mag = top | u32(rng.range(0, 0xff));
        break;
    }
    case 6: // within 16 ulps of pi/2 (the medium path's three-word split)
        mag = 0x3FC90FD0u | u32(rng.range(0, 0xF));
        break;
    case 7: { // the exact thresholds and their neighbours
        static const u32 kEdge[] = {0x3F490FD8u, 0x3F490FD9u, 0x4016CBE3u, 0x4016CBE4u,
                                    0x43490F7Fu, 0x43490F80u, 0x3E999999u, 0x3E99999Au,
                                    0x3F480000u, 0x3F480001u, 0x31FFFFFFu, 0x32000000u,
                                    0x3FC90FD0u, 0x3FC90FDFu, 0x3F000000u, 0x3F800000u};
        mag = kEdge[size_t(rng.range(0, int(sizeof(kEdge) / sizeof(kEdge[0])) - 1))];
        break;
    }
    case 8: // inf / NaN
        mag = 0x7F800000u | u32(rng.range(0, 0x7FFFFF));
        break;
    default: // any magnitude up to the Payne-Hanek boundary
        mag = std::bit_cast<u32>(float(rng.range(0, 201060)) / 1e3f);
        break;
    }
    return mag | (u32(rng.range(0, 1)) << 31);
}

// A reduction correction term y: mostly 0 (the direct calls), else a small signed value.
u32 correction(Rng& rng) {
    if (rng.chance(0.4))
        return 0u;
    const float v = float(rng.range(-100000, 100000)) / 1e6f;
    return std::bit_cast<u32>(v);
}

} // namespace

DIFF_TEST(sdk_kernel_cos, "fn_00299448 vs t4r::sdk::kernel_cosf") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        const u32 x = trig_arg(ctx.rng);
        const u32 y = correction(ctx.rng);
        ctx.ee.reset();
        ctx.ee.call(0x00299448, {Arg::fbits(x), Arg::fbits(y)});
        const u32 ours = sdk::kernel_cosf(x, y);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours),
                      [&] { return "kcos(" + hexf(x) + ", " + hexf(y) + ")"; });
    }
}

DIFF_TEST(sdk_kernel_sin, "fn_00299EF0 vs t4r::sdk::kernel_sinf") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        const u32 x = trig_arg(ctx.rng);
        const u32 y = correction(ctx.rng);
        const int flag = ctx.rng.range(0, 1);
        ctx.ee.reset();
        ctx.ee.call(0x00299EF0, {Arg::fbits(x), Arg::fbits(y), Arg::integer(flag)});
        const u32 ours = sdk::kernel_sinf(x, y, flag != 0);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours),
                      [&] { return "ksin(" + hexf(x) + ", " + hexf(y) + ", " + std::to_string(flag) + ")"; });
    }
}

DIFF_TEST(sdk_rem_pio2f, "fn_00298F30 vs t4r::sdk::rem_pio2f") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        const u32 x = trig_arg(ctx.rng);
        ctx.ee.reset();
        const CallResult r = ctx.ee.call(0x00298F30, {Arg::ptr(0x1000), Arg::fbits(x)});
        const sdk::RemPio2 q = sdk::rem_pio2f(x);
        ctx.expect_eq(u64(u32(r.v0.lo)), u64(u32(q.n)), [&] { return "n of " + hexf(x); });
        ctx.expect_eq(u64(ctx.ee.r32(0x1000)), u64(q.r), [&] { return "r of " + hexf(x); });
        ctx.expect_eq(u64(ctx.ee.r32(0x1004)), u64(q.c), [&] { return "c of " + hexf(x); });
    }
}

DIFF_TEST(sdk_cosf, "fn_00297988 vs t4r::sdk::cosf") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        const u32 x = trig_arg(ctx.rng);
        ctx.ee.reset();
        ctx.ee.call(0x00297988, {Arg::fbits(x)});
        const u32 ours = sdk::cosf(x);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours), [&] { return "cos(" + hexf(x) + ")"; });
    }
}

DIFF_TEST(sdk_sinf, "fn_00297B30 vs t4r::sdk::sinf") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        const u32 x = trig_arg(ctx.rng);
        ctx.ee.reset();
        ctx.ee.call(0x00297B30, {Arg::fbits(x)});
        const u32 ours = sdk::sinf(x);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours), [&] { return "sin(" + hexf(x) + ")"; });
    }
}

} // namespace t4r::diff
