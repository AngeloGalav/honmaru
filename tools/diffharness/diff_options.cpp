// Differential tests for the options screen's hub (docs/specs/menus.md §3.2-3.4) against the original,
// from the options_menu capture (T4R_FIGHT_STATE; skipped on other captures).

#include "state_run.h"

#include "base/ee_float.h"

namespace t4r::diff {

namespace {
constexpr u32 kSub = 0x357D44, kPages = 0x2B9DF0, kK = 0x1E34C20;
constexpr u32 kEdge = 0x356028, kPulse = 0x356030;

bool options_capture(DiffContext& ctx) {
    std::vector<u8> st;
    if (!load_fight_state(ctx, st))
        return false;
    if (rd32(ByteSpan(st), 0x357D38) != 3) {
        ctx.note("skipped: the capture is not the options screen (mode 3)");
        return false;
    }
    return true;
}

u32 pad_word(Rng& r) {
    if (r.chance(0.35))
        return 0;
    static const u32 kBits[] = {1u << 12, 1u << 13, 1u << 14, 1u << 15, 0x800, 0x10, 0x20, 0x40, 0x80, 0x100, 1, 2};
    u32 w = 0;
    for (int k = 0, m = int(r.range(1, 2)); k < m; k++)
        w |= kBits[r.range(0, 11)];
    return r.chance(0.05) ? u32(r.range(0, 0xFFFF)) : w;
}

// The pads, page 0's cursor and DEFAULT bytes, the entrance's frame, the row block.
void shake(std::span<u8> ram, Rng& r) {
    for (u32 p = 0; p < 2; p++) {
        wr32(ram, kEdge + 4 * p, p == 0 || r.chance(0.3) ? pad_word(r) : 0);
        wr32(ram, kPulse + 4 * p, p == 0 || r.chance(0.3) ? pad_word(r) : 0);
    }
    for (u32 pg = 0; pg < 7; pg++) {
        const u32 P = kPages + 0x18 * pg;
        if (r.chance(0.6))
            ram[P + 5] = u8(r.chance(0.9) ? r.range(0, ram[P + 4] - 1) : r.range(0, ram[P + 4]));
        if (r.chance(0.3)) {
            ram[P + 6] = u8(r.range(0, 1));
            ram[P + 7] = u8(r.range(0, 1));
        }
    }
    if (r.chance(0.5)) // the entrance: running, at its end, or done
        wr32(ram, 0x357700, u32(r.chance(0.5) ? r.range(0, 0x12) : 0x11));
    if (r.chance(0.3))
        wr32(ram, kK + 0x30, u32(r.range(0, 1)));
    if (r.chance(0.3))
        wr32(ram, 0x3576A8, u32(r.range(0, 1)));
    if (r.chance(0.4))
        ram[kK + 9] = u8(r.range(0, 1));
    if (r.chance(0.4)) {
        ram[kK + 0xE] = u8(r.range(0, 6));
        ram[kK + 0xF] = u8(r.range(0, 6));
    }
    if (r.chance(0.3))
        wr16(ram, kK + 0x10, u16(r.range(0x13, 0x19)));
    if (r.chance(0.2))
        ram[0x1CD58C1] = u8(r.range(0, 1));
}
} // namespace

DIFF_TEST(options_handler, "fn_001E1A20 (the options screen's frame) vs t4r::fight::options_frame (options capture)") {
    if (!options_capture(ctx))
        return;
    run_state(ctx, 0x1E1A20, 300, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        // Page 0 mostly; the sub-pages run their own (unported) routines as the originals.
        static const u32 kSubs[] = {2, 2, 2, 2, 2, 2, 3, 4, 6, 7, 8, 9, 1};
        wr32(ram, kSub, kSubs[r.range(0, 12)]);
        shake(ram, r);
        return {};
    });
}

