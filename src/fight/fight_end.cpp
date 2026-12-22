// How a fight ends (J8.5), ported from docs/specs/fight_end.md.

#include "fight/fight_end.h"

#include <algorithm>
#include <initializer_list>

namespace t4r::fight {

namespace {

constexpr u32 kGame = 0x2A8BF8, kFighters = 0x2A9420, kWait = 0x356008, kNewRecord = 0x36EE18;
constexpr u32 kTimes = 0x36C5F8, kWins = 0x36D7C8, kForceTimes = 0x36E998, kScores = 0x36ED28;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    void state(u32 s) const { (*this)(0x197A18, {s}); }
    void mode(u32 m, u32 s) const { (*this)(0x197888, {m, s}); }
    // The fighter of a side: the entry on the select screen, and the character it stands for.
    u32 slot(u32 side) const { return (*this)(0x1E5070, {side}); }
    u32 character(u32 slot) const { return (*this)(0x1E2FA0, {slot}); }
};

void add(std::span<u8> ram, u32 a, u32 v) { wr32(ram, a, rd32(ram, a) + v); }
u32 signed_bit(u32 k) { return 1u << (k & 31); }
void set_bits64(std::span<u8> ram, u32 a, u32 bits) { // the 32-bit mask reaches 64 bits with its sign
    wr32(ram, a, rd32(ram, a) | bits);
    if (s32(bits) < 0)
        wr32(ram, a + 4, ~0u);
}
bool any64(ByteSpan ram, u32 a, u32 bits) { return (rd32(ram, a) & bits) != 0 || (s32(bits) < 0 && rd32(ram, a + 4) != 0); }

// Whether a second or more passed: the frames counted, 150 on the challenger's screens.
u32 waited(std::span<u8> ram) {
    add(ram, kWait, 1);
    return rd32(ram, kWait);
}

s32 place_in(std::span<u8> ram, u32 table, u32 character, u32 value, bool lower) {
    for (s32 k = 0; k < 20; k++) {
        const u32 there = rd32(ram, table + 12 * u32(k) + 8);
        if (!(lower ? value < there : there < value))
            continue;
        wr32(ram, kNewRecord, 1);
        wr32(ram, kNewRecord + 4, character);
        wr32(ram, kNewRecord + 8, u32(k));
        for (s32 r = 19; r > k; r--)
            for (u32 w = 0; w < 12; w += 4)
                wr32(ram, table + 12 * u32(r) + w, rd32(ram, table + 12 * u32(r - 1) + w));
        return k;
    }
    return -1;
}

} // namespace

u32 state_replay_over(std::span<u8> ram, StepCall call, u32 fight) {
    const Out out{ram, call};
    out(0x1DE768);
    switch (rd32(ram, fight)) {
    case 1: out(0x1FDAC8); break;
    case 2: out.mode(9, 0); break;
    case 10:
        if (ram[0x3564B8] == 0) {
            out(0x196F60, {1});
            break;
        }
        ram[0x3564B8] = 0;
        out.mode(u32(s32(s8(ram[0x357890]))), u32(s32(s8(ram[0x357891]))));
        break;
    default: out(0x196F60, {2});
    }
    return 0;
}

u32 state_scene_over(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x201BA0) != 0)
        out.state(2);
    return 0;
}

void round_music_side(std::span<u8> ram, StepCall call) {
    const u8 a = ram[rd32(ram, kFighters) + 0x19D], b = ram[rd32(ram, kFighters + 4) + 0x19D];
    const bool against_cpu = a == 1 && b == 0;
    ram[kGame + 0x14] = against_cpu;
    const bool three = against_cpu ? ram[kGame + 0x16] == 0 : !(a == 1 && b == 1) && ram[kGame + 0x15] != 0;
    Out{ram, call}(0x198DD0, {three ? 3u : 2u});
}

