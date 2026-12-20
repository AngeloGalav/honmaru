// Differential test for the camera quad clamp fn @ 0x21DDA8 (t4r::fight::camera_quad_clamp),
// on the user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped
// without it). The scratch quad, the collision flag, the ground-state code (all 18 switch
// cases), the gp height floats, the curve pairs and the +-max sentinels are randomized so the
// floor/ceiling switches, the curve lookups, the sentinel skips and both clamps fire (facts:
// docs/specs/camera_height.md). Every callee is ported, so the port runs without an outside
// hook.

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
constexpr u32 kTbl = 0x2CA540;  // the camera table the director passes (dead argument)
constexpr u32 kQuad = 0x2D8000; // synthetic camera quad: x, y, z

float hf(u32 b) { return ps2f::to_host(b); }

// Jitter a float word into a finite, stage-plausible range.
void jitter(Rng& r, std::span<u8> ram, u32 a, float d) {
    float v = hf(rd32(ram, a));
    if (r.chance(0.7))
        v += r.uniform(-d, d);
    if (!(std::fabs(v) < 1e9f))
        v = r.uniform(-5000.0f, 5000.0f);
    wr32(ram, a, ps2f::from_host(v));
}

} // namespace

DIFF_TEST(camera_quad_clamp,
          "fn_0021DDA8 vs t4r::fight::camera_quad_clamp (randomized save state)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 300);
    std::vector<u8> orig(kCompareEnd), base(kCompareEnd);
    int skipped = 0, clamped = 0;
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
        // The quad: x/z near the capture's camera position (so the stage walks find geometry),
        // y anywhere in the play volume; the whole quad is compared back.
        wr32(ram, kQuad + 0, rd32(ram, 0x1CC9660));
        wr32(ram, kQuad + 4, rd32(ram, 0x1CC9664));
        wr32(ram, kQuad + 8, rd32(ram, 0x1CC9668));
        jitter(ctx.rng, ram, kQuad + 0, 2000.0f);
        jitter(ctx.rng, ram, kQuad + 4, 6000.0f);
        jitter(ctx.rng, ram, kQuad + 8, 2000.0f);
        // Sometimes park y at the +-max floats: the +max sentinel then meets a +max ceiling
        // result, and the −max one a −max floor, so the sentinel reads are observable.
        wr32(ram, kQuad + 4, pick({rd32(ram, kQuad + 4), 0x7F7FFFFFu, 0xFF7FFFFFu}));
        // The gates: collision off ~1/4 (0, 1 or another value), and the ground-state code
        // over all 18 table entries plus the >= 0x12 default.
        wr32(ram, 0x356C08, pick({0u, 1u, 1u, 2u, u32(ctx.rng.next())}));
        wr32(ram, 0x357D5C, pick({0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u, 17u, 0x12u,
                                  0x40u, u32(ctx.rng.next())}));
        // The gp height floats and the curve pairs (runtime data the switches read).
        for (const u32 a : {0x355754u, 0x355758u, 0x35575Cu, 0x355760u, 0x355764u, 0x355768u,
                            0x35576Cu, 0x355770u, 0x355774u, 0x355778u})
            jitter(ctx.rng, ram, a, 500.0f);
        // A ceiling constant at −max makes the first sentinel read observable (the +max
        // result − 200 never stores, so only a −max ceiling separates the two sentinel words).
        wr32(ram, 0x355764, pick({rd32(ram, 0x355764), 0xFF7FFFFFu}));
        for (const u32 a : {0x356C78u, 0x356C7Cu, 0x356C80u, 0x356C84u, 0x356C88u, 0x356C8Cu,
                            0x356C90u, 0x356C94u})
            jitter(ctx.rng, ram, a, 2000.0f);
        // The sentinels: keep the +-max pair most of the time, sometimes replace them so the
        // skip paths fire on ordinary results (and the +max default stops skipping).
        wr32(ram, 0x356C5C, pick({0x7F7FFFFFu, 0x7F7FFFFFu, 0x7F7FFFFFu, u32(ctx.rng.next())}));
        wr32(ram, 0x356C60, pick({0xFF7FFFFFu, 0xFF7FFFFFu, 0xFF7FFFFFu, u32(ctx.rng.next())}));
        std::memcpy(base.data(), ram.data(), kCompareEnd);

        std::string what_orig;
        ee.call_stack.clear();
        try {
            ee.call(0x0021DDA8, {Arg::ptr(kTbl), Arg::ptr(kQuad)}, 100'000'000);
        } catch (const std::exception& ex) { // the randomized state trapped the original
            what_orig = ex.what();
        }
        if (!what_orig.empty()) {
            ++skipped;
            continue;
        }
        if (rd32(ByteSpan(base), kQuad + 4) != rd32(ram, kQuad + 4))
            ++clamped;
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), kCompareEnd);
        const u32 a0[2] = {kTbl, kQuad};
        const fight::Ret r = fight::dispatch(ram, 0x0021DDA8, a0, 2);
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
    ctx.note(std::to_string(clamped) + " iterations changed the quad y");
}

} // namespace t4r::diff
