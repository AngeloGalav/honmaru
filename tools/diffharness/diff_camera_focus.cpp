// Differential test for the camera focus pass fn @ 0x1BA7A0 (t4r::fight::camera_focus_update),
// on the user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped
// without it). The fighter modes, view-slot flags, the two limits, the demo gate, the height
// bases, the threshold and the equality constant are randomized so the normal and demo passes,
// the flow-8 raised probe, the limit break, the 0x7FFFFFFF variant and its equality and
// mode-6 paths all fire (facts: docs/specs/camera_focus.md). Slot pointers stay the capture's
// real ones: the port declines a garbage slot the original might never dereference.

#include "harness.h"
#include "state_run.h"

#include <cmath>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "fight/camera_focus.h"
#include "fight/dispatch.h"
#include "fight/fighters.h"
#include "ps2float.h"

namespace t4r::diff {
namespace {

constexpr u32 kCompareEnd = 0x1F00000;
constexpr u32 kStride = 0xF20;

u32 fb(float v) { return ps2f::from_host(v); }
float hf(u32 b) { return ps2f::to_host(b); }

// Jitter a float word, keeping it finite (NaN heights would make the two runs' float
// comparisons diverge on signalling, not on value).
void jitter(Rng& r, std::span<u8> ram, u32 a, float d) {
    float v = hf(rd32(ram, a));
    if (r.chance(0.7))
        v += r.uniform(-d, d);
    if (!(std::fabs(v) < 1e9f))
        v = r.uniform(-5000.0f, 5000.0f);
    wr32(ram, a, fb(v));
}

} // namespace

DIFF_TEST(camera_focus, "fn_001BA7A0 vs t4r::fight::camera_focus_update (randomized save-state fighters)") {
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

        auto pick = [&](std::initializer_list<u32> v) {
            return *(v.begin() + size_t(ctx.rng.range(0, int(v.size()) - 1)));
        };
        // Fighter count: sometimes shrink, sometimes to 0 (the early return's delay-slot store).
        const u32 count0 = fight::fighter_count(ram);
        const u32 count = ctx.rng.chance(0.35) ? u32(ctx.rng.range(0, int(count0))) : count0;
        wr32(ram, 0x3560E0, count);
        const u32 base0 = fight::fighter_at(ram, 0);
        for (u32 i = 0; i < count; i++) {
            const u32 f = base0 + kStride * i;
            // Mode: active (0 < m < 3), the mode-6 record-scan gate, and plain inactive.
            wr32(ram, f + 0x4C, pick({0u, 1u, 2u, 3u, 6u, 7u, rd32(ram, f + 0x4C)}));
            wr32(ram, f + 0x50, pick({0xFu, 0u, rd32(ram, f + 0x50)}));
            wr8(ram, f + 0x19B, u8(pick({0u, 0u, 1u, 255u})));
            for (const u32 b : {0x00u, 0xE00u})
                for (const u32 o : {0u, 4u, 8u})
                    jitter(ctx.rng, ram, f + b + o, 3000.0f);
            const u32 slot = rd32(ram, f + 0xF0C);
            if (slot + 0x5C >= ram.size())
                continue; // leave a bad slot: the port declines, the original traps, skip
            wr32(ram, slot + 0x04, pick({0u, 1u, rd32(ram, slot + 0x04)}));
            wr32(ram, slot + 0x08, pick({0u, 1u, 2u, rd32(ram, slot + 0x08)}));
            wr32(ram, slot + 0x0C, pick({0u, 1u, 2u, rd32(ram, slot + 0x0C)}));
            jitter(ctx.rng, ram, slot + 0x58, 500.0f);
        }
        // The pass gates and limits.
        wr32(ram, 0x3560E8, pick({0u, 1u, 2u, 3u, 5u, rd32(ram, 0x3560E8), 0x7FFFFFFFu}));
        wr32(ram, 0x3560E4, pick({0u, 1u, 3u, rd32(ram, 0x3560E4)}));
        wr32(ram, 0x3560EC, pick({0u, 1u, 2u, 4u, rd32(ram, 0x3560EC)}));
        wr32(ram, 0x3560F0, pick({0u, 1u, rd32(ram, 0x3560F0)})); // the gate the routine always sets
        jitter(ctx.rng, ram, 0x357814, 500.0f);
        // The 0x1BA670 equality path: sometimes make the constant equal the threshold.
        wr32(ram, 0x3560F4, ctx.rng.chance(0.3) ? rd32(ram, 0x357814) : fb(ctx.rng.uniform(-1e4f, 1e4f)));
        jitter(ctx.rng, ram, 0x35506C, 2000.0f);
        jitter(ctx.rng, ram, 0x355070, 2000.0f);
        wr32(ram, 0x357D5C, pick({8u, 0u, 7u, rd32(ram, 0x357D5C)})); // the flow-8 raised probe
        // demo_active() = (0x2A8BF8 == 9 && 0x357D38 == 4): the slot+0x58 y adjust.
        if (ctx.rng.chance(0.35)) {
            wr32(ram, 0x2A8BF8, 9);
            wr32(ram, 0x357D38, 4);
        }
        std::memcpy(base.data(), ram.data(), kCompareEnd);

        std::string what_orig;
        ee.call_stack.clear();
        try {
            ee.call(0x001BA7A0, {}, 100'000'000);
        } catch (const std::exception& ex) {
            what_orig = ex.what();
        }
        if (!what_orig.empty()) { // the randomized state trapped the original: not a port failure
            ++skipped;
            continue;
        }
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), kCompareEnd);
        const fight::Ret r = fight::dispatch(ram, 0x001BA7A0, nullptr, 0);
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
