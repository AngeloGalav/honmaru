// Differential test for the rig builder (core/fight/rig_builder.cpp, docs/specs/rig_builder.md):
// 0x18FD30 on the user's save states (T4R_FIGHT_STATE). The routine is a leaf, so the shared
// runner would do; it is open-coded here only to skip captures whose fighters carry no builder
// block (u32 rig+0x1BC == 0 in tekken_force, team_battle and ko_final_round_match2).
//
// The captures' block+0x34 points at a stale rig_frame stack, so the setup synthesizes a frame
// matrix and its rigid inverse just above the compared RAM (0x1F00000, zeroed by the runner and
// read identically by both builds) and stores that pointer. The fb floats, the gp-relative
// global at 0x3557F4, the camera quad and the skip flag are randomised to widen the branch
// coverage, and in most samples the cloth's shapes too (kind, place and size: the captures only hold
// some of the four kinds); the vertex lists themselves are the capture's real data.

#include "harness.h"
#include "state_run.h"

#include <cstring>
#include <cstdlib>
#include <vector>

#include "fight/dispatch.h"
#include "ps2float.h"

namespace t4r::diff {

namespace {

constexpr u32 kP0 = 0x2A9420, kP1 = 0x2A9424;
constexpr u32 kPointB = 0x2D1A80; // the builder's dead a2, as rig_frame passes it
constexpr u32 kCompareEnd = 0x1F00000; // state_run.cpp's limit
constexpr u32 kFrameScratch = 0x1F00000; // the synthesized frame: above the compared RAM
constexpr u32 kGlobal3557F4 = 0x3557F4; // stage 4's gp-relative float

u32 fb(float v) { return ps2f::from_host(v); }

// A rigid matrix at `a` (rows 0..2 random with w = 0, row 3 = (B, 1.0)) and its rigid inverse at
// a+0x40 (rows 0..2 = the columns, row 3 = −Rᵀ·B), as rig_frame.md §2 leaves them. Exact
// orthonormality is not required: both builds only read these bytes back.
void write_frame(std::span<u8> ram, Rng& r, u32 a) {
    float m[3][3], b[3];
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++)
            m[i][j] = r.uniform(-2.f, 2.f);
        b[i] = r.uniform(-500.f, 500.f);
    }
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            wr32(ram, a + 0x10 * u32(i) + 4 * u32(j), fb(m[i][j]));
    for (int j = 0; j < 3; j++)
        wr32(ram, a + 0x30 + 4 * u32(j), fb(b[j]));
    wr32(ram, a + 0x3C, fb(1.0f));
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++)
            wr32(ram, a + 0x40 + 0x10 * u32(i) + 4 * u32(j), fb(m[j][i]));
        float t = 0.f;
        for (int j = 0; j < 3; j++)
            t -= m[j][i] * b[j];
        wr32(ram, a + 0x70 + 4 * u32(i), fb(t));
    }
    wr32(ram, a + 0x7C, fb(1.0f));
}

// The cloth's shapes (block+0x30): any of the four kinds, about the vertices of their own lists, so
// each handler and its copy run inside, outside, and across a shape's faces and edges.
void random_shapes(std::span<u8> ram, Rng& r, u32 block) {
    const u32 list = rd32(ram, block + 0x30);
    for (u32 i = 0; i < rd32(ram, list); i++) {
        const u32 e = rd32(ram, list + 4 + 4 * i), o = rd32(ram, e);
        if (o == 0)
            continue;
        if (r.chance(0.7))
            wr32(ram, o + 0x124, u32(r.range(0, 3)));
        u32 bone = 0;
        for (u32 k = 0; k < rd32(ram, e + 4); k++) // the lists are {count, first vertex}
            if (const u32 n = rd32(ram, e + 8 + 8 * k); s32(n) > 0 && (bone == 0 || r.chance(0.5)))
                bone = rd32(ram, e + 0xC + 8 * k) + 0x60 * u32(r.range(0, s32(n) - 1));
        if (bone == 0 || r.chance(0.3))
            continue;
        float at[3], size[3];
        for (u32 q = 0; q < 3; q++) {
            size[q] = r.uniform(20.f, 400.f);
            at[q] = ps2f::to_host(rd32(ram, bone + 4 * q)) + size[q] * r.uniform(-1.3f, 1.3f);
        }
        for (u32 row = 0; row < 4; row++)
            for (u32 q = 0; q < 4; q++) {
                const float one = row == q ? 1.f : 0.f;
                wr32(ram, o + 0x20 + 0x10 * row + 4 * q, fb(q == 3 ? one : row == 3 ? at[q] : one * size[q]));
                const float back = q == 3 ? one : row == 3 ? -at[q] / size[q] : one / size[q];
                wr32(ram, o + 0x60 + 0x10 * row + 4 * q, fb(back));
                // where the shape was a frame ago: here, or a little off
                const float off = row == 3 && q < 3 ? r.uniform(-0.6f, 0.6f) : 0.f;
                wr32(ram, o + 0xA0 + 0x10 * row + 4 * q, fb(back + off));
            }
        for (u32 q = 0; q < 3; q++) {
            wr32(ram, o + 4 * q, fb(size[q]));
            wr32(ram, o + 0x10 + 4 * q, fb(1.f / size[q]));
        }
    }
}

