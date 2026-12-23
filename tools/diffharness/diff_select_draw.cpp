// Differential tests for the select screen's draw helpers (core/fight/select_draw.cpp, docs/specs/menus.md
// §9.2), on the user's save states (T4R_FIGHT_STATE; character_select has the screen's tables loaded).

#include "harness.h"
#include "state_run.h"

#include "ps2float.h"

namespace t4r::diff {

namespace {

constexpr u32 kScratch = 0x1EF0000; // free RAM below the compared limit
constexpr u32 kPlayers = 0x36C340, kSelectRec = 0x36C410;

u32 fb(float v) { return ps2f::from_host(v); }

// A float: mostly moderate, sometimes zero, tiny, huge or raw bits.
u32 random_float(Rng& r, float span) {
    const double p = r.uniform(0, 1);
    if (p < 0.06)
        return r.chance(0.5) ? 0u : 0x80000000u;
    if (p < 0.1)
        return u32(r.next()) & 0x807FFFFFu; // denormal: read as zero
    if (p < 0.14)
        return (u32(r.next()) & 0x80000000u) | 0x7F000000u | (u32(r.next()) & 0x7FFFFF);
    if (p < 0.18)
        return u32(r.next());
    return fb(float(r.uniform(-span, span)));
}

void random_matrix(std::span<u8> ram, Rng& r, u32 at, float span) {
    for (u32 k = 0; k < 16; k++)
        wr32(ram, at + 4 * k, random_float(r, span));
}

// A list count: empty, at the limit or random.
void random_count(std::span<u8> ram, Rng& r, u32 at, s32 max) {
    const double p = r.uniform(0, 1);
    if (p < 0.4)
        wr32(ram, at, 0);
    else if (p < 0.6)
        wr32(ram, at, u32(max - r.range(0, 2)));
    else if (p < 0.9)
        wr32(ram, at, u32(r.range(0, max - 1)));
}

// True when the capture's texture table `list` holds `n` valid picture headers (a fight capture does
// not: the original would fault on them, so those runs keep the texture out of range).
bool tex_ok(std::span<u8> ram, u32 list, s32 n) {
    const u32 tab = rd32(ram, 0x1B213C0 + 4 * list);
    bool ok = tab != 0 && tab < 0x2000000 - 32 * 32;
    for (s32 i = 0; ok && i < n; i++) {
        const u32 h = rd32(ram, tab + 32 * u32(i) + 0x18);
        ok = h != 0 && h < 0x2000000 - 0x20;
    }
    return ok;
}

void random_corners(std::span<u8> ram, Rng& r) {
    for (u32 k = 0; k < 16; k++)
        wr32(ram, kScratch + 4 * k, u32(r.next()));
    for (u32 k = 0; k < 4; k++)
        ram[kScratch + 0x100 + k] = u8(r.next());
}

} // namespace

DIFF_TEST(front_quad83_push, "fn_001F2830 vs t4r::fight::front_quad83_push (save state)") {
    run_state_f(ctx, 0x1F2830, 100, [](std::span<u8> ram, Rng& r) -> StateArgs {
        random_count(ram, r, 0x3568C4, 8);
        random_corners(ram, r);
        const u32 tex = tex_ok(ram, 0x82, 0x1C) ? u32(r.range(0, 0x1E)) : u32(0x1C + r.range(0, 3));
        return {{tex, u32(r.range(0, 0x3F)), kScratch, kScratch + 0x100},
                {fb(float(r.uniform(0, 400))), fb(float(r.uniform(0, 400))), fb(float(r.uniform(0, 1.5)))}};
    });
}

DIFF_TEST(front_sprite7b_push, "fn_001F2360 vs t4r::fight::front_sprite7b_push (save state)") {
    run_state_f(ctx, 0x1F2360, 80, [](std::span<u8> ram, Rng& r) -> StateArgs {
        random_count(ram, r, 0x3568B8, 0x10);
        return {{u32(r.range(0, 0x11)), u32(r.range(0, 0x3F)), u32(r.next()), u32(r.next()), u32(r.next()),
                 u32(r.range(0, 0x200)), u32(r.range(0, 0x200))},
                {fb(float(r.uniform(0, 1.5)))}};
    });
}

DIFF_TEST(select_portrait_quad, "fn_001F3AF0/1F3BE8 vs the select portrait pushes (save state)") {
    run_state_f(ctx, 0x1F3AF0, 160, [](std::span<u8> ram, Rng& r) -> StateArgs {
        random_count(ram, r, 0x3568C4, 8);
        random_corners(ram, r);
        for (u32 k = 0; k < 3; k++)
            ram[0x3568E0 + k] = u8(r.next());
        static const s32 kPics[] = {-1, -5, 0xC, 0xE, 0x12, 0xD, 0x11, 0x19};
        s32 pic = r.chance(0.5) ? kPics[r.range(0, 7)] : s32(r.range(0, 0x1D));
        if (!tex_ok(ram, 0x82, 0x1C) && pic >= 0)
            pic = 0x1C + s32(r.range(0, 2)); // out of range: the push does nothing
        return {{r.chance(0.85) ? 1u : 0u, u32(r.range(0, 2)), u32(pic), kScratch}, {fb(float(r.uniform(0, 1.5)))}};
    });
    run_state_f(ctx, 0x1F3BE8, 60, [](std::span<u8> ram, Rng& r) -> StateArgs {
        random_count(ram, r, 0x3568C4, 8);
        random_corners(ram, r);
        if (!tex_ok(ram, 0x82, 0x1C))
            wr32(ram, 0x3568C4, 8); // the list is full: no texture lookup
        return {{kScratch, kScratch + 0x100}, {fb(float(r.uniform(0, 1.5)))}};
    });
}

DIFF_TEST(select_seen, "fn_001F21B8/1F22A8/1F22B0 vs the select seen bits (save state)") {
    run_state(ctx, 0x1F21B8, 200, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        static const s32 kStates[] = {3, 5, 6, 7, 8, 0xE, 0xA, 0xF, 4, 9, 2, 0x10, 0, -1};
        for (u32 i = 0; i < 2; i++) {
            const u32 rec = kPlayers + 0x68 * i;
            ram[rec + 0x20] = u8(kStates[r.range(0, 13)]);
            wr32(ram, 0x357908 + 4 * i, u32(kStates[r.range(0, 13)]));
            wr32(ram, 0x357900 + 4 * i, r.chance(0.6) ? 0u : 1u);
            wr32(ram, rec, r.chance(0.3) ? 8u : u32(r.range(0, 40)));
        }
        wr32(ram, 0x3578FC, r.chance(0.5) ? 0u : u32(r.next()));
        return {};
    });
    run_state(ctx, 0x1F22A8, 10, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        wr32(ram, 0x3578FC, u32(r.next()));
        return {};
    });
    run_state(ctx, 0x1F22B0, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        wr32(ram, 0x3578FC, u32(r.next()));
        return {u32(r.range(0, 40))};
    });
}

