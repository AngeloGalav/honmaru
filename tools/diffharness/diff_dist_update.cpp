// Differential test for the fighter distance pass fn @ 0x1A4DE0 (t4r::fight::dist_update), on
// the user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped without
// it). The positions, stance words, input-source bytes, opponent pointers, flow state, fighter
// count and demo mode are randomized around the capture so the state gate, the far-apart snap,
// the demo block and its 7424.0 override all fire (facts: docs/specs/dist_update.md). The count
// shrinks sometimes so the demo distance loop stops before +0x20C and the override survives.
// Positions are kept finite: the original's sqrtf NaN path writes errno, which the port does not
// model.

#include "harness.h"
#include "state_run.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "fight/dispatch.h"
#include "fight/fighters.h"
#include "ps2float.h"

namespace t4r::diff {
namespace {

constexpr u32 kCompareEnd = 0x1F00000;
constexpr u32 kStride = 0xF20;

u32 fb(float v) { return ps2f::from_host(v); }
float hf(u32 b) { return ps2f::to_host(b); }

// Jitter a float word, then keep it finite and sane (no NaN/inf/huge: see the header note).
void jitter(Rng& r, std::span<u8> ram, u32 a, float d) {
    float v = hf(rd32(ram, a));
    if (r.chance(0.7))
        v += r.uniform(-d, d);
    if (!(std::fabs(v) < 1e9f))
        v = r.uniform(-5000.0f, 5000.0f);
    wr32(ram, a, fb(v));
}

void fuzz_fighter(Rng& r, std::span<u8> ram, u32 f) {
    auto pick = [&](std::initializer_list<u32> v) {
        return *(v.begin() + size_t(r.range(0, int(v.size()) - 1)));
    };
    // Positions: jitter big enough to cross the 3712 snap radius and the 5487 far gate.
    for (const u32 base : {0x00u, 0xE00u}) {
        jitter(r, ram, f + base + 0, 5000.0f);
        jitter(r, ram, f + base + 8, 5000.0f);
    }
    wr16(ram, f + 0x42, u16(pick({0xBu, 0xBu, 0u, 0xFu, u32(r.range(0, 0xFFFF))})));
    wr8(ram, f + 0x19D, u8(pick({0u, 0u, 1u})));
}

} // namespace

DIFF_TEST(dist_update, "fn_001A4DE0 vs t4r::fight::dist_update (randomized save-state fighters)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 400);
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

        const u32 p0 = rd32(ram, 0x2A9420), p1 = rd32(ram, 0x2A9424);
        const u32 count = fight::fighter_count(ram);
        const u32 walk = fight::fighter_at(ram, 0);
        auto pick = [&](std::initializer_list<u32> v) {
            return *(v.begin() + size_t(ctx.rng.range(0, int(v.size()) - 1)));
        };
        // The state gate and the demo mode, both directions.
        wr32(ram, 0x357830, pick({rd32(ram, 0x357830), 4u, 5u, 6u, 0xEu, 0xFu, 0x10u, 0u, 2u, 7u, 0x11u}));
        if (ctx.rng.chance(0.35)) {
            wr32(ram, 0x2A8BF8, 9);
            wr32(ram, 0x357D38, 4);
        }
        // The midpoint the snap pivots on.
        jitter(ctx.rng, ram, 0x358090, 6000.0f);
        jitter(ctx.rng, ram, 0x358098, 6000.0f);
        // Opponent pointers: always real fighters (the demo block dereferences them).
        const u32 slot = count ? walk + u32(ctx.rng.range(0, s32(count) - 1)) * kStride : p1;
        wr32(ram, p0 + 0x68, pick({p1, slot}));
        wr32(ram, p1 + 0x68, pick({p0, slot}));
        fuzz_fighter(ctx.rng, ram, p0);
        fuzz_fighter(ctx.rng, ram, p1);
        // Sometimes park p1 right next to p0: the §2.4 clamp only bites when d01 < 40·count.
        if (ctx.rng.chance(0.15)) {
            wr32(ram, p1 + 0xE00, fb(hf(rd32(ram, p0 + 0xE00)) + ctx.rng.uniform(0.f, 30.f)));
            wr32(ram, p1 + 0xE08, fb(hf(rd32(ram, p0 + 0xE08)) + ctx.rng.uniform(0.f, 30.f)));
        }
        // Sometimes shrink the fighter count: the demo block's 7424.0 override at q+0x20C only
        // survives when its q+0x1CC distance loop (i < count) stops before +0x20C, count ≤ 16.
        if (ctx.rng.chance(0.3))
            wr32(ram, 0x3560E0, u32(ctx.rng.range(1, 15)));
        for (u32 k = 0; k < count; k++)
            fuzz_fighter(ctx.rng, ram, walk + k * kStride);
        // Sometimes make the demo block's opponent the demo fighter (recorder base + 0x7E0):
        // only then does the 7424.0 override of §2.5 fire.
        if (rd32(ram, 0x2A8BF8) == 9 && rd32(ram, 0x357D38) == 4 && ctx.rng.chance(0.5)) {
            const u32 q = rd8(ram, p0 + 0x19D) ? p1 : p0;
            wr32(ram, 0x357468, rd32(ram, q + 0x68) - 0x7E0);
        }
        std::memcpy(base.data(), ram.data(), kCompareEnd);

        std::string what_orig;
        ee.call_stack.clear();
        try {
            ee.call(0x001A4DE0, {}, 100'000'000);
        } catch (const std::exception& ex) {
            what_orig = ex.what();
        }
        if (!what_orig.empty()) { // the randomized state trapped the original: not a port failure
            ++skipped;
            continue;
        }
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), kCompareEnd);
        const fight::Ret r = fight::dispatch(ram, 0x001A4DE0, nullptr, 0);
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
