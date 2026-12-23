// Differential tests for the rig floor frame (core/fight/rig_frame.cpp, docs/specs/rig_frame.md):
// 0x193800 on the user's save states (T4R_FIGHT_STATE). Like state_run.h's runner the original runs
// whole and the port runs through fight::dispatch with the unported builder 0x18FD30 as the
// original nested at the port's sp — but here the frame the routine leaves on its stack is compared
// too: the builder only feeds on it through VU0 flags below the compared RAM, so the frame region
// itself is the direct evidence that the frame math matches.

#include "harness.h"
#include "state_run.h"

#include <vector>

#include "fight/dispatch.h"
#include "ps2float.h"

namespace t4r::diff {

namespace {

constexpr u32 kP0 = 0x2A9420, kP1 = 0x2A9424;
constexpr u32 kPointB = 0x2D1A80, kPointC = 0x2D1A90, kPointA = 0x2D1AA0;
constexpr u32 kDemoBits = 0x3579E0, kPad2 = 0x357D8C, kFlowBase = 0x1CE6DA0;
constexpr u32 kDemoMask = 0x00200000u; // the routine's lui $a0, 0x20
constexpr u32 kCompareEnd = 0x1F00000; // state_run.cpp's limit
constexpr u32 kFrameBase = Ee::kStackTop - 0xD0; // the original's sp, and the port's frame base
constexpr u32 kFrameBytes = 0x80; // the frame matrix at sp+0x00 and its rigid inverse at sp+0x40

u32 fb(float v) { return ps2f::from_host(v); }

// A random ground point (x, y, z, 1.0); the routine overwrites y with the floor height.
void random_point(std::span<u8> ram, Rng& r, u32 a) {
    wr32(ram, a + 0, fb(r.uniform(-2000, 2000)));
    wr32(ram, a + 4, fb(r.uniform(-100, 100)));
    wr32(ram, a + 8, fb(r.uniform(-2000, 2000)));
    wr32(ram, a + 12, fb(1.0f));
}

// The captured stage's axis-aligned points (B at the origin, A and C on the axes): the cross
// product gets exact zero lanes, where the original's vsub negation and a sign flip differ.
void axis_points(std::span<u8> ram, Rng& r) {
    const float ax = r.uniform(100, 2000) * (r.chance(0.5) ? 1.f : -1.f);
    const float cz = r.uniform(100, 2000) * (r.chance(0.5) ? 1.f : -1.f);
    for (u32 a : {kPointB, kPointC, kPointA})
        for (u32 k = 0; k < 16; k += 4)
            wr32(ram, a + k, 0);
    wr32(ram, kPointA + 0, fb(ax));
    wr32(ram, kPointC + 8, fb(cz));
    for (u32 a : {kPointB, kPointC, kPointA})
        wr32(ram, a + 12, fb(1.0f));
}

// Points that make the cross product's y underflow (rig_frame.md §2 step 4): u.x = v.x = v.z =
// 2^-63 and u.z = (1+2^-23)·2^-63, so the msub's product is 2^-126, the accumulator
// (1+2^-23)·2^-126 and the difference −2^-149 flushes to −0 — the MAC guard flips the frame, and
// the negated y lands back at +0, which the frame comparison sees.
void underflow_points(std::span<u8> ram) {
    const u32 tiny = 0x20000000u, tiny1 = 0x20000001u;
    for (u32 a : {kPointB, kPointC, kPointA})
        for (u32 k = 0; k < 16; k += 4)
            wr32(ram, a + k, 0);
    wr32(ram, kPointA + 0, tiny);  // u.x
    wr32(ram, kPointA + 8, tiny1); // u.z
    wr32(ram, kPointC + 0, tiny);  // v.x
    wr32(ram, kPointC + 8, tiny);  // v.z
    for (u32 a : {kPointB, kPointC, kPointA})
        wr32(ram, a + 12, fb(1.0f));
}

// Cut the copy table at a random record: the loop stops at the first negative field.
void random_tail(std::span<u8> ram, Rng& r, u32 s1) {
    const u32 a2 = rd32(ram, s1 + 0x14);
    const u32 rec = a2 + 8 * u32(r.range(0, 12));
    switch (r.range(0, 2)) {
    case 0: wr16(ram, rec, 0xFFFF); break;           // i0 < 0
    case 1: wr16(ram, rec + 2, 0xFFFF); break;       // i1 < 0
    default: wr32(ram, rec + 4, 0xFFFFFFFF); break;  // off < 0
    }
}

// One randomised setup. With force_gate the demo bit is always set, so the frame path always runs;
// otherwise the closed-gate early return is sampled too.
std::vector<u32> setup(std::span<u8> ram, Rng& r, bool force_gate) {
    u32 f = rd32(ram, r.chance(0.5) ? kP0 : kP1);
    if (rd32(ram, rd32(ram, f + 0xF08) + 0x1BC) == 0) { // prefer a fighter with a builder block
        const u32 g = rd32(ram, f == rd32(ram, kP0) ? kP1 : kP0);
        if (rd32(ram, rd32(ram, g + 0xF08) + 0x1BC) != 0)
            f = g;
    }
    const u32 rig = rd32(ram, f + 0xF08);
    const u32 s1 = rd32(ram, rig + 0x1BC);
    const u32 s0 = rd32(ram, rig + 0x174);
    const u32 s2 = rd32(ram, s1 + 0x1C);
    const u32 demo = kDemoMask << (s0 & 31);
    if (s1 != 0) {
        if (force_gate || r.chance(0.8)) { // open the gate: the demo bit, the request flag, or both
            if (force_gate || r.chance(0.6))
                wr32(ram, kDemoBits, rd32(ram, kDemoBits) | demo);
            if (r.chance(0.6))
                ram[s2 + 1] = 1;
        } else { // closed: both clear, the routine returns after the gates
            wr32(ram, kDemoBits, rd32(ram, kDemoBits) & ~demo);
            ram[s2 + 1] = 0;
        }
        random_tail(ram, r, s1);
    }
    wr32(ram, kFlowBase + 0x54 * (s0 & 1) + 0x4C, fb(r.uniform(3000, 5000)));
    wr32(ram, kPad2, r.chance(0.5) ? 1u : 0u);
    const int shape = r.range(0, 9);
    if (shape < 5)
        for (u32 a : {kPointB, kPointC, kPointA})
            random_point(ram, r, a);
    else if (shape < 8)
        axis_points(ram, r);
    else
        underflow_points(ram);
    return {rig, f + 0x660};
}

// Original and port from the same randomised state, comparing the RAM below the stack and the
// frame region both builds at kFrameBase (the builder feeds on it through the VU0 flags only).
void run_rig(DiffContext& ctx, int iters, bool force_gate) {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, iters);
    std::vector<u32> frame_o(kFrameBytes / 4), frame_p(kFrameBytes / 4);
    for (int it = 0; it < ctx.iterations; ++it) {
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        ee.clear_probes();
        ee.syscall_nop = true;
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        std::memset(ram.data() + kCompareEnd, 0, Ee::kRamSize - kCompareEnd);
        const std::vector<u32> a = setup(ram, ctx.rng, force_gate);
        const std::vector<u8> base(ram.begin(), ram.end());
        std::vector<Arg> args;
        for (u32 v : a)
            args.push_back(Arg::integer(s64(s32(v))));
        ee.call(0x193800, args, 2'000'000'000);
        std::vector<u8> orig(kCompareEnd);
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        for (u32 k = 0; k < kFrameBytes / 4; k++)
            frame_o[k] = rd32(ram, kFrameBase + 4 * k);
        std::memcpy(ram.data(), base.data(), base.size());
        use_nested_outside(ee);
        fight::dispatch(ram, 0x193800, a.data(), u32(a.size()));
        ctx.sample();
        u32 bad = 0;
        for (u32 x = 0; x < kCompareEnd && bad < 8; x += 4) {
            const u32 o = rd32(ByteSpan(orig), x), p = rd32(ram, x);
            if (o != p) {
                ++bad;
                ctx.expect_eq(u64(o), u64(p), [&] { return "ram @" + hex32(x) + " iter " + std::to_string(it); });
            }
        }
        for (u32 k = 0; k < kFrameBytes / 4 && bad < 16; k++) {
            const u32 p = rd32(ram, kFrameBase + 4 * k);
            if (frame_o[k] != p) {
                ++bad;
                ctx.expect_eq(u64(frame_o[k]), u64(p),
                              [&] { return "frame +" + hex32(4 * k) + " iter " + std::to_string(it); });
            }
        }
    }
}

} // namespace

DIFF_TEST(rig_frame, "fn_00193800 vs t4r::fight::rig_frame_step (save state)") {
    run_rig(ctx, 80, false);
}

DIFF_TEST(rig_frame_tail, "fn_00193800 frame and copy table, gate always open (save state)") {
    run_rig(ctx, 60, true);
}

} // namespace t4r::diff