DIFF_TEST(select_tables, "the select table getters (0x1E2FC0, 0x1E2F50, 0x1E2DA0, 0x24F0D8.., 0x1E9EE8)") {
    run_state(ctx, 0x1E2FC0, 80, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const u32 e = 0x30E100 + 0x1C * u32(r.range(0, 0x6F));
        if (r.chance(0.3)) // an id from the table, or near it, sometimes negative
            return {u32(s32(s16(rd16(ram, e))))};
        return {r.chance(0.5) ? u32(r.range(-3, 0x40)) : u32(r.next())};
    });
    run_state(ctx, 0x1E2F50, 80, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        s32 a = s32(r.range(-2, 0x18));
        const u32 ptr = rd32(ram, 0x2BA620 + 12 * u32(a));
        if (a < 0 && !(ptr > 0x100000 && ptr < 0x1F00000))
            a = 0x15 + s32(r.range(0, 2)); // a negative row with no pointer there: take the clamp path
        return {u32(a), u32(r.range(0, 0x18))};
    });
    run_state(ctx, 0x1E2DA0, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        return {u32(r.range(0, 0x6F)), u32(r.range(0, 3)), u32(r.range(0, 3)), u32(r.next())};
    });
    static const u32 kIdx[] = {0x24F0D8, 0x24F0F0, 0x24F108, 0x1E9EE8, 0x1E30B8};
    for (u32 a : kIdx)
        run_state(ctx, a, 30, [](std::span<u8>, Rng& r) -> std::vector<u32> { return {u32(r.range(0, 0x20))}; });
    run_state(ctx, 0x24F120, 40, [](std::span<u8>, Rng& r) -> std::vector<u32> {
        return {r.chance(0.7) ? u32(r.range(0, 0x30)) : u32(r.next())};
    });
}

DIFF_TEST(select_record, "the select record getters (0x1E4FD8, 0x1E4FE8, 0x1E50D0.., 0x1E50F0, 0x1F7A50)") {
    static const u32 kGet[] = {0x1E4FD8, 0x1E4FE8, 0x1E50D0, 0x1E51A0, 0x1E51C0, 0x1E51E0, 0x1E5200, 0x1E5220};
    for (u32 a : kGet)
        run_state(ctx, a, 6, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            for (u32 k = 0; k < 0xA0; k += 4)
                wr32(ram, kSelectRec + k, u32(r.next()));
            return {};
        });
    run_state(ctx, 0x1E50F0, 160, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        wr32(ram, 0x357D38, u32(r.range(0, 12)));
        wr32(ram, 0x2A8BF8, u32(r.range(0, 10)));
        ram[0x2A8C1F] = u8(r.range(0, 4));
        wr32(ram, kSelectRec + 0x84, u32(r.next()));
        return {};
    });
    run_state(ctx, 0x1F7A50, 20, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        wr32(ram, 0x3568D4, u32(r.next()));
        return {};
    });
}

DIFF_TEST(select_small_writes, "0x1FEA00, 0x1FEA10, 0x1FEA20, 0x250C78, 0x24F148") {
    run_state(ctx, 0x1FEA00, 10, [](std::span<u8>, Rng& r) -> std::vector<u32> { return {u32(r.next())}; });
    run_state(ctx, 0x1FEA10, 10, [](std::span<u8>, Rng& r) -> std::vector<u32> { return {u32(r.next())}; });
    run_state_f(ctx, 0x1FEA20, 60, [](std::span<u8>, Rng& r) -> StateArgs { return {{}, {random_float(r, 2)}}; });
    run_state(ctx, 0x250C78, 80, [](std::span<u8>, Rng& r) -> std::vector<u32> {
        const u32 n = r.chance(0.2) ? 0u : r.chance(0.2) ? u32(r.range(-40, -1)) : u32(r.range(1, 300));
        return {n, u32(r.range(0, 0x1FF)), u32(r.range(0, 0x1FF)), u32(r.range(0, 0x1FF))};
    });
    run_state_f(ctx, 0x24F148, 120, [](std::span<u8> ram, Rng& r) -> StateArgs {
        if (r.chance(0.5)) // the bounds, in either order
            for (u32 k = 0; k < 3; k++)
                wr32(ram, 0x355AE0 + 4 * k, fb(float(r.uniform(-400, 400))));
        const u32 a = rd32(ram, 0x355AE0), c = rd32(ram, 0x355AE8);
        const double p = r.uniform(0, 1);
        const u32 f = p < 0.2 ? a : p < 0.4 ? c : random_float(r, 600);
        return {{}, {f}};
    });
}

