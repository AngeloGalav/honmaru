// Differential test for the camera shot selector fn @ 0x2172E0 (t4r::fight::camera_shot_select),
// on the user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped
// without it). The path gates (TBL +0x288/+0x1A8/+0xC8/+0x270), the distance/rate floats
// (TBL +0x38/+0x3C), the camera block counters (0x1CC98C0 family), the entry-gate words
// (0x1CC9900/0x1CC98FC), the simple-path flag-tweak words, the collision word and the fighter
// fields (move id, +0x19F, +0x14C) are randomized so both paths, the flip tests, the rate
// limiter, the holds, the counters and the f26 weight block all fire
// (facts: docs/specs/camera_shot_select.md). The stack is snapshotted and restored between the
// two runs so both read identical bytes.

#include "harness.h"
#include "state_run.h"

#include <cmath>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "base/ee_float.h"
#include "fight/dispatch.h"
#include "fight/frame.h"
#include "ps2float.h"
#include "sdk/trig.h"

namespace t4r::diff {
namespace {

constexpr u32 kCompareEnd = 0x1F00000;
constexpr u32 kTbl = 0x2CA540; // the camera shot record table
constexpr u32 kG = 0x1CC98C0;  // the camera block
Ee* s_ee = nullptr;

fight::Ret nested_outside(std::span<u8>, u32 addr, const u32* args, u32 n, const u32* fargs,
                          u32 nf, u32 sp) {
    // Only the sqrt error wrapper 0x298110 reaches here (the NaN paths of the lerp and the
    // blend); zero the caller-saved state (gp/sp/ra stay) so the callee starts from a fixed
    // state, as the helpers' test does.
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

// A finite float in [lo, hi].
u32 fnum(Rng& r, float lo, float hi) { return ps2f::from_host(r.uniform(lo, hi)); }

// A vec3 pair of fuzzed points at a.
void fuzz_vec(Rng& r, std::span<u8> ram, u32 a) {
    wr32(ram, a, fnum(r, -4000.0f, 4000.0f));
    wr32(ram, a + 4, fnum(r, -500.0f, 5000.0f));
    wr32(ram, a + 8, fnum(r, -4000.0f, 4000.0f));
    wr32(ram, a + 12, 0x3F800000u);
}

} // namespace

DIFF_TEST(camera_shot_select,
          "fn_002172E0 vs t4r::fight::camera_shot_select (randomized save-state gates)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 300);
    std::vector<u8> orig(kCompareEnd), base(kCompareEnd), stack_base(Ee::kRamSize - kCompareEnd);
    int skipped = 0, n_simple = 0, n_full = 0;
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
        const u32 A = rd32(ram, 0x2A9420), B = rd32(ram, 0x2A9424);
        // The shot table rows the slot copies and the fighter row indices read. Fuzzed first:
        // rows 0..39 span TBL+0x10..0x28F and would overwrite the path gates below.
        for (u32 i = 0; i < 40; i++)
            for (u32 k = 0; k < 4; k++)
                wr32(ram, kTbl + 0x10u + 16u * i + 4u * k,
                     k == 2u ? fnum(ctx.rng, -500.0f, 500.0f)
                              : fnum(ctx.rng, -4000.0f, 4000.0f));
        // Path gates: all three zero selects the full path; any nonzero the simple one.
        wr32(ram, kTbl + 0x288, pick({0u, 0u, 1u}));
        wr32(ram, kTbl + 0x1A8, pick({0u, 0u, 1u}));
        wr32(ram, kTbl + 0xC8, pick({0u, 0u, 1u}));
        wr32(ram, kTbl + 0x270, pick({0u, 4u, rd32(ram, kTbl + 0x270)}));
        // The distance and the rate float: below/above 2000 and 3750, below/above 300 and 800.
        wr32(ram, kTbl + 0x38, pick({rd32(ram, kTbl + 0x38), fnum(ctx.rng, 100.0f, 6000.0f)}));
        wr32(ram, kTbl + 0x3C, pick({rd32(ram, kTbl + 0x3C), fnum(ctx.rng, 0.0f, 2000.0f)}));
        // The camera block: the two quads, the stored yaw/pitch, the counters, the energy.
        fuzz_vec(ctx.rng, ram, kG);
        fuzz_vec(ctx.rng, ram, kG + 0x10);
        wr32(ram, kG + 0x24, fnum(ctx.rng, 0.0f, 1.0f));
        wr32(ram, kG + 0x28, pick({0u, 0x1000u, 0x8000u, 0xAAAU, 0xFFFFu}));
        wr32(ram, kG + 0x2C, pick({0u, 0x11C7u, 0x4000u, 0x8000u, 0xFFFEu, u32(ctx.rng.range(0, 65535))}));
        wr32(ram, kG + 0x30, pick({0u, 30u, 60u, 120u}));
        wr32(ram, kG + 0x34, pick({0u, 30u, 60u, 120u}));
        wr32(ram, kG + 0x38, fnum(ctx.rng, 0.0f, 900.0f));
        wr32(ram, kG + 0x3C, pick({0u, 1u}));
        wr32(ram, kG + 0x40, pick({0u, 1u, 5u}));
        wr32(ram, kG + 0x44, fnum(ctx.rng, -500.0f, 500.0f));
        wr32(ram, kG + 0x48, pick({0u, 30u, 59u, 60u, 100u, 119u, 120u}));
        // The entry gates and the simple-path flag tweak.
        wr32(ram, 0x1CC9900, pick({0u, 1u, 5u}));
        wr32(ram, 0x1CC98FC, pick({0u, 0u, 1u}));
        wr32(ram, 0x2CA7B0, pick({0u, 2u, rd32(ram, 0x2CA7B0)}));
        wr32(ram, 0x2CA6D0, pick({0u, 2u, rd32(ram, 0x2CA6D0)}));
        wr32(ram, 0x2CA5F0, pick({0u, 0u, rd32(ram, 0x2CA5F0)}));
        wr32(ram, 0x356C08, pick({0u, 1u, 2u, rd32(ram, 0x356C08)}));
        // The fighter fields: move ids that hit the 19 holds, the 22 flip gate and the f26
        // weight table (21/22/14..18), the +0x19F yaw selector and the +0x14C energy flags.
        wr16(ram, A + 0x168, u16(pick({rd16(ram, A + 0x168), 19u, 21u, 22u, 14u, 16u, 17u, 18u, 3u})));
        wr16(ram, B + 0x168, u16(pick({rd16(ram, B + 0x168), 19u, 21u, 22u, 15u, 16u, 17u, 18u, 3u})));
        wr8(ram, A + 0x19F, u8(pick({0u, 1u, 2u})));
        wr16(ram, A + 0x14C, u16(pick({0u, 0u, 1u})));
        wr16(ram, B + 0x14C, u16(pick({0u, 0u, 1u})));

        u32 flag = pick({0u, 1u});
        // The caller's a3 is fuzzed to prove it is dead: every read of it in the original is
        // preceded by a reload (0x21743C/0x217750/0x217768).
        const u32 a3 = pick({0u, 19u, rd16(ram, A + 0x168), 0x1234u});

        // Targeted boundary scenarios: exact values random fuzzing cannot hit.
        const u32 rA = (kTbl + 16u * u32(s16(rd16(ram, A + 0x3C))) + 0x10) & ~15u;
        const u32 rB = (kTbl + 16u * u32(s16(rd16(ram, B + 0x3C))) + 0x10) & ~15u;
        const auto atan_now = [&] {
            return fight::atan2_turn_16(ram, ee::sub(rd32(ram, rB), rd32(ram, rA)),
                                        ee::sub(rd32(ram, rB + 8), rd32(ram, rA + 8)));
        };
        const u32 scen = pick({0u, 0u, 0u, 0u, 0u, 0u, 1u, 2u, 3u, 4u, 5u, 6u});
        if (scen == 1) { // |atan − G[0x2C]| == 32768 exactly (the wrap16 boundary)
            wr32(ram, kG + 0x2C, atan_now() - 32768u);
            wr16(ram, A + 0x14C, 0);
            wr16(ram, B + 0x14C, 0);
        } else if (scen == 2) { // |atan − G[0x2C]| == 0x4000 exactly (the wrap-test boundary)
            wr32(ram, kTbl + 0x288, 0);
            wr32(ram, kTbl + 0x1A8, 0);
            wr32(ram, kTbl + 0xC8, 0);
            wr32(ram, kG + 0x2C, atan_now() - 0x4000u);
            wr32(ram, kG + 0x48, 30);
            wr32(ram, kTbl + 0x3C, ps2f::from_host(400.0f));
        } else if (scen == 3) { // the energy fe lands inside (old−5, old+15) at old = 12
            wr32(ram, kG + 0x2C, atan_now() - 0x11C7u - 10u);
            wr32(ram, kG + 0x38, ps2f::from_host(12.0f));
            wr16(ram, A + 0x14C, 0);
            wr16(ram, B + 0x14C, 0);
        } else if (scen == 4) { // the move-21 double weight vs an exactly equal G[0x24]
            flag = 0;
            wr32(ram, 0x1CC98FC, 0);
            wr32(ram, kG + 0x48, 60);
            wr16(ram, A + 0x168, 21);
            wr16(ram, B + 0x168, 3);
            wr32(ram, kG + 0x24, ee::mul(rd32(ram, 0x317AB4), rd32(ram, 0x3555CC)));
        } else if (scen >= 5) { // dot == cos15 exactly at gate 1 (scen 5) or gate 2 (scen 6)
            const u32 c15 = sdk::cosf(rd32(ram, 0x355580));
            // The EE multiply is not IEEE: mul(1.0, x) can be x − 1 ulp (the carry-save tree
            // drops a carry), and the two multiply orders differ. The chain is normalize's
            // mul(v, 1.0) (inv is 1.0 when |v,t| == 1.0 exactly) then the dot's mul(1.0, ·),
            // so search a v whose double multiply lands on c15 exactly.
            u32 v = 0, tv = 0;
            for (s32 dv = -8; dv <= 8 && !v; dv++) {
                const u32 cand = c15 + u32(dv);
                if (ee::mul(0x3F800000u, ee::mul(cand, 0x3F800000u)) != c15)
                    continue;
                float t = std::sqrt(1.0f - ee::to_host(ee::mul(cand, cand)));
                for (int k = 0; k < 64 && !tv; k++) {
                    for (const float tt : {t, std::nextafter(t, 2.0f)}) {
                        const u32 tc = ps2f::from_host(tt);
                        if (ee::madd(ee::mul(cand, cand), tc, tc) == 0x3F800000u)
                            tv = tc;
                    }
                    t = std::nextafter(t, 0.0f);
                }
                if (tv)
                    v = cand;
            }
            if (v != 0) {
                wr32(ram, kTbl + 0x288, 0);
                wr32(ram, kTbl + 0x1A8, 0);
                wr32(ram, kTbl + 0xC8, 0);
                wr32(ram, kTbl + 0x270, 0); // pos/tgt from the camera block
                wr32(ram, kG, 0);
                wr32(ram, kG + 4, 0);
                wr32(ram, kG + 8, 0);
                wr32(ram, kG + 0xC, 0x3F800000u); // pos = (0,0,0,1)
                wr32(ram, kG + 0x10, 0x40800000u);
                wr32(ram, kG + 0x14, 0);
                wr32(ram, kG + 0x18, 0);
                wr32(ram, kG + 0x1C, 0x3F800000u); // tgt = (4,0,0,1) → q1n = (1,0,0)
                for (u32 k = 0; k < 4; k++)
                    wr32(ram, rA + 4 * k, 0); // rowA = 0
                wr32(ram, rB, scen == 5 ? v : ee::neg(v));
                wr32(ram, rB + 4, 0);
                wr32(ram, rB + 8, tv); // rowB = (±v, 0, t) → the dot is ±c15 exactly
                wr32(ram, rB + 0xC, 0x3F800000u);
                wr32(ram, kG + 0x2C, atan_now()); // d = 0: the wrap test never flips
                wr8(ram, A + 0x19F, 1); // the flip test does
                wr16(ram, A + 0x168, 3);
                wr16(ram, B + 0x168, 4);
                wr32(ram, kG + 0x48, 60);
                wr32(ram, kTbl + 0x3C, ps2f::from_host(400.0f));
            }
        }
        if (rd32(ram, kTbl + 0x288) == 0 && rd32(ram, kTbl + 0x1A8) == 0 && rd32(ram, kTbl + 0xC8) == 0)
            ++n_full;
        else
            ++n_simple;

        std::memcpy(base.data(), ram.data(), kCompareEnd);
        std::memcpy(stack_base.data(), ram.data() + kCompareEnd, Ee::kRamSize - kCompareEnd);

        std::string what_orig;
        ee.call_stack.clear();
        try {
            ee.call(0x002172E0,
                    {Arg::integer(s64(s32(A))), Arg::integer(s64(s32(B))),
                     Arg::integer(s64(s32(flag))), Arg::integer(s64(s32(a3)))},
                    100'000'000);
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
        ee.clear_probes();
        fight::dispatch_set_outside(nested_outside);
        fight::dispatch_set_sp(Ee::kStackTop);
        const u32 args[4] = {A, B, flag, a3};
        const fight::Ret r = fight::dispatch(ram, 0x002172E0, args, 4);
        fight::dispatch_set_sp(Ee::kStackTop);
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
    ctx.note(std::to_string(n_simple) + " simple-path, " + std::to_string(n_full) + " full-path");
}

} // namespace t4r::diff