u32 state_round_ready(std::span<u8> ram, StepCall call, u32 fight) {
    const Out out{ram, call};
    add(ram, 0x35788C, ~0u);
    if (out(0x202850) == 0 || s32(rd32(ram, 0x35788C)) > 0)
        return 0;
    out(0x197A68, {1});
    out.state(13);
    out(0x22A030, {0});
    ram[rd32(ram, kFighters) + 0x19B] = ram[fight + 0x1B];
    ram[rd32(ram, kFighters + 4) + 0x19B] = ram[fight + 0x1C];
    out(0x1BB6D0);
    out(0x19A338, {~0u});
    out(0x197DA8, {1});
    out(0x250CD8, {0x10, 0, 0, 0});
    return 0;
}

u32 state_challenger_load(std::span<u8> ram, StepCall call, u32 fight) {
    const Out out{ram, call};
    out(0x1DF300, {fight});
    out(0x22BAF8, {0x30D300, 2, 0x16, 0x4D, 0xD1});
    if (s32(waited(ram)) > 150 && out(0x201BA0) != 0) {
        out(0x1FA478);
        out(0x1E4FB0, {1});
        out(0x1DDE48);
    }
    return 0;
}

u32 state_story_won(std::span<u8> ram, StepCall call, u32 fight) {
    if (rd32(ram, fight) == 2)
        Out{ram, call}(0x1E9668, {fight});
    return 1;
}

u32 state_film(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x228580, {out(0x1DEA28), 3, 4, 30, 4, 30});
    return 0;
}

u32 state_game_over(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x222EF0, {0x11});
    wr32(ram, kWait, 0);
    out(0x1BB6C0, {0});
    out.state(15);
    out(0x224A48, {0, 0x11B, 1, 0x100});
    out(0x1BE528);
    return 1;
}

u32 state_game_over_wait(std::span<u8> ram, StepCall call, u32 fight) {
    const Out out{ram, call};
    out(0x22BAF8, {0x30D2D0, 3, 0x14, 0x56, 0xC6});
    out(0x19AA48);
    if (s32(waited(ram)) <= 180)
        return 0;
    out(0x1DE768);
    if (rd32(ram, kGame) == 9) { // Tekken Force: its score
        const u32 slot = u32(s32(s16(rd16(ram, rd32(ram, kFighters + 4 * ram[fight + 0x2E]) + 0x48))));
        const u32 character = out.character(slot), score = rd32(ram, out(0x25C020) + 0x1780);
        if (const u32 place = out(0x1EA650, {slot, score}); s32(place) >= 0) {
            out(0x1EA788, {4, slot, score, place});
            out(0x1FBA10, {4, character, ram[fight + 0x2E]});
        }
    }
    out(0x1FDAC8);
    return 0;
}

u32 state_continue(std::span<u8> ram, StepCall call, u32 fight) {
    const Out out{ram, call};
    const s32 left = s32(out(0x1E8878, {ram[fight + 0x2E], 1}));
    const u32 loser = ram[fight + 0x2E];
    out(0x19AA48);
    if (left <= 0) {
        out.state(14);
        out(0x222F60, {0});
    } else if (out(0x1DE450, {loser, 0}) != 0) {
        out(0x222F60, {0});
        out(0x22A980, {0});
        out(0x1BB6C0, {ram[fight + 5]});
        if (rd32(ram, kGame) == 9) {
            out(0x263D80);
            out(0x233328);
        }
        out(0x1E8870, {loser});
        if (ram[fight + 0xD] == 0) {
            out.state(0);
        } else { // another character may be picked
            out(0x1E4F68, {loser});
            out(0x1E4D70, {loser == 0 ? 1u : 2u});
            out(0x1DDE48);
        }
    }
    out(0x22BAF8, {0x30D2E8, 3, 0x12, 0x22, 0xC2, u32(left / 110 + 1)});
    return 0;
}

u32 state_challenger(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x1DE768);
    out(0x222EF0, {2});
    wr32(ram, kWait, 0);
    out(0x1A8FA0, {1});
    out(0x1EFCE8);
    out.state(17);
    return 1;
}

