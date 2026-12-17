// Differential test for the main menu's per-frame handler (docs/specs/menus.md §2.1) against the
// original at 0x1E0AA0, from the main_menu capture (T4R_FIGHT_STATE; skipped on other captures).

#include "state_run.h"

namespace t4r::diff {

namespace {
constexpr u32 kSub = 0x357D44, kCursor = 0x36C288, kTimer = 0x356008, kCount = 0x357894;
constexpr u32 kEdge = 0x356028, kPulse = 0x356030, kEntries = 0x36C150, kPadPort = 0x1CC9C80;
} // namespace

DIFF_TEST(main_menu_handler, "fn_001E0AA0 (the main menu's frame) vs t4r::fight::main_menu_frame (menu capture)") {
    {
        std::vector<u8> st;
        if (!load_fight_state(ctx, st))
            return;
        if (rd32(ByteSpan(st), 0x357D38) != 2) {
            ctx.note("skipped: the capture is not the main menu (mode 2)");
            return;
        }
    }
    run_state(ctx, 0x1E0AA0, 400, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        // Mostly the menu itself (7); the other states with their callees as they are in the capture.
        static const u32 kSubs[] = {7, 7, 7, 7, 7, 7, 3, 3, 2, 4, 5, 6, 8, 9, 1, 0, 12};
        wr32(ram, kSub, kSubs[r.range(0, 16)]);
        const s32 n = s32(rd32(ram, kCount));
        wr32(ram, kCursor, u32(r.chance(0.9) ? r.range(0, n - 1) : r.range(-1, n)));
        // The timer around its thresholds (0x10, 0x3C, 0x1E1).
        static const s32 kTimes[] = {0, 5, 0xF, 0x10, 0x11, 0x3B, 0x3C, 0x3D, 0x1E0, 0x1E1, 0x1E2};
        wr32(ram, kTimer, u32(r.chance(0.7) ? kTimes[r.range(0, 10)] : r.range(0, 600)));
        // One word per port: a few bits often, the confirm/direction bits mostly.
        auto word = [&]() -> u32 {
            if (r.chance(0.4))
                return 0;
            static const u32 kBits[] = {1u << 12, 1u << 13, 1u << 14, 1u << 15, 0x800, 0x10, 0x20, 0x40, 0x80, 0x100, 1, 2};
            u32 w = 0;
            for (int k = 0, m = int(r.range(1, 2)); k < m; k++)
                w |= kBits[r.range(0, 11)];
            return r.chance(0.05) ? u32(r.range(0, 0xFFFF)) : w;
        };
        for (u32 p = 0; p < 2; p++) {
            wr32(ram, kEdge + 4 * p, p == 0 || r.chance(0.3) ? word() : 0);
            wr32(ram, kPulse + 4 * p, p == 0 || r.chance(0.3) ? word() : 0);
            if (r.chance(0.5)) // the pads present (0x221580: status 0x30)
                wr32(ram, kPadPort + 0x14 * p, r.chance(0.6) ? 0x30u : 0u);
        }
        if (r.chance(0.4)) // the entries' "needs two pads" bytes
            for (s32 i = 0; i < n; i++)
                ram[kEntries + 0x1C * u32(i) + 5] = u8(r.chance(0.4) ? 1 : 0);
        if (r.chance(0.3)) { // other kinds under the rows: TEKKEN FORCE, OPTIONS, THEATER, odd ones
            static const s8 kKinds[] = {9, 11, 12, 10, 13, -1, 5, 0};
            ram[kEntries + 0x1C * u32(r.range(0, n - 1)) + 4] = u8(kKinds[r.range(0, 7)]);
        }
        if (r.chance(0.3)) // 0x1E2208's byte: TEKKEN FORCE's card check done (and state 8 passes)
            ram[0x36C2EF] = u8(r.range(0, 1));
        if (r.chance(0.3))
            wr32(ram, 0x36C28C, u32(r.range(0, 1)));
        if (r.chance(0.3))
            wr32(ram, 0x36C290, u32(r.range(0, 3)));
        return {};
    });
}

} // namespace t4r::diff
