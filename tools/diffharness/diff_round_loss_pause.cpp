// Differential test for the round-loss pause driver fn @ 0x1BC090 (t4r::fight::round_loss_pause),
// on the user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped
// without it). The gates (round_human_lost 0x357828, 0x35606C, the flow state 0x357830), the
// per-player gate words (0x356028/2C & 0xF0 for 0x1E8878, 0x357870/74 for 0x1DE450), the s16
// countdown 0x3578B4, u8@0x2A8BFE (the s1=3-vs-1<<s gate), the 0x2A8C0D/0E bytes and the
// written words (0x357D48, 0x3580A0) are randomized so the early returns, both 0x1DE450
// outcomes, both s2 paths and the movz gate all fire (facts: docs/specs/round_loss_pause.md).
// The unported helpers (0x1E8878, 0x1DE450, 0x1E4F68, 0x1E4EE8, 0x1E4D70) run as original code
// in both runs, nested below the port's frame through the outside hook. The full RAM (stack
// included) is restored between the two runs.

#include "harness.h"
#include "state_run.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "fight/dispatch.h"
#include "fight/round_loss_pause.h"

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

DIFF_TEST(round_loss_pause, "fn_001BC090 vs t4r::fight::round_loss_pause (randomized gates)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> orig(kCompareEnd), base(Ee::kRamSize);
    int skipped = 0;
    s_ee = &ctx.ee;
    fight::dispatch_set_sp(Ee::kStackTop); // the port's frame base = kStackTop − 0x70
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
        wr32(ram, 0x357828, pick({0u, 1u}));                    // round_human_lost
        wr32(ram, 0x35606C, pick({0u, 1u, 2u, 5u}));
        wr32(ram, 0x357830, pick({4u, 5u, 0x18u}));             // flow_state
        wr32(ram, 0x356028, pick({0u, 0xF0u, 0x8F0u}));         // 0x1E8878 gate, P1
        wr32(ram, 0x35602C, pick({0u, 0xF0u, 0x8F0u}));         // 0x1E8878 gate, P2
        wr32(ram, 0x357870, pick({0u, 1u}));                    // 0x1DE450 gate, P1
        wr32(ram, 0x357874, pick({0u, 1u}));                    // 0x1DE450 gate, P2
        wr16(ram, 0x3578B4, u16(pick({0u, 1u, 0x6Eu, 0x100u, 0xFFFFu}))); // the countdown (1 → s2 = 0)
        wr8(ram, 0x2A8BFE, u8(pick({0u, 1u})));                 // s1 = 3 vs 1 << s0
        wr8(ram, 0x36C2BC, u8(pick({0u, 1u})));  // 0x1E4EE8's extra-write gate (s2 == 0 path)
        // 0x1E2288(s0) = u8@(0x36C2B8+s0+0x33): the value 0x1E4F68 stores; the capture holds
        // 9/0xA there — the same constants 0x1E4EE8 writes — so dirty them to tell the pair apart.
        wr8(ram, 0x36C2EB, u8(pick({9u, 0x55u})));
        wr8(ram, 0x36C2EC, u8(pick({0x0Au, 0x55u})));
        wr8(ram, 0x2A8C0D, u8(pick({0u, 0x77u})));
        wr8(ram, 0x2A8C0E, u8(pick({0u, 0x77u})));
        wr32(ram, 0x357D48, pick({0u, 0x14u}));                 // the sub-mode request
        wr32(ram, 0x3580A0, pick({0u, 2u}));                    // the pause master word
        std::memcpy(base.data(), ram.data(), Ee::kRamSize); // full, incl. the zeroed stack

        std::string what_orig;
        ee.call_stack.clear();
        try {
            ee.call(0x001BC090, {}, 100'000'000);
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
        const fight::Ret r = fight::dispatch(ram, 0x001BC090, nullptr, 0);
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
