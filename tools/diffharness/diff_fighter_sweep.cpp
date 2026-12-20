// Differential test for the fighter sweep driver fn @ 0x1AEC50 (t4r::fight::fighter_sweep),
// on the user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped
// without it). The extra-fighter count u32@0x3560E0 ∈ {0,1,2} and the array base
// u32@0x2A9428 ∈ {P0, P1} are fuzzed so the extra-fighter loop runs on real fighter structs
// (the captures all have count 0; the fighters sit 0xF20 apart) — facts:
// docs/specs/fighter_sweep.md. 0x1AE5F8 is not ported: it runs as original code in both runs,
// nested below the port's frame through the outside hook. The full RAM (stack included) is
// restored between the two runs.

#include "harness.h"
#include "state_run.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "fight/dispatch.h"
#include "fight/fighter_sweep.h"

namespace t4r::diff {
namespace {

constexpr u32 kCompareEnd = 0x1F00000;
Ee* s_ee = nullptr;

// The port's dispatcher hook: unported callees run as the originals, nested below the port's
// frame — the same addresses the original's jal reached.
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

DIFF_TEST(fighter_sweep, "fn_001AEC50 vs t4r::fight::fighter_sweep (randomized count/base)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> orig(kCompareEnd), base(Ee::kRamSize);
    int skipped = 0;
    s_ee = &ctx.ee;
    fight::dispatch_set_sp(Ee::kStackTop); // the port's frame base = kStackTop − 0x50
    for (int it = 0; it < ctx.iterations; ++it) {
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        ee.clear_probes();
        ee.syscall_nop = true;
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        std::memset(ram.data() + kCompareEnd, 0, Ee::kRamSize - kCompareEnd);

        auto pick = [&](std::initializer_list<u32> v) {
            return *(v.begin() + size_t(ctx.rng.range(0, int(v.size()) - 1)));
        };
        wr32(ram, 0x3560E0, pick({0u, 1u, 2u}));
        wr32(ram, 0x2A9428, pick({rd32(ram, 0x2A9420), rd32(ram, 0x2A9424)}));
        // 0x1AE5F8 skips its body when fighter+0x4C != 0; zero it so the P0/P1 calls run it.
        for (const u32 f : {rd32(ram, 0x2A9420), rd32(ram, 0x2A9424)})
            if (f + 0x50 <= Ee::kRamSize)
                wr32(ram, f + 0x4C, pick({0u, rd32(ram, f + 0x4C)}));
        // The case bodies copy floats into f+0x4C0..; dirty them so the copies are visible.
        for (const u32 f : {rd32(ram, 0x2A9420), rd32(ram, 0x2A9424)})
            for (u32 off = 0x4C0; off <= 0x4D4; off += 4)
                wr32(ram, f + off, pick({rd32(ram, f + off), 0x5A5A5A5Au}));
        std::memcpy(base.data(), ram.data(), Ee::kRamSize); // full, incl. the zeroed stack

        std::string what_orig;
        ee.call_stack.clear();
        try {
            ee.call(0x001AEC50, {}, 100'000'000);
        } catch (const std::exception& ex) {
            what_orig = ex.what();
        }
        if (!what_orig.empty()) { // the randomized state trapped the original: not a port failure
            ++skipped;
            continue;
        }
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), Ee::kRamSize); // full restore
        fight::dispatch_set_outside(nested_outside);
        const fight::Ret r = fight::dispatch(ram, 0x001AEC50, nullptr, 0);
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

} // namespace t4r::diff
