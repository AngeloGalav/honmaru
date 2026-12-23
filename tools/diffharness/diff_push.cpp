// Differential tests for the body push (core/fight/push.cpp, docs/specs/body_push.md): the solver
// 0x1BF318 and its driver 0x1A57E0, on the user's save state with the fields they read randomised.

#include "harness.h"
#include "state_run.h"

#include <vector>

#include "ps2float.h"

namespace t4r::diff {

namespace {

constexpr u32 kP0 = 0x2A9420, kP1 = 0x2A9424;

u32 fb(float v) { return ps2f::from_host(v); }

// Spheres, roots, facings, move flags and the blend counter of P0/P1 around a common centre, so
// overlaps, the facing guard and both output paths all occur.
void random_bodies(std::span<u8> ram, Rng& r) {
    const float cx = r.uniform(-3000, 3000), cy = r.uniform(-200, 200), cz = r.uniform(-3000, 3000);
    const float spread = r.chance(0.5) ? 400.0f : 1200.0f;
    for (u32 slot : {kP0, kP1}) {
        const u32 f = rd32(ram, slot);
        const float rx = cx + r.uniform(-spread, spread), rz = cz + r.uniform(-spread, spread);
        const float ry = r.chance(0.6) ? cy : cy + r.uniform(-500, 500);
        wr32(ram, f + 0xE00, fb(rx));
        wr32(ram, f + 0xE04, fb(ry));
        wr32(ram, f + 0xE08, fb(rz));
        for (u32 i = 0; i < 3; i++)
            wr32(ram, f + 4 * i, r.chance(0.8) ? rd32(ram, f + 0xE00 + 4 * i) : fb(r.uniform(-3000, 3000)));
        for (u32 k = 0; k < 8; k++) {
            const u32 s = f + 0x4B4 + 0x10 * k;
            wr32(ram, s + 0, fb(rx + r.uniform(-250, 250)));
            wr32(ram, s + 4, fb(ry + r.uniform(-250, 250)));
            wr32(ram, s + 8, fb(rz + r.uniform(-250, 250)));
            wr32(ram, s + 0xC, r.chance(0.25) ? (r.chance(0.5) ? 0u : 0x80000000u) : fb(r.uniform(20, 300)));
        }
        const bool same = r.chance(0.15);
        for (u32 i = 0; i < 3; i++)
            wr32(ram, f + 0x538 + 4 * i,
                 same ? rd32(ram, f + 0xE00 + 4 * i) : fb(r.uniform(-1, 1) * 200 + (i == 1 ? ry : i == 0 ? rx : rz)));
        wr16(ram, f + 0xE, u16(r.range(0, 0xFFFF)));
        wr16(ram, f + 0x14C, u16(r.chance(0.2) ? r.range(-3, 3) : 0));
        wr8(ram, rd32(ram, f + 0xC0) + 0x30, u8(r.chance(0.8) ? r.range(1, 3) : 0));
        for (u32 i = 0; i < 3; i++)
            wr32(ram, f + 0x6B0 + 4 * i, fb(r.uniform(-5, 5)));
    }
    // Aligned roots and quarter-turn facings put the folded angle differences exactly on 0x400.
    if (r.chance(0.3)) {
        const u32 a = rd32(ram, kP0), b = rd32(ram, kP1);
        wr32(ram, b + 0xE00, rd32(ram, a + 0xE00));
        for (u32 f : {a, b})
            wr16(ram, f + 0xE, u16(0x4000 * r.range(-2, 2) + r.range(-1, 1) * 16));
    }
    const s64 n[] = {0, 0, 1, 2, 0x10, -1};
    wr32(ram, 0x35784C, u32(s32(n[r.range(0, 5)])));
}

} // namespace

DIFF_TEST(body_push_solver, "fn_001BF318 vs t4r::fight::body_push_solve (save state)") {
    run_state(ctx, 0x1BF318, 400, [](std::span<u8> ram, Rng& r) {
        random_bodies(ram, r);
        const bool swap = r.chance(0.3);
        return std::vector<u32>{rd32(ram, swap ? kP1 : kP0), rd32(ram, swap ? kP0 : kP1)};
    });
}

DIFF_TEST(body_push, "fn_001A57E0 vs t4r::fight::body_push (save state)") {
    run_state(ctx, 0x1A57E0, 300, [](std::span<u8> ram, Rng& r) {
        random_bodies(ram, r);
        if (r.chance(0.1)) {
            wr32(ram, 0x2A8BF8, 9);
            wr32(ram, 0x357D38, 4);
        } else if (r.chance(0.1)) {
            wr32(ram, 0x2A8BF8, 0);
        }
        wr32(ram, 0x354D30, fb(r.uniform(0, 2)));
        wr32(ram, 0x356060, r.chance(0.85) ? 0u : fb(r.uniform(0, 2)));
        for (u32 slot : {kP0, kP1}) {
            const u32 f = rd32(ram, slot);
            wr8(ram, f + 0x25E, r.chance(0.1) ? 1 : 0);
            wr8(ram, f + 0x25C, 0);
            if (r.chance(0.1))
                for (u32 i = 0; i < 0x80; i += 0x10)
                    wr32(ram, f + 0x4B4 + i + 0xC, 0);
        }
        u32 mask = rd32(ram, 0x3579E0) | 0xC0u;
        if (r.chance(0.1))
            mask &= ~(r.chance(0.5) ? 0x40u : 0x80u);
        wr32(ram, 0x3579E0, mask);
        return std::vector<u32>{};
    });
}

} // namespace t4r::diff