DIFF_TEST(select_matrices, "fn_001D5A20/1D5D40/1D5D90 vs the select matrix helpers (save state)") {
    run_state(ctx, 0x1D5A20, 120, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_matrix(ram, r, kScratch, 100);
        for (u32 k = 0; k < 3; k++)
            wr32(ram, kScratch + 0x80 + 4 * k, random_float(r, 7));
        const u32 dst = r.chance(0.3) ? kScratch : kScratch + 0x40;
        return {dst, kScratch, kScratch + 0x80};
    });
    run_state(ctx, 0x1D5D40, 120, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_matrix(ram, r, kScratch, 4);
        for (u32 k = 0; k < 4; k++)
            wr32(ram, kScratch + 0x40 + 4 * k, random_float(r, 500));
        if (r.chance(0.2)) // a w row that cancels: the divide by (near) zero
            for (u32 k = 0; k < 4; k++)
                wr32(ram, kScratch + 0xC + 0x10 * k, r.chance(0.5) ? 0u : 0x80000000u);
        return {kScratch + 0x80, kScratch, kScratch + 0x40, r.chance(0.5) ? 1u : 0u};
    });
    run_state(ctx, 0x1D5D90, 80, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_matrix(ram, r, kScratch, 4);
        for (u32 k = 0; k < 4 * 6; k++)
            wr32(ram, kScratch + 0x40 + 4 * k, random_float(r, 500));
        return {kScratch + 0x100, kScratch, kScratch + 0x40, u32(r.range(-1, 6)), r.chance(0.5) ? 1u : 0u};
    });
}

DIFF_TEST(select_grid, "fn_001F42C8 vs t4r::fight::select_grid (save state)") {
    run_state(ctx, 0x1F42C8, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        if (!tex_ok(ram, 0x85, 0x1B)) // a fight capture: the grid list stays full, no texture lookups
            wr32(ram, 0x3568C8, 0x30);
        else
            random_count(ram, r, 0x3568C8, 0x30);
        for (u32 i = 0; i < 20; i++) {
            const u32 S = 0x397850 + 0x190 * i;
            if (r.chance(0.7))
                wr32(ram, S + 0xF0, u32(r.range(0, 9)));
            if (r.chance(0.5))
                wr32(ram, S + 0xF4, u32(r.range(-2, 0x3C)));
            if (r.chance(0.5))
                wr32(ram, S + 0xFC, r.chance(0.3) ? 0u : fb(float(r.uniform(-4, 8)))); // 0: cosf = 1
            if (r.chance(0.3))
                wr32(ram, S + 0x108, fb(float(r.uniform(0, 2))));
        }
        u32 f = rd32(ram, 0x3578F4);
        if (r.chance(0.5))
            f ^= 8;
        if (r.chance(0.4))
            f ^= 0x200;
        wr32(ram, 0x3578F4, f);
        for (u32 p = 0; p < 2; p++) {
            const u32 rec = kPlayers + 0x68 * p;
            if (r.chance(0.6))
                ram[rec + 0x20] = u8(r.chance(0.6) ? (r.chance(0.5) ? 3 : 10) : r.range(0, 15));
            if (r.chance(0.6))
                wr32(ram, rec, u32(r.range(0, 21)));
        }
        if (r.chance(0.5))
            wr32(ram, 0x3578FC, u32(r.next()));
        // The static tables the picture choice reads (all in RAM): cell slot ids, the unlock routines
        // (only the two trivial ones), and the picture numbers (0x14 has its own rule).
        if (r.chance(0.4))
            for (u32 i = 0; i < 20; i++)
                if (r.chance(0.3))
                    wr16(ram, 0x30F078 + 6 * i, u16(r.range(0x12, 0x17)));
        if (r.chance(0.5))
            for (u32 k = 0; k < 0x70; k++)
                wr32(ram, 0x30E118 + 0x1C * k, r.chance(0.5) ? 0x1E2C80u : 0x1E2C88u);
        if (r.chance(0.5))
            for (u32 k = 0; k < 0x20; k++)
                if (r.chance(0.3))
                    wr32(ram, 0x329F3C + 16 * k, 0x14);
        if (r.chance(0.3)) // pause the ticks (0x1A8F70 reads these two words)
            wr32(ram, 0x3580AC, r.chance(0.5) ? 1u : 0u), wr32(ram, 0x3580A0, 0);
        return {kPlayers, kPlayers + 0x68};
    });
}

DIFF_TEST(select_panels, "fn_001F3C28 vs t4r::fight::select_panels (save state)") {
    run_state(ctx, 0x1F3C28, 120, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        if (!tex_ok(ram, 0x82, 0x1C)) // a fight capture: list 0x83 stays full, no texture lookups
            wr32(ram, 0x3568C4, 8);
        else
            random_count(ram, r, 0x3568C4, 8);
        for (u32 i = 0; i < 2; i++) {
            const u32 B = 0x397530 + 0x190 * i, P = kPlayers + 0x68 * i;
            if (r.chance(0.8))
                wr32(ram, B + 0xF0, u32(r.range(0, 9)));
            if (r.chance(0.5))
                wr32(ram, B + 0xF4, u32(r.range(-1, 0x1E)));
            if (r.chance(0.5))
                wr32(ram, B + 0xFC, r.chance(0.2) ? 0u : fb(float(r.uniform(-4, 8))));
            if (r.chance(0.5))
                wr32(ram, B + 0x104, r.chance(0.3) ? 0xFFFFFFFFu : u32(r.range(0, 0x1B)));
            if (r.chance(0.5))
                wr32(ram, B + 0x108, u32(r.range(0, 0x1B)));
            if (r.chance(0.7))
                ram[P + 0x20] = u8(r.range(0, 17));
            if (r.chance(0.5))
                wr32(ram, P, u32(r.range(0, 21)));
            if (r.chance(0.5))
                wr32(ram, P + 8, u32(r.range(0, 0x18)));
            if (r.chance(0.3))
                wr32(ram, P + 0x10, u32(r.range(0, 0x40)));
            if (r.chance(0.3))
                wr32(ram, 0x357D84 + 4 * i, r.chance(0.5) ? 1u : 0u);
        }
        u32 f = rd32(ram, 0x3578F4);
        if (r.chance(0.3))
            f ^= 0x100;
        if (r.chance(0.5))
            f ^= 4;
        wr32(ram, 0x3578F4, f);
        if (r.chance(0.5))
            wr32(ram, 0x3568D4, r.chance(0.5) ? 0u : 1u);
        if (r.chance(0.4))
            ram[0x2A8C06] = u8(r.range(0, 2));
        if (r.chance(0.3))
            for (u32 i = 0; i < 20; i++)
                if (r.chance(0.3))
                    wr16(ram, 0x30F078 + 6 * i, u16(r.range(0x12, 0x17)));
        if (r.chance(0.5))
            for (u32 k = 0; k < 0x70; k++)
                wr32(ram, 0x30E118 + 0x1C * k, r.chance(0.5) ? 0x1E2C80u : 0x1E2C88u);
        if (r.chance(0.5)) { // picture numbers at and past the limits
            static const u32 kPics[] = {0x14, 0x1B, 0x1C, 0x1D, 0x40};
            for (u32 k = 0; k < 0x20; k++)
                if (r.chance(0.3))
                    wr32(ram, 0x329F38 + 16 * k, kPics[r.range(0, 4)]);
        }
        if (r.chance(0.5)) // the panel's own colour, unlike the pictures' table
            for (u32 k = 0; k < 3; k++)
                ram[0x3568E0 + k] = u8(r.next());
        for (u32 i = 0; i < 2; i++) // the player's own cell id, at the 0x15 bound
            if (r.chance(0.4)) {
                const u32 cell = rd32(ram, kPlayers + 0x68 * i);
                if (cell < 20)
                    wr16(ram, 0x30F078 + 6 * cell, u16(r.range(0x13, 0x16)));
            }
        if (r.chance(0.3))
            wr32(ram, 0x3580AC, r.chance(0.5) ? 1u : 0u), wr32(ram, 0x3580A0, 0);
        return {kPlayers, kPlayers + 0x68};
    });
}