u32 state_challenger_wait(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x19AA48);
    out(0x22BAF8, {0x30D300, 2, 0x16, 0x4D, 0xD1});
    const s32 n = s32(waited(ram));
    if (out(0x2695A8) != 0 && n > 150) {
        out(0x1E4FB0, {1});
        out(0x1DDE48);
        out(0x22A980, {0});
    }
    return 0;
}

void end_time_attack(std::span<u8> ram, StepCall call, u32 fight) {
    const Out out{ram, call};
    const u32 slot = out.slot(ram[fight + 0x29]), character = out.character(slot);
    if (ram[fight + 0x2D] != ram[fight + 0x29]) {
        wr32(ram, fight + 0x3C, rd32(ram, fight + 0x38));
        out(0x197BD8, {ram[fight + 0x2E], 0});
        out(0x1EAB28, {character});
        out.state(18);
        return;
    }
    wr32(ram, fight + 0x3C, 0);
    add(ram, fight + 0x40, rd32(ram, fight + 0x38));
    add(ram, fight + 0x30, 1);
    if (rd32(ram, fight + 0x30) < ram[fight + 0x24]) {
        out.state(1);
        return;
    }
    out(0x1EC1A0, {slot});
    wr32(ram, fight + 0x48, slot);
    wr32(ram, fight + 0x44, ram[fight + 0x2D]);
    if (const u32 place = out(0x1EA190, {slot, rd32(ram, fight + 0x40)}); s32(place) >= 0) {
        out(0x1EA788, {0, slot, rd32(ram, fight + 0x40), place});
        out(0x1FBA10, {0, character, ram[fight + 0x2D]});
    }
    out(0x197A68, {0});
    out(0x1EAB28, {character});
    out(0x197BD8, {ram[fight + 0x2D], 0});
    out(0x266CF0);
    out.mode(12, 0);
}

void end_story(std::span<u8> ram, StepCall call, u32 fight) {
    const Out out{ram, call};
    const u32 character = out.character(out.slot(ram[fight + 0x29]));
    if (ram[fight + 0x2D] == ram[fight + 0x29]) {
        const u32 time = rd32(ram, fight + 0x38);
        wr32(ram, fight + 0x38, 0);
        wr32(ram, fight + 0x3C, 0);
        add(ram, fight + 0x40, time);
        out.state(3);
        return;
    }
    out(0x1EAB28, {character});
    wr32(ram, fight + 0x3C, rd32(ram, fight + 0x38));
    out(0x197BD8, {ram[fight + 0x2E], 0});
    out.state(18);
}

void end_vs(std::span<u8> ram, StepCall call, u32 fight) {
    const Out out{ram, call};
    const u8 how = ram[fight + 0x2C]; // 1 and 2 a winner, 3 a draw
    add(ram, fight + 0x34, 1);
    const auto count = [&](u32 at) { wr16(ram, at, u16(rd16(ram, at) + 1)); };
    if (how == 1 || how == 2) {
        const u32 winner = out.character(out.slot(ram[fight + 0x2D])), loser = out.character(out.slot(ram[fight + 0x2E]));
        count(fight + 0x44 + 4 * ram[fight + 0x2D]);
        out(0x1EAA98, {winner, loser});
        out(0x1EAB28, {winner});
    } else if (how == 3) {
        const u32 a = out.character(out.slot(0)), b = out.character(out.slot(1));
        count(fight + 0x4C);
        out(0x1EAAE0, {a, b});
    }
    out(0x1E4D70, {3});
    out(0x1DDE48);
}

