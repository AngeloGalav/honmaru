// Differential tests for the secondary chains (core/fight/chains.cpp, docs/specs/chains.md): the
// angle limits 0x18DE68 and the chain step 0x18E1E0, on the user's save states (T4R_FIGHT_STATE).

#include "harness.h"
#include "state_run.h"

#include <cmath>
#include <vector>

#include "ps2float.h"

namespace t4r::diff {

namespace {

constexpr u32 kP0 = 0x2A9420, kP1 = 0x2A9424;
// A work block for 0x18DE68 called alone: free RAM below the compared limit, above the bss.
constexpr u32 kTestW = 0x1EF0000;

u32 fb(float v) { return ps2f::from_host(v); }
float hf(u32 b) { return ps2f::to_host(b); }

void jitter(std::span<u8> ram, Rng& r, u32 a, float d, double p = 0.5) {
    if (r.chance(p))
        wr32(ram, a, fb(hf(rd32(ram, a)) + r.uniform(-d, d)));
}

// Flags: the captured ones or random picks of the bits the routines test (1, 8, 0x20, 0x40, 0x80).
u8 random_flags(Rng& r, u8 orig) {
    if (r.chance(0.4))
        return orig;
    u8 f = 0;
    for (u8 b : {u8(1), u8(8), u8(0x20), u8(0x40), u8(0x80)})
        if (r.chance(0.4))
            f |= b;
    return f;
}

// Limits, gains and the physics floats of a link, jittered (angles in radians).
void random_link(std::span<u8> ram, Rng& r, u32 L) {
    for (u32 o : {0x30u, 0x34u, 0x38u, 0x3Cu})
        if (r.chance(0.3))
            wr32(ram, L + o, fb(r.uniform(-1.6f, 1.6f)));
    for (u32 o : {0x40u, 0x44u, 0x48u})
        jitter(ram, r, L + o, 0.5f, 0.3);
    jitter(ram, r, L + 0x20, 20, 0.3);
    if (r.chance(0.3))
        wr32(ram, L + 0x24, fb(r.uniform(0.5f, 1.0f)));
    if (r.chance(0.3))
        wr32(ram, L + 0x28, fb(r.uniform(0.0f, 1.0f)));
    for (u32 o = 0x10; o < 0x1C; o += 4)
        jitter(ram, r, L + o, 60, 0.4);
}

} // namespace

DIFF_TEST(chain_limits, "fn_0018DE68 vs t4r::fight::chain_limits (save state)") {
    run_state(ctx, 0x18DE68, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const u32 f = rd32(ram, r.chance(0.5) ? kP0 : kP1);
        const u32 skel = rd32(ram, f + 0xF08);
        const u32 count = rd32(ram, skel + 0x180);
        // A chain node and its link when the fighter has one, else any node with the first link.
        const u32 i = count ? u32(r.range(0, s32(count) - 1)) : 0;
        const u32 N = count ? rd32(ram, skel + 0x198) + 0x90 * i : rd32(ram, skel + 0x18C) + 0x90 * 5;
        u32 L = rd32(ram, skel + 0x1C8) + 0x60 * i;
        if (count == 0) // borrow the other fighter's first link
            L = rd32(ram, rd32(ram, rd32(ram, (f == rd32(ram, kP0)) ? kP1 : kP0) + 0xF08) + 0x1C8);
        random_link(ram, r, L);
        // W: the node's local matrix (row 3 = 0,0,0,1), a direction, the translation.
        for (u32 k = 0; k < 0x40; k += 4)
            wr32(ram, kTestW + k, rd32(ram, N + k));
        wr32(ram, kTestW + 0x30, 0), wr32(ram, kTestW + 0x34, 0), wr32(ram, kTestW + 0x38, 0);
        wr32(ram, kTestW + 0x3C, fb(1.0f));
        for (u32 k = 0; k < 0x10; k += 4)
            wr32(ram, kTestW + 0xE0 + k, rd32(ram, N + 0x30 + k));
        for (u32 k = 0; k < 0xC; k += 4)
            wr32(ram, kTestW + 0xC0 + k, fb(r.uniform(-1, 1)));
        wr32(ram, kTestW + 0xD0, r.chance(0.7) ? 0u : fb(r.uniform(-1, 1)));
        if (r.chance(0.2)) // zero components: the zero-angle signs
            wr32(ram, kTestW + 0xC0 + 4 * u32(r.range(0, 2)), 0);
        const u8 flags = random_flags(r, ram[rd32(ram, L + 0x50) + 0x13]);
        return {N, kTestW, L, u32(flags) | (r.chance(0.2) ? 0x100u : 0u)};
    });
}

