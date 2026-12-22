// Differential test for the camera view builder fn @ 0x216BB8 (t4r::fight::camera_view_build), on
// the user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped without it).
// The working block's input quads and floats, the roll word (+0x74), the matrix word (+0x78), the
// fov word (+0x60) and float (+0x64), the up-vector source 0x317A60, the backup gate 0x356C20 and
// the flow-mode word are randomized so the roll paths, the matrix rotation, the degenerate up
// guard and the mode-6 tail gate all fire (facts: docs/specs/camera_view.md). The five unported
// callees (0x297C20, 0x298110, 0x2161A8, 0x18D3A0, 0x180498) run as original code in the interpreter
// through the outside hook, in both the original and the port run.

#include "harness.h"
#include "state_run.h"

#include <cmath>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "fight/camera_view.h"
#include "fight/dispatch.h"
#include "ps2float.h"

namespace t4r::diff {
namespace {

constexpr u32 kCompareEnd = 0x1F00000;
Ee* s_ee = nullptr;

u32 fb(float v) { return ps2f::from_host(v); }
float hf(u32 b) { return ps2f::to_host(b); }

// Jitter a float word, keeping it finite (NaN/inf camera inputs would make the two runs' float
// comparisons diverge on signalling, not on value).
void jitter(Rng& r, std::span<u8> ram, u32 a, float d) {
    float v = hf(rd32(ram, a));
    if (r.chance(0.7))
        v += r.uniform(-d, d);
    if (!(std::fabs(v) < 1e9f))
        v = r.uniform(-5000.0f, 5000.0f);
    wr32(ram, a, fb(v));
}

// The port's dispatcher hook: unported callees run as the originals, nested below the port's
// frame — the same addresses the original builder's jal reached.
fight::Ret nested_outside(std::span<u8>, u32 addr, const u32* args, u32 n, const u32* fargs,
                          u32 nf, u32 sp) {
    std::vector<Arg> a;
    for (u32 i = 0; i < n; i++)
        a.push_back(Arg::integer(s64(s32(args[i]))));
    for (u32 i = 0; i < nf; i++)
        a.push_back(Arg::fbits(fargs[i]));
    const CallResult res = s_ee->call_nested(addr, a, sp);
    return fight::Ret{res.v0.lo, res.f0, false};
}

} // namespace

DIFF_TEST(camera_view, "fn_00216BB8 vs t4r::fight::camera_view_build (randomized save-state block)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> orig(kCompareEnd), base(kCompareEnd);
    int skipped = 0;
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
        // §1: the input quads (eye at +0x40, look at +0x50) and the staged fov. The degenerate
        // straight-down case (eye.x == dx and eye.z == dz, §3.3) needs look == eye with eye.x =
        // eye.z = 0, so a third of the iterations build exactly that.
        if (ctx.rng.chance(0.33)) {
            wr32(ram, 0x1CC9660, fb(0.f));
            wr32(ram, 0x1CC9664, fb(ctx.rng.uniform(-500.f, 500.f)));
            wr32(ram, 0x1CC9668, fb(0.f));
            wr32(ram, 0x1CC9670, rd32(ram, 0x1CC9660));
            wr32(ram, 0x1CC9674, rd32(ram, 0x1CC9664));
            wr32(ram, 0x1CC9678, rd32(ram, 0x1CC9668));
        } else {
            for (const u32 o : {0x40u, 0x44u, 0x48u, 0x50u, 0x54u, 0x58u})
                jitter(ctx.rng, ram, 0x1CC9620 + o, 4000.0f);
        }
        wr32(ram, 0x1CC9680, pick({0u, 1u, 0x7FFFu, 0x8000u, 0xFFFFu, 0x10000u,
                                   rd32(ram, 0x1CC9680)}));  // +0x60 → working yaw word +0x30
        wr32(ram, 0x1CC9684, fb(ctx.rng.chance(0.2) ? ctx.rng.uniform(0.f, 179.9f)
                                                    : hf(rd32(ram, 0x1CC9684))));  // +0x64 fov
        // §3.1 roll word: 0 skips; >0x7FFF takes the v1-1 path; 0x10000 is nonzero as u32 but 0 as
        // the u16 the angle uses. §3.2 matrix word.
        wr32(ram, 0x1CC9694, pick({0u, 1u, 0x4000u, 0x7FFFu, 0x8000u, 0xFFFFu, 0x10000u,
                                   rd32(ram, 0x1CC9694)}));
        wr32(ram, 0x1CC9698, pick({0u, 1u, 0x4000u, 0xFFFFu, rd32(ram, 0x1CC9698)}));
        if (ctx.rng.chance(0.15)) { // half-equal §3.3 guard: dx == eye.x but dz != eye.z
            wr32(ram, 0x1CC9698, 0u); // no rotation, so the equality survives to the guard
            const float v = ctx.rng.uniform(-500.f, 500.f);
            wr32(ram, 0x1CC9660, fb(v));
            wr32(ram, 0x1CC9670, fb(2.f * v)); // dx = look.x - eye.x = eye.x
        }
        jitter(ctx.rng, ram, 0x1CC969C, 100.0f);   // +0x7C obj-init float
        jitter(ctx.rng, ram, 0x1CC96A0, 50000.0f); // +0x80 obj-init stack argument
        // §1.4 up-vector source and §5 backup gate; the flow-mode word gates the tail (§5).
        for (const u32 o : {0x00u, 0x04u, 0x08u})
            wr32(ram, 0x317A60 + o, fb(ctx.rng.uniform(-1.f, 1.f)));
        wr32(ram, 0x356C20, pick({0u, 1u}));
        wr32(ram, 0x357D38, pick({6u, 4u, 0u, rd32(ram, 0x357D38)}));
        std::memcpy(base.data(), ram.data(), kCompareEnd);

        std::string what_orig;
        ee.call_stack.clear();
        try {
            ee.call(0x00216BB8, {}, 100'000'000);
        } catch (const std::exception& ex) { // the randomized state trapped the original: not a port failure
            what_orig = ex.what();
        }
        if (!what_orig.empty()) {
            ++skipped;
            continue;
        }
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), kCompareEnd);
        fight::dispatch_set_outside(nested_outside);
        const fight::Ret r = fight::dispatch(ram, 0x00216BB8, nullptr, 0);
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