void end_team(std::span<u8> ram, StepCall call, u32 fight, u32 sp) {
    const Out out{ram, call};
    for (u32 k = 0; k < 2; k++)
        wr32(ram, sp + 4 * k, out.character(out.slot(k)));
    const auto character = [&](u32 side) { return rd32(ram, sp + 4 * side); };
    const u8 how = ram[fight + 0x2C], who = ram[fight + 0x27]; // `who` plays: 1 one person, 2 two
    wr16(ram, fight + 0x48 + 2 * ram[fight + 0x68], how);
    if (how == 1 || how == 2) {
        out(0x1DE6E0, {ram[fight + 0x2D]});
        ram[fight + 0x72 + 13 * ram[fight + 0x2E]]++;
        if (ram[fight + 0x27] == 1) {
            if (ram[fight + 0x2E] == ram[fight + 0x29])
                out(0x1EAB28, {character(ram[fight + 0x29])});
        } else if (ram[fight + 0x27] == 2) {
            out(0x1EAA98, {character(ram[fight + 0x2D]), character(ram[fight + 0x2E])});
        }
    } else if (how == 3) {
        ram[fight + 0x72]++;
        ram[fight + 0x7F]++;
        if (who == 1)
            out(0x1EAB28, {character(ram[fight + 0x29])});
        else if (who == 2)
            out(0x1EAA98, {character(0), character(1)});
    }
    ram[fight + 0x68]++;
    if (ram[fight + 0x72] < ram[fight + 0x75] && ram[fight + 0x7F] < ram[fight + 0x82]) { // both teams have someone left
        out(0x1BB6C0, {ram[fight + 5]});
        out.state(1);
        return;
    }
    for (u32 k = 0; k < 2; k++) {
        if (ram[fight + 0x72 + 13 * k] < ram[fight + 0x75 + 13 * k] && ((ram[fight + 0x28] >> k) & 1) != 0 && ram[fight + 0x2C] != 3)
            out(0x1EAB28, {character(k)});
        out(0x197BD8, {k, 0});
    }
    out(0x1BB6C0, {0});
    out(0x265660);
    out.mode(12, 0);
}

void end_survival(std::span<u8> ram, StepCall call, u32 fight) {
    const Out out{ram, call};
    const u32 player = ram[fight + 0x29], slot = out.slot(ram[fight + 0x2E]), character = out.character(slot);
    if (ram[fight + 0x2D] == player) {
        add(ram, fight + 0x30, 1);
        add(ram, fight + 0x68 + 4 * character, 1);
        out.state(1);
        return;
    }
    const u32 wins = fight + 0x50;
    wr32(ram, fight + 0x44, player);
    wr32(ram, fight + 0x48, slot);
    if (const u32 place = out(0x1EA330, {slot, rd32(ram, wins)}); s32(place) >= 0) {
        out(0x1EA788, {1, slot, rd32(ram, wins), place});
        out(0x1FBA10, {1, character, ram[fight + 0x2E]});
    }
    out(0x197BD8, {player, 0});
    out(0x1EAB28, {character});
    out(0x266F50);
    out.mode(12, 0);
}

void end_force_stage(std::span<u8> ram, StepCall call, u32 fight) {
    const Out out{ram, call};
    const u32 character = out.character(out.slot(ram[fight + 0x29]));
    if (ram[fight + 0x2D] != ram[fight + 0x29]) {
        wr32(ram, fight + 0x3C, rd32(ram, fight + 0x38));
        out(0x197BD8, {ram[fight + 0x29], 0});
        out(0x1EAB28, {character});
        out.state(18);
        return;
    }
    wr32(ram, fight + 0x3C, 0);
    add(ram, fight + 0x40, rd32(ram, fight + 0x38));
    add(ram, fight + 0x30, 1);
    if (rd32(ram, fight + 0x30) < ram[fight + 0x24]) {
        out.state(1);
        return;
    }
    out(0x1EC3B0);
    out(0x197A68, {0});
    out(0x1EAB28, {character});
    out(0x197BD8, {ram[fight + 0x29], 0});
    out.mode(9, 0);
}

