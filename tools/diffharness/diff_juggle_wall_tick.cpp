// Differential test for the juggle-wall per-frame processor fn @ 0x242040
// (t4r::fight::juggle_wall_tick), on the user's own fight save state (T4R_FIGHT_STATE; game
// data, never committed; skipped without it). The counters (0x357AB4/AB8/ABC), the phase float
// (0x35735C), the flow words (0x357784, 0x357D5C, 0x356C18, 0x35734C, the 0x357350/54 reset
// flags, the demo mask 0x3579E0), the near-floor/ceiling words (0x1CE6D60..0x1CE6D9C), the gate
// arrays (0x2D35B0/C0/C8/E0/F8/610), the record-entry fields (+0x20/24/28/60/64 of both blocks),
// the u16 slots (0x357AC0), the per-bone timers (0x1CDF680), the per-side object blocks
// (0x1CE6DA0), the fighter fields (+0x20/3C/94/14C, the move record +0x28/2C/30/31) and the
// skeleton bone quads are randomized so every gate, arm, lerp clamp, timer branch and record
// path fires (facts: docs/specs/juggle_wall_tick.md). The unported callees (0x23C178, 0x226D98,
// 0x2407E0 and the armed entry handlers) run as original code in both runs, nested below the
// port's frame through the outside hook. The full RAM (stack included) is restored between the
// two runs.

#include "harness.h"
#include "state_run.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "fight/dispatch.h"
#include "fight/juggle_wall_tick.h"

