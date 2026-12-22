// Differential test for the fighter animation state machine pump 0x253440
// (t4r::fight::fighter_state_pump, with its sampler 0x2538A0), on the user's own fight save
// state (T4R_FIGHT_STATE; game data, never committed; skipped without it). The fighter comes from
// the state (P0/P1); what the pump reads is randomized: the gates, the state words, the counters,
// the record's window bytes and flags (facts: docs/specs/fighter_state.md). The record pointer,
// the moveset id @0x328, the record's own id @rec+0x10 and the motion set @0xF08 stay as
// captured, so the motion sampling runs on real data. All callees are ported; the original runs
// them in the interpreter, the port calls the C++ ports directly. Iterations where the fuzzed
// state traps the original are skipped.

#include "harness.h"
#include "state_run.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "base/ee_float.h"
#include "fight/body_pose.h"
#include "fight/dispatch.h"
#include "fight/moveset.h"

namespace t4r::diff {
namespace {

constexpr u32 kCompareEnd = 0x1F00000;

void fuzz_fighter(Rng& r, std::span<u8> ram, u32 f) {
    auto pick = [&](std::initializer_list<u32> v) {
        return *(v.begin() + size_t(r.range(0, int(v.size()) - 1)));
    };
    auto fpick = [&] {
        return ee::from_host(pick({0x0u, 0x1u, 0x2u, 0x3u, 0x4u, 0x5u}) *
                             (r.chance(0.5) ? 10.f : 1.f));
    };
    // The gates (§2–§5, §8).
    wr8(ram, f + 0x173, u8(pick({0, 0, 1, 2})));
    wr8(ram, f + 0x178, u8(pick({0, 1, 2, 3, 3, 5})));
    wr8(ram, f + 0x17A, u8(pick({0, 1, 2, 5, 10, 30})));
    wr8(ram, f + 0x17B, u8(pick({0, 1, 2, 5, 10, 30})));
    wr8(ram, f + 0x17C, u8(pick({0, 1, 2, 5, 10, 30})));
    wr8(ram, f + 0x257, u8(pick({0, 0, 0, 1})));
    wr8(ram, f + 0x25F, u8(pick({0, 0, 1})));
    wr8(ram, f + 0x261, u8(pick({0, 0, 1})));
    wr8(ram, f + 0x330, u8(pick({0, 0, 1})));
    wr8(ram, f + 0x26E, u8(pick({0, 1})));
    wr16(ram, f + 0x94, u16(pick({0, 1, 5, 10, 15, 20, 30, 40, 60, u32(r.range(0, 63))})));
    wr16(ram, f + 0x96, u16(pick({0, 1, 5, 10, 20, 40})));
    wr16(ram, f + 0x14A, u16(pick({0, 1, 5, 0xFFFF, 0xFFFB})));
    wr16(ram, f + 0x14C, u16(pick({0, 1, 0xFFFF})));
    wr16(ram, f + 0x15A, u16(pick({0, 0, 1})));
    wr16(ram, f + 0x322, u16(pick({0, 1, 5, 10, 20, 30, 40, 60})));
    wr32(ram, f + 0x334, pick({0, 1, 2}));
    // Half the time, run on another move's record: the capture's current move is a stance with
    // zero root motion, which would make the §6 root rotation blind. moveset_record answers every
    // id (fallbacks included), so the record and its bank stay real.
    if (r.chance(0.5))
        wr32(ram, f + 0xC0, fight::moveset_record(ram, f, u32(r.range(0, 0x400))));
    // The state machine words (§6–§8).
    wr32(ram, f + 0xC4, pick({0, 0, rd32(ram, f + 0xC0), rd32(ram, f + 0xC4)}));
    wr32(ram, f + 0xE78, pick({rd32(ram, f + 0xC0), rd32(ram, f + 0xC0), rd32(ram, f + 0xE78), 0}));
    wr32(ram, f + 0xE74, pick({0, 1, 2, 3, 4, 0xFFFFFFFF}));
    const u32 e6c = pick({0, 1, 2, 5, 10, 20, 40});
    wr32(ram, f + 0xE6C, e6c);
    wr32(ram, f + 0xE70, pick({0, 0x1000, 5u << 12, 10u << 12, 20u << 12, e6c << 12}));
    wr32(ram, f + 0xE8C, pick({0, 1, 5, 10, e6c}));
    wr32(ram, f + 0xE90, pick({0, 0x1000, 5u << 12, 10u << 12, rd32(ram, f + 0xE70)}));
    wr32(ram, f + 0xE94, pick({0, 1, 5, 0xFFFFFFFF}));
    wr32(ram, f + 0xE98, pick({0, 0x1000, 0xFFFFF000, 5u << 12, 10u << 12, 0x20000,
                               rd32(ram, f + 0xE90)}));
    wr32(ram, f + 0xCC, pick({0, 0x1000, 0xFFFFF000, 0x800, 0xFFFFF800, 0x123456}));
    // The record's window bytes and flags (§2–§5, §8); the bank pointer and the record's own id
    // (@rec+0x10, read by the state-3 block) stay as captured.
    const u32 rec = rd32(ram, f + 0xC0);
    wr32(ram, rec + 0x28, pick({0, 1, 2, 3, 0x80000000, r.u32_()}));
    wr8(ram, rec + 0x30, u8(pick({0, 1, 5, 10, 20, 40})));
    wr8(ram, rec + 0x31, u8(pick({0, 1, 5, 10, 20, 40})));
    wr8(ram, rec + 0x1C, u8(pick({0, 1, 5, 10, 20, 40, 60})));
    // The root and its snapshot (§1, §6): plain copies and float subtractions.
    for (u32 off : {0x30u, 0x34u, 0x38u, 0xE60u, 0xE64u, 0xE68u})
        wr32(ram, f + off, fpick());
    // The keyframe_scale factors (0x182CC8): the sampled root at buf+0x10/0x18 is scaled by
    // f+0xDB4 + f+0x100 (elements 0/8/0x10/0x18) and f+0xDB8 (elements 4/0x14). The capture's
    // values zero the root, so the §6 root rotation would be blind without these.
    auto fpick2 = [&] {
        return r.chance(0.4) ? 0x3F800000u
                             : ee::from_host(float(r.range(-20, 20)) + r.uniform(0.f, 1.f));
    };
    wr32(ram, f + 0x100, fpick2());
    wr32(ram, f + 0xDB4, fpick2());
    wr32(ram, f + 0xDB8, fpick2());
    // The reset flag (§8) and the pause gates (flow_paused): mostly the live path.
    wr32(ram, 0x356088, pick({0, 0, 0, 0, 1, 20}));
    wr32(ram, 0x3580AC, 0);
    wr32(ram, 0x3580A0, 0);
}

} // namespace

DIFF_TEST(fighter_state_pump,
          "fn_00253440 vs t4r::fight::fighter_state_pump (randomized save-state fighters)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 1500);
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
        const u32 f = rd32(ram, 0x2A9420 + 4 * u32(ctx.rng.range(0, 1)));
        fuzz_fighter(ctx.rng, ram, f);
        std::memcpy(base.data(), ram.data(), kCompareEnd);
        const std::array<u32, 4> vf9 = ee.vf[9]; // the stale VU0 register euler_matrix reads
        std::string what_orig;
        try {
            ee.call(0x00253440, {Arg::ptr(f)}, 2'000'000'000);
        } catch (const std::exception& ex) {
            what_orig = ex.what();
        }
        if (!what_orig.empty()) { // the randomized state trapped the original: not a port failure
            ++skipped;
            continue;
        }
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), kCompareEnd);
        use_nested_outside(ee);
        for (u32 l = 0; l < 4; l++)
            fight::vu0_vf9()[l] = vf9[l];
        fight::dispatch(ram, 0x00253440, &f, 1, nullptr, 0);
        ctx.sample();
        u32 ndiff = 0;
        std::string first;
        for (u32 a = 0; a < kCompareEnd && ndiff < 8; a += 4) {
            const u32 o = rd32(ByteSpan(orig), a), m = rd32(ram, a);
            if (o == m)
                continue;
            if (!ndiff++)
                first = " first @" + hex32(a) + " orig " + hex32(o) + " ours " + hex32(m);
        }
        ctx.check(ndiff == 0, "iteration " + std::to_string(it) + " f=" + hex32(f) + first +
                                  " (" + std::to_string(ndiff) + " words)");
    }
    if (skipped)
        ctx.note(std::to_string(skipped) +
                 " iterations skipped (original trapped on fuzzed state)");
}

} // namespace t4r::diff
