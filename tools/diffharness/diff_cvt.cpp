// Differential tests: the SDK float-to-integer conversion port (core/sdk/cvt.cpp) against
// the original 0x29F110 (facts in docs/specs/ai.md). The function only touches its stack
// frame, so the return value is the whole contract.

#include "harness.h"

#include "sdk/cvt.h"

namespace t4r::diff {

DIFF_TEST(sdk_fptoui_sat, "fn_0029F110 vs t4r::sdk::fptoui_sat") {
    ctx.iterations = 1;
    ctx.ee.reset();
    Ee& ee = ctx.ee;
    std::vector<u32> pats;
    // Every exponent with the mantissa corners and both signs, then randoms.
    static constexpr u32 kMants[] = {0u, 1u, 0x100000u, 0x7FFFFFu, 0x400000u};
    for (u32 exp = 0; exp < 256; exp++)
        for (u32 m : kMants)
            for (u32 s : {0u, 1u})
                pats.push_back((s << 31) | (exp << 23) | m);
    for (int i = 0; i < 200; i++)
        pats.push_back(u32(ctx.rng.range(0, 0x7FFFFFFF)) | u32(ctx.rng.range(0, 1)) << 31);
    for (u32 bits : pats) {
        const CallResult r = ee.call(0x0029F110, {Arg::fbits(bits)});
        ctx.sample();
        ctx.expect_eq(u32(r.v0.lo), sdk::fptoui_sat(bits),
                      [&] { return "bits=" + std::to_string(bits); });
    }
}

DIFF_TEST(sdk_float_decompose, "fn_0029E780 vs t4r::sdk::float_decompose") {
    ctx.iterations = 1;
    std::vector<u32> pats;
    // Every exponent with the mantissa corners and both signs, then randoms.
    static constexpr u32 kMants[] = {0u, 1u, 0x100000u, 0x7FFFFFu, 0x400000u};
    for (u32 exp = 0; exp < 256; exp++)
        for (u32 m : kMants)
            for (u32 s : {0u, 1u})
                pats.push_back((s << 31) | (exp << 23) | m);
    for (int i = 0; i < 200; i++)
        pats.push_back(u32(ctx.rng.range(0, 0x7FFFFFFF)) | u32(ctx.rng.range(0, 1)) << 31);
    for (u32 bits : pats) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 xp = 0x340000, out = 0x341000; // outside .text
        ee.w32(xp, bits);
        const CallResult r = ee.call(0x0029E780, {Arg::ptr(xp), Arg::ptr(out)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        const u32 got = sdk::float_decompose(ram, xp, out);
        ctx.expect_eq(u64(u32(r.v0.lo)), u64(got),
                      [&] { return "kind bits=" + std::to_string(bits); });
        for (u32 i = 0; i < 0x10; i++)
            ctx.expect_eq(u64(ee.r8(out + i)), u64(ram[out + i]),
                          [&] { return "out byte " + std::to_string(i); });
    }
}

DIFF_TEST(sdk_float_recompose_rounded,
          "fn_0029E670 vs t4r::sdk::float_recompose_rounded") {
    ctx.iterations = 1;
    static constexpr s32 kEs[] = {-200, -127, -126, -125, -101, -100, -27, -26, -25, -1,
                                  0, 1, 126, 127, 128, 129, 0x7FFFFFFF, s32(0x80000000)};
    static constexpr u32 kA1s[] = {0u,       1u,        0x3Fu,      0x40u,     0x41u,
                                   0x7Fu,    0x80u,     0xBFu,      0xC0u,     0x7FFFFFu,
                                   0x800000u,0x40000000u,0x7FFFFFFFu,0x80000000u,0xFFFFFFFFu,
                                   0x4000007Fu};
    std::vector<std::array<u32, 4>> recs;
    for (u32 kind = 0; kind < 6; kind++)
        for (u32 sign : {0u, 1u})
            for (s32 e : kEs)
                for (u32 a1 : kA1s)
                    recs.push_back({kind, sign, u32(e), a1});
    for (int i = 0; i < 400; i++)
        recs.push_back({u32(ctx.rng.range(0, 9)), u32(ctx.rng.range(0, 1)),
                        u32(ctx.rng.range(-300, 300)), u32(ctx.rng.range(0, 0xFFFFFFFF))});
    for (const auto& rec : recs) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 rp = 0x340000;  // outside .text
        for (int i = 0; i < 4; i++)
            ee.w32(rp + 4u * u32(i), rec[u32(i)]);
        const CallResult r = ee.call(0x0029E670, {Arg::ptr(rp)});
        std::vector<u8> ram(0x341000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        const u32 got = sdk::float_recompose_rounded(ram, rp);
        ctx.expect_eq(u64(r.f0), u64(got),
                      [&] {
                          return "kind=" + std::to_string(rec[0]) + " e=" +
                                 std::to_string(s32(rec[2])) + " a1=" + hex32(rec[3]);
                      });
    }
}

DIFF_TEST(sdk_float_recompose_rounded_regs,
          "fn_0029F1E0 vs t4r::sdk::float_recompose_rounded_regs") {
    ctx.iterations = 1;
    static constexpr s32 kEs[] = {-127, -126, -101, -26, -1, 0, 1, 127, 128, s32(0x80000000)};
    static constexpr u32 kSigs[] = {0u, 0x40u, 0x41u, 0x80u, 0xC0u, 0x7FFFFFu, 0x40000000u,
                                    0x80000000u, 0xFFFFFFFFu};
    for (u32 kind = 0; kind < 6; kind++)
        for (u32 sign : {0u, 1u})
            for (s32 e : kEs)
                for (u32 sig : kSigs) {
                    ctx.ee.reset();
                    Ee& ee = ctx.ee;
                    const CallResult r = ee.call(0x0029F1E0, {Arg::integer(kind), Arg::integer(sign),
                                                             Arg::integer(u32(e)), Arg::integer(sig)});
                    ctx.sample();
                    const u32 got = sdk::float_recompose_rounded_regs(kind, sign, e, sig);
                    ctx.expect_eq(u64(r.f0), u64(got),
                                  [&] {
                                      return "kind=" + std::to_string(kind) + " e=" +
                                             std::to_string(e) + " sig=" + hex32(sig);
                                  });
                }
    for (int i = 0; i < 300; i++) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 kind = u32(ctx.rng.range(0, 9)), sign = u32(ctx.rng.range(0, 1));
        const s32 e = s32(u32(ctx.rng.range(-300, 300)));
        const u32 sig = u32(ctx.rng.range(0, 0xFFFFFFFF));
        const CallResult r =
            ee.call(0x0029F1E0, {Arg::integer(kind), Arg::integer(sign), Arg::integer(u32(e)),
                                 Arg::integer(sig)});
        ctx.sample();
        ctx.expect_eq(u64(r.f0), u64(sdk::float_recompose_rounded_regs(kind, sign, e, sig)),
                      [&] { return "random " + std::to_string(i); });
    }
}

DIFF_TEST(sdk_double_to_float, "fn_0029DEC0 vs t4r::sdk::double_to_float") {
    ctx.iterations = 1;
    static constexpr u64 kMants[] = {0ull,
                                     1ull,
                                     1ull << 29,
                                     (1ull << 29) | 1ull,
                                     1ull << 30,
                                     (1ull << 30) | 1ull,
                                     (1ull << 30) - 1ull,
                                     0x3FFFFFFFull,
                                     1ull << 51,
                                     (1ull << 52) - 1ull};
    std::vector<u64> pats;
    for (u32 exp = 0; exp < 0x800u; exp++)
        for (u64 m : kMants)
            for (u32 s : {0u, 1u})
                pats.push_back((u64(s) << 63) | (u64(exp) << 52) | m);
    for (int i = 0; i < 300; i++) {
        const u64 lo = u64(u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 hi = u64(u32(ctx.rng.range(0, 0xFFFFFFFF)));
        pats.push_back((hi << 32) | lo);
    }
    for (const u64 bits : pats) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const CallResult r = ee.call(0x0029DEC0, {Arg::integer(s64(bits))});
        ctx.sample();
        ctx.expect_eq(u64(r.f0), u64(sdk::double_to_float(bits)),
                      [&] { return "bits=" + std::to_string(bits); });
    }
}

DIFF_TEST(sdk_double_decompose, "fn_0029D350 vs t4r::sdk::double_decompose") {
    ctx.iterations = 1;
    std::vector<u64> pats;
    // Every exponent with the mantissa corners and both signs, then randoms.
    static constexpr u64 kMants[] = {0ull, 1ull, 1ull << 51, 1ull << 52, (1ull << 52) - 1};
    for (u32 exp = 0; exp < 0x800; exp++)
        for (u64 m : kMants)
            for (u32 s : {0u, 1u})
                pats.push_back((u64(s) << 63) | (u64(exp) << 52) | m);
    for (int i = 0; i < 200; i++)
        pats.push_back(u64(ctx.rng.range(0, 0x7FFFFFFF)) << 32 |
                       u64(ctx.rng.range(0, 0xFFFFFFFF)) | u64(ctx.rng.range(0, 1)) << 63);
    for (u64 bits : pats) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 xp = 0x340000, out = 0x341000; // outside .text
        ee.w64(xp, bits);
        const CallResult r = ee.call(0x0029D350, {Arg::ptr(xp), Arg::ptr(out)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        const u32 got = sdk::double_decompose(ram, xp, out);
        ctx.expect_eq(u64(u32(r.v0.lo)), u64(got),
                      [&] { return "kind bits=" + std::to_string(bits); });
        for (u32 i = 0; i < 0x18; i++)
            ctx.expect_eq(u64(ee.r8(out + i)), u64(ram[out + i]),
                          [&] { return "out byte " + std::to_string(i); });
    }
}

DIFF_TEST(sdk_double_recompose_rounded, "fn_0029D220 vs t4r::sdk::double_recompose_rounded") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 rec = 0x340000;  // outside .text
        ee.w32(rec + 0x0, u32(r.range(0, 4)));  // kind
        ee.w32(rec + 0x4, u32(r.range(0, 1)));  // sign
        s32 e;
        switch (r.range(0, 5)) {  // corners at the subnormal and overflow edges
            case 0: e = -1023; break;
            case 1: e = -1022; break;
            case 2: e = -1021; break;
            case 3: e = 1022; break;
            case 4: e = 1023; break;
            default: e = r.range(-1400, 1400); break;
        }
        ee.w32(rec + 0x8, u32(e));
        u64 mant = u64(u32(r.range(0, 0xFFFFFFFF))) << 32 | u32(r.range(0, 0xFFFFFFFF));
        switch (r.range(0, 5)) {
            case 0: mant = 0; break;
            case 1: mant = 1ull << 60; break;  // the implicit-bit scale from double_decompose
            case 2: mant = (1ull << 61) - 1; break;  // the rounding-carry corner
            case 3: mant = (mant & ~0xFFull) | 0x80; break;  // the round-to-even tie
            case 4: mant &= 0xFFFFFFFFFFFFFull; break;  // the raw NaN mantissa
            default: mant |= 1ull << 60; break;
        }
        ee.w64(rec + 0x10, mant);
        const u64 a2 = r.chance(0.3)
                           ? 0ull
                           : (u64(u32(r.range(0, 0xFFFFFFFF))) << 32 | u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult orig =
            ee.call(0x0029D220, {Arg::ptr(rec), Arg::integer(0), Arg::integer(s64(a2))});
        const u64 ours = sdk::double_recompose_rounded(ram, rec, a2);
        ctx.sample();
        ctx.expect_eq(u64(orig.v0.lo), u64(ours), [&] { return "v0"; });
    }
}

DIFF_TEST(sdk_double_recompose_rounded_regs,
          "fn_0029DE90 vs t4r::sdk::double_recompose_rounded_regs") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 kind = u32(r.range(0, 4)), sign = u32(r.range(0, 1));
        s32 e;
        switch (r.range(0, 5)) {
            case 0: e = -1023; break;
            case 1: e = -1022; break;
            case 2: e = -1021; break;
            case 3: e = 1022; break;
            case 4: e = 1023; break;
            default: e = r.range(-1400, 1400); break;
        }
        u64 mant = u64(u32(r.range(0, 0xFFFFFFFF))) << 32 | u32(r.range(0, 0xFFFFFFFF));
        switch (r.range(0, 5)) {
            case 0: mant = 0; break;
            case 1: mant = 1ull << 60; break;
            case 2: mant = (1ull << 61) - 1; break;
            case 3: mant = (mant & ~0xFFull) | 0x80; break;
            case 4: mant &= 0xFFFFFFFFFFFFFull; break;
            default: mant |= 1ull << 60; break;
        }
        const u64 a2 = r.chance(0.3)
                           ? u64(u32(e))
                           : (u64(u32(r.range(0, 0xFFFFFFFF))) << 32 | u32(r.range(0, 0xFFFFFFFF)));
        const CallResult orig = ee.call(0x0029DE90, {Arg::integer(kind), Arg::integer(sign),
                                                    Arg::integer(s64(a2)), Arg::integer(s64(mant))});
        const u64 ours = sdk::double_recompose_rounded_regs(kind, sign, a2, mant);
        ctx.sample();
        ctx.expect_eq(u64(orig.v0.lo), u64(ours), [&] { return "v0"; });
    }
}

