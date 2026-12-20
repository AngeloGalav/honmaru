// Differential tests for the camera render record fn @ 0x18D3A0 (t4r::fight::camera_render_setup)
// and the camera projection setup fn @ 0x258DB0 (t4r::fight::camera_projection), on the user's own
// fight save state (T4R_FIGHT_STATE; game data, never committed; skipped without it). The four gp
// floats, the focal (block+0x70) and the block+0x7C/0x80 floats are randomized
// (facts: docs/specs/camera_render.md). The unported callee 0x258DB0 runs as original code in the
// interpreter through the outside hook in the camera_render test; the camera_projection test calls
// it directly (both its callees are ported).

#include "harness.h"
#include "state_run.h"

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "fight/camera_render.h"
#include "fight/dispatch.h"
#include "ps2float.h"

namespace t4r::diff {
namespace {

constexpr u32 kCompareEnd = 0x1F00000;
Ee* s_ee = nullptr;

u32 fb(float v) { return ps2f::from_host(v); }
float hf(u32 b) { return ps2f::to_host(b); }

void jitter(Rng& r, std::span<u8> ram, u32 a, float d) {
    float v = hf(rd32(ram, a));
    if (r.chance(0.7))
        v += r.uniform(-d, d);
    if (!(std::fabs(v) < 1e9f))
        v = r.uniform(-5000.0f, 5000.0f);
    wr32(ram, a, fb(v));
}

// The port's dispatcher hook: 0x258DB0 runs as the original, nested below the port's frame.
fight::Ret nested_outside(std::span<u8>, u32 addr, const u32* args, u32 n, const u32* fargs,
                          u32 nf, u32 sp) {
    std::vector<Arg> a;
    for (u32 i = 0; i < n; i++)
        a.push_back(Arg::integer(s64(s32(args[i]))));
    for (u32 i = 0; i < nf; i++)
        a.push_back(Arg::fbits(fargs[i]));
    const CallResult res = s_ee->call_nested(addr, a, sp);
    return fight::Ret{res.v0.lo, res.f0, false};
}

} // namespace

DIFF_TEST(camera_render, "fn_0018D3A0 vs t4r::fight::camera_render_setup (randomized save state)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> orig(kCompareEnd), base(kCompareEnd);
    int skipped = 0;
    s_ee = &ctx.ee;
    for (int it = 0; it < ctx.iterations; ++it) {
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        ee.clear_probes();
        ee.syscall_nop = true;
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        std::memset(ram.data() + kCompareEnd, 0, Ee::kRamSize - kCompareEnd);

        // The gp floats and the camera-block inputs the record and the 0x258DB0 call read.
        for (const u32 a : {0x355D94u, 0x355D98u, 0x355D9Cu})
            jitter(ctx.rng, ram, a, 0.01f);
        jitter(ctx.rng, ram, 0x355DA0, 500.0f);
        jitter(ctx.rng, ram, 0x1CC9690, 400.0f);  // +0x70 focal (0x216688's result)
        jitter(ctx.rng, ram, 0x1CC969C, 100.0f);  // +0x7C → f17
        jitter(ctx.rng, ram, 0x1CC96A0, 50000.0f); // +0x80 → f18
        // The record itself: the capture already holds the routine's own writes from the
        // previous frame, so garbage there makes every store observable.
        for (u32 o = 0; o <= 0x1C; o += 4)
            wr32(ram, 0x2DB530 + o, ctx.rng.range(0, 0xFFFFFFFF));
        std::memcpy(base.data(), ram.data(), kCompareEnd);

        std::string what_orig;
        ee.call_stack.clear();
        try {
            ee.call(0x0018D3A0, {}, 100'000'000);
        } catch (const std::exception& ex) { // the randomized state trapped the original
            what_orig = ex.what();
        }
        if (!what_orig.empty()) {
            ++skipped;
            continue;
        }
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), kCompareEnd);
        fight::dispatch_set_outside(nested_outside);
        const fight::Ret r = fight::dispatch(ram, 0x0018D3A0, nullptr, 0);
        fight::dispatch_set_outside(nullptr);
        ctx.check(!r.declined,
                  "iteration " + std::to_string(it) + ": the port declined a state the original ran");
        u32 ndiff = 0;
        std::string first;
        for (u32 a = 0; a < kCompareEnd && ndiff < 8; a += 4) {
            const u32 o = rd32(ByteSpan(orig), a), m = rd32(ram, a);
            if (o == m)
                continue;
            if (!ndiff++)
                first = " first @" + hex32(a) + " orig " + hex32(o) + " ours " + hex32(m);
        }
        ctx.check(ndiff == 0, "iteration " + std::to_string(it) + first + " (" +
                                  std::to_string(ndiff) + " words)");
        ctx.sample();
    }
    if (skipped)
        ctx.note(std::to_string(skipped) +
                 " iterations skipped (original trapped on fuzzed state)");
}

