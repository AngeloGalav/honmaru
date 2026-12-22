// Differential test for the camera shot record fn @ 0x21E678 (t4r::fight::camera_shot_record),
// on the user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped
// without it). The pad-2 word, the flow state, the camera mode word (tbl + 0), the table
// mode/selector (+0x270/+0x274) and the three sub-record gate words are randomized so the
// early return, the 0xC record, the tail with its three 0x2187B0 calls and each +0x1C skip,
// the mode switch and the final tbl + 4 clear all fire (facts: docs/specs/camera_shot_record.md).
// The five unported callees (0x21C6C8, 0x21BD78, 0x21BFF8, 0x2187B0, 0x21F050) run as original
// code in the interpreter through the outside hook, in both the original and the port run.
// Two emulations make the nested runs agree: the hook entry zeroes every caller-saved register
// (the original's jal inherited the 0x21E678 state, which is all-zero below v0/v1/a0-a2), and
// the RAM above kCompareEnd (the stack — some callees read uninitialized locals) is snapshotted
// before the original run and restored before the port run.

#include "harness.h"
#include "state_run.h"

#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "fight/dispatch.h"

namespace t4r::diff {
namespace {

constexpr u32 kCompareEnd = 0x1F00000;
constexpr u32 kTbl = 0x2CA540;
Ee* s_ee = nullptr;

// The port's dispatcher hook: unported callees run as the originals, nested below the port's
// frame — the same addresses the original's jal reached.
fight::Ret nested_outside(std::span<u8>, u32 addr, const u32* args, u32 n, const u32* fargs,
                          u32 nf, u32 sp) {
    // The original's jal inherited the 0x21E678 register state: after ee.reset() only
    // v0/v1/a0-a2 are set, so every other caller-saved register is 0. Reproduce that.
    for (int i = 0; i < 32; i++)
        if (i != 28 && i != 29 && i != 31)
            s_ee->gpr[i] = {};
    for (int i = 0; i < 32; i++)
        s_ee->fpr[i] = 0;
    std::vector<Arg> a;
    for (u32 i = 0; i < n; i++)
        a.push_back(Arg::integer(s64(s32(args[i]))));
    for (u32 i = 0; i < nf; i++)
        a.push_back(Arg::fbits(fargs[i]));
    const CallResult res = s_ee->call_nested(addr, a, sp);
    return fight::Ret{res.v0.lo, res.f0, false};
}

} // namespace

DIFF_TEST(camera_shot_record,
          "fn_0021E678 vs t4r::fight::camera_shot_record (randomized save-state gates)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> orig(kCompareEnd), base(kCompareEnd), stack_base(Ee::kRamSize - kCompareEnd);
    int skipped = 0, tail_runs = 0, switch_runs = 0;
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
        const u32 a = rd32(ram, 0x2A9420), b = rd32(ram, 0x2A9424);
        wr32(ram, 0x357D8C, pick({1u, 1u, 1u, 0u})); // pad 2 active ~75%
        wr32(ram, 0x357830, pick({8u, 0xCu, 0x15u, 4u, rd32(ram, 0x357830)}));
        const u32 mode = pick({0u, 1u, 2u, 3u, rd32(ram, kTbl)});
        wr32(ram, kTbl, mode);
        // Types 8 and 9 play a camera motion: without one both sides read what the stack holds.
        const u32 bank = rd32(ram, a + 0xEE4);
        const bool motions = bank != 0 && rd16(ram, bank + 2) > 3;
        const u32 v1 = pick({0u, 6u, 7u, motions ? 8u : 0u, motions ? 9u : 0u, 0xAu, 0xCu, rd32(ram, kTbl + 0x270)});
        wr32(ram, kTbl + 0x270, v1);
        wr32(ram, kTbl + 0x274, pick({0u, 1u, 2u, 3u, rd32(ram, kTbl + 0x274)}));
        if (v1 == 8 || v1 == 9)
            wr32(ram, kTbl + 0x270 + 0x14, bank);
        for (const u32 o : {0xB0u, 0x190u}) // sub-record words: 0x2187B0's jump index (0/1 are no-ops)
            wr32(ram, kTbl + o, pick({0u, 1u, 2u, 10u, 11u, rd32(ram, kTbl + o)}));
        for (const u32 o : {0xCCu, 0x1ACu, 0x28Cu}) // the 0x21F050 skip gates: only != 0 matters
            wr32(ram, kTbl + o, pick({0u, 1u, rd32(ram, kTbl + o)}));
        wr32(ram, kTbl + 4, ctx.rng.next()); // so the == 8 clear is observable
        const bool tail = mode == 0 || v1 == 6 || v1 == 8 || v1 == 9 || v1 == 0xA || v1 == 0xC ||
                          (v1 == 7 && rd32(ram, kTbl + 0x274) >= 3);
        if (rd32(ram, 0x357D8C) != 0) {
            if (tail)
                tail_runs++;
            else
                switch_runs++;
        }
        std::memcpy(base.data(), ram.data(), kCompareEnd);
        std::memcpy(stack_base.data(), ram.data() + kCompareEnd, Ee::kRamSize - kCompareEnd);

        std::string what_orig;
        ee.call_stack.clear();
        try {
            ee.call(0x0021E678, {Arg::ptr(kTbl), Arg::ptr(a), Arg::ptr(b)}, 100'000'000);
        } catch (const std::exception& ex) { // the randomized state trapped the original
            what_orig = ex.what();
        }
        if (!what_orig.empty()) {
            ++skipped;
            continue;
        }
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), kCompareEnd);
        std::memcpy(ram.data() + kCompareEnd, stack_base.data(), Ee::kRamSize - kCompareEnd);
        const u32 args[3] = {kTbl, a, b};
        fight::dispatch_set_outside(nested_outside);
        fight::dispatch_set_sp(Ee::kStackTop - 0x90); // the nested frames of the original
        const fight::Ret r = fight::dispatch(ram, 0x0021E678, args, 3);
        fight::dispatch_set_outside(nullptr);
        ctx.check(!r.declined,
                  "iteration " + std::to_string(it) + ": the port declined a state the original ran");
        u32 ndiff = 0;
        std::string first;
        for (u32 a2 = 0; a2 < kCompareEnd && ndiff < 8; a2 += 4) {
            const u32 o = rd32(ByteSpan(orig), a2), m = rd32(ram, a2);
            if (o == m)
                continue;
            if (!ndiff++)
                first = " first @" + hex32(a2) + " orig " + hex32(o) + " ours " + hex32(m);
        }
        ctx.check(ndiff == 0, "iteration " + std::to_string(it) + first + " (" +
                                  std::to_string(ndiff) + " words)");
        ctx.sample();
    }
    if (skipped)
        ctx.note(std::to_string(skipped) +
                 " iterations skipped (original trapped on fuzzed state)");
    ctx.note(std::to_string(tail_runs) + " tail, " + std::to_string(switch_runs) + " switch");
}

} // namespace t4r::diff