namespace t4r::diff {
namespace {

constexpr u32 kCompareEnd = 0x1F00000;
Ee* s_ee = nullptr;

// The original keeps live callee-saved registers across its jal to unported code ($fp = the
// side's object block, the reset ticks' loop residues in $s5, …) and the record builder
// 0x23BA70 saves those registers into the records it builds. To replay them on the port's
// nested calls, the test captures s0-s7/fp/f20-f31 at every hook-boundary jal in the
// original run and pops them, in call order, in nested_outside.
constexpr u32 kSnapSites[] = {0x2425BC, 0x242618, 0x242B18, 0x242FF0, 0x24303C, 0x243234,
                              0x24334C, 0x243714};
struct Snap {
    u64 g[9];  // s0..s7, fp
    u32 f[12]; // f20..f31
};
std::vector<Snap> s_snaps;
size_t s_pos = 0;
bool s_rec = false;

// The port's dispatcher hook: unported callees run as the originals, nested below the port's
// frame — the same addresses the original's jal reached.
fight::Ret nested_outside(std::span<u8>, u32 addr, const u32* args, u32 n, const u32* fargs,
                          u32 nf, u32 sp) {
    if (s_pos < s_snaps.size()) {
        const Snap& sn = s_snaps[s_pos++];
        for (int k = 0; k < 8; k++)
            s_ee->gpr[16 + k].lo = sn.g[k];
        s_ee->gpr[30].lo = sn.g[8];
        for (int k = 0; k < 12; k++)
            s_ee->fpr[20 + k] = sn.f[k];
    }
    std::vector<Arg> a;
    for (u32 i = 0; i < n; i++)
        a.push_back(Arg::integer(s64(s32(args[i]))));
    for (u32 i = 0; i < nf; i++)
        a.push_back(Arg::fbits(fargs[i]));
    const CallResult res = s_ee->call_nested(addr, a, sp);
    return fight::Ret{res.v0.lo, res.f0, false};
}

} // namespace

DIFF_TEST(juggle_wall_tick, "fn_00242040 vs t4r::fight::juggle_wall_tick (randomized walls)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 900);
    std::vector<u8> orig(kCompareEnd), base(Ee::kRamSize);
    int skipped = 0;
    s_ee = &ctx.ee;
    fight::dispatch_set_sp(Ee::kStackTop); // the port's frame base = kStackTop - 0x160
    for (int it = 0; it < ctx.iterations; ++it) {
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        ee.clear_probes();
        ee.syscall_nop = true;
        for (u32 at : {0x242040u, 0x23BA70u}) { // bytes nobody writes read as zero, as in mode4_frames
            const u32 frame = at == 0x242040 ? 0x160 : u32(-s32(s16(rd32(state, at))));
            ee.probe(at, [frame](Ee& e) { std::memset(e.host_ptr(e.g32(29) - frame, frame), 0, frame); });
        }
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        std::memset(ram.data() + kCompareEnd, 0, Ee::kRamSize - kCompareEnd);

        auto pick = [&](std::initializer_list<u32> v) {
            return *(v.begin() + size_t(ctx.rng.range(0, int(v.size()) - 1)));
        };
        auto fb = [](float f) {
            u32 b;
            std::memcpy(&b, &f, sizeof b);
            return b;
        };
        auto fpick = [&](std::initializer_list<float> v) {
            return fb(*(v.begin() + size_t(ctx.rng.range(0, int(v.size()) - 1))));
        };

        // T4R_JWT_NOFUZZ=1 runs the tick once per capture on the raw captured state —
        // handy for reproducing fight_frame_spine divergences.
        const bool nofuzz = std::getenv("T4R_JWT_NOFUZZ") != nullptr;
        if (!nofuzz) {
        // The routine reads the fighters' skeleton/move-record pointers directly. In the menu
        // captures those chains are null or float garbage (the original would trap on them),
        // so skip such states instead of fuzzing into invalid memory.
        {
            auto in_ram = [](u32 a) { return a >= 0x1000u && a + 0x1A00u < Ee::kRamSize; };
            bool sane = true;
            for (u32 i = 0; i < 2 && sane; i++) {
                const u32 f = rd32(ram, 0x2A9420 + i * 4);
                if (!in_ram(f)) {
                    sane = false;
                    break;
                }
                const u32 mrec = rd32(ram, f + 0xC0);
                const u32 sk = rd32(ram, f + 0xF08);
                if (!in_ram(mrec) || !in_ram(sk)) {
                    sane = false;
                    break;
                }
                if (!in_ram(rd32(ram, sk + 0x18C)))
                    sane = false;
            }
            if (!sane) {
                ++skipped;
                continue;
            }
        }

        // Counters and flow words.
        wr32(ram, 0x357AB4, pick({0u, 9u, 10u, 14u, 0x7FFFFFFEu, 0xFFFFFFFFu}));
        wr32(ram, 0x357AB8, pick({0u, 1u, 0xFFFFFFFFu, 0x7FFFFFFFu})); // the -1 is the prologue's
        wr32(ram, 0x357ABC, pick({0u, 1u, 0xFFFFFFFFu}));
        wr32(ram, 0x35735C, pick({0x00000000u, 0x3F7FFFFFu, 0x3F800000u, 0x40000000u, 0x7FC00000u}));
        wr32(ram, 0x357784, pick({0u, 1u}));
        wr32(ram, 0x3579A8, pick({0u, 7u, 1u}));
        wr32(ram, 0x357D5C, pick({0u, 2u, 3u, 5u, 8u, 21u}));
        wr32(ram, 0x356C18, pick({0u, 1u}));
        wr32(ram, 0x35734C, pick({0u, 20u, 21u, 145u}));
        wr32(ram, 0x357350, pick({0u, 1u})); // the C50 reset-tick flag
        wr32(ram, 0x357354, pick({0u, 1u})); // the 630 reset-tick flag
        wr32(ram, 0x3579E0, pick({0x07604AF8u, 0u, 0xFFFFFFFFu, 0x40u, 0x80u})); // demo bits 6/7
        for (u32 k = 0; k < 8; k++) // the u16 rand accumulators
            wr16(ram, 0x357AC0 + k * 2, u16(pick({0u, 5u, 0x7FFFu, 0x8000u, 0xFFFFu})));

        // Near-floor/ceiling words, both sides.
        for (u32 side = 0; side < 2; side++) {
            wr32(ram, 0x1CE6D60 + 16 * side, pick({0u, 1u, 2u, 3u, 0x40u, 0x10u}));
            wr32(ram, 0x1CE6D68 + 16 * side, pick({0u, 1u, 2u, 4u, 8u}));
            wr32(ram, 0x1CE6D80 + 16 * side, pick({0u, 1u, 2u, 3u, 0x40u, 0x10u}));
            wr32(ram, 0x1CE6D88 + 16 * side, pick({0u, 1u, 2u, 4u, 8u}));
            wr32(ram, 0x1CE6D8C + 16 * side, pick({0u, 1u, 2u, 4u, 8u}));
        }

        // Gate arrays: B0[0..6] bit masks (B0[6] aliases C8[0]), the bone-index arrays.
        for (u32 k = 0; k < 7; k++)
            wr32(ram, 0x2D35B0 + k * 4, pick({0u, 1u, 2u, 4u, 8u, 0x10u, 0x40u}));
        wr32(ram, 0x2D35C8, pick({0u, 1u, 2u, 3u, 4u})); // C8[0] = B0[6]
        for (u32 k = 1; k < 6; k++)
            wr32(ram, 0x2D35C8 + k * 4, pick({0u, 1u, 2u, 3u, 4u, 6u}));
        for (u32 k = 0; k < 6; k++) {
            wr32(ram, 0x2D35E0 + k * 4, pick({16u, 20u, 8u, 12u, 0u, 3u}));
            wr32(ram, 0x2D35F8 + k * 4, pick({23u, 25u, 8u, 12u, 0u, 3u}));
            wr32(ram, 0x2D3610 + k * 4, pick({15u, 19u, 7u, 11u, 0u, 3u}));
        }

        // Record entries of both blocks, both sides. C50 +0x20 stays 0 so the reset ticks only
        // call handlers the run itself armed; 630 entries arm with a valid +0x30/+0x34 so the
        // state loop's busy/record path and the reset-tick dispatch both run on random entries.
        for (u32 base : {0x2D3630u, 0x2D3C50u})
            for (u32 side = 0; side < 2; side++)
                for (u32 b = 0; b < 7; b++) {
                    const u32 e = base + side * 0x310 + b * 0x70;
                    u32 busy = base == 0x2D3630u ? pick({0u, 0u, 1u}) : 0u;
                    // The handler arg must be a real bone pointer: on menu captures the
                    // fighter chain is garbage, so verify each link and stay idle if not.
                    u32 arg = 0;
                    if (busy != 0) {
                        auto in_ram = [](u32 a) { return a >= 0x1000u && a + 8u < Ee::kRamSize; };
                        const u32 f = rd32(ram, 0x2A9420 + side * 4);
                        const u32 p1 = in_ram(f + 0xF08) ? rd32(ram, f + 0xF08) : 0u;
                        const u32 p2 = in_ram(p1 + 0x18C) ? rd32(ram, p1 + 0x18C) : 0u;
                        arg = in_ram(p2 + 0x70) ? p2 + 0x70 : 0u;
                        if (arg == 0)
                            busy = 0;
                    }
                    wr16(ram, e + 0x20, u16(busy));
                    wr8(ram, e + 0x21, u8(pick({0u, 1u})));
                    wr8(ram, e + 0x22, u8(pick({0u, 1u})));
                    wr32(ram, e + 0x24, pick({0u, 1u, 5u}));
                    wr32(ram, e + 0x28, pick({0u, 1u, 3u, 0xFFFFFFFFu}));
                    wr32(ram, e + 0x60, pick({0u, 3u, 6u, 7u, 0xFFFFFFFFu, 0xFFFFFFFAu}));
                    wr32(ram, e + 0x64, pick({0u, 1u, 0xFFFFFFFFu, 3u}));
                    if (busy != 0) {
                        wr32(ram, e + 0x30, pick({0x241640u, 0x241938u}));
                        wr32(ram, e + 0x34, arg);
                    }
                }

        // Per-side object blocks: floor/ceiling heights and the bone records.
        for (u32 side = 0; side < 2; side++) {
            const u32 fp = 0x1CE6DA0 + 0x54 * side;
            wr32(ram, fp + 4, fpick({4361.52f, 4400.0f, 0.0f, -1.0f}));
            wr32(ram, fp + 8, fpick({4361.52f, 4400.0f, 4391.5f, 30.5f}));
            for (u32 b = 0; b < 7; b++) {
                wr32(ram, fp + 0xC * b + 4, fpick({4361.52f, 4300.0f, 0.0f, 100.0f}));
                wr32(ram, fp + 0xC * b + 8, fpick({4361.52f, 4400.0f, 4391.5f, 30.5f, -5.0f}));
            }
        }

        // Fighters, move records and skeleton bone quads.
        for (u32 i = 0; i < 2; i++) {
            const u32 f = rd32(ram, 0x2A9420 + i * 4);
            const u32 v94 = pick({0u, 47u, 57u, 300u});
            wr32(ram, f + 0x20, fpick({0.0f, 2.0f, -2.0f, 3.1f}));
            wr16(ram, f + 0x3C, u16(pick({0u, 1u, 2u})));
            wr16(ram, f + 0x94, u16(v94));
            wr16(ram, f + 0x14C, u16(pick({0u, 1u})));
            wr8(ram, f + 0x261, u8(pick({0u, 1u}))); // the ceiling arm2 gates
            wr8(ram, f + 0x17D, u8(pick({0u, 1u})));
            const u32 mrec = rd32(ram, f + 0xC0);
            wr32(ram, mrec + 0x28, pick({0u, 0x20u, 0xB0000000u}));
            const u32 c = pick({0x73u, 0u});
            wr8(ram, mrec + 0x2C, u8(c));
            if (c == 0x73) { // make the tail's +0x30 == s16@+0x94 check fire, with a small n
                wr8(ram, mrec + 0x30, u8(v94 & 0xFF));
                wr8(ram, mrec + 0x31, u8((v94 & 0xFF) + pick({0u, 1u, 2u})));
            }
            const u32 s7 = rd32(ram, rd32(ram, f + 0xF08) + 0x18C);
            for (u32 b = 0; b < 26; b++) {
                wr32(ram, s7 + b * 0x90 + 0x70, fpick({0.0f, 100.0f, -50.0f, 4361.5f}));
                wr32(ram, s7 + b * 0x90 + 0x74, fpick({0.0f, 10.0f, 5000.0f, -3.0f}));
                wr32(ram, s7 + b * 0x90 + 0x78, fpick({0.0f, 100.0f, -50.0f}));
                wr32(ram, s7 + b * 0x90 + 0x7C, fpick({0.0f, 100.0f, -50.0f}));
            }
        }

        // The per-bone distance timers.
        for (u32 i = 0; i < 2; i++)
            for (u32 s4 = 0; s4 < 6; s4++)
                wr32(ram, 0x1CDF680 + s4 * 4 + i * 0x1C,
                     pick({0x00000000u, fb(-1.0f), fb(-4.9f), fb(6000.0f), fb(7000.0f),
                           fb(10000.0f), 0x7FC00000u}));
        } // !nofuzz

        std::memcpy(base.data(), ram.data(), Ee::kRamSize); // full, incl. the zeroed stack

        std::string what_orig;
        ee.call_stack.clear();
        s_snaps.clear();
        s_pos = 0;
        s_rec = true;
        for (u32 a : kSnapSites)
            ee.probe(a, [](Ee& e) {
                if (!s_rec)
                    return;
                Snap sn;
                for (int k = 0; k < 8; k++)
                    sn.g[k] = e.gpr[16 + k].lo;
                sn.g[8] = e.gpr[30].lo;
                for (int k = 0; k < 12; k++)
                    sn.f[k] = e.fpr[20 + k];
                s_snaps.push_back(sn);
            });
        try {
            ee.call(0x00242040, {}, 100'000'000);
        } catch (const std::exception& ex) {
            what_orig = ex.what();
        }
        s_rec = false;
        s_pos = 0;
        if (!what_orig.empty()) { // the randomized state trapped the original: not a port failure
            ++skipped;
            continue;
        }
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), Ee::kRamSize); // full restore
        fight::dispatch_set_outside(nested_outside);
        const fight::Ret r = fight::dispatch(ram, 0x00242040, nullptr, 0);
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