DIFF_TEST(select_cursors, "fn_001F4888 vs t4r::fight::select_cursors (save state)") {
    run_state(ctx, 0x1F4888, 100, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        if (!tex_ok(ram, 0x7A, 0xF)) // a fight capture: the lists stay full, no texture lookups
            wr32(ram, 0x3568C0, 0x40), wr32(ram, 0x3568BC, 0x10);
        else
            random_count(ram, r, 0x3568C0, 0x40), random_count(ram, r, 0x3568BC, 0x10);
        for (u32 i = 0; i < 2; i++) {
            const u32 B = 0x399790 + 0x190 * i, P = kPlayers + 0x68 * i;
            if (r.chance(0.7))
                wr32(ram, B + 0xF0, u32(r.range(0, 3)));
            if (r.chance(0.5))
                wr32(ram, B + 0xE0, fb(float(r.uniform(-4, 8))));
            if (r.chance(0.5))
                wr32(ram, B + 0x88, fb(float(r.uniform(-500, 500))));
            if (r.chance(0.4))
                wr32(ram, B + 0x108, u32(r.range(0, 19)));
            if (r.chance(0.4)) // the cursor's position, unlike the cells' (all four words are copied)
                for (u32 k = 0; k < 4; k++)
                    wr32(ram, B + 0x90 + 4 * k, fb(float(r.uniform(-300, 300))));
            if (r.chance(0.7)) {
                static const u8 kSt[] = {2, 3, 10, 10, 4, 1, 11};
                ram[P + 0x20] = kSt[r.range(0, 6)];
                ram[P + 0x21] = r.chance(0.2) ? 9 : u8(r.range(0, 3));
            }
            if (r.chance(0.6))
                wr32(ram, P, u32(r.range(0, 19)));
        }
        if (r.chance(0.5))
            wr32(ram, 0x3578F4, rd32(ram, 0x3578F4) ^ 0x80000);
        if (r.chance(0.3))
            for (u32 k = 0; k < 3; k++)
                wr32(ram, 0x3551C0 + 4 * k, fb(float(r.uniform(0.01, 2))));
        if (r.chance(0.3))
            wr32(ram, 0x3580AC, r.chance(0.5) ? 1u : 0u), wr32(ram, 0x3580A0, 0);
        return {kPlayers, kPlayers + 0x68};
    });
}

DIFF_TEST(front_quad80_push, "fn_001F2E70 vs t4r::fight::front_quad80_push (save state)") {
    run_state_f(ctx, 0x1F2E70, 100, [](std::span<u8> ram, Rng& r) -> StateArgs {
        random_count(ram, r, 0x3568CC, 4);
        random_corners(ram, r);
        const u32 tex = tex_ok(ram, 0x7F, 0x18) ? u32(r.range(0, 0x1A)) : u32(0x18 + r.range(0, 3));
        return {{tex, u32(r.range(0, 0x3F)), kScratch},
                {fb(float(r.uniform(0, 400))), fb(float(r.uniform(0, 400))), fb(float(r.uniform(0, 1.5)))}};
    });
}