DIFF_TEST(chains, "fn_0018E1E0 vs t4r::fight::chains (save state)") {
    run_state(ctx, 0x18E1E0, 150, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const u32 f = rd32(ram, r.chance(0.5) ? kP0 : kP1);
        const u32 skel = rd32(ram, f + 0xF08);
        const u32 side = rd32(ram, skel + 0x174);
        const u32 count = rd32(ram, skel + 0x180);
        // Run it: the gate (pad 2 active or the side's enable word), dyn either way.
        wr32(ram, 0x357D8C, r.chance(0.5) ? 1u : 0u);
        wr32(ram, 0x357AD0 + 4 * side, r.chance(0.9) ? 1u : 0u);
        wr32(ram, 0x357AC8 + 4 * side, r.chance(0.5) ? 1u : 0u);
        u32 N = rd32(ram, skel + 0x198), L = rd32(ram, skel + 0x1C8);
        float node_y = 0;
        for (u32 i = 0; i < count; i++, N += 0x90, L += 0x60) {
            node_y = hf(rd32(ram, N + 0x74));
            random_link(ram, r, L);
            const u32 P = rd32(ram, L + 0x50);
            ram[P + 0x13] = random_flags(r, ram[P + 0x13]);
            if (r.chance(0.1))
                wr16(ram, P, 0x3E8);
            if (r.chance(0.1))
                wr32(ram, L + 0x4C, 0);
            const u32 C = rd32(ram, L + 0x4C);
            if (C != 0)
                for (u32 k = 0; k < rd32(ram, C + 4) && k < 8; k++) {
                    const u32 E = rd32(ram, C + 8 + 4 * k);
                    if (r.chance(0.5))
                        wr32(ram, E + 0x124, u32(r.range(0, 3)));
                    // A shape around the link: M2 = M3 map a sphere of radius rad near the node
                    // onto the unit sphere, M1 maps back, so the deep test paths run.
                    if (r.chance(0.6)) {
                        const float L2C = std::abs(hf(rd32(ram, L + 0x2C)));
                        const float rad = L2C * r.uniform(0.3f, 1.5f) + 1.0f;
                        float cen[3];
                        for (u32 q = 0; q < 3; q++)
                            cen[q] = hf(rd32(ram, N + 0x70 + 4 * q)) + r.uniform(-L2C - 5, L2C + 5);
                        for (u32 m : {0x60u, 0xA0u})
                            for (u32 row = 0; row < 4; row++)
                                for (u32 q = 0; q < 4; q++) {
                                    float v = row == q ? (row == 3 ? 1.0f : 1.0f / rad) : 0.0f;
                                    if (row == 3 && q < 3)
                                        v = -cen[q] / rad;
                                    wr32(ram, E + m + 0x10 * row + 4 * q, fb(v));
                                }
                        for (u32 row = 0; row < 4; row++)
                            for (u32 q = 0; q < 4; q++) {
                                float v = row == q ? (row == 3 ? 1.0f : rad) : 0.0f;
                                if (row == 3 && q < 3)
                                    v = cen[q];
                                wr32(ram, E + 0x20 + 0x10 * row + 4 * q, fb(v));
                            }
                    } else if (r.chance(0.5)) {
                        const float s = r.uniform(0.2f, 3.0f);
                        for (u32 m : {0x60u, 0xA0u})
                            for (u32 q = 0; q < 0x30; q += 4)
                                wr32(ram, E + m + q, fb(hf(rd32(ram, E + m + q)) * s));
                    }
                    for (u32 q = 0; q < 0x20; q += 4)
                        jitter(ram, r, E + q, 0.5f, 0.2);
                }
        }
        // The floor near the chain's nodes, so the floor step runs either way.
        const u32 floor_at = 0x1CE6DA0 + 0x54 * (side & 1) + 0x4C;
        if (r.chance(0.6))
            wr32(ram, floor_at, fb(node_y + r.uniform(-150, 150)));
        return {rd32(ram, skel + 0x198), skel, count, f + 0x660};
    });
}

} // namespace t4r::diff
