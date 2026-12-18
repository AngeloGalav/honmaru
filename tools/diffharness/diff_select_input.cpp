// Differential tests for the character select screen's input and flow (docs/specs/menus.md §8.1-8.4)
// against the original, from the character_select capture (T4R_FIGHT_STATE; skipped on other captures).

#include "state_run.h"

namespace t4r::diff {

namespace {
constexpr u32 kSub = 0x357D44, kKind = 0x2A8BF8, kTeam = 0x2A8C06;
constexpr u32 kEdge = 0x356028, kPulse = 0x356030, kFrame = 0x356018, kPlaying = 0x357D84;
constexpr u32 P0 = 0x36C340, P1 = 0x36C3A8, S = 0x36C410;

bool select_capture(DiffContext& ctx) {
    std::vector<u8> st;
    if (!load_fight_state(ctx, st))
        return false;
    if (rd32(ByteSpan(st), 0x357D38) != 6) {
        ctx.note("skipped: the capture is not the select screen (mode 6)");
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

bool unlocked(std::span<const u8> ram, u32 slot) { return (rd32(ram, 0x35789C) >> (slot & 31)) & 1; }

// A fighter file the game can pick: costume j of slot a in the table at 0x2BA620 (0x1E2F50).
u32 some_file(std::span<const u8> ram, Rng& r) {
    for (;;) {
        const u32 a = u32(r.range(0, 20));
        const s32 n = s32(s16(rd16(ram, 0x2BA626 + 12 * a)));
        if (n >= 1 && unlocked(ram, a))
            return rd32(ram, rd32(ram, 0x2BA620 + 12 * a) + 4 * u32(r.range(0, n - 1)));
    }
}

// Randomises what the select routines read: the pads, the kind, the ports, the countdown, both players.
void shake(std::span<u8> ram, Rng& r, bool states) {
    for (u32 p = 0; p < 2; p++) {
        wr32(ram, kEdge + 4 * p, pad_word(r));
        wr32(ram, kPulse + 4 * p, pad_word(r));
        if (r.chance(0.4))
            wr32(ram, kPlaying + 4 * p, u32(r.range(0, 1)));
    }
    if (r.chance(0.5))
        wr32(ram, kKind, u32(r.chance(0.9) ? r.range(0, 10) : r.range(11, 12)));
    if (r.chance(0.4))
        ram[kTeam] = u8(r.range(0, 1));
    if (r.chance(0.3))
        ram[0x2A8C22] = u8(r.range(0, 1));
    if (r.chance(0.3))
        wr32(ram, 0x357D64, u32(r.range(0, 1)));
    wr32(ram, kFrame, u32(r.range(0, 1000)));
    static const s32 kTimes[] = {0, 1, 0x3B, 0x3C, 0x3D, 0x708, 0x672};
    wr32(ram, S + 8, u32(r.chance(0.6) ? kTimes[r.range(0, 6)] : r.range(0, 0x708)));
    if (r.chance(0.3))
        wr32(ram, S + 0x90, u32(r.range(0, 1)));
    if (r.chance(0.3))
        wr32(ram, S + 4, u32(r.range(0, 3)));
    if (r.chance(0.2))
        wr32(ram, S + 0x8C, u32(r.range(0, 1)));
    for (u32 Q : {P0, P1}) {
        if (r.chance(0.6)) // a cell the cursor can stand on: an unlocked slot, or RANDOM (8)
            for (;;) {
                const u32 cell = u32(r.range(0, 19));
                if (cell == 8 || unlocked(ram, rd16(ram, 0x30F078 + 6 * cell))) {
                    wr32(ram, Q, cell);
                    break;
                }
            }
        if (states) {
            const u8 st = u8(r.chance(0.9) ? r.range(0, 15) : r.range(16, 20));
            ram[Q + 0x20] = st;
            ram[Q + 0x21] = u8(r.chance(0.7) ? st : r.range(0, 15));
        }
        if (r.chance(0.5)) // the rotation only rests on unlocked slots
            for (;;) {
                const u32 v = u32(r.range(0, 20));
                if (unlocked(ram, v)) {
                    wr32(ram, Q + 4, v);
                    break;
                }
            }
        if (r.chance(0.4)) {
            wr32(ram, Q + 0x34, u32(r.range(0, 9)));
            const u32 n = u32(r.range(0, 7));
            wr32(ram, Q + 0x38, n);
            for (u32 i = 0; i < 8; i++)
                wr32(ram, Q + 0x40 + 4 * i, i < n ? some_file(ram, r) : 0xFFFFFFFFu);
        }
        if (r.chance(0.4)) {
            wr32(ram, Q + 0x10, some_file(ram, r));
            wr32(ram, Q + 0x14, u32(r.chance(0.5) ? rd32(ram, Q + 0x10) : (r.chance(0.3) ? 0xFFFFFFFFu : some_file(ram, r))));
            wr32(ram, Q + 0x18, u32(r.chance(0.5) ? rd32(ram, Q + 0x10) : (r.chance(0.3) ? 0xFFFFFFFFu : some_file(ram, r))));
            wr32(ram, Q + 0x1C, u32(r.range(0, 3)));
        }
        if (r.chance(0.3)) {
            wr32(ram, Q + 0x60, u32(r.range(0, 160)));
            wr32(ram, Q + 0x64, u32(r.range(0, 1)));
        }
        if (r.chance(0.3)) // the slot mask: always one unlocked slot (KAZUYA, 14) or the rotation spins
            wr32(ram, Q + 0x24, u32(r.range(0, 0x1FFFFF)) | (1u << 14));
        if (r.chance(0.2))
            ram[Q + 0x22] = u8(r.range(0, 1));
    }
    for (u32 c = 0; c < 2; c++) {
        if (r.chance(0.3)) // a join pending on the port (0x1DE450 then lets it in)
            wr32(ram, 0x357870 + 4 * c, u32(r.range(0, 1)));
        if (r.chance(0.3)) // the port's fighter files loaded: status 3 on each resource of its list
            for (u32 k = 0; k < 16; k++) {
                const u32 id = rd32(ram, 0x311898 + 4 * k);
                if (id == 0x7B)
                    break;
                wr32(ram, 0x2C1164 + 0x54 * (id + 13 * c), 3);
            }
    }
    if (r.chance(0.3)) { // a stage list, as 0x1E3618 leaves it
        const u32 n = u32(r.range(1, 11));
        for (u32 i = 0; i < n; i++)
            wr32(ram, S + 0x14 + 4 * i, i + 1 == n ? 0x1A : u32(r.range(0, 9)));
        wr32(ram, S + 0x88, n);
        wr32(ram, S + 0x80, u32(r.range(0, s32(n) - 1)));
        wr32(ram, S + 0x84, u32(r.range(0, 2)));
        wr32(ram, S + 0x10, u32(r.range(0, s32(n) - 1)));
        wr32(ram, 0x357D5C, u32(r.range(0, 9)));
    }
}
} // namespace

DIFF_TEST(select_handler, "fn_001E4A68 (the select screen's frame) vs t4r::fight::select_mode_frame (select capture)") {
    if (!select_capture(ctx))
        return;
    Ee* ee = &ctx.ee;
    run_state(ctx, 0x1E4A68, 300, [ee](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        // The menu-frame recipe's stubs (menus.md §9), installed per sample (run_state clears them):
        // the wait on the CD/IOP reply word (from 0x1FE668) and sceGsSyncPath spin without the IOP
        // and the GS. Both runs reach them as originals.
        for (u32 a : {0x227568u, 0x28A910u})
            ee->hle(a, [](Ee& e) { e.set_v0(0); }, "spin");
        // The backdrop video's tick (0x1FE668, menus.md §9.15) stamps the request it sends the IOP
        // with a hardware time, which differs between the two runs: both get a no-op instead.
        ee->hle(0x1FE668, [](Ee& e) { e.set_v0(0); }, "video_tick");
        static const u32 kSubs[] = {2, 2, 2, 2, 2, 2, 2, 3, 3, 4, 5};
        wr32(ram, kSub, kSubs[r.range(0, 10)]);
        shake(ram, r, r.chance(0.5));
        if (r.chance(0.3))
            wr32(ram, S + 0xC, u32(r.range(-1, 2)));
        if (r.chance(0.3))
            ram[0x2A8BFD] = u8(r.range(0, 1));
        return {};
    });
}

DIFF_TEST(select_player_step, "fn_001E4070 (one player's select step) vs t4r::fight::select_player_step (select capture)") {
    if (!select_capture(ctx))
        return;
    run_state(ctx, 0x1E4070, 600, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r, true);
        const bool second = r.chance(0.5);
        return {S, second ? P1 : P0, second ? P0 : P1};
    });
}

DIFF_TEST(select_player_init, "fn_001E4070 in state 0 (a player's start, every kind) vs t4r::fight::select_player_step") {
    if (!select_capture(ctx))
        return;
    run_state(ctx, 0x1E4070, 300, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r, false);
        wr32(ram, kKind, u32(r.range(0, 11)));
        wr32(ram, S + 4, u32(r.range(0, 3)));
        for (u32 p = 0; p < 2; p++)
            wr32(ram, kPlaying + 4 * p, u32(r.range(0, 1)));
        const bool second = r.chance(0.5);
        const u32 Q = second ? P1 : P0;
        ram[Q + 0x20] = 0;
        return {S, Q, second ? P0 : P1};
    });
}