DIFF_TEST(select_name_plate, "fn_001F4DA8 vs t4r::fight::select_name_plate (save state)") {
    run_state_f(ctx, 0x1F4DA8, 100, [](std::span<u8> ram, Rng& r) -> StateArgs {
        // Where a texture table is not loaded (fight captures) its list stays full or its texture out of range.
        const bool tex = tex_ok(ram, 0x7F, 0x18);
        if (!tex_ok(ram, 0x7A, 0xF))
            wr32(ram, 0x3568C0, 0x40);
        else
            random_count(ram, r, 0x3568C0, 0x40);
        random_count(ram, r, 0x3568CC, 4);
        const u32 x = kScratch + 0x200, y = kScratch + 0x400;
        random_matrix(ram, r, x, 2);
        random_matrix(ram, r, y, 2);
        for (u32 k = 0; k < 3; k++) {
            wr32(ram, x + 0x80 + 4 * k, fb(float(r.uniform(-3.2, 3.2))));
            wr32(ram, y + 0x80 + 4 * k, fb(float(r.uniform(-3.2, 3.2))));
        }
        for (u32 k = 0; k < 4; k++) {
            wr32(ram, x + 0x90 + 4 * k, fb(float(k == 3 ? 1 : r.uniform(-300, 300))));
            wr32(ram, y + 0x90 + 4 * k, fb(float(k == 3 ? 1 : r.uniform(-300, 300))));
        }
        if (r.chance(0.5))
            for (u32 k = 0; k < 24; k++)
                wr32(ram, 0x310000 + 4 * k, u32(r.range(0, 7)));
        if (r.chance(0.5))
            for (u32 k = 0; k < 0x30; k++)
                wr32(ram, 0x30FEC0 + 4 * k, fb(float(r.uniform(-100, 100))));
        if (r.chance(0.3))
            for (u32 k = 0; k < 3; k++)
                wr32(ram, 0x3551CC + 4 * k, fb(float(r.uniform(0.1, 400))));
        for (u32 k = 0; k < 3; k++)
            ram[0x3568E0 + k] = u8(r.next());
        static const s32 kPics[] = {-1, 0, 3, 0x10, 0x17};
        s32 pic = kPics[r.range(0, 4)];
        if (!tex && pic >= 0)
            pic = 0x18 + s32(r.range(0, 2));
        const s32 colour = r.chance(0.1) ? -1 : s32(r.range(0, 3));
        return {{x, y, u32(pic), u32(colour)}, {fb(float(r.uniform(0, 1.5)))}};
    });
}

DIFF_TEST(select_name_plates, "fn_001F5228 vs t4r::fight::select_name_plates (save state)") {
    run_state(ctx, 0x1F5228, 160, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        // Where a texture table is not loaded (fight captures) its list stays full.
        if (!tex_ok(ram, 0x7A, 0xF))
            wr32(ram, 0x3568C0, 0x40);
        else
            random_count(ram, r, 0x3568C0, 0x40);
        if (!tex_ok(ram, 0x7F, 0x18))
            wr32(ram, 0x3568CC, 4);
        else
            random_count(ram, r, 0x3568CC, 4);
        static const u8 kSt[] = {2, 3, 4, 8, 9, 10, 10, 11, 11, 12, 14, 15, 1, 16};
        for (u32 i = 0; i < 2; i++) {
            const u32 P = kPlayers + 0x68 * i, Q = 0x399AB0 + 0x190 * i;
            if (r.chance(0.8))
                ram[P + 0x20] = kSt[r.range(0, 13)];
            if (r.chance(0.5))
                wr32(ram, P, u32(r.range(0, 19)));
            if (r.chance(0.4))
                wr32(ram, P + 8, u32(r.range(0, 0x1C)));
            if (r.chance(0.4))
                wr32(ram, P + 0x10, u32(r.range(0, 0x1C)));
            if (r.chance(0.8))
                wr32(ram, Q + 0xF0, u32(r.range(0, 6)));
            if (r.chance(0.6))
                wr32(ram, Q + 0xF4, u32(r.range(-1, 13)));
            if (r.chance(0.6))
                wr32(ram, Q + 0xFC, fb(float(r.uniform(-1, 4))));
            for (u32 k = 0; k < 4; k++)
                if (r.chance(0.5))
                    wr32(ram, Q + 0x104 + 4 * k, r.chance(0.3) ? ~0u : u32(r.range(0, 0x17)));
            if (r.chance(0.3))
                wr32(ram, 0x397260 + 0xF0 * i + 0x84, fb(float(r.uniform(-2, 2))));
        }
        if (r.chance(0.5))
            for (u32 n = 0; n < 20; n++)
                wr16(ram, 0x30F078 + 6 * n, u16(0x12 + r.range(0, 5)));
        if (r.chance(0.5))
            wr32(ram, 0x3578F4, rd32(ram, 0x3578F4) ^ (r.chance(0.5) ? 0x10u : 0x200u));
        if (r.chance(0.5))
            ram[0x2A8C06] = u8(r.range(0, 2));
        if (r.chance(0.5)) // the unlock routines behind 0x1E2DA0 (only the two trivial ones)
            for (u32 k = 0; k < 0x70; k++)
                wr32(ram, 0x30E118 + 0x1C * k, r.chance(0.5) ? 0x1E2C80u : 0x1E2C88u);
        if (r.chance(0.6)) { // picture and colour numbers at and past the limits
            static const u32 kPics[] = {0x14, 0x14, 0x17, 0x18, 0x19, 0x40};
            static const u32 kCols[] = {0x1B, 0x1C, 0x1D, 0x40};
            for (u32 k = 0; k < 0x20; k++) {
                if (r.chance(0.4))
                    wr32(ram, 0x329F34 + 16 * k, kPics[r.range(0, 5)]);
                if (r.chance(0.3))
                    wr32(ram, 0x329F38 + 16 * k, kCols[r.range(0, 3)]);
            }
        }
        if (r.chance(0.3))
            for (u32 k = 0; k < 10; k++)
                wr32(ram, 0x3551D8 + 4 * k, fb(float(r.uniform(-2, 4))));
        if (r.chance(0.3))
            wr32(ram, 0x3580AC, r.chance(0.5) ? 1u : 0u), wr32(ram, 0x3580A0, 0);
        return {kPlayers, kPlayers + 0x68};
    });
}

