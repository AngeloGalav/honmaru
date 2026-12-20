// Differential test for the pause control driver fn @ 0x1A9100 (t4r::fight::pause_control),
// on the user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped
// without it). The pause control block (0x3580A0..0x3580E4), the demo byte u8@0x2A8BFC, the
// per-player pause-enable words (0x357D84/0x357D88), the pad bits (0x356028/0x35602C & 0x800),
// the per-state pause-allow table (0x30A288), the flow state (0x357830), the kind word
// (0x2A8BF8), 0x35606C, 0x2AF140 and the words the clears/edge stores touch (0x2AE638,
// 0x2AF5A8, 0x2AF260..0x2AF28C, 0x1CC9614/0x1CC961C, 0x2B61F4) are randomized so the pad/replay
// reason selection, the request cancel, the pause edge, the unpause edge and the sound gates
// all fire (facts: docs/specs/pause_control.md). The ported sound callees (0x222F80, 0x2248A0)
// dispatch to their ports in the port run and run as original code in the original run. The
// full RAM (stack included) is restored between the two runs.

#include "harness.h"
#include "state_run.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "fight/dispatch.h"
#include "fight/pause_control.h"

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

DIFF_TEST(pause_control, "fn_001A9100 vs t4r::fight::pause_control (randomized control block)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> orig(kCompareEnd), base(Ee::kRamSize);
    int skipped = 0;
    s_ee = &ctx.ee;
    fight::dispatch_set_sp(Ee::kStackTop); // the port's frame base = kStackTop − 0x90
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
        // The control block: reason, request bits, previous, sub-state words, the replay request.
        for (u32 off = 0; off <= 0x44; off += 4)
            wr32(ram, 0x3580A0 + off, pick({0u, 1u, 2u, 4u, 0xFFu, rd32(ram, 0x3580A0 + off)}));
        wr8(ram, 0x2A8BFC, u8(pick({0u, 1u})));
        wr32(ram, 0x357D84, pick({0u, 1u}));
        wr32(ram, 0x357D88, pick({0u, 1u}));
        wr32(ram, 0x356028, pick({0u, 0x800u, 0x1800u}));
        wr32(ram, 0x35602C, pick({0u, 0x800u, 0x1800u}));
        wr32(ram, 0x357830, pick({0u, 1u, 5u, 0xAu, 0x17u, 0x18u, 0x1Au, 0x1Cu, 16u}));
        for (u32 i = 0; i < 0x30; i++) // the pause-allow table
            wr32(ram, 0x30A288 + i * 4, pick({0u, 1u}));
        wr32(ram, 0x2A8BF8, pick({0u, 1u, 7u, 8u, 9u, 16u, rd32(ram, 0x2A8BF8)}));
        wr32(ram, 0x35606C, pick({0u, 1u}));
        wr32(ram, 0x2AF140, pick({0u, 1u}));
        wr32(ram, 0x356EFC, pick({0u, 1u})); // the sound_70 gate word
        // The words the clears and edge stores must visibly touch.
        wr32(ram, 0x2AE638, pick({0u, 0x5A5Au}));
        wr32(ram, 0x2AF5A8, pick({0u, 0x5A5Au}));
        for (u32 off = 0x260; off <= 0x28C; off += 4)
            wr32(ram, 0x2AF000 + off, pick({0u, 0x5A5Au}));
        wr32(ram, 0x1CC9614, pick({0u, 1u, 0x7777u}));
        wr32(ram, 0x1CC961C, pick({0u, 1u, 0x7777u}));
        wr32(ram, 0x2B61F4, pick({0u, 0x7777u}));
        std::memcpy(base.data(), ram.data(), Ee::kRamSize); // full, incl. the zeroed stack

        std::string what_orig;
        ee.call_stack.clear();
        try {
            ee.call(0x001A9100, {}, 100'000'000);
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
        const fight::Ret r = fight::dispatch(ram, 0x001A9100, nullptr, 0);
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
