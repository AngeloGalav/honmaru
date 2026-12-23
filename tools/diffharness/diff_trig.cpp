// Differential tests: the SDK libm sinf/cosf/tanf family port (core/sdk/trig.cpp) against the
// originals — cosf 0x297988, sinf 0x297B30, tanf 0x297C20, the range reducer 0x298F30 and the
// kernels 0x299448 / 0x299EF0 / 0x299FF8 (docs/specs/sdk_libm.md). Random bit patterns aimed at
// every band the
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
    switch (rng.range(0, 11)) {
    case 10: // beyond the Payne-Hanek boundary: any finite magnitude, the top ones included
        mag = rng.chance(0.2) ? u32(0x7F7FFFFF - rng.range(0, 3)) : u32(rng.range(0x43490F81, 0x7F7FFFFF));
        if (rng.chance(0.3)) // low 8 or 16 mantissa bits clear: trailing zero chunks
            mag &= rng.chance(0.5) ? 0xFFFFFF00u : 0xFFFF0000u;
        break;
    case 11: // just beyond the boundary, where the kernel's extra-terms path is likelier
        mag = u32(rng.range(0x43490F81, 0x4D000000));
        break;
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
                                    0x3FC90FD0u, 0x3FC90FDFu, 0x3F000000u, 0x3F800000u,
                                    0x3F490FDAu, 0x3F490FDBu, 0x3F2CA13Fu, 0x3F2CA140u};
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

DIFF_TEST(sdk_fabsf, "fn_00297A70 vs t4r::sdk::fabsf") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        const u32 x = u32(ctx.rng.range(0, 0xFFFFFFFF));  // integer AND: any bit pattern
        ctx.ee.reset();
        ctx.ee.call(0x00297A70, {Arg::fbits(x)});
        const u32 ours = sdk::fabsf(x);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours), [&] { return "fabs(" + hexf(x) + ")"; });
    }
}

DIFF_TEST(sdk_is_nanf, "fn_0029A3A0 vs t4r::sdk::is_nanf") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        // NaNs, infinities and plain values: only NaN returns 1.
        static constexpr u32 kSpecial[4] = {0x7FC00000u, 0xFFC00001u, 0x7F800000u, 0xFF800000u};
        const u32 x = ctx.rng.chance(0.5) ? u32(ctx.rng.range(0, 0xFFFFFFFF))
                                          : kSpecial[ctx.rng.next() % 4];
        ctx.ee.reset();
        const u64 orig = u32(ctx.ee.call(0x0029A3A0, {Arg::fbits(x)}).v0.lo);
        const u32 ours = sdk::is_nanf(x);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "isnan(" + hexf(x) + ")"; });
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

DIFF_TEST(sdk_kernel_tan, "fn_00299FF8 vs t4r::sdk::kernel_tanf") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        // ±0 sometimes: the π/2 pole path (ix == 0 with n = -1) is otherwise unreachable.
        const u32 x = ctx.rng.chance(0.05) ? (ctx.rng.chance(0.5) ? 0u : 0x80000000u)
                                           : trig_arg(ctx.rng);
        const u32 y = correction(ctx.rng);
        const int flag = ctx.rng.chance(0.5) ? 1 : -1;
        ctx.ee.reset();
        ctx.ee.call(0x00299FF8, {Arg::fbits(x), Arg::fbits(y), Arg::integer(flag)});
        const u32 ours = sdk::kernel_tanf(x, y, flag);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours),
                      [&] { return "ktan(" + hexf(x) + ", " + hexf(y) + ", " + std::to_string(flag) + ")"; });
    }
}

DIFF_TEST(sdk_tanf, "fn_00297C20 vs t4r::sdk::tanf") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        const u32 x = trig_arg(ctx.rng);
        ctx.ee.reset();
        ctx.ee.call(0x00297C20, {Arg::fbits(x)});
        const u32 ours = sdk::tanf(x);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours), [&] { return "tan(" + hexf(x) + ")"; });
    }
}

DIFF_TEST(sdk_sin_poly, "fn_001D4450 vs t4r::sdk::sin_poly") {
    ctx.iterations = std::min(ctx.iterations, 4000);
    for (int it = 0; it < ctx.iterations; ++it) {
        // Mostly the +-pi/2 the callers reduce to, plus random finite magnitudes.
        u32 mag;
        switch (ctx.rng.range(0, 3)) {
        case 0:
            mag = std::bit_cast<u32>(float(ctx.rng.range(0, 1570796)) / 1e6f);
            break;
        case 1: mag = u32(ctx.rng.range(0x30000000, 0x42000000)); break;
        default: mag = u32(ctx.rng.range(0, 0x7F7FFFFF)); break;
        }
        const u32 x = mag | (u32(ctx.rng.range(0, 1)) << 31);
        ctx.ee.reset();
        ctx.ee.call(0x001D4450, {Arg::fbits(x)});
        const u32 ours = sdk::sin_poly(x);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours), [&] { return "P(" + hexf(x) + ")"; });
    }
}