DIFF_TEST(select_headers, "fn_001F57C8 vs t4r::fight::select_headers (save state)") {
    run_state(ctx, 0x1F57C8, 150, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        random_count(ram, r, 0x3568BC, 0x10);
        for (u32 k = 0; k < 3; k++) {
            const u32 S = 0x397020 + 0x34 * k;
            if (r.chance(0.8))
                wr32(ram, S + 0x28, u32(r.range(0, 7)));
            if (r.chance(0.6))
                wr32(ram, S + 0x2C, u32(r.range(-1, 4)));
            if (r.chance(0.6))
                wr32(ram, S + 0x30, fb(float(r.uniform(-1, 4))));
            if (r.chance(0.4))
                wr32(ram, S + 0x1C, fb(float(r.uniform(0, 1.5))));
            if (r.chance(0.3))
                wr32(ram, S, u32(r.range(0, 0x10)));
            if (r.chance(0.3))
                for (u32 w = 1; w < 7; w++)
                    wr32(ram, S + 4 * w, u32(r.next()));
        }
        const u32 flip[] = {1, 0x200, 0x10000};
        for (u32 f : flip)
            if (r.chance(0.4))
                wr32(ram, 0x3578F4, rd32(ram, 0x3578F4) ^ f);
        if (r.chance(0.3))
            for (u32 k = 0; k < 5; k++)
                wr32(ram, 0x355200 + 4 * k, fb(float(r.uniform(-1, 4))));
        if (r.chance(0.3))
            wr32(ram, 0x3580AC, r.chance(0.5) ? 1u : 0u), wr32(ram, 0x3580A0, 0);
        return {};
    });
}

DIFF_TEST(front_quad89_push, "fn_001F3170 / 1F3470 vs t4r::fight::front_quad89_push / _uv_push (save state)") {
    run_state_f(ctx, 0x1F3170, 100, [](std::span<u8> ram, Rng& r) -> StateArgs {
        random_count(ram, r, 0x3568D0, 0x10);
        random_corners(ram, r);
        const u32 tex = tex_ok(ram, 0x88, 0x28) ? u32(r.range(0, 0x2A)) : u32(0x28 + r.range(0, 3));
        return {{tex, u32(r.range(0, 0x3F)), kScratch},
                {fb(float(r.uniform(0, 400))), fb(float(r.uniform(0, 400))), fb(float(r.uniform(0, 1.5)))}};
    });
    run_state_f(ctx, 0x1F3470, 160, [](std::span<u8> ram, Rng& r) -> StateArgs {
        random_count(ram, r, 0x3568D0, 0x10);
        random_corners(ram, r);
        const u32 tex = tex_ok(ram, 0x88, 0x28) ? u32(r.range(0, 0x2A)) : u32(0x28 + r.range(0, 3));
        auto uv = [&] { // zero (either sign) reads as 0.5
            const double p = r.uniform(0, 1);
            return p < 0.15 ? 0u : p < 0.2 ? 0x80000000u : fb(float(r.uniform(0, 400)));
        };
        return {{tex, u32(r.range(0, 0x3F)), kScratch}, {uv(), uv(), uv(), uv(), fb(float(r.uniform(0, 1.5)))}};
    });
}

DIFF_TEST(select_stage_panel, "fn_001F5B30 vs t4r::fight::select_stage_panel (save state)") {
    run_state(ctx, 0x1F5B30, 200, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        if (!tex_ok(ram, 0x88, 0x28)) // a fight capture: the list stays full, no texture lookups
            wr32(ram, 0x3568D0, 0x10);
        else
            random_count(ram, r, 0x3568D0, 0x10);
        const u32 R = kSelectRec, T = 0x39A8C0;
        wr32(ram, R + 0x94, r.chance(0.08) ? 0u : r.chance(0.3) ? 2u : 1u); // the mode
        wr32(ram, R + 0x98, r.chance(0.5) ? 1u : 0u);                      // the side
        wr32(ram, R + 0x88, u32(r.range(0, 5)));
        wr32(ram, R + 0x80, u32(r.range(-2, 6)));
        wr32(ram, R + 0x10, u32(r.range(-1, 18)));
        for (u32 k = 0; k < 6; k++)
            wr32(ram, R + 0x14 + 4 * k, u32(r.range(-2, 18)));
        wr32(ram, 0x357D5C, u32(r.range(-2, 18)));
        if (r.chance(0.8)) { // the variant from R+0x84
            wr32(ram, 0x2A8BF8, 7);
            wr32(ram, R + 0x84, u32(r.range(-1, 3)));
        }
        if (r.chance(0.6)) {
            static const u32 kSt[] = {0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 4, 4, 5, 6};
            wr32(ram, T, kSt[r.range(0, 13)]);
        }
        if (r.chance(0.6))
            wr32(ram, T + 4, u32(r.range(-1, 13)));
        if (r.chance(0.6))
            wr32(ram, T + 8, fb(float(r.uniform(-1, 4))));
        if (r.chance(0.5))
            wr32(ram, T + 0xC, fb(float(r.uniform(0, 1.2))));
        if (r.chance(0.6))
            wr32(ram, T + 0x10, u32(r.range(-1, 5)));
        if (r.chance(0.6)) {
            wr32(ram, T + 0x14, u32(r.range(0, 16)));
            wr32(ram, T + 0x18, u32(r.range(0, 0x2A)));
            wr32(ram, T + 0x1C, u32(r.range(0, 1))); // groups often equal: the wipe's direction 2 / 3
            wr32(ram, T + 0x20, r.chance(0.4) ? rd32(ram, R + 0x84) : u32(r.range(-1, 3)));
            wr32(ram, T + 0x28, u32(r.range(0, 0x2A)));
        }
        if (r.chance(0.5))
            wr32(ram, T + 0x34, u32(r.range(0, 4)));
        if (r.chance(0.4))
            for (u32 k = 0; k < 8; k++)
                wr32(ram, T + 0x38 + 4 * k, fb(float(r.uniform(-200, 300))));
        for (u32 i = 0; i < 2; i++) {
            const u32 P = kPlayers + 0x68 * i;
            if (r.chance(0.5))
                ram[P + 0x22] = r.chance(0.6) ? 0 : u8(r.range(1, 0xFF));
            if (r.chance(0.5))
                ram[P + 0x20] = r.chance(0.5) ? 7 : u8(r.range(2, 11));
        }
        if (r.chance(0.5))
            wr32(ram, 0x3578F0, fb(float(r.uniform(-4, 8))));
        if (r.chance(0.4))
            wr32(ram, 0x3578F4, rd32(ram, 0x3578F4) ^ 0x200);
        if (r.chance(0.5)) // groups, pictures and variant counts
            for (u32 id = 0; id < 0x11; id++) {
                wr32(ram, 0x310064 + 0x14 * id, u32(r.range(0, 1)));
                for (u32 v = 0; v < 3; v++)
                    wr32(ram, 0x310068 + 0x14 * id + 4 * v, u32(r.range(0, 0x29)));
                wr32(ram, 0x2BC390 + 12 * id, u32(r.range(0, 3)));
            }
        if (r.chance(0.5))
            for (u32 k = 0; k < 0x15; k++)
                wr32(ram, 0x355214 + 4 * k, fb(float(r.uniform(-3, 3))));
        if (r.chance(0.3))
            wr32(ram, 0x3580AC, r.chance(0.5) ? 1u : 0u), wr32(ram, 0x3580A0, 0);
        return {kPlayers, kPlayers + 0x68};
    });
    // The wipe's start on its own: state 1, a list choice with room to move, the groups and variants close.
    run_state(ctx, 0x1F5B30, 80, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        wr32(ram, 0x3568D0, 0x10); // no pushes: only the state is under test here
        const u32 R = kSelectRec, T = 0x39A8C0;
        wr32(ram, R + 0x94, 1);
        wr32(ram, R + 0x98, r.chance(0.5) ? 1u : 0u);
        wr32(ram, R + 0x88, 5);
        wr32(ram, R + 0x80, u32(r.range(0, 2)));
        for (u32 k = 0; k < 5; k++)
            wr32(ram, R + 0x14 + 4 * k, u32(r.range(0, 16)));
        wr32(ram, 0x2A8BF8, 7);
        const s32 var = s32(r.range(0, 2));
        wr32(ram, R + 0x84, u32(var));
        for (u32 id = 0; id < 0x11; id++) {
            wr32(ram, 0x310064 + 0x14 * id, u32(r.range(0, 1)));
            for (u32 v = 0; v < 3; v++)
                wr32(ram, 0x310068 + 0x14 * id + 4 * v, u32(r.range(0, 0x29)));
        }
        wr32(ram, T, 1);
        wr32(ram, T + 0x10, u32(r.range(-1, 2)));
        wr32(ram, T + 0x18, 0x2A); // never a picture: the choice always differs
        wr32(ram, T + 0x1C, u32(r.range(0, 1)));
        wr32(ram, T + 0x20, u32(var + s32(r.range(-1, 1))));
        for (u32 i = 0; i < 2; i++)
            ram[kPlayers + 0x68 * i + 0x22] = 0;
        wr32(ram, 0x3578F4, rd32(ram, 0x3578F4) & ~0x200u);
        return {kPlayers, kPlayers + 0x68};
    });
}

