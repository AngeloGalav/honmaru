// Differential test for the replay progress pump fn @ 0x1A9ED0 (t4r::fight::replay_progress_pump),
// on the user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped
// without it). The two gate words (0x3580BC, 0x3580C0), the kind word (0x2A8BF8), the
// 0x270518 inputs (f32@0x1E346F8, u32@0x1E346FC) and the slot-107 state word the pokes read
// are randomized so the early returns, the kind-7 path and the progress/UI path all fire
// (facts: docs/specs/replay_progress_pump.md). The ported callees (0x26D640, 0x270518,
// 0x201A88) dispatch to their ports in the port run and run as original code in the original
// run; 0x1A9450 runs as original code in both. The full RAM (stack included) is restored
// between the two runs.

#include "harness.h"
#include "state_run.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "fight/dispatch.h"
#include "fight/replay_progress_pump.h"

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

DIFF_TEST(replay_progress_pump, "fn_001A9ED0 vs t4r::fight::replay_progress_pump (randomized gates)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> orig(kCompareEnd), base(Ee::kRamSize);
    int skipped = 0;
    s_ee = &ctx.ee;
    fight::dispatch_set_sp(Ee::kStackTop); // the port's frame base = kStackTop − 0x10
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
        wr32(ram, 0x3580BC, pick({0u, 1u, 0xFFu}));
        wr32(ram, 0x3580C0, pick({0u, 1u, 0xFFu}));
        wr32(ram, 0x2A8BF8, pick({0u, 7u, 8u, 16u, rd32(ram, 0x2A8BF8)}));
        wr32(ram, 0x1E346F8, pick({0u, 0x3F800000u, 0x41200000u, 0x449A5200u})); // 1.0 10.0 1234.0
        wr32(ram, 0x1E346FC, pick({0u, 1u, 16u, 100u, 0xFFFFFFFFu, 0x80000000u}));
        wr32(ram, 0x2C1148u + 0x54u * 107u + 0x1Cu, pick({0u, 3u})); // the poked slot's state
        wr32(ram, 0x3580D4, pick({0u, 1u, 5u, 0x10u})); // 0x1A9450's frame counter (blez gate)
        wr32(ram, 0x3580DC, pick({0u, 1u}));
        wr32(ram, 0x357C34, pick({0u, 0xDEADBEEFu}));
        std::memcpy(base.data(), ram.data(), Ee::kRamSize); // full, incl. the zeroed stack

        std::string what_orig;
        ee.call_stack.clear();
        try {
            ee.call(0x001A9ED0, {}, 100'000'000);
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
        const fight::Ret r = fight::dispatch(ram, 0x001A9ED0, nullptr, 0);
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
