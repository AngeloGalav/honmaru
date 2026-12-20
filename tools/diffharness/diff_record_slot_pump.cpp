// Differential test for the record slot pump fn @ 0x222420 (t4r::fight::record_slot_pump),
// on the user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped
// without it). The collision word 0x356C08 (the 0.0f-vs-1.0f gate), the eight slot fn
// pointers 0x1CC9D30+0x38 (0 or the capture value, so the beql and the jalr both fire) and
// the counters 0x1CC9D30+0x30 (incl. 0xFFFFFFFF for the signed blez) are randomized so the
// call skip, the countdown and its no-decrement path all fire (facts:
// docs/specs/record_slot_pump.md). The slot callees (0x2225F8…, 0x2225B0, 0x221A08, 0x221A58)
// and 0x221700 run as original code in both runs, nested below the port's frame through the
// outside hook. The full RAM (stack included) is restored between the two runs.

#include "harness.h"
#include "state_run.h"

#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "fight/dispatch.h"
#include "fight/record_slot_pump.h"

namespace t4r::diff {
namespace {

constexpr u32 kCompareEnd = 0x1F00000;
Ee* s_ee = nullptr;

// The port's dispatcher hook: unported callees run as the originals, nested below the port's
// frame — the same addresses the original's jal/jalr reached.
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

DIFF_TEST(record_slot_pump, "fn_00222420 vs t4r::fight::record_slot_pump (randomized slots)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> orig(kCompareEnd), base(Ee::kRamSize);
    int skipped = 0;
    s_ee = &ctx.ee;
    fight::dispatch_set_sp(Ee::kStackTop); // the port's frame base = kStackTop − 0x30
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
        wr32(ram, 0x356C08, pick({0u, 1u, 2u})); // the collision-off word (== 1 → 0.0f)
        // Dirty the stored words so the three stores are observable (the capture already
        // holds the same fighter pointers).
        wr32(ram, 0x1CC9CB8, pick({0u, 0x7777u}));
        wr32(ram, 0x1CC9CC0, pick({0u, 0x7777u}));
        wr32(ram, 0x1CC9CC4, pick({0u, 0x7777u}));
        // The six 16-byte records 0x221700 walks: word 0 gates its call (0 → call) and
        // counts down when > 0.
        for (u32 i = 0; i < 6; i++) {
            wr32(ram, 0x1CC9CC8 + i * 0x10, pick({0u, 1u, 0xFFFFFFFFu}));
            wr16(ram, 0x1CC9CC8 + i * 0x10 + 4, u16(pick({0u, 3u})));
            wr32(ram, 0x1CC9CC8 + i * 0x10 + 8, pick({0u, 0x3F000000u}));
            wr32(ram, 0x1CC9CC8 + i * 0x10 + 0xC, pick({0u, 0x3F000000u}));
        }
        // Slot 8 (0x1CC9F30) stays empty in the capture: dirty its counter so a loop that
        // runs nine times is visible.
        wr32(ram, 0x1CC9F30 + 0x30, pick({0u, 1u, 2u}));
        u32 fns[8];
        for (u32 i = 0; i < 8; i++)
            fns[i] = rd32(ram, 0x1CC9D30 + i * 0x40 + 0x38);
        for (u32 i = 0; i < 8; i++) {
            // Keep the fn pointers inside the capture's live set (or 0): a random pointer
            // would trap the original, not test the port.
            wr32(ram, 0x1CC9D30 + i * 0x40 + 0x38,
                 pick({0u, fns[0], fns[1], fns[2], fns[3]}));
            wr32(ram, 0x1CC9D30 + i * 0x40 + 0x30,
                 pick({0u, 1u, 2u, 0x106u, 0xFFFFFFFFu})); // the signed countdown
        }
        const u32 args[2] = {rd32(ram, 0x2A9420), rd32(ram, 0x2A9424)}; // P0, P1 records
        std::memcpy(base.data(), ram.data(), Ee::kRamSize); // full, incl. the zeroed stack

        std::string what_orig;
        ee.call_stack.clear();
        try {
            ee.call(0x00222420, {Arg::integer(args[0]), Arg::integer(args[1])}, 100'000'000);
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
        const fight::Ret r = fight::dispatch(ram, 0x00222420, args, 2);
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