DIFF_TEST(select_timer, "fn_001EF7F0 / 1EFBB0 / 1F6800 vs the select timer ports (save state)") {
    // The GS packet buffer: a word index in range, sometimes the ceiling the store is guarded by.
    auto packet_state = [](std::span<u8> ram, Rng& r) {
        if (r.chance(0.5))
            wr32(ram, 0x35688C, r.chance(0.3) ? 0x17u : u32(r.range(0, 0x1A)));
        if (r.chance(0.5))
            wr32(ram, 0x356894, u32(r.range(0, 4)));
        if (r.chance(0.5))
            wr32(ram, 0x356898, u32(r.range(0, 7)));
        if (r.chance(0.5))
            wr32(ram, 0x356890, u32(r.next()));
    };
    run_state_f(ctx, 0x1EF7F0, 150, [&](std::span<u8> ram, Rng& r) -> StateArgs {
        packet_state(ram, r);
        static const u32 kCh[] = {0x30, 0x39, 0x41, 0x5A, 0x61, 0x7A, 0x20, 0x7B, 0x10, 0x60};
        const u32 ch = r.chance(0.7) ? kCh[r.range(0, 9)] : u32(r.range(0, 0x7F));
        return {{u32(r.range(0, 0x4000)), u32(r.range(0, 0x4000)), u32(r.range(0, 0x800)), u32(r.range(0, 0x800)), ch,
                 r.chance(0.5) ? 0x10u : u32(r.range(0, 0x3F))},
                {fb(float(r.uniform(-0.5, 2.5))), fb(float(r.uniform(-1, 2)))}};
    });
    run_state_f(ctx, 0x1EFBB0, 100, [&](std::span<u8> ram, Rng& r) -> StateArgs {
        packet_state(ram, r);
        if (r.chance(0.3))
            wr32(ram, 0x355160, fb(float(r.uniform(0, 1))));
        const s32 frames = r.chance(0.8) ? s32(r.range(0, 7000)) : s32(r.range(-7000, 0));
        return {{u32(r.range(0, 0x2000)), u32(r.range(0, 0x2000)), u32(frames)},
                {fb(float(r.uniform(0, 1.2))), fb(float(r.uniform(0, 1.2)))}};
    });
    run_state_f(ctx, 0x1F6800, 120, [&](std::span<u8> ram, Rng& r) -> StateArgs {
        packet_state(ram, r);
        random_count(ram, r, 0x3568BC, 0x10);
        const u32 S = 0x397120;
        wr32(ram, S, u32(r.range(0, 5)));
        if (r.chance(0.6))
            wr32(ram, S + 4, u32(r.range(-1, 3)));
        if (r.chance(0.6))
            wr32(ram, S + 8, fb(float(r.uniform(-1, 4))));
        for (u32 f : {2u, 0x200u, 0x20000u})
            if (r.chance(0.4))
                wr32(ram, 0x3578F4, rd32(ram, 0x3578F4) ^ f);
        if (r.chance(0.3))
            for (u32 k = 0; k < 3; k++)
                wr32(ram, 0x355264 + 4 * k, fb(float(r.uniform(-1, 4))));
        if (r.chance(0.3))
            wr32(ram, 0x3580AC, r.chance(0.5) ? 1u : 0u), wr32(ram, 0x3580A0, 0);
        return {{u32(r.range(0, 6000))}, {}};
    });
}

