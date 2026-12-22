// Differential test for the movement phase tail fn @ 0x220D00 (t4r::fight::status_flag_scan),
// on the user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped
// without it). The game mode 0x2A8BF8 (the extra-slot loop gate), the extra count 0x3560E0,
// the extra-slot pointers 0x2A9428/2C, the fighter record flag bytes (+0x255/256/25A/25B,
// +0x29A, +0x19B) and the flow_port_is_player inputs (replay flag 0x2AC868, s8@0x1B34D64,
// 0x2AF248) are randomized so the loop runs, both mask paths fire and the per-port gate
// flips (facts: docs/specs/status_flag_scan.md). Every callee is ported, so the ported run
// is pure C++ — no outside hook. The full RAM (stack included) is restored between runs.

#include "harness.h"
#include "state_run.h"

#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "fight/dispatch.h"
#include "fight/status_flag_scan.h"

namespace t4r::diff {
namespace {

constexpr u32 kCompareEnd = 0x1F00000;

} // namespace

DIFF_TEST(status_flag_scan, "fn_00220D00 vs t4r::fight::status_flag_scan (randomized gates)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> orig(kCompareEnd), base(Ee::kRamSize);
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

        auto pick = [&](std::initializer_list<u32> v) {
            return *(v.begin() + size_t(ctx.rng.range(0, int(v.size()) - 1)));
        };
        wr32(ram, 0x2A8BF8, pick({5u, 7u, 9u})); // the game mode (9 runs the extra loop)
        wr32(ram, 0x3560E0, pick({0u, 1u, 2u, 0xFFFFFFFFu})); // the extra-slot count (signed slt)
        wr32(ram, 0x2A9428, pick({rd32(ram, 0x2A9420), rd32(ram, 0x2A9424)}));
        wr32(ram, 0x2A942C, pick({rd32(ram, 0x2A9420), rd32(ram, 0x2A9424)}));
        wr32(ram, 0x2AC868, pick({0u, 1u})); // the replay flag
        wr8(ram, 0x1B34D64, u8(pick({0u, 1u, 2u})));
        wr32(ram, 0x2AF248, pick({0u, 10u}));
        wr32(ram, 0x357D84, pick({0u, 1u})); // pad_active port 0 (the flow_port_is_player gate)
        wr32(ram, 0x357D88, pick({0u, 1u})); // pad_active port 1
        // The record slots: record_kind_slot_set only writes while the slot's state word
        // (0x31A1E8 + 16·kind + 8) is < 4 — the capture holds ≥ 4 for some kinds, which hid
        // the extra records from the mutants. Dirty them so every recorded kind is visible.
        for (const u32 k : {4u, 5u, 6u, 8u, 9u, 0xBu, 0x10u, 0x11u, 0x12u, 0x13u, 0x14u,
                            0x15u, 0x16u, 0x17u, 0x19u})
            wr32(ram, 0x31A1E8 + 16 * k + 8, pick({0u, 2u, 5u}));
        // The flag bytes and the player marker of every record the scan can reach.
        for (const u32 f : {rd32(ram, 0x2A9420), rd32(ram, 0x2A9424)}) {
            if (f + 0x2A0 > Ee::kRamSize)
                continue;
            for (const u32 off : {0x255u, 0x256u, 0x25Au, 0x25Bu, 0x19Bu})
                wr8(ram, f + off, u8(pick({0u, 1u})));
            wr16(ram, f + 0x29A, u16(pick({0u, 5u, 0x14u, 0x15u, 0xFFFFu})));
        }
        std::memcpy(base.data(), ram.data(), Ee::kRamSize); // full, incl. the zeroed stack

        std::string what_orig;
        ee.call_stack.clear();
        try {
            ee.call(0x00220D00, {}, 100'000'000);
        } catch (const std::exception& ex) {
            what_orig = ex.what();
        }
        if (!what_orig.empty()) { // the randomized state trapped the original: not a port failure
            ++skipped;
            continue;
        }
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), Ee::kRamSize); // full restore
        const fight::Ret r = fight::dispatch(ram, 0x00220D00, nullptr, 0);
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
