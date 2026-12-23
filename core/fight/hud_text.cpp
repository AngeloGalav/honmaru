// The fight HUD's driver and text side, ported from docs/specs/hud.md §5.

#include "fight/hud_text.h"

#include <initializer_list>

namespace t4r::fight {

namespace {

constexpr u32 kGame = 0x2A8BF8, kFighters = 0x2A9420;
constexpr u32 kSpriteCount = 0x3568A4;
constexpr u32 kOne = 0x3F800000u, kZ = 0x0FFFFFF0u;

// Strings and tables of the program (hud.md §5).
constexpr u32 kFmtFHVC = 0x30F348, kFmtFCHVs = 0x30F578, kFmtFCHV = 0x30F588, kFinal = 0x30F598,
              kStage = 0x30F5A8, kTime = 0x30F5B8, kPct = 0x30F560, kScore = 0x30F690;
constexpr u32 kCreditTable = 0x30F508, kPromptTable = 0x30F480, kWinsTable = 0x2BC9C0,
              kRankTable = 0x2BC9D0;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

constexpr u32 kPrintf = 0x22BAF8, kCopy = 0x22B1C0;

} // namespace

void hud_driver(std::span<u8> ram, StepCall call) {
    const Out c{ram, call};
    const u32 kind = rd32(ram, kGame);
    if (kind == 1 || kind == 10) {
        if (s32(c(0x1BB590, {})) >= 5)
            c(0x1FA858, {});
        if (rd32(ram, kGame) != 10)
            c(0x1FA9E0, {});
    } else {
        c(0x1F1628, {});
    }
    c(0x1EB5A8, {kGame});
    c(0x1EADD8, {});
}

void hud_top_line(std::span<u8> ram, u32 rec, StepCall call) {
    const Out c{ram, call};
    if (s32(c(0x197A28, {})) < 0xD)
        return;
    u32 x = 0x8C;
    for (u32 side = 0; side < 2; side++, x += 0x154) {
        u32 code = 0;
        if (c(0x19AAA8, {}) == 0) {
            switch (rd32(ram, rec)) {
            case 0: code = c(0x1EB328, {rec, side}); break;
            case 1: code = 1; break;
            case 2: code = c(0x1EB590, {rec, side}); break;
            case 4: code = c(0x1EB400, {rec, side}); break;
            case 5: code = c(0x1EB498, {rec, side}); break;
            case 6: code = c(0x1EB4D8, {rec, side}); break;
            case 8: code = c(0x1EB578, {rec, side}); break;
            case 9: code = c(0x1EB560, {rec, side}); break;
            case 10: code = c(0x1DFFF0, {}) == 0 ? 1u : 0u; break;
            default: code = 0; break; // 3, 7 and past the table
            }
        }
        c(0x1EB188, {rec, side, code, x});
    }
    const u32 mode = rd32(ram, 0x2DFBBC);
    if (mode == 0x2DFC44 || mode == 0x2DFC84)
        return;
    const u32 kind = rd32(ram, kGame);
    if (kind == 1 || kind == 10)
        return;
    c(0x1EAFE8, {rec});
}

void hud_top_case(std::span<u8> ram, u32 rec, u32 side, u32 code, u32 x, StepCall call) {
    const Out c{ram, call};
    auto label = [&](u32 str, u32 colour) { c(0x1EAEA0, {str, colour, x, 4}); };
    switch (code) {
    case 1: c(0x1E9B80, {side, x, 4, 7}); break;
    case 2: label(0x30F610, 3); break; // GAME OVER
    case 3: label(0x30F620, 7); break; // PLEASE WAIT
    case 4:
        if (c(0x197A78, {}) != 0 && c(0x197A48, {}) != 0)
            c(0x1EAF10, {rec, x, 4, 4});
        break;
    case 5: label(0x30F640, 7); break; // TIME ATTACK
    case 6:
        c(0x1EB130, {rd32(ram, rec + 0x4C), x - 0x50, 4});
        c(0x1EB068, {rd32(ram, rec + 0x50), x - 0x50 + 0x40, 4});
        break;
    case 7: label(0x30F650, 7); break; // SURVIVAL
    case 8: label(0x30F630, 7); break; // TEAM BATTLE
    case 10:
        if (side == 0)
            c(kPrintf, {kScore, 1, 6, x, 4, 7, 0});
        break;
    case 11: label(0x30F660, 7); break; // PRACTICE
    case 12: label(0x30F670, 7); break; // STORY BATTLE
    case 13: label(0x30F680, 7); break; // TRAINING
    case 14: label(0x3567C0, 7); break; // REPLAY
    default: break; // 0, 9 and past the table
    }
}

u32 hud_code_kind4(std::span<u8> ram, u32 rec, u32 side, StepCall call) {
    const Out c{ram, call};
    const u32 t = ram[rec + 0x27];
    if (t == 1) {
        if (side == ram[rec + 0x29] && c(0x197BF0, {side}) != 0)
            return 8;
        return c(0x1BB6C8, {side}) != 0 ? t : 3;
    }
    if (t == 2)
        return side != 0 ? 0 : 8;
    return 0;
}

u32 hud_code_kind5(std::span<u8> ram, u32 rec, u32 side, StepCall call) {
    const Out c{ram, call};
    if (side != ram[rec + 0x29])
        return 5;
    return c(0x197BF0, {side}) != 0 ? 4 : 1;
}

u32 hud_code_kind6(std::span<u8> ram, u32 rec, u32 side, StepCall call) {
    const Out c{ram, call};
    if (side != ram[rec + 0x29])
        return 7;
    if (c(0x19AAA8, {}) != 0) {
        const u32 f = rd32(ram, kFighters + 4 * side);
        if (rd32(ram, f + 0x4C) == 0 && ram[f + 0x19D] == 0)
            return 6;
    }
    return c(0x197BF0, {side}) != 0 ? 6 : 2;
}

u32 hud_code_kind9(std::span<u8> ram, u32 rec, u32 side) { return ram[rec + 0x29] == side ? 0 : 9; }
u32 hud_code_kind8(std::span<u8> ram, u32 rec, u32 side) { return ram[rec + 0x29] == side ? 0 : 0xD; }
u32 hud_code_kind2(std::span<u8> ram, u32 rec, u32 side) { return ram[rec + 0x29] == side ? 4 : 0xC; }

u32 hud_story_flag(std::span<u8> ram) {
    const s32 b = s8(ram[0x3564B8]);
    if (b != 1)
        return 0;
    return s8(ram[0x357890]) == 0xD ? u32(b) : 0;
}

void hud_label(std::span<u8> ram, u32 str, u32 colour, u32 x, u32 y, StepCall call) {
    const Out c{ram, call};
    const u32 len = c(0x22B330, {str});
    c(kPrintf, {kFmtFCHVs, 1, colour, x - 7 * len, y, str});
}

void hud_stage_time(std::span<u8> ram, u32 rec, u32 x, u32 y, u32 colour, u32 sp, StepCall call) {
    const Out c{ram, call};
    wr32(ram, sp, rd32(ram, rec + 0x40) + rd32(ram, rec + 0x38));
    c(0x1E9C30, {sp});
    c(kPrintf, {kFmtFCHV, 1, colour, x - 0x77, y});
    const u32 stage = rd32(ram, rec + 0x30);
    if ((c(0x197C90, {}) & 0x40) != 0 && stage == u32(ram[rec + 0x24]) - 1)
        c(kPrintf, {kFinal, stage});
    else
        c(kPrintf, {kStage, stage + 1});
    c(kPrintf, {kTime, rd32(ram, sp + 4), rd32(ram, sp + 8), rd32(ram, sp + 0xC)});
}

void hud_credit(std::span<u8> ram, u32 side, u32 x, u32 y, u32 colour, StepCall call) {
    const Out c{ram, call};
    if (c(0x1A8F70, {}) != 0)
        return;
    const u32 m = c(0x1E9E20, {});
    if ((m & 0x30) == 0)
        return;
    if (m & 0x40) {
        const u32 v = c(0x221580, {side});
        c(0x1E9AE0, {side, v != 0xFFFFFFFFu ? 1u : 0u, x, y, colour});
    } else {
        c(0x1E9D18, {side, x, y, colour});
    }
}

void hud_credit_line(std::span<u8> ram, u32 side, u32 free, u32 x, u32 y, u32 colour, u32 sp,
                     StepCall call) {
    (void)side;
    const Out c{ram, call};
    const u32 e = kCreditTable + (free == 0 ? 8u : 0u);
    const u32 p = c(kCopy, {sp, kFmtFHVC});
    c(kCopy, {p, rd32(ram, e)});
    c(kPrintf, {sp, 1, x - rd16(ram, e + 4), y, colour, free, 1});
}

void hud_coin_prompt(std::span<u8> ram, u32 side, u32 x, u32 y, u32 colour, StepCall call) {
    const Out c{ram, call};
    if ((c(0x1E9E20, {}) & 0x30) == 0)
        return;
    u32 idx = 0;
    if (c(0x221580, {side}) != 0xFFFFFFFFu)
        idx = side == 0 ? 3 : 4;
    c(0x1E9C98, {idx, kPromptTable, x, y, colour});
}

void hud_table_line(std::span<u8> ram, u32 index, u32 table, u32 x, u32 y, u32 colour, u32 sp,
                    StepCall call) {
    const Out c{ram, call};
    const u32 e = table + 8 * index;
    const u32 p = c(kCopy, {sp, kFmtFHVC});
    c(kCopy, {p, rd32(ram, e)});
    c(kPrintf, {sp, 1, x - rd16(ram, e + 4), y, colour});
}

void hud_rank(std::span<u8> ram, u32 rank, u32 x, u32 y, StepCall call) {
    const Out c{ram, call};
    if (rank == 0)
        return;
    const u32 i = s32(rank) < 0x15 ? rank : 0x14;
    c(kPrintf, {kFmtFCHVs, 1, 6, x, y, rd32(ram, kRankTable + 4 * i)});
}

void hud_wins(std::span<u8> ram, u32 wins, u32 x, u32 y, u32 sp, StepCall call) {
    const Out c{ram, call};
    const s32 n = s32(wins) < 1000 ? s32(wins) : 999;
    u32 sel;
    if (n == 0)
        sel = 1;
    else if (n < 2)
        sel = 0;
    else if (n < 10)
        sel = 1;
    else
        sel = n > 99 ? 3 : 2;
    const u32 p = c(kCopy, {sp, kFmtFCHV});
    c(kCopy, {p, rd32(ram, kWinsTable + 4 * sel)});
    c(kPrintf, {sp, 1, 2, x, y, u32(n)});
}

void hud_timeout_pct(std::span<u8> ram, u32 sp, StepCall call) {
    const Out c{ram, call};
    const u32 a = rd16(ram, rd32(ram, kFighters) + 0x6C8);
    const u32 b = rd16(ram, rd32(ram, kFighters + 4) + 0x6C8);
    if (c(0x197A78, {}) == 0 || c(0x197A48, {}) == 0 || c(0x1BE4B0, {0}) == 0)
        return;
    if (rd32(ram, kGame) == 9)
        return;
    u32 ca = 7, cb = 7;
    if (s32(b) < s32(a))
        ca = 3, cb = 1;
    else if (s32(a) < s32(b))
        ca = 1, cb = 3;
    wr32(ram, sp, b); // the ninth argument, on the stack
    c(kPrintf, {kPct, 1, 0xD4, 0x4A, ca, a, 0x174, cb});
}

u32 hud_win_counter(std::span<u8> ram, u32 x, u32 y, u32 n, StepCall call) {
    const Out c{ram, call};
    const u32 pic = 1 < s32(n) ? 14 : 13;
    c(0x1F0468, {pic, 2, x << 4, y << 4, kZ, 0x100, 0x100}, {kOne});
    return c(0x1F0940, {(x + 0x3B) << 4, (y - 2) << 4, kZ, n});
}

u32 hud_digits(std::span<u8> ram, u32 x, u32 y, u32 z, u32 n, StepCall call) {
    const Out c{ram, call};
    s32 v = s32(n) < 1000 ? s32(n) : 999;
    if (!(-1 < v))
        v = 0;
    s32 d = 100;
    if (v < 100)
        d = v < 10 ? 1 : 10;
    u32 r = 0;
    while (d > 0) {
        const s32 k = s32(rd32(ram, kSpriteCount));
        if (!(k < 0x30))
            return 0;
        const s32 digit = v / d;
        v = v % d;
        d = d / 10;
        r = c(0x205CE8, {0x49}) + u32(k) * 0x28;
        wr32(ram, r + 0x8, x);
        wr32(ram, r + 0x20, u32(digit));
        x += 0x1F0;
        wr32(ram, r + 0x24, 0x1D0022);
        wr32(ram, r + 0x0, 12);
        wr32(ram, r + 0x4, 2);
        wr32(ram, r + 0xC, y);
        wr32(ram, r + 0x10, z);
        wr32(ram, r + 0x14, 0x100);
        wr32(ram, r + 0x18, 0x100);
        wr32(ram, r + 0x1C, kOne);
        wr32(ram, kSpriteCount, u32(k + 1));
    }
    return r;
}

} // namespace t4r::fight
