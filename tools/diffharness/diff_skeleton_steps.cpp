// Differential tests for the pose step's node writers (core/fight/skeleton_steps.cpp,
// docs/specs/skeleton_steps.md), on the user's save states with the animation inputs randomised.
// mid_fight2 (character 4) and tekken_force (character 0x12) carry costume nodes.

#include "harness.h"
#include "state_run.h"

#include <vector>

#include "ps2float.h"

namespace t4r::diff {

namespace {

constexpr u32 kP0 = 0x2A9420, kP1 = 0x2A9424;

u32 fb(float v) { return ps2f::from_host(v); }

u32 pick(std::span<u8> ram, Rng& r) { return rd32(ram, r.chance(0.5) ? kP0 : kP1); }

// Times near the captured ones, blend counts 0..3, the 0x4000 bank flag, and the side caches
// either matching (the cached path) or not.
void random_anim(std::span<u8> ram, Rng& r, u32 f) {
    auto jitter = [&](u32 a, float d) {
        if (r.chance(0.6))
            wr32(ram, a, fb(std::max(0.0f, ps2f::to_host(rd32(ram, a)) + r.uniform(-d, d))));
    };
    jitter(f + 0xEB4, 3), jitter(f + 0xEC4, 3), jitter(f + 0xEC8, 3), jitter(f + 0xEDC, 3);
    for (u32 a : {0xEBAu, 0xED0u, 0xED2u, 0xEE2u})
        if (r.chance(0.7))
            wr16(ram, f + a, u16(r.range(0, 3)));
    for (u32 a : {0xEB8u, 0xECCu, 0xECEu, 0xEE0u})
        if (r.chance(0.2))
            wr16(ram, f + a, u16(rd16(ram, f + a) ^ 0x4000));
    if (r.chance(0.1))
        wr32(ram, f + (r.chance(0.5) ? 0xEACu : 0xED4u), 0);
    const u32 side = rd16(ram, f + 0x3C) & 1;
    for (u32 hand = 0; hand < 2; hand++) {
        const u32 slot = 4 * hand + 8 * side;
        if (r.chance(0.5)) {
            wr32(ram, 0x1D42AC0 + slot, rd32(ram, f + 0xEC4 + 4 * hand));
            wr32(ram, 0x1D42AE0 + slot, rd16(ram, f + 0xED0 + 2 * hand));
            wr32(ram, 0x1D42AD0 + slot, rd16(ram, f + 0xECC + 2 * hand));
            if (r.chance(0.3))
                wr32(ram, 0x1D42AC0 + slot, fb(ps2f::to_host(rd32(ram, f + 0xEC4 + 4 * hand)) + r.uniform(-2e-5f, 2e-5f)));
        }
    }
    wr8(ram, f + 0x271, r.chance(0.5) ? 1 : 0);
    if (r.chance(0.3))
        wr32(ram, 0x357BE0 + 4 * side, fb(r.uniform(-0.5f, 1.5f)));
    if (r.chance(0.3))
        wr32(ram, 0x357BD8 + 4 * side, u32(r.range(0, 3)));
    if (r.chance(0.2))
        wr32(ram, 0x2A8BF8, r.chance(0.5) ? 0u : 9u); // flow_paused reads the game kind
    // Boundaries: the costume counter at 59 / 60 (it wraps above 60.0) and a hand cache time
    // exactly the epsilon away (the cache needs strictly less).
    if (r.chance(0.15))
        wr32(ram, f + 0xEDC, fb(r.chance(0.5) ? 59.0f : 60.0f));
    if (r.chance(0.15)) {
        const u32 hand = u32(r.range(0, 1)), slot = 4 * hand + 8 * side;
        wr32(ram, f + 0xEC4 + 4 * hand, 0);
        wr32(ram, 0x1D42AC0 + slot, rd32(ram, 0x355CC8));
        wr32(ram, 0x1D42AE0 + slot, rd16(ram, f + 0xED0 + 2 * hand));
        wr32(ram, 0x1D42AD0 + slot, rd16(ram, f + 0xECC + 2 * hand));
    }
}

// Character 0x12's costume records: some kinds replaced by the switch's values and the
// 0x44C boundary.
void random_costume_kinds(std::span<u8> ram, Rng& r, u32 f) {
    if (s16(rd16(ram, f + 0x42)) != 0x12)
        return;
    const u32 rig = rd32(ram, f + 0xF08);
    const u32 rec = rd32(ram, rig + 0x204 + 0xB0 * rd32(ram, rig + 0x1EC)) + 0xDE0 + 32 * rd32(ram, rig + 0x180);
    static constexpr u32 kKinds[] = {0x3E8, 0x3E9, 0x3EA, 0x44B, 0x44C, 0x3E7, 0};
    for (s32 i = 0; i < s32(rd32(ram, rig + 0x184)); i++)
        if (r.chance(0.3))
            wr32(ram, rec + 0x20 * u32(i) + 0x1C, kKinds[size_t(r.range(0, 6))]);
}

// A unit-ish direction for the limb rows the solve aims at.
void random_dir(std::span<u8> ram, Rng& r, u32 a) {
    for (u32 i = 0; i < 3; i++)
        wr32(ram, a + 4 * i, fb(r.uniform(-1, 1)));
}

} // namespace

DIFF_TEST(extra_nodes, "fn_00183B88 vs t4r::fight::extra_nodes (save state)") {
    run_state(ctx, 0x183B88, 40, [](std::span<u8> ram, Rng& r) {
        const u32 f = pick(ram, r);
        random_anim(ram, r, f);
        return std::vector<u32>{f};
    });
}

DIFF_TEST(hand_quats, "fn_00184028 vs t4r::fight::hand_quats (save state)") {
    run_state(ctx, 0x184028, 80, [](std::span<u8> ram, Rng& r) {
        const u32 f = pick(ram, r);
        random_anim(ram, r, f);
        return std::vector<u32>{f, u32(r.range(0, 1))};
    });
}

DIFF_TEST(hands, "fn_001842F8 vs t4r::fight::hands (save state)") {
    run_state(ctx, 0x1842F8, 40, [](std::span<u8> ram, Rng& r) {
        const u32 f = pick(ram, r);
        random_anim(ram, r, f);
        return std::vector<u32>{f};
    });
}

DIFF_TEST(costume_nodes, "fn_002586A8 vs t4r::fight::costume_nodes (save state)") {
    run_state(ctx, 0x2586A8, 60, [](std::span<u8> ram, Rng& r) {
        const u32 f = pick(ram, r);
        random_anim(ram, r, f);
        if (r.chance(0.2))
            wr16(ram, f + 0x40, u16(r.chance(0.5) ? 4 : 2));
        if (r.chance(0.5))
            random_costume_kinds(ram, r, f);
        return std::vector<u32>{f};
    });
}

DIFF_TEST(limb_solve, "fn_00251E30 vs t4r::fight::limb_solve (save state)") {
    run_state(ctx, 0x251E30, 60, [](std::span<u8> ram, Rng& r) {
        const u32 f = pick(ram, r);
        const u32 B = rd32(ram, rd32(ram, f + 0xF08) + 0x18C);
        for (u32 row : {0x2D0u, 0x510u, 0x360u, 0x5A0u, 0x480u, 0x6C0u, 0x7E0u, 0xA20u, 0x3F0u, 0x630u, 0x870u, 0xAB0u})
            if (r.chance(0.4))
                random_dir(ram, r, B + row);
        return std::vector<u32>{rd16(ram, f + 0x3C), B};
    });
}

} // namespace t4r::diff
