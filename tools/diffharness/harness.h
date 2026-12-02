#pragma once

// Differential test registry and helpers. A test runs a function of the user's SLUS_203.28 in the interpreter
// and our reimplementation on the same generated inputs, and records mismatches and the maximum error.
// Adapted from GT3 Revisited's tools/diffharness (MIT, see THIRD-PARTY-NOTICES.md).
//
//   DIFF_TEST(example, "fn_0012AB30 vs t4r::math::example") {
//       for (int i = 0; i < ctx.iterations; ++i) {
//           s32 x = s32(ctx.rng.range(-1000, 1000));
//           ctx.ee.reset();
//           u64 orig = ctx.ee.call(0x0012AB30, {Arg::integer(x)}).v0.lo;
//           ctx.expect_eq(orig, u64(s64(example(x))), [&] { return "x=" + std::to_string(x); });
//       }
//   }
//
// Tests hold only addresses, argument layouts and input generators: never original code or data, and never
// expected values copied from the original (docs/REVERSE_ENGINEERING.md). SELF_TEST(...) registers an interpreter
// unit test that needs no disc: it runs hand-encoded instructions (asm.h) in an empty program.

#include "ee.h"
#include "program.h"

#include <cmath>
#include <functional>
#include <string>
#include <vector>

namespace t4r::diff {

// xorshift64* generator with helpers for typical inputs.
class Rng {
public:
    explicit Rng(u64 seed = 0x9E3779B97F4A7C15ull) : s_(seed ? seed : 1) {}
    u64 next() {
        s_ ^= s_ >> 12;
        s_ ^= s_ << 25;
        s_ ^= s_ >> 27;
        return s_ * 0x2545F4914F6CDD1Dull;
    }
    u32 u32_() { return u32(next() >> 32); }
    // Uniform integer in [lo, hi].
    s64 range(s64 lo, s64 hi) { return lo + s64(next() % u64(hi - lo + 1)); }
    float uniform(float lo, float hi) { return lo + (hi - lo) * float(next() >> 40) / float(1ull << 24); }
    bool chance(double p) { return double(next() >> 11) / double(1ull << 53) < p; }
    // Random printable label of length [lo, hi].
    std::string label(int lo, int hi);
    // Random bytes 1..255 (no NUL) of length [lo, hi].
    std::string bytes_no_nul(int lo, int hi);

private:
    u64 s_;
};

struct DiffStats {
    u64 samples = 0, mismatches = 0;
    double max_abs = 0, max_rel = 0;
    std::string worst; // inputs of the largest error
    std::vector<std::string> examples;
};

class DiffContext {
public:
    Ee& ee;
    const ProgramInfo* program = nullptr; // null for self tests
    Rng rng;
    int iterations = 1000;                // suggested sample count (scaled by --iters)
    bool verbose = false;
    DiffStats stats;
    std::vector<std::string> notes;

    DiffContext(Ee& e, u64 seed) : ee(e), rng(seed) {}

    // Exact comparison.
    void expect_eq(u64 orig, u64 ours, const std::function<std::string()>& inputs);
    // Floating comparison: passes when |orig - ours| <= abs_tol or relative error <= rel_tol.
    void expect_near(double orig, double ours, double abs_tol, double rel_tol, const std::function<std::string()>& inputs);
    // Self-test assertion (counts as one sample).
    void check(bool ok, const std::string& what);
    void note(std::string s) { notes.push_back(std::move(s)); }
    void sample() { ++stats.samples; }

private:
    void record(const std::string& line);
};

struct DiffTest {
    const char* name;
    const char* description;
    void (*fn)(DiffContext&);
    bool needs_disc;
};

std::vector<DiffTest>& registry();

struct DiffRegistrar {
    DiffRegistrar(const char* n, const char* d, void (*fn)(DiffContext&), bool disc) {
        registry().push_back({n, d, fn, disc});
    }
};

// The first 128 bits of a u128 as hex, for messages.
std::string hex128(const u128& v);
std::string hexf(u32 ps2_bits);

} // namespace t4r::diff

#define DIFF_TEST(id, desc)                                                                                            \
    static void diff_test_##id(::t4r::diff::DiffContext& ctx);                                                         \
    static ::t4r::diff::DiffRegistrar diff_reg_##id(#id, desc, diff_test_##id, true);                                  \
    static void diff_test_##id([[maybe_unused]] ::t4r::diff::DiffContext& ctx)

#define SELF_TEST(id, desc)                                                                                            \
    static void self_test_##id(::t4r::diff::DiffContext& ctx);                                                         \
    static ::t4r::diff::DiffRegistrar self_reg_##id("self." #id, desc, self_test_##id, false);                         \
    static void self_test_##id([[maybe_unused]] ::t4r::diff::DiffContext& ctx)
