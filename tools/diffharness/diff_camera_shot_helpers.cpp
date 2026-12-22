// Differential test for the camera shot helper family — the FOV look-at builder fn @ 0x215E88
// (t4r::fight::camera_lookat_fov), the shot-pair blend and push-out fn @ 0x21D9E0
// (camera_shot_blend) and the shot distance metric fn @ 0x21E310 (camera_shot_distance) — on the
// user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped without it).
// The shot-table rows, the blend inputs, the look-at eye/pivot, the object row
// indices, the gp constants and the frame-base scratch are all randomized so the push, the
// max/clamp chain and both blend paths fire (facts: docs/specs/camera_shot_helpers.md). The
// stack region is snapshotted and restored between the two runs so both read identical bytes.

#include "harness.h"
#include "state_run.h"

#include <cmath>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "fight/dispatch.h"
#include "ps2float.h"

namespace t4r::diff {
namespace {

constexpr u32 kCompareEnd = 0x1F00000;
constexpr u32 kScr = 0x1E30000; // the fuzz scratch block
constexpr u32 kTbl = 0x2CA540;  // the camera shot record table
Ee* s_ee = nullptr;

fight::Ret nested_outside(std::span<u8>, u32 addr, const u32* args, u32 n, const u32* fargs,
                          u32 nf, u32 sp) {
    // Zero the caller-saved state (gp/sp/ra stay) so the callee starts from a fixed state; the
    // nested callees (0x298110 on the NaN path) read no other registers.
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

// A 4x4 matrix: zero, identity, or finite randoms.
void fuzz_mat(Rng& r, std::span<u8> ram, u32 a) {
    const u32 mode = u32(r.range(0, 2));
    for (u32 row = 0; row < 4; row++)
        for (u32 col = 0; col < 4; col++) {
            u32 v = 0;
            if (mode == 1u)
                v = row == col ? 0x3F800000u : 0u;
            else if (mode == 2u)
                v = fnum(r, -2.0f, 2.0f);
            wr32(ram, a + 16 * row + 4 * col, v);
        }
}

} // namespace

DIFF_TEST(camera_shot_helpers,
          "fn_00215E88 / fn_0021D9E0 / fn_0021E310 vs the camera_shot_* ports (randomized state)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 300);
    std::vector<u8> orig(kCompareEnd), base(kCompareEnd), stack_base(Ee::kRamSize - kCompareEnd);
    int skipped = 0, n_lookat = 0, n_blend = 0, n_dist = 0;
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
        // The gp constants: π and 100000.0 shipped, plus values that make the cap and the fov
        // scale observable.
        wr32(ram, 0x3554E8, pick({0x40490FDBu, 0x3F800000u, 0x41200000u})); // π, 1.0, 10.0
        wr32(ram, 0x355780, pick({0x47C35000u, 0x459C4000u, 0x451C8000u, 0x42C80000u}));
        // The shot table rows the row-index picks land on.
        for (u32 i = 0; i < 40; i++)
            for (u32 k = 0; k < 4; k++)
                wr32(ram, kTbl + 0x10u + 16u * i + 4u * k,
                     k == 2u ? fnum(ctx.rng, -500.0f, 500.0f)
                              : fnum(ctx.rng, -4000.0f, 4000.0f));

        const int which = it % 3;
        const u32 fov = pick({0x42480000u, 0x42B40000u, 0u, 0x3F800000u, 0x43338000u}); // 50/90/0/1/179
        u32 a[8] = {}, f[8] = {fov, fnum(ctx.rng, 0.0f, 100.0f), fnum(ctx.rng, 0.0f, 100.0f), 0};
        if (which == 0) { // 0x215E88(dst, eye, target, fov)
            ++n_lookat;
            fuzz_vec(ctx.rng, ram, kScr);        // eye
            fuzz_vec(ctx.rng, ram, kScr + 0x10); // target
            a[0] = kScr + 0x30, a[1] = kScr + 4u * u32(pick({0u, 1u})), a[2] = kScr + 0x10;
            f[0] = fov; // the lq reads (eye & ~15), so the odd pick must read one word lower
        } else if (which == 1) { // 0x21D9E0(_, outA, outB, X, Y, Z, W, flag, f12, f13, w)
            ++n_blend;
            fuzz_vec(ctx.rng, ram, kScr + 0x20); // X
            fuzz_vec(ctx.rng, ram, kScr + 0x30); // Y
            fuzz_vec(ctx.rng, ram, kScr + 0x40); // Z
            fuzz_vec(ctx.rng, ram, kScr + 0x50); // W
            const u32 flag = pick({0u, 1u, 1u});
            a[0] = kTbl;
            for (u32 k = 0; k < 4; k++)
                a[1 + k] = kScr + 0x10u * k; // outA, outB, X, Y
            a[5] = kScr + 0x40;              // Z (t1)
            a[6] = kScr + 0x50;              // W (t2)
            a[7] = flag;                     // t3
            f[1] = fnum(ctx.rng, -1.0f, 2.0f); // f13
            f[2] = pick({0u, 0x3F800000u, 0x3F000000u, 0x3E800000u,
                         fnum(ctx.rng, -1.0f, 2.0f)}); // w: 0/1/0.5/0.25/random
        } else { // 0x21E310(_, M, P, obj1, obj2, fov)
            ++n_dist;
            fuzz_mat(ctx.rng, ram, kScr);        // M: the look-at eye point (first 16 bytes)
            fuzz_vec(ctx.rng, ram, kScr + 0x40); // P
            wr16(ram, kScr + 0x50 + 0x3C, u16(pick({0u, 1u, 2u, 7u, 0xFFFFu})));  // obj1 idx
            wr16(ram, kScr + 0x90 + 0x3C, u16(pick({0u, 3u, 8u, 39u, 0x8000u}))); // obj2 idx
            a[0] = 0, a[1] = kScr, a[2] = kScr + 0x40, a[3] = kScr + 0x50, a[4] = kScr + 0x90;
            // The frame base is scratch the look-at matrix lands on; fuzz it anyway and keep
            // the stack identical between the runs so any read of untouched bytes matches.
            fuzz_mat(ctx.rng, ram, Ee::kStackTop - 0x140);
        }
        std::memcpy(base.data(), ram.data(), kCompareEnd);
        std::memcpy(stack_base.data(), ram.data() + kCompareEnd, Ee::kRamSize - kCompareEnd);

        std::string what_orig;
        u32 orig_f0 = 0;
        ee.call_stack.clear();
        try {
            if (which == 0) {
                ee.call(0x00215E88,
                        {Arg::ptr(a[0]), Arg::ptr(a[1]), Arg::ptr(a[2]), Arg::fbits(f[0])},
                        100'000'000);
            } else if (which == 1) {
                ee.call(0x0021D9E0,
                        {Arg::ptr(kTbl), Arg::ptr(a[1]), Arg::ptr(a[2]), Arg::ptr(a[3]),
                         Arg::ptr(a[4]), Arg::ptr(a[5]), Arg::ptr(a[6]), Arg::integer(a[7]),
                         Arg::fbits(f[0]), Arg::fbits(f[1]), Arg::fbits(f[2])},
                        100'000'000);
            } else {
                ee.call(0x0021E310,
                        {Arg::integer(0), Arg::ptr(a[1]), Arg::ptr(a[2]), Arg::ptr(a[3]),
                         Arg::ptr(a[4]), Arg::fbits(f[0])},
                        100'000'000);
            }
        } catch (const std::exception& ex) { // the randomized state trapped the original
            what_orig = ex.what();
        }
        orig_f0 = ee.fpr[0];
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
        const u32 entry = which == 0 ? 0x00215E88u : (which == 1 ? 0x0021D9E0u : 0x0021E310u);
        const fight::Ret r = fight::dispatch(ram, entry, a, 8, f, which == 1 ? 3 : 1);
        fight::dispatch_set_sp(Ee::kStackTop);
        fight::dispatch_set_outside(nullptr);
        ctx.check(!r.declined,
                  "iteration " + std::to_string(it) + ": the port declined a state the original ran");
        if (which != 0)
            ctx.check(r.f0 == orig_f0, "iteration " + std::to_string(it) + ": f0 orig " +
                                           hex32(orig_f0) + " ours " + hex32(r.f0));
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
    ctx.note(std::to_string(n_lookat) + " lookat, " + std::to_string(n_blend) + " blend, " +
             std::to_string(n_dist) + " distance");
}

} // namespace t4r::diff