void end_force(std::span<u8> ram, StepCall call, u32 fight) {
    const Out out{ram, call};
    const u32 character = out.character(out.slot(ram[fight + 0x29]));
    wr32(ram, fight + 0x3C, 0);
    add(ram, fight + 0x40, rd32(ram, fight + 0x38));
    out(0x197A68, {0});
    out(0x1EAB28, {character});
    out(0x197BD8, {ram[fight + 0x2D], 0});
    out.mode(9, 0);
}

void story_next(std::span<u8> ram, StepCall call, u32 fight) {
    const Out out{ram, call};
    const u32 slot = out.slot(ram[fight + 0x29]), character = out.character(slot);
    add(ram, fight + 0x30, 1);
    out(0x1DE9F8, {fight});
    if (rd32(ram, fight + 0x30) < ram[fight + 0x24]) {
        out.state(1);
        return;
    }
    out(0x1EC450);
    out(0x1EC4B0, {slot});
    out(0x1EC248, {slot});
    out(0x1EAB28, {character});
    out(0x197BD8, {ram[fight + 0x2D], 0});
    out(0x197A68, {0});
    out.state(20);
}

void fight_over(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x22A980, {0});
    out.mode(11, 0);
    out.state(0);
    const u32 tables = rd32(ram, 0x39AEC8); // which record was beaten: 4 Tekken Force, 1 time attack, 2 survival
    const u32 page = rd32(ram, 0x357938) != 1 ? 0 : tables & 4 ? 4 : tables & 1 ? 0 : 1;
    wr32(ram, 0x356924, page);
    wr32(ram, 0x357934, rd32(ram, 0x3103B8 + 4 * page));
}

void wins_in_a_row(std::span<u8> ram, StepCall call, u32 port) {
    const Out out{ram, call};
    if (port == out(0x197AD8)) {
        wr32(ram, 0x357860, u32(std::min(s32(rd32(ram, 0x357860) + 1), 999)));
        return;
    }
    out(0x197AC8, {port});
    out(0x197AE8, {(port + 1) & 1});
    wr32(ram, 0x357860, 1);
}

void save_story_seen(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 save = out(0x1E2050);
    if (ram[save + 0x75] == 0)
        ram[save + 0x38] = 1;
    ram[save + 0x75] = 1;
    out(0x231AE8);
}

void save_story_won(std::span<u8> ram, StepCall call, u32 slot) {
    const Out out{ram, call};
    const u32 save = out(0x1E2050), k = out(0x1E3098, {slot});
    set_bits64(ram, save + 0x48, signed_bit(k));
    if (k == 0x10 || k == 0x11)
        set_bits64(ram, save + 0x48, 0x30000);
    out(0x231AE8);
}

void save_story_unlocks(std::span<u8> ram, StepCall call, u32 slot) {
    const Out out{ram, call};
    const u32 save = out(0x1E2050), character = out.character(slot), entry = 0x30F7E8 + 12 * character;
    if (rd32(ram, entry) != 0) {
        out(0x1EC100, {save, entry});
        out(0x231AE8);
    }
    const u32 won = signed_bit(character), prize = rd32(ram, entry + 8);
    if (any64(ram, save + 0x40, won))
        return;
    if (prize == 9 || any64(ram, save + 0x50, signed_bit(prize))) {
        out(0x1EC1A0, {slot});
        return;
    }
    set_bits64(ram, save + 0x50, signed_bit(prize));
    set_bits64(ram, save + 0x40, won);
    out(0x1EC100, {save, 0x30F7A0 + 8 * prize});
    out(0x231AE8);
}

s32 record_place_time(std::span<u8> ram, StepCall call, u32 slot, u32 value) {
    const u32 character = Out{ram, call}.character(slot);
    return place_in(ram, kTimes + 0xF0 * character, character, value, true);
}
s32 record_place_wins(std::span<u8> ram, StepCall call, u32 slot, u32 value) {
    const u32 character = Out{ram, call}.character(slot);
    return place_in(ram, kWins + 0xF0 * character, character, value, false);
}
s32 record_place_score(std::span<u8> ram, StepCall call, u32 slot, u32 value) {
    return place_in(ram, kScores, Out{ram, call}.character(slot), value, false);
}