DIFF_TEST(select_stage_list, "fn_001E3618 (the stage list) vs t4r::fight::select_stage_list (select capture)") {
    if (!select_capture(ctx))
        return;
    run_state(ctx, 0x1E3618, 50, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r, false);
        return {S};
    });
}

DIFF_TEST(select_preload, "fn_001E36B8 (the preload rotation) vs t4r::fight::select_preload (select capture)") {
    if (!select_capture(ctx))
        return;
    run_state(ctx, 0x1E36B8, 300, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r, false);
        if (rd32(ram, S + 0x88) < 2)
            wr32(ram, S + 0x88, u32(r.range(2, 12)));
        return {S, P0, u32(r.chance(0.3) ? 1 : 0)};
    });
}

DIFF_TEST(select_finish, "fn_001E48A0 (the select's finish) vs t4r::fight::select_finish (select capture)") {
    if (!select_capture(ctx))
        return;
    run_state(ctx, 0x1E48A0, 200, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r, false);
        return {S, P0};
    });
}

DIFF_TEST(select_setup, "fn_001E47A0 (the players' setup) vs t4r::fight::select_setup_players (select capture)") {
    if (!select_capture(ctx))
        return;
    run_state(ctx, 0x1E47A0, 100, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        shake(ram, r, false);
        return {S, P0};
    });
}

} // namespace t4r::diff
