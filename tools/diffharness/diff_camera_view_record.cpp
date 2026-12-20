// Differential test for the camera view record build fn @ 0x180498
// (t4r::fight::camera_view_record_build), on the user's own fight save state (T4R_FIGHT_STATE;
// game data, never committed; skipped without it). The camera slot and focal matrices, the gp
// floats, the demo globals (mode, sub-state, recorder block, fighter pair, enable mask, replay
// switch), the flow words and the record regions are randomized so the demo shuffle, the
// non-demo entry loop with its max, the gate paths and the tail all fire (facts:
// docs/specs/camera_record.md). Every callee is ported, so the port runs without an outside hook.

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
constexpr u32 kSlot = 0x1CC96B0;    // camera_slot_ptr(0): the input record and the shuffle matrix
constexpr u32 kFocal = 0x1CC96F0;   // camera_slot_focal_ptr(0)
constexpr u32 kRecBlock = 0x2D8000; // synthetic recorder block for the demo paths
constexpr u32 kRecByte = 0x2D8100;  // ... and the block its +0x1754 pointer may use

float hf(u32 b) { return ps2f::to_host(b); }

// Jitter a float word, keeping it finite (the +-750 pair and the focal float feed the
// projection; huge values would only test the clamp paths the random words already hit).
void jitter(Rng& r, std::span<u8> ram, u32 a, float d) {
    float v = hf(rd32(ram, a));
    if (r.chance(0.7))
        v += r.uniform(-d, d);
    if (!(std::fabs(v) < 1e9f))
        v = r.uniform(-5000.0f, 5000.0f);
    wr32(ram, a, ps2f::from_host(v));
}

// Random words over [a, a+len) — the record regions, so every store is observable.
void garbage(Rng& r, std::span<u8> ram, u32 a, u32 len) {
    for (u32 o = 0; o < len; o += 4)
        wr32(ram, a + o, r.next());
}

// Fuzz the fighter entry sources: the animation block quads, the +0x168 float, the +0x174
// selector and the two words, through the pointer chain, only where the pointers are sane.
void fuzz_fighter(Rng& r, std::span<u8> ram, u32 f) {
    if (f == 0 || f > kCompareEnd - 0x1000)
        return;
    wr32(ram, f + 0xDA8, r.next());
    wr32(ram, f + 0xDAC, r.next());
    const u32 w = rd32(ram, f + 0xF08);
    if (w == 0 || w > kCompareEnd - 0x1000)
        return;
    for (const u32 o : {0x160u, 0x164u, 0x168u, 0x16Cu})
        jitter(r, ram, w + o, 4000.0f);
    wr32(ram, w + 0x174, r.chance(0.5) ? 0u : 1u);
    const u32 p = rd32(ram, w + 0x18C);
    if (p != 0 && p < kCompareEnd - 0x800)
        for (u32 o = 0x7C0; o < 0x7D0; o += 4)
            jitter(r, ram, p + o, 4000.0f);
}

} // namespace

DIFF_TEST(camera_view_record,
          "fn_00180498 vs t4r::fight::camera_view_record_build (randomized save state)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> orig(kCompareEnd), base(kCompareEnd);
    int skipped = 0, demo_runs = 0;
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
        // The slot matrix (input record and shuffle source) and the focal matrix: random words,
        // so the shuffle, the projection and the w == 0 divide-by-zero all fire.
        garbage(ctx.rng, ram, kSlot, 0x80);
        garbage(ctx.rng, ram, kFocal, 0x40);
        // The gp floats and the tail sources.
        jitter(ctx.rng, ram, 0x35741C, 10.0f);
        jitter(ctx.rng, ram, 0x357420, 10.0f);
        jitter(ctx.rng, ram, 0x355438, 500.0f);
        jitter(ctx.rng, ram, 0x35543C, 500.0f);
        wr32(ram, 0x3569C8, pick({rd32(ram, 0x3569C8), 0u, 0x3FC00000u, 0xBF800000u}));
        wr32(ram, 0x2DFBBC, pick({rd32(ram, 0x2DFBBC), 0x1CC9620u}));
        wr32(ram, 0x1CC963C, ctx.rng.next()); // the camera_slot_10_copy source quad
        // §2/§3 demo globals: force demo_active ~45% of the time, with the recorder block
        // either the synthetic one (gated by its own words) or 0 (the low-RAM path).
        const bool demo = ctx.rng.chance(0.45);
        wr32(ram, 0x2A8BF8, demo ? 9u : pick({0u, 8u}));
        wr32(ram, 0x357D38, demo ? 4u : pick({0u, 3u}));
        wr32(ram, 0x357468, demo ? pick({kRecBlock, 0u}) : 0u);
        wr32(ram, kRecBlock + 0x1758, pick({0u, 1u}));
        wr32(ram, kRecBlock + 0x1754, pick({kRecByte, 0u}));
        wr32(ram, kRecByte + 0x19B, pick({0u, 1u}));
        wr32(ram, kRecBlock + 0x1DB0, pick({0u, 1u}));
        wr32(ram, 0x1D83E28, pick({0u, 1u}));
        wr32(ram, 0x2B9420, pick({rd32(ram, 0x2A9420), rd32(ram, 0x2A9424), rd32(ram, 0x2B9420)}));
        wr32(ram, 0x2B9424, pick({rd32(ram, 0x2A9424), rd32(ram, 0x2A9420), rd32(ram, 0x2B9424)}));
        wr32(ram, 0x3579E0, pick({rd32(ram, 0x3579E0), 0x40u, 0x80u, 0xC0u, 0u, 0xFFFFFFFFu}));
        // The low-RAM words the g == 0 path reads, and the flow words.
        wr32(ram, 0x1758, pick({0u, 1u}));
        wr32(ram, 0x1754, pick({0u, kRecByte}));
        wr32(ram, 0x19B, pick({0u, 1u}));
        wr32(ram, 0x3579E4, pick({rd32(ram, 0x3579E4), 0x10u, 0u}));
        wr32(ram, 0x1CC9900, pick({0u, 1u, 0xFFFFFFFFu}));
        wr32(ram, 0x357D8C, pick({0u, 1u}));
        fuzz_fighter(ctx.rng, ram, rd32(ram, 0x2A9420));
        fuzz_fighter(ctx.rng, ram, rd32(ram, 0x2A9424));
        // The record regions (A, B and the tail words up to +0x254) start as garbage so every
        // store, and every word the routine only reads back, is observable.
        garbage(ctx.rng, ram, 0x2C66A0, 0x2A0);
        std::memcpy(base.data(), ram.data(), kCompareEnd);

        std::string what_orig;
        ee.call_stack.clear();
        CallResult res;
        try {
            res = ee.call(0x00180498, {Arg::ptr(kSlot)}, 100'000'000);
        } catch (const std::exception& ex) { // the randomized state trapped the original: not a port failure
            what_orig = ex.what();
        }
        if (!what_orig.empty()) {
            ++skipped;
            continue;
        }
        if (demo)
            ++demo_runs;
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), kCompareEnd);
        const u32 a0[1] = {kSlot};
        const fight::Ret r = fight::dispatch(ram, 0x00180498, a0, 1);
        ctx.check(!r.declined,
                  "iteration " + std::to_string(it) + ": the port declined a state the original ran");
        ctx.check(u32(res.v0.lo) == r.v0, "iteration " + std::to_string(it) + ": v0 orig " +
                                              hex32(u32(res.v0.lo)) + " ours " + hex32(r.v0));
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
    ctx.note(std::to_string(demo_runs) + " iterations ran the demo path");
}

} // namespace t4r::diff
