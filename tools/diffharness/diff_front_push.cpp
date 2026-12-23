// Differential tests for the front end's list pushes (core/fight/front_push.cpp, docs/specs/menus.md §9),
// on the user's save states (T4R_FIGHT_STATE; the character_select capture has the menu's lists).

#include "harness.h"
#include "state_run.h"

#include "ps2float.h"

namespace t4r::diff {

namespace {

constexpr u32 kCorners = 0x1EF0000, kRgb = 0x1EF0100; // free RAM below the compared limit

u32 fb(float v) { return ps2f::from_host(v); }

// A count: empty, the capture's, random, or at the limit.
void random_count(std::span<u8> ram, Rng& r, u32 at, s32 max) {
    const double p = r.uniform(0, 1);
    if (p < 0.4)
        wr32(ram, at, 0);
    else if (p < 0.6)
        wr32(ram, at, u32(max - r.range(0, 2)));
    else if (p < 0.9)
        wr32(ram, at, u32(r.range(0, max - 1)));
}

void random_corners(std::span<u8> ram, Rng& r) {
    for (u32 k = 0; k < 16; k++)
        wr32(ram, kCorners + 4 * k, u32(r.next()));
    for (u32 k = 0; k < 4; k++)
        ram[kRgb + k] = u8(r.next());
}

u32 random_uv(Rng& r) {
    const double p = r.uniform(0, 1);
    if (p < 0.1)
        return r.chance(0.5) ? 0u : 0x80000000u;
    if (p < 0.8)
        return fb(r.uniform(0, 128));
    return u32(r.next());
}

// A texture number: random, but out of range (the gate) when the capture's table `list` has no valid
// picture headers (a fight capture: the menu's tables are not loaded, and the original would fault).
u32 pick_tex(std::span<u8> ram, Rng& r, u32 list, s32 max) {
    const u32 tab = rd32(ram, 0x1B213C0 + 4 * list);
    bool ok = tab != 0 && tab < 0x2000000 - 32 * 32;
    for (s32 i = 0; ok && i < max; i++) {
        const u32 h = rd32(ram, tab + 32 * u32(i) + 0x18);
        ok = h != 0 && h < 0x2000000 - 0x20;
    }
    return ok ? u32(r.range(0, max + 2)) : u32(max + r.range(0, 3));
}

} // namespace

DIFF_TEST(front_grid_quad_push, "fn_001F2B60 vs t4r::fight::front_grid_quad_push (save state)") {
    run_state_f(ctx, 0x1F2B60, 120, [](std::span<u8> ram, Rng& r) -> StateArgs {
        random_count(ram, r, 0x3568C8, 0x30);
        random_corners(ram, r);
        return {{pick_tex(ram, r, 0x85, 0x1B), u32(r.range(0, 0x3F)), kCorners, u32(r.next()) & 0x1FF},
                {random_uv(r), random_uv(r), fb(r.uniform(0, 1.5))}};
    });
}

DIFF_TEST(front_quad_push, "fn_001F2500 vs t4r::fight::front_quad_push (save state)") {
    run_state_f(ctx, 0x1F2500, 120, [](std::span<u8> ram, Rng& r) -> StateArgs {
        random_count(ram, r, 0x3568C0, 0x40);
        random_corners(ram, r);
        return {{pick_tex(ram, r, 0x7A, 0xF), u32(r.range(0, 0x3F)), kCorners, kRgb},
                {random_uv(r), random_uv(r), fb(r.uniform(0, 1.5))}};
    });
}

DIFF_TEST(front_sprite_push, "fn_001F2430 vs t4r::fight::front_sprite_push (save state)") {
    run_state_f(ctx, 0x1F2430, 80, [](std::span<u8> ram, Rng& r) -> StateArgs {
        random_count(ram, r, 0x3568BC, 0x10);
        return {{u32(r.range(0, 0x11)), u32(r.range(0, 0x3F)), u32(r.next()), u32(r.next()), u32(r.next()),
                 u32(r.range(0, 0x200)), u32(r.range(0, 0x200))},
                {fb(r.uniform(0, 1.5))}};
    });
}

} // namespace t4r::diff