DIFF_TEST(sdk_cos_poly, "fn_001D44E8 vs t4r::sdk::cos_poly") {
    ctx.iterations = std::min(ctx.iterations, 4000);
    for (int it = 0; it < ctx.iterations; ++it) {
        // The angles the callers pass (|x| up to about pi) plus random finite magnitudes.
        u32 mag;
        switch (ctx.rng.range(0, 3)) {
        case 0:
            mag = std::bit_cast<u32>(float(ctx.rng.range(0, 3141593)) / 1e6f);
            break;
        case 1: mag = u32(ctx.rng.range(0x30000000, 0x42000000)); break;
        default: mag = u32(ctx.rng.range(0, 0x7F7FFFFF)); break;
        }
        const u32 x = mag | (u32(ctx.rng.range(0, 1)) << 31);
        ctx.ee.reset();
        ctx.ee.call(0x001D44E8, {Arg::fbits(x)});
        const u32 ours = sdk::cos_poly(x);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours), [&] { return "C(" + hexf(x) + ")"; });
    }
}

DIFF_TEST(sdk_sin_poly_fold, "fn_001D4498 vs t4r::sdk::sin_poly_fold") {
    ctx.iterations = std::min(ctx.iterations, 4000);
    for (int it = 0; it < ctx.iterations; ++it) {
        // Angles around all three fold paths: |x| <= pi/2, pi/2 < x <= pi, -pi <= x < -pi/2.
        u32 mag;
        switch (ctx.rng.range(0, 3)) {
        case 0:
            mag = std::bit_cast<u32>(float(ctx.rng.range(0, 1570797)) / 1e6f);
            break;
        case 1:
            mag = std::bit_cast<u32>(float(ctx.rng.range(1570797, 3141593)) / 1e6f);
            break;
        default: mag = u32(ctx.rng.range(0, 0x7F7FFFFF)); break;
        }
        const u32 x = mag | (u32(ctx.rng.range(0, 1)) << 31);
        ctx.ee.reset();
        ctx.ee.call(0x001D4498, {Arg::fbits(x)});
        const u32 ours = sdk::sin_poly_fold(x);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours), [&] { return "S(" + hexf(x) + ")"; });
    }
}

// The Payne-Hanek tables: the port's computed words against the ROM's, word by word.
DIFF_TEST(sdk_payne_hanek_tables, "ROM 0x353898 / 0x353C80 / 0x353C90 vs t4r::sdk tables") {
    ctx.ee.reset();
    for (u32 i = 0; i < sdk::kTwoOverPiCount; ++i)
        ctx.expect_eq(u64(ctx.ee.r32(0x353898 + 4 * i)), u64(sdk::two_over_pi(i)),
                      [&] { return "2/pi byte " + std::to_string(i); });
    ctx.expect_eq(u64(ctx.ee.r32(0x353C88)), 9u, [] { return std::string("init_jk[2]"); });
    for (u32 k = 0; k < sdk::kPiO2PieceCount; ++k)
        ctx.expect_eq(u64(ctx.ee.r32(0x353C90 + 4 * k)), u64(sdk::pio2_piece(k)),
                      [&] { return "pi/2 piece " + std::to_string(k); });
}

DIFF_TEST(sdk_scalbnf, "fn_0029A3C8 vs t4r::sdk::scalbnf") {
    ctx.iterations = std::min(ctx.iterations, 3000);
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        const u32 x = r.chance(0.15) ? u32(r.range(0, 0x7FFFFF)) | (r.chance(0.5) ? 0x80000000u : 0u)
                                     : u32(r.next());
        s32 n;
        switch (r.range(0, 3)) {
        case 0: n = s32(r.range(-40, 40)); break;
        case 1: n = s32(r.range(-300, 300)); break;
        case 2: n = r.chance(0.5) ? s32(r.range(-60000, -49990)) : s32(r.range(49990, 60000)); break;
        default: n = s32(u32(r.next())); break;
        }
        ctx.ee.reset();
        ctx.ee.call(0x0029A3C8, {Arg::integer(n), Arg::fbits(x)});
        const u32 ours = sdk::scalbnf(x, n);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours),
                      [&] { return "scalbnf(" + hexf(x) + ", " + std::to_string(n) + ")"; });
    }
}

DIFF_TEST(sdk_floorf, "fn_0029A2B8 vs t4r::sdk::floorf") {
    ctx.iterations = std::min(ctx.iterations, 3000);
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        u32 x;
        switch (r.range(0, 3)) {
        case 0: x = std::bit_cast<u32>(float(r.range(-2000000, 2000000)) / 1000.0f); break;
        case 1: x = u32(r.range(0x3E000000, 0x4C000000)); break;
        case 2: x = u32(r.range(0, 0x7FFFFF)); break;
        default: x = u32(r.next()); break;
        }
        if (r.chance(0.5)) x ^= 0x80000000u;
        ctx.ee.reset();
        ctx.ee.call(0x0029A2B8, {Arg::fbits(x)});
        const u32 ours = sdk::floorf(x);
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours), [&] { return "floorf(" + hexf(x) + ")"; });
    }
}

} // namespace t4r::diff
