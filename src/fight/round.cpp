#include "fight/round.h"

#include "base/ee_float.h"
#include "fight/fighters.h"
#include "fight/frame.h"

namespace t4r::fight {

namespace {

constexpr u32 kP0 = 0x2A9420, kG = 0x2A8BF8, kMainMode = 0x357D38;
constexpr u32 kRoundFrames = 0x356100;   // frames since the state reached 6
constexpr u32 kStateFrames = 0x35606C;   // frames in the current state
constexpr u32 kRoundOver = 0x356074;
constexpr u32 kRoundsPlayed = 0x356078;
constexpr u32 kTimerHold = 0x356080;
constexpr u32 kFlags = 0x357838, kKo = 0x35783C, kVoice = 0x357840, kHumanLost = 0x357828;
constexpr u32 kRoundsToWin = 0x357D74, kRoundLimit = 0x357D78, kEndAllowed = 0x357D8C, kTieWinner = 0x357D60;
constexpr u32 kSubRequest = 0x357D48, kIntroFlag = 0x357D58;
constexpr u32 kPause = 0x3580A0, kPause2 = 0x3580AC;
constexpr u32 kResultTable = 0x30B998; // 12-byte rows, word 2 = the announcer id
constexpr u32 kHudFlags = 0x392E70;
constexpr u32 kReplayMode = 0x2AC868;           // getter 0x19AAA8
constexpr u32 kPadOn = 0x357D84;                // u32 per port, getter 0x197BF0
constexpr u32 kPadEdge = 0x356028, kPadEdge2 = 0x356054;
constexpr u32 kAfterRound = 0x357844;
constexpr u32 kFloat125 = 0x3FA00000, kFloat2 = 0x40000000;
constexpr u32 kCarryWinner = 0x309CA8, kCarryTime = 0x309CC8;

bool human(ByteSpan ram, u32 f) { return rd32(ram, f + 0x4C) == 0 && rd8(ram, f + 0x19D) == 0; }

u32 no_call(std::span<u8>, u32, const u32*, u32) { return 0; }
const RoundHooks kDefault{no_call};

u32 call(const RoundHooks& h, std::span<u8> ram, u32 addr, std::initializer_list<u32> args) {
    return h.call(ram, addr, args.begin(), u32(args.size()));
}

u32 p(ByteSpan ram, u32 i) { return rd32(ram, kP0 + 4 * i); }
u32 mode(ByteSpan ram) { return rd32(ram, kG); }
s32 hp(ByteSpan ram, u32 f) { return s32(rd32(ram, f + 0x6BC)); }
s16 wins(ByteSpan ram, u32 f) { return s16(rd16(ram, f + 0x8E)); }
void inc32(std::span<u8> ram, u32 a) { wr32(ram, a, rd32(ram, a) + 1); }

// The R5900 DIV / DIVU quotient, including division by zero.
s32 div_s(s32 n, s32 d) {
    if (d == 0)
        return n < 0 ? 1 : -1;
    if (n == INT32_MIN && d == -1)
        return INT32_MIN;
    return n / d;
}
u32 div_u(u32 n, u32 d) { return d == 0 ? 0xFFFFFFFFu : n / d; }

// The fighter whose input comes from the pad side checked by the "mode 2, stage 6" exceptions:
// P1 when P0 is CPU-driven, else P0.
u32 human(ByteSpan ram) { return rd8(ram, p(ram, 0) + 0x19D) ? p(ram, 1) : p(ram, 0); }

bool boss_exception(ByteSpan ram) {
    return mode(ram) == 2 && rd32(ram, kG + 0x30) == 6 && s16(rd16(ram, human(ram) + 0x42)) == 0xE;
}

void hud_flag(std::span<u8> ram, u32 f) {
    const u32 side = u32(s32(s16(rd16(ram, f + 0x3C)))) & 1;
    wr32(ram, kHudFlags + 0x1C * side + 0xC, 1);
}

bool below(ByteSpan ram, u32 f, u32 r) { return u32(s32(wins(ram, f))) < r; }

void add_wins(std::span<u8> ram, u32 f, s32 d) { wr16(ram, f + 0x8E, u16(rd16(ram, f + 0x8E) + d)); }

// 0x1972C0 / 0x197328: health plus (max >> 8) * table[k], at most max.
void carry(std::span<u8> ram, u32 f, u32 table, u32 k) {
    const s32 h = hp(ram, f), m = s32(rd32(ram, f + 0x6C0));
    s32 v = s32(u32(m >> 8) * rd32(ram, table + 4 * k) + u32(h));
    if (m < v)
        v = m;
    wr32(ram, f + 0x6C4, u32(v));
}

} // namespace

const RoundHooks& round_default_hooks() { return kDefault; }

void round_health_percent(std::span<u8> ram) {
    const u32 f0 = p(ram, 0);
    for (u32 i = 0; i < 2; i++) {
        const u32 f = f0 + 0xF20 * i;
        wr16(ram, f + 0x6C8, u16(div_s(s32(u32(hp(ram, f)) * 100u), s32(rd32(ram, f + 0x6C0)))));
    }
}

u32 round_result_code(ByteSpan ram) {
    const u32 f = rd32(ram, kFlags);
    if (f & 1)
        return 1;
    if (f & 4)
        return 2;
    if (f & 8)
        return 3;
    return (f >> 2) & 4;
}

u32 round_tie_break(ByteSpan ram) {
    switch (rd8(ram, kG + 0x28)) {
    case 1: return 1;
    case 3: return rd32(ram, kTieWinner);
    default: return 0;
    }
}

void round_voice_countdown(std::span<u8> ram, const RoundHooks& h) {
    const s32 v = s32(rd32(ram, kVoice));
    if (v <= 0 || rd32(ram, kRoundState) == 0x1C)
        return;
    wr32(ram, kVoice, u32(v - 1));
    if (v - 1 != 0 || boss_exception(ram))
        return;
    call(h, ram, 0x2248A0, {0x10C8, 0, 0x100});
}

void round_start(std::span<u8> ram, const RoundHooks& h) {
    const u8 s0 = rd8(ram, p(ram, 0) + 0x19D), s1 = rd8(ram, p(ram, 1) + 0x19D);
    if (s0 == 1 && s1 == 0) {
        wr8(ram, kG + 0x14, 1);
        round_action(ram, rd8(ram, kG + 0x16) ? 2u : 3u, h);
        return;
    }
    wr8(ram, kG + 0x14, 0);
    if (s0 == 1 && s1 == 1)
        round_action(ram, 2, h);
    else
        round_action(ram, rd8(ram, kG + 0x15) ? 3u : 2u, h);
}

void round_result(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h) {
    u32 flags = 0;
    const s32 ha = hp(ram, a), hb = hp(ram, b);
    if (s32(rd32(ram, kRoundTimer)) <= 0 && ha != 0)
        flags = hb != 0;
    if (ha == hb && hb == 0) {
        flags |= 0x26;
    } else if (rd16(ram, a + 0x6C8) == rd16(ram, b + 0x6C8) && ha != 0 && hb != 0) {
        flags |= 0x20;
    } else {
        const u32 wi = hb < ha ? 0 : 1;
        const u32 w = p(ram, wi), l = p(ram, wi ^ 1);
        if (hp(ram, l) == 0) {
            flags |= 2;
            wr32(ram, kKo, 1);
            const u16 wp = rd16(ram, w + 0x6C8);
            if (wp == 100)
                flags |= 8;
            else if (wp < 5 && (rd16(ram, w + 0x3E) == rd8(ram, kG + 0x29) || rd8(ram, kG + 0x27) == 2))
                flags |= 0x10;
            call(h, ram, 0x222FE8, {rd32(ram, 0x357788), 0, 0, 0, rd32(ram, kRoundsPlayed) % 3});
        }
    }
    wr32(ram, kFlags, flags);
    const u32 m = mode(ram);
    if (m == 1 || m == 0xA || m == 9 || rd32(ram, kMainMode) == 9 || boss_exception(ram))
        return;
    call(h, ram, 0x224A48, {0, rd32(ram, kResultTable + 12 * round_result_code(ram) + 8), 1, 0x100});
}

void round_score(std::span<u8> ram, u32 a, u32 b) {
    if (rd32(ram, kFlags) & 0x20) {
        wr32(ram, kRoundLimit, rd32(ram, kRoundLimit) - 1);
        const u32 r = rd32(ram, kRoundsToWin);
        u32 s, o;
        if (wins(ram, b) < wins(ram, a))
            s = a, o = b;
        else if (wins(ram, a) < wins(ram, b))
            s = b, o = a;
        else if (round_tie_break(ram))
            s = b, o = a;
        else
            s = a, o = b;
        add_wins(ram, s, 1);
        add_wins(ram, o, 1);
        wr16(ram, s + 0x90, 0xFFFF);
        wr16(ram, o + 0x90, 0xFFFF);
        if (rd8(ram, kG + 0x08)) {
            if (!below(ram, s, r) && below(ram, o, r))
                wr16(ram, s + 0x90, 1);
            hud_flag(ram, s);
            hud_flag(ram, o);
        } else {
            if (!below(ram, s, r))
                wr16(ram, s + 0x90, 1);
            if (!below(ram, o, r)) {
                add_wins(ram, o, -1);
            } else {
                hud_flag(ram, o);
            }
            hud_flag(ram, s);
        }
    } else {
        const s32 ha = hp(ram, a), hb = hp(ram, b);
        if (hb < ha) {
            wr16(ram, a + 0x90, 1);
            wr16(ram, b + 0x90, 0xFFFF);
            add_wins(ram, a, 1);
            hud_flag(ram, a);
        } else if (ha < hb) {
            wr16(ram, a + 0x90, 0xFFFF);
            wr16(ram, b + 0x90, 1);
            add_wins(ram, b, 1);
            hud_flag(ram, b);
        }
    }
    const u32 r = rd32(ram, kRoundsToWin);
    if (rd32(ram, kRoundsPlayed) < rd32(ram, kRoundLimit) && below(ram, a, r) && below(ram, b, r))
        return;
    round_match_result(ram, a, b);
}

void round_match_result(std::span<u8> ram, u32 a, u32 b) {
    u8 result, winner, loser;
    if (wins(ram, b) < wins(ram, a)) {
        result = 1, winner = 0, loser = 1;
    } else if (wins(ram, a) < wins(ram, b)) {
        result = 2, winner = 1, loser = 0;
    } else {
        winner = u8(round_tie_break(ram));
        loser = winner ^ 1;
        result = 3;
    }
    wr8(ram, kG + 0x2C, result);
    wr8(ram, kG + 0x2E, loser);
    wr8(ram, kG + 0x2D, winner);
    if (rd8(ram, kG + 0x27) != 1)
        return;
    if (winner != rd8(ram, kG + 0x29))
        wr32(ram, kHumanLost, 0);
    if (rd8(ram, kG + 0x27) == 1 && winner == rd8(ram, kG + 0x29) && rd32(ram, kG + 0x30) >= 7)
        wr32(ram, kHumanLost, 0);
}

void round_carry_health(std::span<u8> ram, u32 a, u32 b) {
    for (u32 i = 0; i < 2; i++) {
        const u32 f = i ? b : a, m = mode(ram), h = rd32(ram, f + 0x6BC);
        if (m == 4) {
            if (i == rd8(ram, kG + 0x2D) && s32(h) > 0) {
                const u32 k = div_u(h << 3, rd32(ram, f + 0x6C0));
                carry(ram, f, kCarryWinner, k < 8 ? k : 7);
                continue;
            }
        } else if (m == 6) {
            if (i == rd8(ram, kG + 0x2D) && i == rd8(ram, kG + 0x29) && s32(h) > 0) {
                const u32 t = rd32(ram, kG + 0x38);
                const u32 k = t < 300 ? 0 : t < 600 ? 1 : t < 900 ? 2 : t < 1200 ? 3 : t < 1500 ? 4
                            : t < 1800 ? 5 : t <= 0x833 ? 6 : 7;
                carry(ram, f, kCarryTime, k);
                continue;
            }
        }
        wr32(ram, f + 0x6C4, h);
    }
}

void round_time_totals(std::span<u8> ram) {
    if (mode(ram) != 6)
        return;
    const u32 t = rd32(ram, kG + 0x38);
    wr32(ram, 0x3575DC, t);
    wr32(ram, 0x3575D8, rd32(ram, 0x3575D8) + t);
}

u32 round_match_over(ByteSpan ram, u32 a, u32 b) {
    const u32 r = rd32(ram, kRoundsToWin);
    return !(rd32(ram, kRoundsPlayed) < rd32(ram, kRoundLimit)) || !below(ram, a, r) || !below(ram, b, r);
}

u32 round_move_done(ByteSpan ram, u32 f) {
    const u32 rec = rd32(ram, f + 0xC0);
    return !(s32(s16(rd16(ram, f + 0x94))) + 1 < s32(rd8(ram, rec + 0x1C))) || rd8(ram, f + 0x272) != 0;
}

u32 round_move_done_any(ByteSpan ram, u32 a, u32 b) {
    return round_move_done(ram, b) != 0 || round_move_done(ram, a) != 0 ? 1u : 0u;
}

u32 round_move_done_pick(ByteSpan ram, u32 a, u32 b) {
    return round_move_done(ram, rd8(ram, 0x2A8C25) != 0 ? b : a);
}

namespace {

u32 button_mask(ByteSpan ram) { return rd32(ram, kReplayMode) ? 0x8F0 : 0x800; }

// Action 4: the round intro starts.
void to_intro(std::span<u8> ram, const RoundHooks& h) {
    round_action(ram, 4, h);
    wr32(ram, kRoundPending, 4);
    inc32(ram, kStateFrames);
    call(h, ram, 0x224B78, {});
}

} // namespace

void round_state0(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h) {
    const u32 m = button_mask(ram);
    wr32(ram, kIntroFlag, 0);
    inc32(ram, kStateFrames);
    bool go = rd8(ram, a + 0x272) || rd8(ram, b + 0x272);
    if (!go) {
        const bool press = (rd32(ram, kPadOn) && (rd32(ram, kPadEdge) & m)) ||
                           (rd32(ram, kPadOn + 4) && (rd32(ram, kPadEdge + 4) & m));
        go = press && rd32(ram, kEndAllowed);
    }
    if (!go)
        return;
    switch (rd32(ram, kRoundState)) {
    case 0: {
        call(h, ram, 0x222F80, {0xFFFFFFFF, 0x78, 0});
        wr32(ram, 0x357D5C, 9);
        call(h, ram, 0x233328, {});
        wr32(ram, 0x357780, 0);
        call(h, ram, 0x202930, {});
        const u32 p0 = p(ram, 0), p1 = p(ram, 1);
        wr8(ram, kG + 0x1B, rd8(ram, p0 + 0x19B));
        wr8(ram, kG + 0x1C, rd8(ram, p1 + 0x19B));
        wr8(ram, p1 + 0x19B, 0);
        wr8(ram, p0 + 0x19B, 0);
        call(h, ram, 0x22A030, {1});
        call(h, ram, 0x250C78, {0x2D, 0, 0, 0});
        call(h, ram, 0x1E0578, {0x2D});
        wr32(ram, kSubRequest, 0x16);
        break;
    }
    case 0x16: case 0x19:
        wr32(ram, kRoundPending, 0x1D);
        wr32(ram, kRoundOver, 1);
        wr8(ram, kG + 0x2D, rd8(ram, kG + 0x29));
        round_result(ram, a, b, h);
        call(h, ram, 0x222F80, {0xFFFFFFFF, 0x3C, 0});
        break;
    case 0x17: case 0x1A:
        round_action(ram, 4, h);
        wr32(ram, kRoundPending, 4);
        wr32(ram, kIntroFlag, 1);
        break;
    default: break;
    }
    call(h, ram, 0x224B78, {});
}

void round_state1(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h) {
    const u32 m = button_mask(ram);
    wr8(ram, kG + 0x15, 1);
    inc32(ram, kStateFrames);
    bool go = false;
    if (rd32(ram, kEndAllowed)) {
        if (round_move_done(ram, a)) {
            go = true;
        } else {
            const bool h0 = human(ram, p(ram, 0));
            if (h0)
                go = rd32(ram, kPadEdge) & m;
            else
                go = human(ram, p(ram, 1)) && (rd32(ram, kPadEdge + 4) & m);
            if (!go)
                go = rd32(ram, kReplayMode) && (rd32(ram, kPadEdge2) & m);
        }
    }
    if (!go)
        return;
    const u8 src = rd8(ram, b + 0x19D);
    const bool intro = rd8(ram, kG + 0x14) || src > 1 || (rd8(ram, kG + 0x16) && (src == 0 || mode(ram) == 4));
    if (intro) {
        to_intro(ram, h);
        return;
    }
    round_action(ram, 3, h);
    wr32(ram, kRoundPending, 2);
    call(h, ram, 0x224B78, {});
}

void round_state2(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h) {
    wr8(ram, kG + 0x16, 1);
    const u32 m = button_mask(ram);
    inc32(ram, kStateFrames);
    if (!rd32(ram, kEndAllowed))
        return;
    bool go = round_move_done(ram, b);
    if (!go) {
        const bool h1 = human(ram, p(ram, 1));
        go = h1 && (rd32(ram, kPadEdge + 4) & m);
        if (!go)
            go = human(ram, p(ram, 0)) && !h1 && (rd32(ram, kPadEdge) & m);
        if (!go)
            go = rd32(ram, kReplayMode) && (rd32(ram, kPadEdge2) & m);
    }
    if (!go)
        return;
    const u8 src = rd8(ram, a + 0x19D);
    const bool intro = !rd8(ram, kG + 0x14) || src > 1 || (rd8(ram, kG + 0x15) && (src == 0 || mode(ram) == 4));
    if (intro) {
        to_intro(ram, h);
        return;
    }
    round_action(ram, 2, h);
    wr32(ram, kRoundPending, 1);
    call(h, ram, 0x224B78, {});
}

void round_intro(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h) {
    (void)a, (void)b;
    if (rd32(ram, kEndAllowed))
        inc32(ram, kStateFrames);
    const u32 m = mode(ram);
    if (m != 1 && m != 0xA && rd32(ram, kMainMode) != 9) {
        const bool more = rd32(ram, kRoundsPlayed) < rd32(ram, kRoundLimit);
        if (rd32(ram, kStateFrames) == 8) {
            if (more) {
                call(h, ram, 0x2A2A00, {kRoundStackBuffer, 0x30B890, rd32(ram, kRoundsPlayed)});
                call(h, ram, 0x22B330, {kRoundStackBuffer});
                call(h, ram, 0x1EFD20, {0xE1, 0xBA, 0xA, 2, kRoundStackBuffer, 0x1E, kFloat125});
            } else {
                call(h, ram, 0x1EFD20, {0xAB, 0xBA, 0xA, 2, 0x30B8A0, 0x1E, kFloat125});
            }
            call(h, ram, 0x1EFD20, {0xA4, 0xE4, 0xA, 3, 0x356130, 0x1E, kFloat125});
        }
        if (rd32(ram, kStateFrames) == 2) {
            const bool more2 = rd32(ram, kRoundsPlayed) < rd32(ram, kRoundLimit);
            call(h, ram, 0x2248A0, {1, 0, 0x100});
            call(h, ram, 0x224A48, {0, more2 ? rd32(ram, kRoundsPlayed) + 0x101 : 0x10C, 1, 0x100});
        }
        if (rd32(ram, kStateFrames) == 0x70)
            call(h, ram, 0x1EFD20, {0xA4, 0xC2, 7, 3, 0x356138, 0x1E, kFloat2});
        if (rd32(ram, kStateFrames) == 0x78) {
            call(h, ram, 0x2248A0, {0x10CA, 0, 0x100});
            if (rd32(ram, kRoundsPlayed) >= 2)
                call(h, ram, 0x222FE8, {rd32(ram, 0x357788), 0, 1, 0, 0});
        }
    }
    if (rd32(ram, kStateFrames) >= 2) { // 0x199D08(1)
        wr32(ram, p(ram, 0) + 0x6D0, 1);
        wr32(ram, p(ram, 1) + 0x6D0, 1);
    }
    if (rd32(ram, kStateFrames) < 0x97)
        return;
    round_set_6d0(ram, 2);
    if (mode(ram) != 1 && mode(ram) != 0xA)
        call(h, ram, 0x2684F0, {0x2DFBB8, 1});
    wr32(ram, kRoundPending, 5);
}

void round_end_wait(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h) {
    const u32 m = mode(ram);
    if (m == 1 || m == 0xA) {
        if (rd32(ram, kRoundFrames) == 0x6E)
            call(h, ram, 0x250C78, {0xC, 0, 0, 0});
    } else if (rd32(ram, kRoundFrames) == 2 && rd32(ram, kMainMode) != 9) {
        call(h, ram, 0x1BB7B0, {});
    }
    if (s32(rd32(ram, kRoundFrames)) < 0x78)
        return;
    if (mode(ram) == 1 || mode(ram) == 0xA) {
        wr32(ram, kSubRequest, 0x14);
        return;
    }
    u32 k = 4;
    if (rd32(ram, 0x357598) != 0 && (rd32(ram, kFlags) & 0x1E) != 0) {
        if (rd32(ram, 0x3575A4) != 0 && round_match_over(ram, a, b))
            k = 2;
        else
            k = rd32(ram, 0x3575A4) != 0 ? 4 : 2;
    }
    call(h, ram, 0x2694B0, {a, b});
    call(h, ram, 0x2684F0, {0x2DFBB8, k});
    wr32(ram, kRoundPending, 9);
    wr32(ram, kAfterRound, 1);
    if (!rd32(ram, kReplayMode))
        call(h, ram, 0x19B490, {rd32(ram, kRoundsPlayed)});
    if (!round_match_over(ram, a, b) || rd32(ram, kReplayMode))
        return;
    if (rd8(ram, kG + 0x27) == 2) {
        if (mode(ram) == 3)
            call(h, ram, 0x1E8E28, {kG});
        else if (mode(ram) == 0)
            call(h, ram, 0x1E8A48, {kG});
    }
    if (mode(ram) == 6)
        call(h, ram, 0x1E9970, {kG});
}

namespace {

constexpr u32 kBlock = 0x357468; // pointer to the 0x357468 block (getter 0x25C020)
constexpr u32 kCard = 0x1CD58C1;  // u8, getter 0x231730
constexpr u32 kPromptShown = 0x357798, kSaved828 = 0x3577A0, kSaveFlag = 0x357848;

bool allowed(ByteSpan ram) { return rd32(ram, kEndAllowed) != 0; }
bool pad_on(ByteSpan ram, u32 port) { return rd32(ram, kPadOn + 4 * port) != 0; }

// The pad word of the human side: with a CPU fighter, word[port & 1] of the per-port array (port =
// the pad fighter's +0x3E); with two pad fighters, the single word.
u32 side_word(ByteSpan ram, u32 a, u32 b, u32 ports, u32 single) {
    if (rd8(ram, a + 0x19D))
        return rd32(ram, ports + 4 * (rd16(ram, b + 0x3E) & 1));
    if (rd8(ram, b + 0x19D))
        return rd32(ram, ports + 4 * (rd16(ram, a + 0x3E) & 1));
    return rd32(ram, single);
}

u32 pad_fighter(ByteSpan ram) { return rd8(ram, p(ram, 0) + 0x19D) ? p(ram, 1) : p(ram, 0); }

// 0x19C890: remember the save prompt state once.
void prompt_once(std::span<u8> ram) {
    if (rd32(ram, kReplayMode) || rd32(ram, kPromptShown))
        return;
    wr32(ram, 0x35779C, (rd32(ram, 0x356024) & 0x100) ? 1 : 0);
    wr32(ram, kSaved828, rd32(ram, kHumanLost));
    wr32(ram, kHumanLost, 0);
    wr32(ram, kPromptShown, 1);
}

// The "save replay data" line (0x22C2B0 measures it, 0x22BAF8 draws it centred on x = 0x140).
void save_prompt(std::span<u8> ram, const RoundHooks& h) {
    const s32 w = s32(call(h, ram, 0x22C2B0, {6, 0x30B8B0}));
    const s32 half = s32(u32(w) + (u32(w) >> 31)) >> 1;
    call(h, ram, 0x22BAF8, {0x30B8C8, 6, 7, u32(0x140 - half), 0x167, 0x30B8B0});
}

u32 block_fighters(std::span<u8> ram) { // 0x25C068
    const u32 blk = rd32(ram, kBlock), p0 = p(ram, 0), p1 = p(ram, 1);
    const bool cpu = rd8(ram, p0 + 0x19D) != 0;
    wr32(ram, blk + 0x7A8, cpu ? p1 : p0);
    wr32(ram, blk + 0x1754, cpu ? p0 : p1);
    return rd32(ram, rd32(ram, kBlock) + 0x7A8);
}

void announce(std::span<u8> ram, const RoundHooks& h) {
    call(h, ram, 0x224A48, {0, rd32(ram, kResultTable + 12 * round_result_code(ram) + 8), 1, 0x100});
}

} // namespace

void round_result_text(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h) {
    wr32(ram, 0x356104, 1);
    wr32(ram, 0x356108, 5);
    const s16 ma = s16(rd16(ram, a + 0x90));
    if (ma == -1 && s16(rd16(ram, b + 0x90)) == -1) {
        call(h, ram, 0x2A2A00, {0x361000, 0x356110, 5}); // a2 still 5 (the format takes none)
        call(h, ram, 0x2248A0, {0x10D2, 0, 0x100});
        wr32(ram, 0x356108, 0xD);
        return;
    }
    const u32 wi = ma <= 0 ? 1 : 0;
    if (rd8(ram, kG + 0x27) == 1) {
        if (wi == rd8(ram, kG + 0x29)) {
            call(h, ram, 0x2A2A00, {0x361000, 0x356118, 5});
            call(h, ram, 0x2248A0, {0x10C6, 0, 0x100});
            wr32(ram, 0x356108, 5);
        } else {
            call(h, ram, 0x2A2A00, {0x361000, 0x30B808, 5});
            call(h, ram, 0x2248A0, {0x10C7, 0, 0x100});
            wr32(ram, 0x356108, 6);
        }
        return;
    }
    wr32(ram, 0x356104, 2);
    const u32 name = call(h, ram, 0x1E2E80, {u32(s32(s16(rd16(ram, p(ram, wi) + 0x48))))});
    call(h, ram, 0x2A2A00, {0x361000, 0x356120, name});
    call(h, ram, 0x2A2A00, {0x361020, 0x356128, name}); // a2 still the name
    wr32(ram, 0x356108, 5);
    const u32 v = call(h, ram, 0x1E2FF8, {u32(s32(s16(rd16(ram, p(ram, wi) + 0x48))))});
    call(h, ram, 0x2248A0, {1, 0, 0x100});
    call(h, ram, 0x224A48, {0, call(h, ram, 0x1E2C90, {v}), 1, 0x100});
    wr32(ram, kVoice, call(h, ram, 0x1E2CA8, {v}));
}

void round_reset_health(std::span<u8> ram, u32 f, const RoundHooks& h) {
    if (rd32(ram, kReplayMode)) {
        call(h, ram, 0x19B2A0, {f});
    } else {
        const s32 max = s32(rd32(ram, f + 0x6C0)), c = s32(rd32(ram, f + 0x6C4));
        s32 v = max;
        if (rd8(ram, kG + 0x09) && c != 0 && !(max < c))
            v = c;
        wr32(ram, f + 0x6BC, u32(v));
    }
    call(h, ram, 0x1B4090, {f});
    wr16(ram, f + 0x6C8, 0);
}

// fn @ 0x1BCEA8(a, b): the match-end tail of state 9 (round_flow.md §2). round_set_6d0(0), and
// nothing more while the match is not over (the original's bnez jumps straight to the epilogue).
// Otherwise sound_70_gate_356efc(−1, 0x78, 0), then pending 0x18 and action 0x1D when the game-flow
// phase G+0x30 is 7, the main mode is 2, a pad-driven fighter has animation 0xE, and the fighter
// with animation 0xE has more rounds than the other; else pending 0xA and action 7.
void round_state9_match_end(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h) {
    round_set_6d0(ram, 0);
    if (!round_match_over(ram, a, b))
        return;
    call(h, ram, 0x222F80, {0xFFFFFFFF, 0x78, 0});
    bool boss = false;
    if (rd32(ram, kG + 0x30) == 7 && mode(ram) == 2) {
        const u32 p0 = p(ram, 0), p1 = p(ram, 1);
        boss = (!rd8(ram, p0 + 0x19D) && s16(rd16(ram, p0 + 0x42)) == 0xE) ||
               (!rd8(ram, p1 + 0x19D) && s16(rd16(ram, p1 + 0x42)) == 0xE);
    }
    if (boss && ((s16(rd16(ram, a + 0x42)) == 0xE && wins(ram, b) < wins(ram, a)) ||
                 (s16(rd16(ram, b + 0x42)) == 0xE && wins(ram, a) < wins(ram, b)))) {
        wr32(ram, kRoundPending, 0x18);
        round_action(ram, 0x1D, h);
    } else {
        wr32(ram, kRoundPending, 0xA);
        round_action(ram, 7, h);
    }
}

// fn @ 0x1BA508(): the extra-fighter reset (round_flow.md). Clears u32@0x3560F0 and reloads the stage
// rig list 0x2C7E08, then for each of the s32@0x3560E0 extra fighters f = fighter_at(0) + k·0xF20,
// with roster entry e = (flow_get_1b33b08(1) ? u32@(block+0x4C) : 0) + 0x70k (the count re-read before
// every repeat): the fighter reset with the first fighter slot u32@0x2A9420 as the opponent and action
// 4; the rig-matrix reset with the loop index and the entry's kind u32@(e+0x68); kind 0 loads the demo
// record u32@(e+0x6C) over the fighter; kind 1 appends the fighter to the rig list and, only there,
// when u32@0x357D5C equals the kind or 0xB the float u32@0x355068 (read once, before the loop) goes to
// f+0xDB0/0xDB4/0xDB8 (the kind-0 and other-kind paths jump straight to the reacquire); then the input
// reacquire and the rig-quaternion reset, all kinds alike. Ends with fighter_extra_set_6d0(2), stores
// the return 1 back to u32@0x3560F0 and returns 1.
u32 round_extra_fighters_reset(std::span<u8> ram, const RoundHooks& h) {
    u32 f = fighter_at(ram, 0);
    const u32 opp = rd32(ram, kP0);
    const u32 block = flow_get_1b33b08(ram, 1);
    const u32 entries = block ? rd32(ram, block + 0x4C) : 0;
    wr32(ram, 0x3560F0, 0);
    call(h, ram, 0x20E168, {0x2C7E08});  // obj_load_rig_list
    const u32 scale = rd32(ram, 0x355068);
    for (s32 k = 0; k < s32(rd32(ram, 0x3560E0)); k++, f += 0xF20) {
        const u32 e = entries + 0x70 * u32(k);
        const u32 kind = rd32(ram, e + 0x68);
        call(h, ram, 0x199E08, {f, opp, 4});
        call(h, ram, 0x25B078, {f, u32(k), kind});
        if (kind == 0) {
            call(h, ram, 0x25B148, {f, rd32(ram, e + 0x6C)});
        } else if (kind == 1) {
            // Only this path reaches the 0x357D5C compare: the other two jump straight to the
            // input reacquire.
            rig_list_append(ram, 0x2C7E08, f);
            if (const u32 v = flow_get_357d5c(ram); v == kind || v == 0xB) {
                wr32(ram, f + 0xDB0, scale);
                wr32(ram, f + 0xDB4, scale);
                wr32(ram, f + 0xDB8, scale);
            }
        }
        call(h, ram, 0x197EC0, {f});
        call(h, ram, 0x25A080, {f});
    }
    call(h, ram, 0x199D28, {2});
    wr32(ram, 0x3560F0, 1);  // the epilogue stores v0 back to the gate word it cleared on entry
    return 1;
}

void round_state9(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h) {
    inc32(ram, kStateFrames);
    const u32 m = button_mask(ram);
    wr32(ram, 0x3560F0, 0);
    wr32(ram, kIntroFlag, 0);
    const u32 q = rd32(ram, 0x2DFBBC);
    if (q == 0x2DFC44 || q == 0x2DFC84) { // the replay is playing
        if (rd32(ram, kAfterRound)) {
            const u32 v = rd32(ram, 0x357D5C);
            call(h, ram, 0x21F3E0, {0x2CA540, a, b, v});
            call(h, ram, 0x21E890, {0x2CA540, 6, a, b, 0, 0});
            call(h, ram, 0x233548, {});
            wr32(ram, kAfterRound, 0);
            call(h, ram, 0x26AC00, {});
            call(h, ram, 0x1A8710, {});
            call(h, ram, 0x1BA508, {});
            wr32(ram, 0x3560F0, 0);
            call(h, ram, 0x1BAEB0, {});
            call(h, ram, 0x2695B0, {a, b});
            call(h, ram, 0x1BAF18, {});
            call(h, ram, 0x247FF0, {});
            call(h, ram, 0x246E50, {});
        }
        if (!rd32(ram, kTimerHold) && round_match_over(ram, a, b) && call(h, ram, 0x1EC490, {}) && allowed(ram)) {
            if ((side_word(ram, a, b, 0x356020, 0x356050) & 0x100) &&
                !(side_word(ram, a, b, 0x356020, 0x356050) & 0x800))
                prompt_once(ram);
            if (!rd32(ram, kPromptShown) && !rd32(ram, kReplayMode))
                save_prompt(ram, h);
        }
        const s32 rf = s32(rd32(ram, kRoundFrames));
        if (rf - div_s(rf, 60) * 60 >= 0x15 && allowed(ram))
            call(h, ram, 0x22BAF8, {0x30B8D8, 2, 0x15, s16(rd16(ram, b + 0x90)) < 1 ? 0x1CAu : 0x14u, 0x18E});
        const u32 skel = s16(rd16(ram, b + 0x90)) <= 0 ? rd32(ram, b + 0xF08) : rd32(ram, a + 0xF08);
        wr32(ram, skel + 0x1F0, 1);
        if ((side_word(ram, a, b, 0x356028, 0x356054) & m) && !rd32(ram, kAfterRound))
            call(h, ram, 0x2684F0, {0x2DFBB8, 4});
        return;
    }
    call(h, ram, 0x269520, {a, b});
    call(h, ram, 0x20D420, {0x2DFEC0});
    call(h, ram, 0x233548, {});
    wr32(ram, kRoundFrames, 0x78);
    if (rd32(ram, kMainMode) != 9)
        round_result_text(ram, a, b, h);
    if (!round_match_over(ram, a, b)) {
        round_reset_health(ram, a, h);
        round_reset_health(ram, b, h);
        wr32(ram, kRoundPending, 0xB);
        round_set_6d0(ram, 0); // 0x1BD008
        wr32(ram, kRoundPending, 0xB);
        round_action(ram, 6, h);
        return;
    }
    wr32(ram, kRoundPending, 0xA);
    round_state9_match_end(ram, a, b, h);
}

void round_match_end(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h) {
    inc32(ram, kStateFrames);
    if (rd32(ram, kRoundFrames) == 0x82)
        call(h, ram, 0x1BB9F0, {a, b});
    // 0x2695A8 always returns 1.
    bool saved = false; // reached the save-prompt tail (0x1BD5A0) without recording
    if (!rd32(ram, kTimerHold) && round_match_over(ram, a, b) && call(h, ram, 0x1EC490, {})) {
        if (rd32(ram, kSaveFlag)) {
            saved = true;
        } else if (allowed(ram)) {
            if ((side_word(ram, a, b, 0x356020, 0x356050) & 0x100) &&
                !(side_word(ram, a, b, 0x356020, 0x356050) & 0x800))
                prompt_once(ram);
            if (!rd32(ram, kPromptShown) && !rd32(ram, kReplayMode)) {
                if (rd32(ram, kSaveFlag))
                    saved = true;
                else
                    save_prompt(ram, h);
            }
        }
    }
    if (!saved && !rd32(ram, kSaveFlag)) {
        wr32(ram, 0x357E18, call(h, ram, 0x2257E0, {p(ram, 0), p(ram, 1)})); // 0x19B260
        if (rd32(ram, kPromptShown)) {
            call(h, ram, 0x19C900, {});
            wr32(ram, kSaveFlag, 1);
        }
    }
    bool beep = pad_on(ram, 0) && (rd32(ram, kPadEdge) & 0x800) && allowed(ram) && !rd8(ram, kCard);
    if (!beep)
        beep = pad_on(ram, 1) && (rd32(ram, kPadEdge + 4) & 0x800) && allowed(ram) && !rd8(ram, kCard);
    if (beep) {
        call(h, ram, 0x224B78, {});
    } else {
        const u32 st = rd32(ram, kRoundState);
        const bool done = (st == 0x18 || st == 0x1B) ? (rd8(ram, a + 0x272) || rd8(ram, b + 0x272))
                                                     : round_move_done(ram, rd8(ram, kG + 0x2D) ? b : a);
        if (!done && s32(rd32(ram, kRoundFrames)) < 0x177)
            return;
    }
    if (rd32(ram, kSaveFlag) && rd8(ram, kCard)) {
        wr32(ram, kRoundPending, 0x1C);
        wr32(ram, 0x3580D0, 2);
        wr32(ram, 0x357D90, 0);
        wr8(ram, kG + 0x04, 0);
        wr32(ram, kRoundFrames, 0);
        inc32(ram, kStateFrames);
    } else {
        if (rd32(ram, kSaveFlag))
            wr32(ram, kHumanLost, rd32(ram, kSaved828)); // 0x19ABB0
        wr32(ram, kRoundPending, 0x1D);
    }
    if (!rd32(ram, kReplayMode) && round_match_over(ram, a, b))
        return;
    if (s8(rd8(ram, 0x3564B8))) {
        call(h, ram, 0x1DE050, {});
        wr8(ram, 0x3564B8, 0);
        wr8(ram, kG + 0x04, 1);
        wr32(ram, 0x357D3C, u32(s32(s8(rd8(ram, 0x357890)))));
        wr32(ram, kSubRequest, u32(s32(s8(rd8(ram, 0x357891)))));
    } else {
        wr32(ram, kSubRequest, 0xC);
    }
}

void round_between(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h) {
    const u32 m = button_mask(ram);
    inc32(ram, kStateFrames);
    if (rd32(ram, kRoundFrames) == 0x82)
        call(h, ram, 0x1BB9F0, {a, b});
    bool go = ((pad_on(ram, 0) && (rd32(ram, kPadEdge) & m)) || (rd32(ram, kReplayMode) && (rd32(ram, kPadEdge2) & m))) &&
              allowed(ram);
    if (!go)
        go = pad_on(ram, 1) && (rd32(ram, kPadEdge + 4) & m) && allowed(ram);
    if (!go)
        go = round_move_done(ram, a) || round_move_done(ram, b) || s32(rd32(ram, kRoundFrames)) >= 0x177;
    if (!go)
        return;
    wr32(ram, kRoundPending, 0x1D);
    if (!round_match_over(ram, a, b))
        wr32(ram, kSubRequest, 0xC);
}

namespace {

void state_1d(std::span<u8> ram, const RoundHooks& h) { // 0x1BD900
    call(h, ram, 0x233328, {});
    call(h, ram, 0x1DDDE8, {});
    call(h, ram, 0x1EFCE8, {});
    call(h, ram, 0x1FAB38, {});
    wr32(ram, kRoundPending, 0x1E);
    call(h, ram, 0x224BD0, {});
}

// float(n) * 64 / 30 (+ base), at most cap.
u32 fade_level(s32 n, u32 base, u32 cap) {
    u32 f = ee::div(ee::mul(ee::from_int(n), 0x42800000), 0x41F00000);
    if (base)
        f = ee::add(f, base);
    return ee::compare(f, cap) < 0 ? f : cap;
}

} // namespace

void round_fade(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h) {
    const s32 rf = s32(rd32(ram, kRoundFrames));
    if (rd8(ram, kCard) || rf < 0x1E) {
        call(h, ram, 0x251848, {0, 0, 0, fade_level(rf, 0, 0x42800000)});
        call(h, ram, 0x2516C0, {});
        wr32(ram, kVoice, u32(rf));
        return;
    }
    const s32 d = rf - s32(rd32(ram, kVoice));
    if (d < 0x1E) {
        call(h, ram, 0x251848, {0, 0, 0, fade_level(d, 0x42800000, 0x43000000)});
        call(h, ram, 0x2516C0, {});
        return;
    }
    call(h, ram, 0x251848, {0, 0, 0, 0x43000000});
    call(h, ram, 0x2516C0, {});
    wr8(ram, kG + 0x04, 1);
    wr32(ram, 0x3580A4, rd32(ram, 0x3580A4) | 1);
    wr32(ram, kHumanLost, rd32(ram, kSaved828));
    state_1d(ram, h);
    wr32(ram, kVoice, 0xFFFFFFFF);
    (void)a, (void)b;
}

void round_state_d(std::span<u8> ram, const RoundHooks& h) {
    const u32 f = pad_fighter(ram);
    inc32(ram, kStateFrames);
    wr32(ram, kIntroFlag, 0);
    if (!round_move_done(ram, f) && !(rd32(ram, kPadEdge + 4 * rd16(ram, f + 0x3E)) & 0x800))
        return;
    round_action(ram, 0x17, h);
    wr32(ram, kRoundPending, 0xE);
    call(h, ram, 0x224B78, {});
}

void round_state_e(std::span<u8> ram, const RoundHooks& h) {
    if (allowed(ram)) {
        inc32(ram, kStateFrames);
        const u32 c = rd32(ram, kStateFrames);
        if (c == 8) {
            const u32 v = call(h, ram, 0x1E2FF8, {u32(s32(s16(rd16(ram, pad_fighter(ram) + 0x48))))});
            call(h, ram, 0x2248A0, {1, 0, 0x100});
            call(h, ram, 0x224A48, {0, call(h, ram, 0x1E2C90, {v}), 1, 0x100});
            call(h, ram, 0x1EFD20, {0xA4, 0xBA, 0xA, 3, 0x356130, 0x1E, kFloat125});
        } else if (c == 0x8E) {
            call(h, ram, 0x1EFD20, {0xA4, 0xC2, 7, 3, 0x356138, 0x1E, kFloat2});
        } else if (c == 0x96) {
            call(h, ram, 0x2248A0, {0x10CA, 0, 0x100});
            wr32(ram, kRoundPending, 0xF);
        }
    }
    if (!call(h, ram, 0x1D3F90, {})) {
        wr32(ram, kAfterRound, 0);
        return;
    }
    const s32 rf = s32(rd32(ram, kRoundFrames)) + 1;
    wr32(ram, kRoundFrames, u32(rf));
    u32 flag = rd32(ram, kAfterRound);
    if (!flag)
        wr8(ram, kG + 0x04, 0);
    if (rf >= 0xB && s16(rd16(ram, pad_fighter(ram) + 0x9C)) == 1) {
        wr32(ram, 0x3580D0, 2);
        if (!rd32(ram, kAfterRound))
            call(h, ram, 0x222EF0, {0x2A, 1});
        flag = 1;
        wr32(ram, kAfterRound, 1);
    }
    if (!flag || !call(h, ram, 0x24EC90, {}))
        return;
    call(h, ram, 0x215410, {0});
    if (rd32(ram, kPadEdge + 4 * rd16(ram, pad_fighter(ram) + 0x3E)) & 0x800) {
        wr8(ram, kG + 0x04, 1);
        call(h, ram, 0x19A338, {0xFFFFFFFF});
        wr32(ram, 0x3580A4, rd32(ram, 0x3580A4) | 1);
    }
}

void round_state_11(std::span<u8> ram, const RoundHooks& h) {
    inc32(ram, kStateFrames);
    const bool press = (pad_on(ram, 0) && (rd32(ram, kPadEdge) & 0x800)) ||
                       (pad_on(ram, 1) && (rd32(ram, kPadEdge + 4) & 0x800));
    if (!press && rd32(ram, kStateFrames) < 0xF1)
        return;
    call(h, ram, 0x224B78, {});
    round_action(ram, 0x12, h);
    wr32(ram, kRoundPending, 0x12);
}

void round_state_12(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h) {
    const u32 s3 = block_fighters(ram);
    const u32 s0 = rd32(ram, rd32(ram, kBlock) + 0x1754);
    if (allowed(ram))
        inc32(ram, kStateFrames);
    if (!rd32(ram, kPause2) && !rd32(ram, kPause) && !rd32(ram, rd32(ram, kBlock) + 0x1DB4)) {
        wr32(ram, kRoundTimer, rd32(ram, kRoundTimer) - 1);
        inc32(ram, kG + 0x38);
    }
    if (hp(ram, s3) != 0 && s32(rd32(ram, kRoundTimer)) > 0) {
        if (hp(ram, s0) != 0)
            return;
        wr32(ram, kRoundFrames, 0);
        call(h, ram, 0x263DE8, {});
        wr32(ram, kRoundPending, 0x14);
        round_result(ram, a, b, h);
        if (s16(rd16(ram, s3 + 0x3C)) != 1) {
            wr8(ram, kG + 0x2E, 1);
            wr8(ram, kG + 0x2C, 1);
            wr8(ram, kG + 0x2D, 0);
        } else {
            wr8(ram, kG + 0x2D, 1);
            wr8(ram, kG + 0x2C, 2);
            wr8(ram, kG + 0x2E, 0);
        }
        announce(ram, h);
        return;
    }
    wr32(ram, kRoundPending, 0x13);
    wr32(ram, kRoundOver, 1);
    wr32(ram, kRoundFrames, 0);
    round_result(ram, a, b, h);
    wr32(ram, kFlags, rd32(ram, kFlags) & ~0x38u);
    announce(ram, h);
    if (s16(rd16(ram, s3 + 0x3C)) != 0) {
        wr8(ram, kG + 0x2E, 1);
        wr8(ram, kG + 0x2C, 1);
        wr8(ram, kG + 0x2D, 0);
    } else {
        wr8(ram, kG + 0x2D, 1);
        wr8(ram, kG + 0x2C, 2);
        wr8(ram, kG + 0x2E, 0);
    }
}

void round_state_14(std::span<u8> ram, const RoundHooks& h) {
    if (rd32(ram, kRoundFrames) == 2)
        call(h, ram, 0x1BB7B0, {});
    if (rd32(ram, 0x2DDF20) != 0x19) // 0x263D30
        return;
    if (rd32(ram, kG + 0x30) < 3) {
        wr32(ram, kRoundPending, 0x1D);
        return;
    }
    const u32 c = call(h, ram, 0x1E5070, {rd8(ram, kG + 0x29)});
    const u32 s0 = call(h, ram, 0x1E2FA0, {c});
    call(h, ram, 0x1EC3B0, {c});
    wr32(ram, kIntroFlag, 0);
    call(h, ram, 0x1EAB28, {s0});
    round_action(ram, 0x14, h);
    call(h, ram, 0x263338, {});
}

void round_state_15(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h) {
    if (rd32(ram, 0x1D83E28) != 9) // 0x2632C0
        return;
    wr8(ram, a + 0x19D, rd8(ram, a + 0x19D) == 0);
    wr8(ram, b + 0x19D, rd8(ram, b + 0x19D) == 0);
    call(h, ram, 0x1DE050, {});
    call(h, ram, 0x1DDE90, {});
    const u32 f = block_fighters(ram);
    const u32 id = u32(s32(s16(rd16(ram, f + 0x48))));
    const u32 s3 = call(h, ram, 0x1E2FA0, {id});
    const u32 s1 = rd32(ram, rd32(ram, kBlock) + 0x1780);
    const s32 v = s32(call(h, ram, 0x1EA650, {id, s1}));
    if (v >= 0) {
        call(h, ram, 0x1EA788, {4, id, s1, u32(v)});
        call(h, ram, 0x1FBA10, {4, s3, u32(s32(s16(rd16(ram, f + 0x3C))))});
    }
    call(h, ram, 0x1FDAC8, {});
}

void round_state3(std::span<u8> ram, u32 a, u32 b) {
    wr32(ram, kIntroFlag, 0);
    inc32(ram, kStateFrames);
    if (!rd8(ram, a + 0x272) && !rd8(ram, b + 0x272))
        return;
    wr32(ram, kRoundOver, 1);
    wr32(ram, kRoundPending, 6);
    wr32(ram, kSubRequest, 0x14);
}

void round_live(std::span<u8> ram, u32 a, u32 b, const RoundHooks& h) {
    if (rd32(ram, kEndAllowed))
        inc32(ram, kStateFrames);
    if (!rd32(ram, kPause2) && !rd32(ram, kPause)) {
        if (!rd32(ram, kTimerHold))
            wr32(ram, kRoundTimer, rd32(ram, kRoundTimer) - 1);
        inc32(ram, kG + 0x38);
    }
    if (hp(ram, a) != 0 && hp(ram, b) != 0 && s32(rd32(ram, kRoundTimer)) > 0 &&
        (mode(ram) != 1 || rd32(ram, kStateFrames) < 0x709))
        return;
    if (!rd32(ram, kEndAllowed))
        return;
    wr32(ram, kRoundPending, 6);
    wr32(ram, kRoundOver, 1);
    round_result(ram, a, b, h);
    round_score(ram, a, b);
    round_carry_health(ram, a, b);
    round_time_totals(ram);
}

void round_tick(std::span<u8> ram, const RoundHooks& h) {
    const u32 a = p(ram, 0), b = p(ram, 1);
    wr32(ram, kRoundState, rd32(ram, kRoundPending));
    const u32 st = rd32(ram, kRoundState);
    if (s32(st) >= 6 && !rd32(ram, kPause) && st != 0xF && st != 0xE)
        inc32(ram, kRoundFrames);
    round_health_percent(ram);
    switch (rd32(ram, kRoundState)) {
    case 0: case 0x16: case 0x17: case 0x19: case 0x1A: round_state0(ram, a, b, h); break;
    case 1: round_state1(ram, a, b, h); break;
    case 2: round_state2(ram, a, b, h); break;
    case 3: round_state3(ram, a, b); break;
    case 4: round_intro(ram, a, b, h); break;
    case 5: round_live(ram, a, b, h); break;
    case 6: case 7: wr32(ram, kRoundPending, 8); break; // 0x1BCC10 is empty, 0x1BCC18
    case 8: round_end_wait(ram, a, b, h); break;
    case 9: round_state9(ram, a, b, h); break;
    case 0xA: case 0x18: case 0x1B: round_match_end(ram, a, b, h); break;
    case 0xB: round_between(ram, a, b, h); break;
    case 0xD: round_state_d(ram, h); break;
    case 0xE: case 0xF: round_state_e(ram, h); break;
    case 0x10:
        if (allowed(ram))
            inc32(ram, kStateFrames);
        call(h, ram, 0x1AD968, {});
        break;
    case 0x11: round_state_11(ram, h); break;
    case 0x12: round_state_12(ram, a, b, h); break;
    case 0x13:
        if (rd32(ram, kRoundFrames) == 2)
            call(h, ram, 0x1BB7B0, {});
        if (s32(rd32(ram, kRoundFrames)) >= 0xB4) {
            wr32(ram, kRoundPending, 0x1D);
            wr32(ram, kIntroFlag, 0);
        }
        break;
    case 0x14: round_state_14(ram, h); break;
    case 0x15: round_state_15(ram, a, b, h); break;
    case 0x1C: round_fade(ram, a, b, h); break;
    case 0x1D:
        state_1d(ram, h);
        call(h, ram, 0x233328, {}); // 0x1BD948
        break;
    case 0x1E: call(h, ram, 0x233328, {}); break;
    default: break;
    }
    const s32 mm = s32(rd32(ram, kMainMode));
    if (mm == 6 || mm == 7)
        return;
    call(h, ram, 0x1BC090, {});
    round_voice_countdown(ram, h);
    if (rd32(ram, kRoundState) != 0x15)
        call(h, ram, 0x1EB758, {});
}

} // namespace t4r::fight