DIFF_TEST(camera_projection, "fn_00258DB0 vs t4r::fight::camera_projection (randomized save state)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> orig(kCompareEnd), base(kCompareEnd);
    int skipped = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        ee.clear_probes();
        ee.syscall_nop = true;
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        std::memset(ram.data() + kCompareEnd, 0, Ee::kRamSize - kCompareEnd);

        // The seven float arguments and the two gp floats, plus garbage in the four records so
        // every store is observable.
        jitter(ctx.rng, ram, 0x1CC9690, 400.0f);   // focal
        jitter(ctx.rng, ram, 0x1CC969C, 100.0f);   // near
        jitter(ctx.rng, ram, 0x1CC96A0, 50000.0f); // far
        jitter(ctx.rng, ram, 0x355D90, 0.5f);      // gp-0x6DE0 (1.01)
        jitter(ctx.rng, ram, 0x355DA0, 500.0f);    // gp-0x6DD0 (2185.7)
        if (ctx.rng.chance(0.1))
            wr32(ram, 0x1CC96A0, rd32(ram, 0x1CC969C)); // far == near: the divide-by-zero edge
        for (u32 a = 0x2DB4B0; a < 0x2DB650; a += 4)
            wr32(ram, a, ctx.rng.range(0, 0xFFFFFFFF));
        std::memcpy(base.data(), ram.data(), kCompareEnd);

        const u32 fl[7] = {rd32(ram, 0x1CC9690), 0x43A00000u,   0x43700000u, 0x44FF0000u,
                           rd32(ram, 0x355DA0),  rd32(ram, 0x1CC969C), rd32(ram, 0x1CC96A0)};
        std::string what_orig;
        ee.call_stack.clear();
        try {
            std::vector<Arg> a;
            for (u32 i = 0; i < 7; i++)
                a.push_back(Arg::fbits(fl[i]));
            ee.call(0x00258DB0, a, 100'000'000);
        } catch (const std::exception& ex) { // the randomized state trapped the original
            what_orig = ex.what();
        }
        if (!what_orig.empty()) {
            ++skipped;
            continue;
        }
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), kCompareEnd);
        const fight::Ret r = fight::dispatch(ram, 0x00258DB0, nullptr, 0, fl, 7);
        ctx.check(!r.declined,
                  "iteration " + std::to_string(it) + ": the port declined a state the original ran");
        u32 ndiff = 0;
        std::string first;
        for (u32 a = 0; a < kCompareEnd && ndiff < 8; a += 4) {
            const u32 o = rd32(ByteSpan(orig), a), m = rd32(ram, a);
            if (o == m)
                continue;
            if (!ndiff++)
                first = " first @" + hex32(a) + " orig " + hex32(o) + " ours " + hex32(m);
        }
        ctx.check(ndiff == 0, "iteration " + std::to_string(it) + first + " (" +
                                  std::to_string(ndiff) + " words)");
        ctx.sample();
    }
    if (skipped)
        ctx.note(std::to_string(skipped) +
                 " iterations skipped (original trapped on fuzzed state)");
}

} // namespace t4r::diff