void record_put(std::span<u8> ram, StepCall call, s32 table, u32 slot, u32 value, s32 place) {
    const Out out{ram, call};
    const u32 character = out.character(slot);
    if (place < 0 || place >= (table == 3 ? 4 : 20))
        return;
    u32 at = 12 * u32(place);
    switch (table) {
    case 0: at += kTimes + 0xF0 * character, value = std::min(value, 0x57E04u); break;
    case 1: at += kWins + 0xF0 * character, value = std::min(value, 999u); break;
    case 3: at += kForceTimes + 0x30 * character, value = std::min(value, 0x57E04u); break;
    case 4: at += kScores, value = std::min(value, 999999u); break;
    default: return;
    }
    wr16(ram, at + 4, u16(slot));
    wr32(ram, at + 8, value);
    out(0x22B258, {at, out(0x1FBBC0, {character}), 3});
    ram[at + 3] = 0;
}

u32 record_name(std::span<u8> ram, StepCall call, u32 character) {
    const Out out{ram, call};
    if (character > 0x12)
        character = 0;
    u32 slot;
    if (character == 15) {
        const u32 first = out(0x1E2F50, {15, 0});
        slot = out(0x1E2F50, {15, 2});
        if (out(0x1E2DA0, {slot}) == 0)
            slot = first;
    } else {
        slot = out(0x1E2F50, {character, 0});
    }
    return out(0x1E2E80, {slot});
}

void name_entry_ask(std::span<u8> ram, s32 table, u32 character, u32 port) {
    constexpr u32 kAsk = 0x39AEC8;
    const u32 bit = table == 0 ? 1 : table == 1 ? 2 : table == 4 ? 4 : 0;
    wr32(ram, 0x357938, bit != 0);
    if (bit == 0)
        return;
    wr32(ram, kAsk, rd32(ram, kAsk) | bit);
    wr32(ram, kAsk + 4, port & 1);
    wr32(ram, kAsk + 8, character);
    wr32(ram, kAsk + 0xC, ~0u);
    wr32(ram, kAsk + 0x10, 0);
    ram[kAsk + 0x18] = ram[kAsk + 0x19] = ram[kAsk + 0x1A] = 0;
    ram[kAsk + 0x1B] = ram[kAsk + 0x1C] = 0x35;
}

s32 times_total(ByteSpan ram) {
    u32 sum = 0;
    for (u32 k = 0; k < 8; k++)
        sum += rd32(ram, 0x2A8C44 + 8 * k);
    return std::min(s32(sum), 359999);
}

void results_time_attack(std::span<u8> ram, StepCall call) {
    for (u32 k = 0; k < 0x10; k += 4)
        wr32(ram, 0x1D84018 + k, 0);
    wr32(ram, 0x1D84028, Out{ram, call}(0x266CB0));
    wr32(ram, 0x1D8402C, 0);
    wr32(ram, 0x1D84030, 0);
}

void results_team(std::span<u8> ram) {
    for (u32 k = 0; k < 0x38; k += 4)
        wr32(ram, 0x1D83E58 + k, 0);
    wr32(ram, 0x1D83E7C, ram[kGame + 0x75]);
    wr32(ram, 0x1D83E80, ram[kGame + 0x82]);
}