DIFF_TEST(sdk_float_to_double, "fn_0029F210 vs t4r::sdk::float_to_double") {
    ctx.iterations = 1;
    ctx.ee.reset();
    Ee& ee = ctx.ee;
    std::vector<u32> pats;
    // Every exponent with the mantissa corners and both signs, then randoms.
    static constexpr u32 kMants[] = {0u, 1u, 1u << 20, (1u << 20) - 1, 0x400000u, 0x7FFFFFu};
    for (u32 exp = 0; exp < 256; exp++)
        for (u32 m : kMants)
            for (u32 s : {0u, 1u})
                pats.push_back((s << 31) | (exp << 23) | m);
    for (int i = 0; i < 400; i++)
        pats.push_back(u32(ctx.rng.range(0, 0x7FFFFFFF)) | u32(ctx.rng.range(0, 1)) << 31);
    for (u32 bits : pats) {
        const CallResult r = ee.call(0x0029F210, {Arg::fbits(bits)});
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(sdk::float_to_double(bits)),
                      [&] { return "bits=" + std::to_string(bits); });
    }
}

DIFF_TEST(sdk_double_compare, "fn_0029DB00 vs t4r::sdk::double_compare") {
    ctx.iterations = std::min(ctx.iterations, 4000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 a = 0x340000, b = 0x341000;  // outside .text
        const auto seed = [&](u32 rec) {
            ee.w32(rec, u32(r.chance(0.85) ? r.range(0, 4) : r.range(0, 7)));
            ee.w32(rec + 4, u32(r.chance(0.9) ? r.range(0, 1) : r.range(0, 3)));
            ee.w32(rec + 8, u32(r.range(-1040, 1040)));
            ee.w64(rec + 0x10, u64(r.range(0, 0xFFFFFFFF)) << 32 |
                                 u64(r.range(0, 0xFFFFFFFF)));
        };
        seed(a);
        if (r.chance(0.25))  // equal records: the 0 answer
            for (u32 o = 0; o < 0x18; o += 8) ee.w64(b + o, ee.r64(a + o));
        else
            seed(b);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult orig = ee.call(0x0029DB00, {Arg::ptr(a), Arg::ptr(b)});
        ctx.sample();
        ctx.expect_eq(u64(s64(orig.v0_s32())),
                      u64(s64(sdk::double_compare(ram, a, b))),
                      [&] { return "compare"; });
    }
}

