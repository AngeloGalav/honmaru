// Differential test for the replay/record director fn @ 0x19C1B0 (t4r::fight::replay_director),
// on the user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped
// without it). The mode word, the exhausted flag, the playback state/countdown, the tail gates
// (0x3564B8, 0x2AC868, 0x356054 & 0x8F0, 0x357830), the tick, the kind word, the §2 getter
// globals (0x2AE618, 0x2AE620, 0x2AF1F8, 0x2AF140, 0x2AF228) and the fighter stream/0x4C/0x19D
// fields are randomized so the record counter, the replay frame loop (all five store paths),
// the playback state machine, the apply block and the tail state machine all fire
// (facts: docs/specs/replay_director.md). The still-unported callees run as original code in
// the interpreter through the outside hook, in both the original and the port run; the ported
// ones (flow_get_2ae618, flow_state, round_action, …) dispatch to their ports in the port run.
// The full RAM (stack included) is restored between the two runs.

#include "harness.h"
#include "state_run.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "fight/dispatch.h"
#include "fight/replay_director.h"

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

DIFF_TEST(replay_director, "fn_0019C1B0 vs t4r::fight::replay_director (randomized save-state gates)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> orig(kCompareEnd), base(Ee::kRamSize);
    int skipped = 0;
    s_ee = &ctx.ee;
    fight::dispatch_set_sp(Ee::kStackTop); // the port's frame base = kStackTop − 0xA0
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
        const u32 f0 = rd32(ram, 0x2A9420), f1 = rd32(ram, 0x2A9424);
        // §1: mode (biased to replay so the loop fires) and the exhausted flag.
        wr32(ram, 0x3577C8, pick({0u, 1u, 2u, 2u, 3u}));
        wr32(ram, 0x2AC860, pick({0u, 0u, 1u}));
        // §3/§4: the playback state machine.
        wr32(ram, 0x3577F0, pick({0u, 2u, 3u, 5u}));
        wr32(ram, 0x3577F4, pick({0u, 5u, 0xFFFFFFFFu}));
        // §5 tail gates.
        wr8(ram, 0x3564B8, u8(pick({0u, 1u})));
        wr32(ram, 0x2AC868, pick({0u, 1u, 5u}));
        wr32(ram, 0x356054, pick({0u, 0x8F0u, 0x10u, 0x800u}));
        wr32(ram, 0x357830, pick({0u, 1u, 2u, 0xBu, 0x17u, 0x1Au, 5u, 16u}));
        wr8(ram, 0x357890, u8(ctx.rng.range(0, 255)));
        wr8(ram, 0x357891, u8(ctx.rng.range(0, 255)));
        wr32(ram, 0x35601C, pick({0u, 2u, 3u, 0x1Eu, 0x1Fu, 100u, rd32(ram, 0x35601C)}));
        wr32(ram, 0x2A8BF8, pick({7u, 0u, 1u, 9u, rd32(ram, 0x2A8BF8)}));
        // §2 getter globals.
        wr32(ram, 0x2AE618, pick({0u, 1u, rd32(ram, 0x2AE618)}));
        wr32(ram, 0x2AE620, pick({0u, f0, f1, 0x1234u}));
        wr32(ram, 0x2AF1F8, pick({0u, 1u}));
        wr16(ram, 0x2AF228, u16(pick({0u, 2u})));
        wr32(ram, 0x2AF140, pick({0u, 1u}));
        // The apply chain's sb target and the AD730 fields/table (so its fighter writes bite).
        wr8(ram, 0x2A8BFC, u8(pick({0u, 1u, 0xFFu})));
        wr16(ram, 0x2AF5B4, u16(pick({0u, 0x3C3Cu})));
        wr16(ram, 0x2AF5B6, u16(pick({0u, 0x4D4Du})));
        wr16(ram, 0x2AF5B8, u16(pick({0u, 0x5E5Eu})));
        wr16(ram, 0x2AF5BA, u16(pick({0u, 0x6F6Fu})));
        // The fighter stream and the C4A0 gate fields.
        for (const u32 f : {f0, f1}) {
            wr32(ram, f + 0x4C, pick({0u, 1u}));
            wr8(ram, f + 0x19D, u8(pick({0u, 1u})));
            wr16(ram, f + 0x3E, u16(pick({0u, 1u, 2u})));
            wr16(ram, f + 0x40, u16(pick({0u, 0x1111u, rd16(ByteSpan(ram), f + 0x40)})));
            wr16(ram, f + 0x42, u16(pick({0u, 0x2222u, rd16(ByteSpan(ram), f + 0x42)})));
            const u32 s = rd32(ram, f + 0xD80);
            if (s && s + 0x10 < kCompareEnd) {
                wr32(ram, s + 0x4, pick({0u, 1u, rd32(ram, s + 0x4)}));
                wr32(ram, s + 0x8, pick({0u, 1u, 2u, rd32(ram, s + 0x8)}));
                const u32 fb = rd32(ram, s + 0xC), idx = rd32(ram, s + 0x4);
                if (ctx.rng.range(0, 2) == 0 && fb && fb < kCompareEnd &&
                    idx * 4u + 3u < kCompareEnd - fb)
                    wr32(ram, s + 0x0, rd8(ram, fb + idx * 4 + 2) + 0xFFFFFFFFu); // fires the advance
                else
                    wr32(ram, s + 0x0, pick({0u, 1u, rd32(ram, s + 0x0)}));
            }
        }
        std::memcpy(base.data(), ram.data(), Ee::kRamSize); // full, incl. the zeroed stack

        std::string what_orig;
        ee.call_stack.clear();
        try {
            ee.call(0x0019C1B0, {}, 100'000'000);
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
        const fight::Ret r = fight::dispatch(ram, 0x0019C1B0, nullptr, 0);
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