DIFF_TEST(select_fades, "fn_001F6A40 / 1F3970 vs t4r::fight::select_level_fade / select_bar (save state)") {
    auto common = [](std::span<u8> ram, Rng& r) {
        if (r.chance(0.4))
            wr32(ram, 0x3578F4, rd32(ram, 0x3578F4) ^ 0x400);
        if (r.chance(0.3))
            wr32(ram, 0x3580AC, r.chance(0.5) ? 1u : 0u), wr32(ram, 0x3580A0, 0);
    };
    run_state(ctx, 0x1F6A40, 100, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        common(ram, r);
        wr32(ram, 0x397158, u32(r.range(0, 4)));
        if (r.chance(0.6))
            wr32(ram, 0x39715C, u32(r.range(-1, 3)));
        if (r.chance(0.6))
            wr32(ram, 0x397160, fb(float(r.uniform(-1, 4))));
        if (r.chance(0.5))
            wr32(ram, 0x357910, u32(r.range(0, 0x400)));
        if (r.chance(0.3))
            for (u32 k = 0; k < 2; k++)
                wr32(ram, 0x355270 + 4 * k, fb(float(r.uniform(-1, 4))));
        return {};
    });
    run_state(ctx, 0x1F3970, 100, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        common(ram, r);
        random_count(ram, r, 0x3568B8, 0x10);
        wr32(ram, 0x3970E8, u32(r.range(0, 3)));
        if (r.chance(0.6))
            wr32(ram, 0x3970EC, u32(r.range(-1, 3)));
        if (r.chance(0.6))
            wr32(ram, 0x3970F0, fb(float(r.uniform(-1, 4))));
        if (r.chance(0.4))
            wr32(ram, 0x3970DC, fb(float(r.uniform(0, 1.2))));
        if (r.chance(0.3))
            for (u32 k = 0; k < 2; k++)
                wr32(ram, 0x35517C + 4 * k, fb(float(r.uniform(-1, 4))));
        return {};
    });
}

DIFF_TEST(select_draw, "fn_001F7288 vs t4r::fight::select_draw: the whole select screen (save state)") {
    run_state(ctx, 0x1F7288, 120, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        // Where a texture table is not loaded (fight captures) its list stays full: no texture lookups.
        static const u32 kLists[][3] = {{0x85, 0x1B, 0x3568C8}, {0x7A, 0xF, 0x3568C0}, {0x82, 0x1C, 0x3568C4},
                                        {0x7F, 0x18, 0x3568CC}, {0x88, 0x28, 0x3568D0}};
        static const u32 kMax[] = {0x30, 0x40, 8, 4, 0x10};
        for (u32 k = 0; k < 5; k++)
            if (!tex_ok(ram, kLists[k][0], s32(kLists[k][1])))
                wr32(ram, kLists[k][2], kMax[k]);
        // The capture as it is, at a random point of the entrance or the exit.
        static const u32 kT[] = {0, 1, 0xE, 0x14, 0x18, 0x19, 0x40};
        if (r.chance(0.7))
            wr32(ram, 0x3578F8, kT[r.range(0, 6)]);
        if (r.chance(0.4))
            wr32(ram, 0x3578F4, rd32(ram, 0x3578F4) ^ 0x100);
        if (r.chance(0.6)) // the entrance bits, so the timed ones have something to set
            wr32(ram, 0x3578F4, rd32(ram, 0x3578F4) & ~u32(r.range(0, 0x1F)));
        if (r.chance(0.5)) // the seen mask and its events (0x1F21B8 sets, 0x1F22A8 clears)
            wr32(ram, 0x3578FC, u32(r.next()) & 0xFFFFF);
        for (u32 k = 0; k < 2; k++) {
            if (r.chance(0.5))
                wr32(ram, 0x357908 + 4 * k, r.chance(0.6) ? 3u : u32(r.range(0, 15)));
            if (r.chance(0.5))
                ram[kPlayers + 0x68 * k + 0x20] = u8(r.range(2, 15));
        }
        if (r.chance(0.3))
            wr32(ram, 0x357D44, u32(r.range(0, 4))); // the submode read by 0x197A28
        if (r.chance(0.3))
            wr32(ram, 0x3580AC, r.chance(0.5) ? 1u : 0u), wr32(ram, 0x3580A0, 0);
        return {kPlayers, kPlayers + 0x68, u32(r.range(0, 6000))};
    });
}

DIFF_TEST(select_unlock_checks, "fn_001EC350 / 1EC0A0 / 1E2F80 / 1E2C80 / 1E2C88 vs the unlock-check ports (save state)") {
    run_state(ctx, 0x1EC350, 150, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const u32 k = u32(r.range(0, 0x6F)), e = 0x30E100 + 0x1C * k;
        if (r.chance(0.5)) {
            wr16(ram, e, u16(r.range(0, 0x20)));
            wr16(ram, e + 2, u16(r.range(0, 7)));
        }
        if (r.chance(0.6))
            for (u32 b = 0; b < 0x40; b++)
                ram[0x36C2B8 + 0x60 + b] = u8(r.next());
        return {k};
    });
    run_state(ctx, 0x1EC0A0, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        for (u32 b = 0; b < 0x40; b++)
            ram[kScratch + 0x60 + b] = u8(r.next());
        return {kScratch, u32(r.range(0, 0x3F)), 1u << r.range(0, 8)};
    });
    for (u32 addr : {0x1E2F80u, 0x1E2C80u, 0x1E2C88u})
        run_state(ctx, addr, 20, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            const u32 k = u32(r.range(0, 0x6F));
            if (r.chance(0.5))
                wr16(ram, 0x30E100 + 0x1C * k + 2, u16(r.next()));
            return {k};
        });
}

} // namespace t4r::diff