DIFF_TEST(sdk_double_compare_regs, "fn_0029DC18 vs t4r::sdk::double_compare_regs") {
    ctx.iterations = std::min(ctx.iterations, 4000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const auto dbl = [&] {
            if (r.chance(0.3)) {  // zeros, infs, NaNs, subnormals, one
                static constexpr u64 kSpec[] = {
                    0ull, 0x8000000000000000ull, 0x7FF000000000000000ull,
                    0xFFF000000000000000ull, 0x7FF800000000000000ull, 1ull,
                    0x8000000000000001ull, 0x3FF000000000000000ull};
                return kSpec[r.range(0, 7)];
            }
            if (r.chance(0.2))  // clean exponents, zero mantissa
                return u64(r.range(0, 1)) << 63 | u64(r.range(0, 0x800)) << 52;
            return u64(r.range(0, 0x7FFFFFFF)) << 32 | u64(r.range(0, 0xFFFFFFFF));
        };
        const u64 x = dbl(), y = r.chance(0.25) ? x : dbl();
        const CallResult orig =
            ee.call(0x0029DC18, {Arg::integer(s64(x)), Arg::integer(s64(y))});
        ctx.sample();
        ctx.expect_eq(u64(s64(orig.v0_s32())), u64(s64(sdk::double_compare_regs(x, y))),
                      [&] { return "compare"; });
    }
}

} // namespace t4r::diff
