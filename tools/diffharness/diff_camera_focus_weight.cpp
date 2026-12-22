// Differential test for the camera focus weight fn @ 0x25B330 (t4r::fight::camera_focus_weight),
// on the user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped
// without it). The demo gate, the 0x3579E0 bits (early return + both demo_bit vecs), the flow
// words (357784/357D5C/357D44/1CC98FC), the pause words (flow_paused → the gate's a1), the
// stage floats (357814/357818), the gp floats (355E04..355E14), the fighter count and, per
// fighter, the char id (+0x3E, both jump-table cases), position, gate byte (+0x19B) and view
// state object words (+0x00/+0x0C/+0x14/+0x34/+0x4C/+0x54) are randomized so all four loops,
// the gate's B/END paths and every clamp branch fire (facts: docs/specs/camera_focus_weight.md).
// The unported gate 0x25ABA0 runs as original code in the interpreter through the outside hook,
// in both runs; it reads only a0/a1 (spec §4), so the hook starts it with a fixed zero register
// state plus the two args. The hook also starts callees at kStackTop − 0xD0 (the original's
// nested-jal sp), and the stack above the compare end is snapshotted/restored because callees
// read uninitialized locals.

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
Ee* s_ee = nullptr;

fight::Ret nested_outside(std::span<u8>, u32 addr, const u32* args, u32 n, const u32* fargs,
                          u32 nf, u32 sp) {
    // Zero the caller-saved state (gp/sp/ra stay) so the callee starts from a fixed state; the
    // gate 0x25ABA0 reads only a0/a1, so this cannot change its behaviour (spec §4).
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

DIFF_TEST(camera_focus_weight,
          "fn_0025B330 vs t4r::fight::camera_focus_weight (randomized save-state gates)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> orig(kCompareEnd), base(kCompareEnd), stack_base(Ee::kRamSize - kCompareEnd);
    int skipped = 0, demo_runs = 0, b3_runs = 0, b4_runs = 0, ret_runs = 0;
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
        const bool demo = ctx.rng.range(0, 4) < 2;
        wr32(ram, 0x2A8BF8, demo ? 9u : pick({0u, 1u, 2u})); // demo_active = (mode 9, sub 4)
        wr32(ram, 0x357D38, demo ? 4u : pick({0u, 1u}));
        wr32(ram, 0x3579E0,
             pick({0x40u, 0x80u, 0x800u, 0xCC0u, 0xCC0u, 0xCC0u, 0u, rd32(ram, 0x3579E0)}));
        wr32(ram, 0x357784, pick({0u, 1u, rd32(ram, 0x357784)}));
        wr32(ram, 0x3580AC, pick({0u, 1u, rd32(ram, 0x3580AC)})); // flow_paused → the gate's a1
        wr32(ram, 0x3580A0, pick({0u, 1u, rd32(ram, 0x3580A0)}));
        wr32(ram, 0x1CC98FC, pick({0u, 1u, rd32(ram, 0x1CC98FC)}));
        wr32(ram, 0x357D5C, pick({8u, 8u, 7u, 0u, rd32(ram, 0x357D5C)}));
        wr32(ram, 0x357D44, pick({0x13u, 0u, 1u, 2u, 3u, rd32(ram, 0x357D44)}));
        wr32(ram, 0x3560E0, pick({1u, 2u, 2u, 3u})); // fighter count (3 may trap → skip)
        // The s3 == 0 scenario (block 3/4 "not fast"): needs 0x357784 == 0 with the 0x800 bit to
        // avoid the early return and the 0x40/0x80 bits for the demo-anchor heights — force the
        // whole combination often enough that the approach-rate branches get exercised.
        const bool s3zero = pick({0u, 1u}) != 0;
        if (s3zero) {
            wr32(ram, 0x357784, 0u);
            wr32(ram, 0x1CC98FC, 0u);
            wr32(ram, 0x3579E0, rd32(ram, 0x3579E0) | 0xCC0u);
        }
        wr32(ram, 0x357814, pick({0x42C80000u, 0x43FA0000u, 0x447A0000u, rd32(ram, 0x357814)}));
        wr32(ram, 0x357818, pick({0x42C80000u, 0x43FA0000u, 0x447A0000u, rd32(ram, 0x357818)}));
        wr32(ram, 0x355E04, pick({0u, 0x42C80000u, rd32(ram, 0x355E04)}));
        wr32(ram, 0x355E08, pick({0u, 0x42C80000u, rd32(ram, 0x355E08)}));
        wr32(ram, 0x355E0C, pick({0u, 0x3F800000u, 0x42C80000u, rd32(ram, 0x355E0C)}));
        wr32(ram, 0x355E10, pick({0u, 0x42C80000u, rd32(ram, 0x355E10)}));
        wr32(ram, 0x355E14, pick({0x3F800000u, 0x42C80000u, rd32(ram, 0x355E14)}));
        // The camera matrix (camera_slot_ptr(0) = 0x1CC96B0) transforms the root/rig vecs into
        // the loop heights — fuzz it (zero/identity/random) so y lands in every comparison band.
        const u32 cammode = s3zero ? pick({2u, 3u}) : pick({0u, 1u, 2u, 3u});
        for (u32 w = 0; w < 16; w++) {
            const u32 a = 0x1CC96B0u + 0x10u * (w / 4u) + 4u * (w % 4u);
            if (cammode == 1u)
                wr32(ram, a, 0u);
            else if (cammode == 2u)
                wr32(ram, a, (w % 5u) == 0u ? 0x3F800000u : 0u);
            else if (cammode == 3u)
                wr32(ram, a, pick({0u, 0x3F800000u, 0x42C80000u, 0xC2C80000u}));
        }
        // The demo anchor chain [[[0x2A9420]+0xF08]+0x18C]+0x7C0: point both ports at a scratch
        // chain with a known height so the demo-bit f20/f21 (block 3/4) are controllable.
        if (s3zero || pick({0u, 1u, 1u})) {
            const u32 A = 0x1E20000u, B = 0x1E20100u, C = 0x1E20200u;
            for (const u32 port : {0x2A9420u, 0x2A9424u}) {
                wr32(ram, port, A);
                wr32(ram, A + 0xF08, B);
                wr32(ram, B + 0x18C, C);
            }
            wr32(ram, C + 0x7C0, 0u);
            wr32(ram, C + 0x7C4, pick({0x451C8000u, 0x447A0000u, 0u})); // 2500/1000/0
            wr32(ram, C + 0x7C8, 0u);
            wr32(ram, C + 0x7CC, 0x3F800000u);
        }
        const u32 f0 = rd32(ram, 0x2A9428); // fighter_at(0); 0 in the attract demo (reads low RAM)
        if (f0 >= kCompareEnd - 0xF20 * 3) { // wild pointer
            ++skipped;
            continue;
        }
        for (u32 i = 0; i < 3; i++) {
            const u32 f = f0 + 0xF20 * i;
            wr16(ram, f + 0x3E,
                 u16(pick({2u, 21u, 22u, 22u, 24u, 26u, 28u, 39u, 45u, 49u, 53u, 60u, 65u, 66u,
                           66u, 1u, 1u, rd16(ram, f + 0x3E)}))); // case B ids doubled
            wr32(ram, f + 0x00, pick({0u, 0x42C80000u, 0xC2C80000u, rd32(ram, f + 0x00)}));
            wr32(ram, f + 0x08, pick({0u, 0x42C80000u, 0xC2C80000u, rd32(ram, f + 0x08)}));
            wr8(ram, f + 0x19B, u8(pick({0u, 1u})));
            // The rig vec the demo loops transform (f+0xE00): fuzz it so the demo y crosses the
            // 500/1000 weight bounds and hits exactly 0.
            const u32 vm = pick({0u, 1u, 2u, 3u});
            for (u32 w = 0; w < 4; w++) {
                const u32 a = f + 0xE00u + 4u * w;
                if (vm == 1u)
                    wr32(ram, a, 0u);
                else if (vm == 2u)
                    wr32(ram, a, 0x44480000u); // 800
                else if (vm == 3u)
                    wr32(ram, a, pick({0u, 0x42C80000u, 0x447A0000u, 0xC3C80000u}));
            }
            const u32 slot = rd32(ram, f + 0xF0C);
            if (slot >= 0x1000 && slot < kCompareEnd - 0x60) {
                wr32(ram, slot + 0x00, pick({0u, 1u, 2u, 3u, rd32(ram, slot + 0x00)}));
                wr32(ram, slot + 0x0C, pick({0u, 1u, rd32(ram, slot + 0x0C)}));
                wr16(ram, slot + 0x14, u16(pick({0u, 1u, rd16(ram, slot + 0x14)})));
                wr32(ram, slot + 0x34, pick({0u, 1u, rd32(ram, slot + 0x34)}));
                wr32(ram, slot + 0x4C,
                     pick({0u, 0x3F000000u, 0x3F000000u, 0x3F800000u, 0x3F800000u, 0x3C000000u,
                           rd32(ram, slot + 0x4C)})); // 0.5/1.0 doubled: the rates must matter
                wr32(ram, slot + 0x54, pick({0u, 0x3F800000u, 0xC2C80000u, rd32(ram, slot + 0x54)}));
                wr32(ram, slot + 0x10, 0xDEADu); // so the clears are observable
                wr32(ram, slot + 0x48, 0xBEEFu);
                // The loop-4 height table: point slot+0x28 at a scratch table so h (and with it
                // the f20 < h ramp and the 4000.0 approach) is fuzzable; keep the original too.
                const u32 scr = 0x1E10000u + 0x100u * i;
                wr32(ram, slot + 0x28, pick({scr, scr, scr, rd32(ram, slot + 0x28)}));
                wr32(ram, scr + 0x50C,
                     pick({0u, 0x42C80000u, 0x447A0000u, 0x457A0000u, 0x45FA0000u, 0xC2C80000u,
                           rd32(ram, scr + 0x50C)})); // 0/100/1000/4000/8000/-100
            }
        }
        const bool early = rd32(ram, 0x357784) == 0 && (rd32(ram, 0x3579E0) & 0x800) == 0;
        if (early)
            ret_runs++;
        else if (demo)
            demo_runs++;
        else if (rd32(ram, 0x357D5C) == 8)
            b3_runs++;
        else
            b4_runs++;
        std::memcpy(base.data(), ram.data(), kCompareEnd);
        std::memcpy(stack_base.data(), ram.data() + kCompareEnd, Ee::kRamSize - kCompareEnd);

        std::string what_orig;
        ee.call_stack.clear();
        try {
            ee.call(0x0025B330, {Arg::integer(0)}, 100'000'000);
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
        const u32 args[1] = {0};
        ee.clear_probes();
        fight::dispatch_set_outside(nested_outside);
        fight::dispatch_set_sp(Ee::kStackTop); // c.sp = kStackTop − 0xD0, the original's frame
        const fight::Ret r = fight::dispatch(ram, 0x0025B330, args, 1);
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
        ctx.note(std::to_string(skipped) + " iterations skipped (original trapped on fuzzed state)");
    ctx.note(std::to_string(demo_runs) + " demo, " + std::to_string(b3_runs) + " block3, " +
             std::to_string(b4_runs) + " block4, " + std::to_string(ret_runs) + " early-return");
}

} // namespace t4r::diff
