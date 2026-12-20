// Differential test for the camera director fn @ 0x216928 (t4r::fight::camera_director), on the
// user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped without it).
// The demo mode word, the mode word, the shot gate 0x1CC9620, the pad-2 word, the collision-off
// word, the flow word and the tail gates (the camera flow table fields +0x270/+0x274) are
// randomized so the shot-selection cases, the pad-2 branch and the position overwrite all fire
// (facts: docs/specs/camera_director.md). The still-unported callees (0x216880 and everything it
// and the ported shot selector/record jal) run as original code in the interpreter through the
// outside hook, in both the original and the port run.
//
// The stack above kCompareEnd is zeroed at the start of every iteration and restored in full
// between the two runs, so both runs start from the identical guest stack. That is deliberate:
// the unported machine code below the director (fn_0021B4B8 above all) reads stale guest-stack
// slots as float inputs — slots the original's own callees filled with their prologue register
// saves — so the ports must reproduce those frame side effects byte for byte (the stale-stack
// contract, docs/specs/camera_shot_select.md §7). A partial restore would let the port run
// inherit the original run's dirty stack and hide a missing save.

#include "harness.h"
#include "state_run.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "fight/camera_director.h"
#include "fight/dispatch.h"
#include "fight/fighters.h"

namespace t4r::diff {
namespace {

constexpr u32 kCompareEnd = 0x1F00000;
Ee* s_ee = nullptr;

// The port's dispatcher hook: unported callees run as the originals, nested below the port's
// frame — the same addresses the original director's jal reached.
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

DIFF_TEST(camera_director, "fn_00216928 vs t4r::fight::camera_director (randomized save-state gates)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> orig(kCompareEnd), base(Ee::kRamSize);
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

        auto pick = [&](std::initializer_list<u32> v) {
            return *(v.begin() + size_t(ctx.rng.range(0, int(v.size()) - 1)));
        };
        const u32 a0 = rd32(ram, 0x2A9420), a1 = rd32(ram, 0x2A9424);
        // The shot-selection gates (§1.1, §2) and the tail gates (§3). The demo word's negative
        // value exercises the s3 < 0 path (tail only, no trap).
        wr32(ram, 0x2A8BF8, pick({0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u, 20u,
                                  0x80000000u}));
        wr32(ram, 0x357D38, pick({6u, 4u, 0u, rd32(ram, 0x357D38)}));
        wr32(ram, 0x1CC9620, pick({0u, 1u, 2u, 3u, 5u}));
        wr32(ram, 0x357D8C, pick({0u, 1u}));
        wr32(ram, 0x356C08, pick({0u, 1u, 2u, 3u}));
        // The flow word F: it gates the tail (F ∈ {12..15} blocks the write) and the 0x21DDA8
        // quad adjuster's getters (0x21D2B8/0x21D118) jump-table on it — only a non-sentinel
        // result makes the tail overwrite observable.
        wr32(ram, 0x357D5C, pick({0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u, 12u, 13u,
                                  14u, 15u, 16u, 17u, rd32(ram, 0x357D5C)}));
        wr32(ram, 0x2CA7B0, pick({0u, 6u, 7u, 8u, 9u, 10u, 11u, rd32(ram, 0x2CA7B0)}));
        wr32(ram, 0x2CA7B4, pick({0u, 1u, 7u, rd32(ram, 0x2CA7B4)}));
        std::memcpy(base.data(), ram.data(), Ee::kRamSize); // full, incl. the zeroed stack

        std::string what_orig;
        ee.call_stack.clear();
        try {
            ee.call(0x00216928, {Arg::integer(s64(s32(a0))), Arg::integer(s64(s32(a1)))},
                    100'000'000);
        } catch (const std::exception& ex) {
            what_orig = ex.what();
        }
        if (!what_orig.empty()) { // the randomized state trapped the original: not a port failure
            ++skipped;
            continue;
        }
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), Ee::kRamSize); // full restore — see the header note
        const u32 args[2] = {a0, a1};
        fight::dispatch_set_outside(nested_outside);
        const fight::Ret r = fight::dispatch(ram, 0x00216928, args, 2);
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