DIFF_TEST(options_navigate, "fn_001E17B0 (the page navigator) vs t4r::fight::options_navigate (options capture)") {
    if (!options_capture(ctx))
        return;
    run_state(ctx, 0x1E17B0, 400, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r);
        static const u32 kPg[] = {0, 1, 1, 2, 2, 6};
        const u32 P = kPages + 0x18 * kPg[r.range(0, 5)];
        const u32 n = ram[P + 4], items = rd32(ram, P);
        ram[P + 5] = u8(r.chance(0.4) ? n - 2 : r.range(0, s32(n) - 1)); // DEFAULT sits before EXIT
        ram[P + 6] = u8(r.range(0, 1));
        ram[P + 7] = u8(r.range(0, 1));
        for (u32 i = 0; i < n; i++) { // each option byte anywhere in its range, its ends often
            const u32 t = rd32(ram, items + 0x18 * i);
            const s32 c = s8(ram[items + 0x18 * i + 0x11]);
            if (t != 0 && c > 0)
                ram[t] = u8(r.chance(0.4) ? (r.chance(0.5) ? 0 : c - 1) : r.range(0, c - 1));
        }
        return {P, rd32(ram, kEdge), rd32(ram, kPulse)};
    });
}

DIFF_TEST(options_reset_pages, "fn_00279130 (every page's reset) vs t4r::fight::options_reset_pages (options capture)") {
    if (!options_capture(ctx))
        return;
    run_state(ctx, 0x279130, 30, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r);
        return {};
    });
}

DIFF_TEST(options_page_resets, "each page's reset 0x273858 ... 0x277D98, 0x1E2B30 and the matrix copy 0x2700C0 vs t4r::fight (options capture)") {
    if (!options_capture(ctx))
        return;
    // The matrices, the shown flags and the words the resets write, all disturbed first.
    const auto disturb = [](std::span<u8> ram, Rng& r) {
        shake(ram, r);
        for (u32 a = 0x1E34920; a < 0x1E34C20; a += 4)
            wr32(ram, a, r.u32_());
        wr32(ram, 0x1E34AD8, ee::from_host(r.uniform(-300.f, 300.f)));
        for (u32 a = 0x3576CC; a <= 0x3576E0; a += 4)
            wr32(ram, a, r.u32_());
        wr32(ram, 0x3576C8, u32(r.range(0, 5)));
        wr32(ram, 0x357C84, r.u32_());
        wr32(ram, 0x357680, r.u32_());
        wr32(ram, 0x357684, r.u32_());
        for (u32 pg = 0; pg < 15; pg++)
            ram[kPages + 0x18 * pg + 5] = u8(r.range(1, 5));
        for (u32 K : {0x1E34C20u, 0x1E34C70u, 0x1E34CC0u, 0x1E34D10u, 0x1E34D60u, 0x1E34DB0u, 0x1E36B98u})
            if (const u32 L = rd32(ram, K + 4); L != 0 && L < 0x1F00000)
                for (u32 i = 0, n = rd32(ram, L + 0x28); i < n && i < 400; i++)
                    if (const u32 o = rd32(ram, L + 0x30 + 4 * i); o != 0 && o < 0x1F00000) {
                        wr16(ram, o + 0x52, u16(r.range(0, 1)));
                        wr32(ram, o + 0x44, ee::from_host(r.uniform(-300.f, 300.f))); // its height
                        // The colour of its first primitive (group 0, at o+0x60).
                        if (const u32 q = rd32(ram, o + 0x68); rd32(ram, o + 0xC) && rd32(ram, o + 0x60) && q < 0x1F00000)
                            for (u32 c = 0; c < 4; c++)
                                wr32(ram, (q & ~15u) + 0x20 + 4 * c, ee::from_host(r.uniform(0.f, 128.f)));
                    }
        if (r.chance(0.1)) // now and then one slot is not loaded
            wr32(ram, 0x2C1148 + 0x54 * u32(r.range(100, 0x6A)) + 0x1C, 1);
    };
    for (u32 addr : {0x273858u, 0x273EE0u, 0x274CD8u, 0x276418u, 0x2756B8u, 0x277550u, 0x277D98u, 0x1E2B30u})
        run_state(ctx, addr, 30, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            disturb(ram, r);
            return {};
        });
    run_state(ctx, 0x2700C0, 30, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        disturb(ram, r);
        return {kK, u32(r.range(100, 106)), u32(r.range(200, 206)), r.chance(0.5) ? 0x1E34920u : 0x1E34AA0u};
    });
}

} // namespace t4r::diff