void results_survival(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kPage = 0x1D84038;
    u32 beaten = 0, at = sp;
    for (u32 k = 0; k < 21; k++)
        if (const u32 times = rd32(ram, kGame + 0x68 + 4 * k); times != 0) {
            wr32(ram, at, k);
            wr32(ram, at + 4, times);
            beaten |= 1u << k;
            at += 8;
        }
    const u32 n = out(0x22B4C8, {beaten});
    wr32(ram, kPage + 8, n);
    out(0x22B5D0, {sp, n, 0}); // the most beaten first
    for (u32 k = 0; s32(k) < s32(rd32(ram, kPage + 8)); k++)
        ram[kPage + 0xC + k] = ram[sp + 8 * k];
    for (u32 k : {0u, 4u, 0x24u, 0x30u, 0x34u})
        wr32(ram, kPage + k, 0);
    wr32(ram, kPage + 0x28, 2);
    wr32(ram, kPage + 0x2C, 30);
    wr32(ram, kPage + 0x38, rd32(ram, kGame + 0x48));
    wr32(ram, kPage + 0x3C, rd32(ram, kGame + 0x4C));
    wr32(ram, kPage + 0x40, rd32(ram, kGame + 0x44));
    out(0x250D40, {0, 0, 0}, {0x43000000});
}

void film_entry(std::span<u8> ram, s32 film) {
    wr32(ram, 0x1CCAF30, 0);
    if (film < 0) {
        wr32(ram, 0x1CCAF34, 0);
        return;
    }
    const u32 entry = 0x31D878 + 8 * u32(film), kind = rd32(ram, entry + 4);
    wr32(ram, 0x1CCAF34, rd32(ram, entry));
    wr32(ram, 0x1CCAF38, kind);
    wr32(ram, 0x1CCAF3C, rd32(ram, 0x31D958 + 4 * kind));
}

bool film_start(std::span<u8> ram, StepCall call, u32 film, s32 kind, u32 from, u32 length, u32 next, u32 next_length) {
    const Out out{ram, call};
    constexpr u32 kFilm = 0x1CCAB40;
    wr32(ram, kFilm + 0x5C, out(0x197CC0));
    if (rd32(ram, kFilm) != 0)
        return false;
    out(0x224B78);
    out(0x222F60, {0});
    wr32(ram, kFilm, 1);
    wr32(ram, kFilm + 4, u32(kind));
    wr32(ram, kFilm + 0x68, film);
    wr32(ram, kFilm + 0x98, 0);
    wr32(ram, kFilm + 0x80, from);
    wr32(ram, kFilm + 0x84, length);
    wr32(ram, kFilm + 0x88, next);
    wr32(ram, kFilm + 0x8C, next_length);
    out(0x2296B8, {film});
    wr32(ram, kFilm + 0x7C, kind == 1 || kind == 2 ? 3 : kind == 3 ? (ram[0x2A8C21] & 1) + 1 : 0);
    wr32(ram, kFilm + 0x90, from);
    wr32(ram, kFilm + 0x94, length);
    out(0x1DDE80, {0});
    out.mode(8, 0);
    return true;
}

void film_over(std::span<u8> ram, StepCall call, u32 how) {
    const Out out{ram, call};
    constexpr u32 kFilm = 0x1CCAB40;
    wr32(ram, kFilm + 0x98, how);
    if (rd32(ram, kFilm + 0x74) == 0)
        out(0x250D40, {0xFF, 0xFF, 0xFF}, {0x43000000});
    out(0x2296B8, {0xFFFFFFFF});
    const u32 to = how == 1 ? 0x88 : how == 2 ? 0x90 : 0x80;
    out.mode(rd32(ram, kFilm + to), rd32(ram, kFilm + to + 4));
    wr32(ram, kFilm + 4, 4);
    wr32(ram, kFilm, 0);
}

u32 film_skips(ByteSpan ram, u32 pressed1, u32 pressed2) {
    constexpr u32 kFilm = 0x1CCAB40;
    const u32 kind = rd32(ram, kFilm + 4), sides = rd32(ram, kFilm + 0x7C);
    if (kind == 0)
        return ((pressed1 | pressed2) & 0x800) != 0 ? 2 : 0;
    if (kind == 1)
        return ((pressed1 | pressed2) & 0x8F0) != 0;
    return kind == 3 && (((sides & 1) != 0 && (pressed1 & 0x800) != 0) || ((sides & 2) != 0 && (pressed2 & 0x800) != 0));
}

} // namespace t4r::fight