// One randomised setup: {block, camera, dead a2}, or empty when no fighter carries a block.
std::vector<u32> setup(std::span<u8> ram, Rng& r) {
    u32 f = rd32(ram, r.chance(0.5) ? kP0 : kP1); // one of the two fighters
    auto block_of = [&](u32 x) {
        const u32 s1 = rd32(ram, rd32(ram, x + 0xF08) + 0x1BC);
        return s1 ? rd32(ram, s1 + 0x1C) : 0u;
    };
    u32 block = block_of(f);
    if (block == 0) {
        const u32 g = rd32(ram, f == rd32(ram, kP0) ? kP1 : kP0);
        if ((block = block_of(g)) != 0)
            f = g;
    }
    if (block == 0)
        return {};
    write_frame(ram, r, kFrameScratch);
    wr32(ram, block + 0x34, kFrameScratch);
    ram[block] = r.chance(0.15) ? 1 : 0; // the skip flag: the second-list path sometimes
    if (const u32 fblk = rd32(ram, block + 0x04))
        for (u32 off : {0x08u, 0x0Cu, 0x14u, 0x18u, 0x1Cu, 0x38u})
            wr32(ram, fblk + off, fb(r.uniform(0.01f, 100.f)));
    wr32(ram, kGlobal3557F4, fb(r.uniform(0.f, 2.f)));
    for (u32 k = 0; k < 4; k++) // the camera quad
        wr32(ram, f + 0x660 + 4 * k, fb(r.uniform(-1000.f, 1000.f)));
    if (r.chance(0.6))
        random_shapes(ram, r, block);
    return {block, f + 0x660, kPointB};
}

void run_builder(DiffContext& ctx, int iters) {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, iters);
    std::vector<u8> orig(kCompareEnd);
    for (int it = 0; it < ctx.iterations; ++it) {
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        ee.clear_probes();
        ee.syscall_nop = true;
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        std::memset(ram.data() + kCompareEnd, 0, Ee::kRamSize - kCompareEnd);
        const std::vector<u32> a = setup(ram, ctx.rng);
        if (a.empty()) {
            ctx.note("skipped: no rig builder block in this capture");
            return;
        }
        const std::vector<u8> base(ram.begin(), ram.end());
        std::vector<Arg> args;
        for (u32 v : a)
            args.push_back(Arg::integer(s64(s32(v))));
        ee.call(0x18FD30, args, 2'000'000'000);
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), base.size());
        use_nested_outside(ee);
        fight::dispatch(ram, 0x18FD30, a.data(), u32(a.size()));
        ctx.sample();
        u32 bad = 0;
        for (u32 x = 0; x < kCompareEnd && bad < 500; x += 4) {
            const u32 o = rd32(ByteSpan(orig), x), p = rd32(ram, x);
            if (o != p) {
                ++bad;
                ctx.expect_eq(u64(o), u64(p), [&] { return "ram @" + hex32(x) + " iter " + std::to_string(it); });
            }
        }
    }
}

} // namespace

DIFF_TEST(rig_builder, "fn_0018FD30 vs t4r::fight::rig_builder (save state)") {
    run_builder(ctx, 200);
}

} // namespace t4r::diff
