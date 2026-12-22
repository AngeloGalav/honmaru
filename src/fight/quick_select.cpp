// The quick character select (J8.5), ported from docs/specs/quick_select.md.

#include "fight/quick_select.h"

#include <algorithm>
#include <initializer_list>

namespace t4r::fight {

namespace {

constexpr u32 kGame = 0x2A8BF8, kPressed = 0x356028, kRepeat = 0x356030, kChosen = 0x2A8C06; // the fight was already chosen once
constexpr u32 kGrid = 0x30F248; // 6 bytes a cell: the character, then its four neighbours
constexpr u32 kStride = 0x68, kRandomCell = 8, kRandomStage = 0x1A;

// The common record.
enum Sel : u32 { kPorts = 4, kTime = 8, kWait = 0xC, kShownStage = 0x10, kStages = 0x14, kStageAt = 0x80, kPicture = 0x84, kStageCount = 0x88,
                 kQuiet = 0x8C, kTurned = 0x90, kStageShow = 0x94, kStageSide = 0x98, kLine = 0xA4 };
// A player's.
enum Pl : u32 { kCell = 0, kRandom = 4, kCharacter = 8, kLast = 0xC, kWho = 0x10, kAsked = 0x14, kLoading = 0x18, kLoad = 0x1C, kState = 0x20,
                kNext = 0x21, kReady = 0x22, kSide = 0x23, kOpen = 0x24, kLook = 0x28, kTeam = 0x34, kTaken = 0x38, kMembers = 0x40,
                kHandicap = 0x60, kMirror = 0x64 };

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}) const { return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0); }
    void click(u32 sound) const { (*this)(0x2248A0, {sound, 0, 0x100}); }
    bool human(u32 side) const { return (*this)(0x197BF0, {side}) != 0; }
};

s32 word(ByteSpan ram, u32 a) { return s32(rd32(ram, a)); }
void add(std::span<u8> ram, u32 a, s32 v) { wr32(ram, a, rd32(ram, a) + u32(v)); }
s32 sideways(u32 pad) { return s32(pad >> 13 & 1) - s32(pad >> 15 & 1); }
s32 upright(u32 pad) { return s32(pad >> 14 & 1) - s32(pad >> 12 & 1); }
u32 side_of(ByteSpan ram, u32 p) { return u32(s32(s8(ram[p + kSide]))); }

// The costume beside `costume` when `who` already wears it: two for most, three for 7 and 8.
u32 other_costume(const Out& out, u32 character, u32 costume, u32 who) {
    if (out(0x1E2F50, {character, costume}) != who)
        return costume;
    if (character == 7 || character == 8)
        return costume == 2 ? 0 : costume ^ 1;
    return character == 15 ? costume ^ 1 : (costume + 1) & 1;
}

} // namespace

void quick_start(std::span<u8> ram, StepCall call, u32 sel, u32 players) {
    const Out out{ram, call};
    u32 open = 0, all = 0;
    for (u32 k = 0; k < 21; k++)
        open += out(0x1E2DD8, {k}) != 0;
    for (u32 k = 0; k < 20; k++)
        if (const u32 who = rd16(ram, kGrid + 6 * k); who != 21)
            all |= 1u << (who & 31);
    wr32(ram, sel + kStageShow, 0);
    for (u32 k = 0; k < 2; k++) {
        const u32 p = players + kStride * k;
        ram[p + kSide] = u8(k);
        ram[p + kState] = 0;
        ram[p + kNext] = 0;
        wr32(ram, p + kRandom, out(0x20E038, {open}));
        wr32(ram, p + kMirror, k != 0);
        wr32(ram, p + kOpen, all);
    }
}

void quick_random_step(std::span<u8> ram, StepCall call, u32 sel, u32 players, bool now) {
    const Out out{ram, call};
    for (u32 k = 0; k < 2; k++) { // what "random" stands for, every third frame
        const u32 p = players + kStride * k;
        if ((out(0x197C90) + k) % 3 != 0 && !now)
            continue;
        u32 who;
        do {
            do {
                who = rd32(ram, p + kRandom) + 1;
                who = s32(who) < 0 ? 20 : s32(who) > 20 ? 0 : who;
                wr32(ram, p + kRandom, who);
            } while ((rd32(ram, p + kOpen) >> who & 1) == 0);
        } while (out(0x1E2DD8, {who}) == 0);
    }
    if ((out(0x197C90) + 2) % 3 != 0 && !now)
        return;
    const s32 at = word(ram, sel + kShownStage) + 1, last = word(ram, sel + kStageCount) - 2;
    wr32(ram, sel + kShownStage, u32(at < 0 ? last : last < at ? 0 : at));
}

void quick_team_start(std::span<u8> ram, u32 p, u32 side) {
    const u32 many = ram[kGame + 0x75 + 13 * side];
    wr32(ram, p + kTaken, 0);
    wr32(ram, p + kTeam, many);
    for (u32 k = 0; k < 8; k++)
        wr32(ram, p + kMembers + 4 * k, ~0u);
}

void quick_team_size(std::span<u8> ram, StepCall call, u32 p, u32 pad) {
    const u32 was = rd32(ram, p + kTeam);
    u32 many = was;
    if (const s32 way = sideways(pad); way != 0 && was + u32(way) < 9)
        many = was + u32(way);
    many = std::clamp(many, 1u, 8u);
    if (many != was)
        Out{ram, call}.click(8);
    wr32(ram, p + kTeam, many);
}

void quick_cursor(std::span<u8> ram, StepCall call, u32 sel, u32 p, u32 pad) {
    const Out out{ram, call};
    if ((pad & 0xF000) == 0)
        return;
    const bool turned = rd32(ram, sel + kTurned) != 0;
    u32 way; // of a cell's neighbours: up, down, left, right
    if (pad & 0x2000)
        way = turned ? 1 : 3;
    else if (pad & 0x8000)
        way = turned ? 0 : 2;
    else if (pad & 0x1000)
        way = turned ? 3 : 0;
    else
        way = turned ? 2 : 1;
    const u32 to = ram[kGrid + 6 * rd32(ram, p + kCell) + 2 + way];
    if (out(0x1E2DD8, {rd16(ram, kGrid + 6 * to)}) == 0 && to != kRandomCell)
        return;
    wr32(ram, p + kCell, to);
    out.click(8);
}

void quick_take(std::span<u8> ram, StepCall call, u32 p, u32 who) {
    wr32(ram, p + kMembers + 4 * rd32(ram, p + kTaken), who);
    const u32 character = Out{ram, call}(0x1E2FA0, {who});
    wr32(ram, p + kOpen, rd32(ram, p + kOpen) & ~(1u << (character & 31)));
    add(ram, p + kTaken, 1);
}

bool quick_take_back(std::span<u8> ram, StepCall call, u32 p) {
    const Out out{ram, call};
    const s32 taken = word(ram, p + kTaken);
    if (taken < 1)
        return true;
    const u32 at = p + kMembers + 4 * u32(taken - 1), who = rd32(ram, at);
    wr32(ram, at, ~0u);
    wr32(ram, p + kTaken, u32(taken - 1));
    const u32 character = out(0x1E2FA0, {who});
    wr32(ram, p + kOpen, rd32(ram, p + kOpen) | 1u << (character & 31));
    out.click(9);
    return false;
}

bool quick_choose(std::span<u8> ram, StepCall call, u32 sel, u32 p, u32 pad, u32 rival, u32 sp) {
    const Out out{ram, call};
    const u32 character = out(0x1E5A48, {p});
    if ((rd32(ram, p + kOpen) >> (character & 31) & 1) == 0)
        return false;
    wr32(ram, p + kCharacter, character);
    if (rd32(ram, p + kCell) != kRandomCell)
        wr32(ram, p + kWho, out(0x1E2F50, {character, 0}));
    const s32 costumes = s32(out(0x1E2F10, {character}));
    u32 costume = 0;
    if (out(0x1E5980, {sel}) != 0) { // the time is up
        costume = out(0x20E038, {u32(costumes)});
    } else {
        for (u32 k = 0; k < 12; k++) // by button: three rows, for up to 2, 3 and 4 costumes
            ram[sp + k] = ram[0x30F120 + k];
        if ((pad & 0xF0) == 0)
            return false;
        const u32 row = sp + (costumes < 3 ? 0 : costumes == 3 ? 4 : 8);
        costume = ram[row + (pad & 0x80 ? 0 : pad & 0x10 ? 1 : pad & 0x40 ? 2 : 3)];
    }
    if (character == 15 && costumes == 4)
        costume ^= 2;
    if (out(0x1E2DA0, {out(0x1E2F50, {character, costume})}) == 0)
        costume = out(0x1E4D98, {character, costume, 1});
    for (u32 k = 0; k < rd32(ram, rival + kTaken); k++)
        costume = other_costume(out, character, costume, rd32(ram, rival + kMembers + 4 * k));
    const u32 who = out(0x1E2F50, {character, costume});
    wr32(ram, p + kCharacter, character);
    wr32(ram, p + kWho, who);
    wr32(ram, p + kLast, who);
    out.click(9);
    const u32 humans = u32(out.human(0)) + u32(out.human(1));
    if (ram[kChosen] != 0 && humans == 1) { // the machine's fighter stays, but not in the same clothes
        const u32 other = out(0x1E5070, {ram[kGame + 0x2A]});
        const u32 its = out(0x1E2FA0, {other}), wears = out(0x1E2F80, {other});
        wr32(ram, rival + kWho, out(0x1E2F50, {its, other_costume(out, its, wears, who)}));
    }
    out(0x1E5C98, {p, who});
    return rd32(ram, p + kTeam) <= rd32(ram, p + kTaken);
}

void quick_handicap(std::span<u8> ram, StepCall call, u32 p, u32 pressed, u32 repeat) {
    const s32 was = word(ram, p + kHandicap);
    s32 v = was, way = sideways(repeat);
    if (way != 0) {
        if (rd32(ram, p + kMirror) == 0)
            way = -way;
        if ((pressed & 0xA000) == 0) // held
            way *= 4;
        v = std::clamp(was + way, 1, 150);
    }
    if (v != was)
        Out{ram, call}.click(8);
    wr32(ram, p + kHandicap, u32(v));
}

void quick_stages(std::span<u8> ram, StepCall call, u32 sel) {
    wr32(ram, sel + kStageCount, 0);
    const auto put = [&](u32 stage) {
        wr32(ram, sel + kStages + 4 * rd32(ram, sel + kStageCount), stage);
        add(ram, sel + kStageCount, 1);
    };
    for (u32 k = 0; k < kRandomStage; k++)
        if (Out{ram, call}(0x1E9E60, {k}) != 0)
            put(k);
    wr32(ram, sel + kPicture, 0);
    wr32(ram, sel + kStageAt, rd32(ram, sel + kStageCount));
    put(kRandomStage);
}

bool quick_stage_step(std::span<u8> ram, StepCall call, u32 sel, u32 p, u32 side) {
    const Out out{ram, call};
    const u32 pad = rd32(ram, kRepeat + 4 * side), list = sel + kStages;
    const s32 way = sideways(pad);
    const u32 stage = ram[p + kReady] != 0 ? out(0x197A98) : rd32(ram, list + 4 * rd32(ram, sel + kStageAt));
    s32 turn = 0; // among a stage's pictures
    if (stage != kRandomStage) {
        const s32 pictures = s32(out(0x1E9EE8, {stage}));
        if (pictures >= 2)
            turn = upright(pad);
        const s32 at = word(ram, sel + kPicture) + turn;
        wr32(ram, sel + kPicture, u32(at));
        if (turn != 0) {
            if (at < 0) {
                wr32(ram, sel + kPicture, 0);
                turn = 0;
            }
            if (word(ram, sel + kPicture) >= pictures) {
                wr32(ram, sel + kPicture, u32(pictures - 1));
                turn = 0;
            }
        }
    }
    if (way != 0 || turn != 0)
        out.click(8);
    const s32 at = word(ram, sel + kStageAt) + way, last = word(ram, sel + kStageCount) - 1;
    wr32(ram, sel + kStageAt, u32(at < 0 ? last : last < at ? 0 : at));
    if ((rd32(ram, kPressed + 4 * side) & 0xF0) == 0 && out(0x1E5980, {sel}) == 0) {
        if (way != 0)
            wr32(ram, sel + kPicture, 0);
        return false;
    }
    out.click(9);
    u32 chosen = rd32(ram, sel + kStageAt);
    if (rd32(ram, list + 4 * chosen) == kRandomStage) { // what the list shows at this moment
        chosen = rd32(ram, sel + kShownStage);
        const s32 pictures = s32(out(0x1E9EE8, {rd32(ram, list + 4 * chosen)}));
        wr32(ram, sel + kPicture, pictures < 2 ? 0 : out(0x20E038, {u32(pictures)}));
    }
    out(0x197A88, {rd32(ram, list + 4 * chosen)});
    return true;
}

bool quick_debug_step(std::span<u8> ram, StepCall call, u32 sel, u32 pad) {
    const Out out{ram, call};
    const s32 many = ram[kGame + 0x24], way = sideways(pad);
    const s32 fight = word(ram, kGame + 0x30);
    const u32 line = out(0x22B4A8, {0, rd32(ram, sel + kLine) + u32(upright(pad)), 0});
    wr32(ram, sel + kLine, line);
    if (line == 0)
        wr32(ram, kGame + 0x30, out(0x22B4A8, {0, u32((fight < many ? fight : many - 1) + way), u32(many - 1)}));
    else if (line == 1)
        out(0x197B08, {out(0x22B4A8, {0, out(0x197B18) + u32(way), 4})});
    else if (line == 2)
        ram[kGame + 0x2B] = u8(out(0x22B4A8, {1, ram[kGame + 0x2B] + u32(way), 5}));
    if (way != 0)
        out.click(8);
    return (pad & 0xF0) != 0;
}

void quick_look(std::span<u8> ram, u32 p) {
    const u32 from = 0x30F0F0 + 3 * u32(s32(s8(ram[p + kState])));
    for (u32 k = 0; k < 3; k++)
        wr32(ram, p + kLook + 4 * k, ram[from + k]);
}

void quick_files_of(std::span<u8> ram, StepCall call, u32 side, u32 who) {
    const Out out{ram, call};
    const u32 f = rd32(ram, 0x2A9420 + 4 * side);
    wr16(ram, f + 0x48, u16(who));
    wr16(ram, f + 0x42, u16(out(0x1E2DE8, {f})));
    wr32(ram, f + 0x44, out(0x1E2E40, {f}));
    wr16(ram, f + 0x40, u16(out(0x1E2E08, {f})));
}

// Loads the files of the character under the cursor; one that changes meanwhile is dropped first.
void quick_files(std::span<u8> ram, StepCall call, u32 p, u32 side) {
    const Out out{ram, call};
    switch (word(ram, p + kLoad)) {
    case 0:
        if (rd32(ram, p + kWho) != rd32(ram, p + kAsked)) {
            out(0x1E5608, {side, rd32(ram, p + kWho)});
            out(0x2024A0, {side});
            out(0x202608, {side});
            wr32(ram, p + kLoad, 1);
            wr32(ram, p + kLoading, rd32(ram, p + kWho));
        }
        if (word(ram, p + kWho) >= 0)
            wr32(ram, p + kAsked, rd32(ram, p + kWho));
        break;
    case 1:
        if (rd32(ram, p + kWho) != rd32(ram, p + kLoading)) {
            out(0x202598, {side});
            wr32(ram, p + kLoad, 2);
        } else if (out(0x2025C0, {side}) != 0) {
            wr32(ram, p + kLoad, 0);
        }
        break;
    case 2:
        if (out(0x2025E0, {side}) != 0) {
            wr32(ram, p + kLoad, 0);
            wr32(ram, p + kAsked, ~0u);
        }
        break;
    default: break;
    }
}

u32 quick_player_step(std::span<u8> ram, StepCall call, u32 sel, u32 p, u32 rival) {
    const Out out{ram, call};
    const u32 side = side_of(ram, p), pressed = rd32(ram, kPressed + 4 * side), repeat = rd32(ram, kRepeat + 4 * side);
    const u32 mode = rd32(ram, kGame);
    const auto to = [&](u32 who, u32 state) { ram[who + kNext] = u8(state); };
    const auto accepted = [&] { // the choice is made: what the mode asks next
        if (ram[kChosen] == 0) {
            const u32 who = rd32(ram, p + kWho);
            const auto pair = [&] { out(0x1E5D78, {rival, out(0x1E7AF8, {who, 0})}); }; // the first rival's files load now
            switch (rd32(ram, kGame)) {
            case 0:
            case 5: out(0x1E8950, {kGame, who}); pair(); break;
            case 2: out(0x1E9438, {kGame, who}); pair(); break;
            case 3: out(0x1E8E10, {kGame}); break;
            case 6: out(0x1E98E8, {kGame}); break;
            case 9: out(0x1E9728, {kGame, who}); break;
            default: break;
            }
        }
        switch (const u32 m = rd32(ram, kGame)) {
        case 4: to(p, 13); break;
        case 0: case 2: case 5: case 9: to(p, 5); break;
        case 3: to(p, 4); break;
        default:
            if (m < 11)
                to(p, 14);
        }
    };
    switch (ram[p + kState]) {
    case 0: {
        ram[p + kReady] = 0;
        for (u32 k = 0; k < 8; k++)
            wr32(ram, p + kMembers + 4 * k, ~0u);
        out(0x1E5970, {sel});
        switch (mode) {
        case 0: case 1: case 2: case 10: {
            const u32 port = out(0x1E5030, {side});
            if (port < 4)
                to(p, port == 2 ? 3 : port == 3 ? 14 : 11);
            out(0x1E5990, {p, side});
            break;
        }
        case 3:
            to(p, 3);
            out(0x1E59A0, {p, side});
            break;
        case 4:
            to(p, out.human(side) ? 1 : 12);
            out(0x1E59F0, {p, side});
            break;
        case 5: case 6: case 9:
            to(p, out.human(side) ? 3 : 13);
            out(0x1E5990, {p, side});
            break;
        case 7: case 8:
            to(p, out.human(side) ? 3 : 9);
            out(0x1E5990, {p, side});
            break;
        default: break;
        }
        wr32(ram, p + kLoad, 0);
        for (u32 at : {kLast, kAsked, kLoading})
            wr32(ram, p + at, ~0u);
        const u32 cell = out(0x1E4FF8, {side}) == 0 ? rd16(ram, kGrid + 6 * rd32(ram, p + kCell)) : 21;
        if (cell == 21) {
            wr32(ram, p + kCharacter, out(0x1E2FA0, {out(0x1E5070, {side})}));
            wr32(ram, p + kWho, out(0x1E5070, {side}));
        } else {
            wr32(ram, p + kCharacter, cell);
            wr32(ram, p + kWho, out(0x1E2F50, {cell, 0}));
        }
        break;
    }
    case 1: // how many in the team
        out(0x1E5B78, {p, repeat});
        if (rd32(ram, kPressed + 4 * side) & 0x8F0) {
            out.click(9);
            to(p, 2);
        }
        break;
    case 2: // the team's members
    case 3: // the character
        out(0x1E5A78, {sel, p, pressed});
        if (ram[p + kState] == 2 && (pressed & 0x800) != 0) {
            out.click(9);
        } else {
            if (ram[p + kState] == 2 && (pressed & 0x100) != 0 && out(0x1E5CF8, {p}) != 0) {
                to(p, 1);
                return 0;
            }
            if (out(0x1E5DF8, {sel, p, pressed, rival}) == 0)
                return 0;
        }
        accepted();
        break;
    case 4:
        out(0x1E5C00, {p, pressed, repeat});
        if (pressed & 0x100) {
            out(0x1E5CF8, {p});
            to(p, 3);
        } else if (pressed & 0xF0) {
            out.click(9);
            to(p, 5);
        }
        break;
    case 5:
        if (side != u32(s32(s8(out(0x197AF8))))) { // the other one chooses the stage
            wr32(ram, sel + kLine, 0);
            to(p, 14);
            break;
        }
        [[fallthrough]];
    case 6:
        out(0x1E5768, {sel});
        to(p, 7);
        wr32(ram, sel + kStageSide, side);
        break;
    case 7:
        wr32(ram, sel + kStageShow, 1);
        if (out(0x1E52A8, {sel, p, side}) != 0) {
            wr32(ram, sel + kStageShow, 2);
            to(p, 14);
        }
        break;
    case 8:
        if (out(0x1E54B0, {sel, p, pressed}) != 0)
            to(p, 14);
        break;
    case 9: // waits for the player, who then chooses the machine's
        if (ram[rival + kState] == 14) {
            to(p, 10);
            wr32(ram, p + kCell, rd32(ram, rival + kCell));
        }
        break;
    case 10: {
        const u32 theirs = 4 * side_of(ram, rival);
        out(0x1E5A78, {sel, p, rd32(ram, kRepeat + theirs)});
        const u32 pad = rd32(ram, kPressed + theirs);
        if (pad & 0x100) {
            out(0x1E5CF8, {rival});
            to(p, 9);
            to(rival, 3);
        } else if (out(0x1E5DF8, {sel, p, pad, rival}) != 0) {
            to(p, 15);
            to(rival, 6);
        }
        break;
    }
    case 12: wr32(ram, p + kTeam, rd32(ram, rival + kTeam)); [[fallthrough]];
    case 11: { // someone may join
        if (out(0x1DE450, {side, 1}) == 0)
            return 1;
        to(p, 0);
        const u32 ports = out(0x1E4FE8) + kPorts;
        wr32(ram, ports, rd32(ram, ports) | 1u << (side & 31));
        out.click(8);
        break;
    }
    case 13: case 14: case 15: return 1;
    default: break;
    }
    return 0;
}

bool quick_players_step(std::span<u8> ram, StepCall call, u32 sel, u32 players) {
    const Out out{ram, call};
    const u32 one = players, two = players + kStride;
    out(0x1E5960, {one});
    out(0x1E5960, {two});
    ram[one + kReady] = u8(out(0x1E61A8, {sel, one, two}));
    ram[two + kReady] = u8(out(0x1E61A8, {sel, two, one}));
    out(0x1E5DB8, {one});
    out(0x1E5DB8, {two});
    out(0x1E5660, {sel, one, 0});
    out(0x1E5660, {sel, two, 1});
    return ram[one + kReady] != 0 && ram[two + kReady] != 0;
}

void quick_leave(std::span<u8> ram, StepCall call, u32 players) {
    const Out out{ram, call};
    for (u32 k = 0; k < 2; k++) {
        const u32 p = players + kStride * k, mode = rd32(ram, kGame), team = kGame + 0x69 + 13 * k;
        if (out.human(k)) {
            out(0x197BA8, {k, 0});
            out(0x1E22A0, {k, rd32(ram, p + kCell)});
        }
        switch (mode) {
        case 3: wr16(ram, kGame + 0x46 + 4 * k, rd16(ram, p + kHandicap)); [[fallthrough]];
        case 0: case 1: case 2: case 5: case 6: case 9: case 10:
            if (out.human(k))
                out(0x1E50A0, {k, rd32(ram, p + kMembers)});
            ram[kChosen] = 1;
            break;
        case 4:
            ram[team + 9] = 0;
            ram[team + 10] = ram[p + kTaken];
            ram[team + 12] = ram[p + kTeam];
            for (u32 m = 0; m < 8; m++)
                ram[team + m] = ram[p + kMembers + 4 * m];
            break;
        case 7: case 8:
            out(0x1E50A0, {k, rd32(ram, p + kMembers)});
            out(0x1E50B8, {k, 0});
            ram[kChosen] = 1;
            break;
        default: break;
        }
    }
}

void quick_credits(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 k = 0; k < 2; k++)
        if (!out.human(k))
            out(0x1E9B80, {k, 0x8C + 0x154 * k, 4, 7});
}

void quick_select_frame(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 players = out(0x1E4FD8), sel = out(0x1E4FE8);
    if (out(0x1DE0E8) != 0)
        return;
    const auto state = [&](u32 to) { out(0x197A18, {to}); };
    switch (out(0x197A28)) {
    case 0:
        out(0x24CDD8);
        out(0x1A8F30);
        out(0x1978A0);
        wr32(ram, sel + kTurned, 0);
        if (rd32(ram, kGame) == 4)
            ram[kChosen] = 0;
        out(0x26BD18);
        out(0x221DD0);
        out(0x250C38);
        if (out(0x201BA0) == 0 || out(0x222938) != 0)
            return;
        out(0x22A030, {0});
        out(0x205808);
        out(0x27DE30);
        out(0x1E68D8, {sel, players});
        out(0x1E5808, {sel, players, 1});
        out(0x224C60, {1});
        out(0x224B58, {2});
        state(1);
        break;
    case 1:
        if (out(0x27DF30) == 0)
            break;
        out(0x197660, {10});
        state(2);
        wr32(ram, sel + kWait, 45);
        out(0x1E67B8, {sel, players});
        out(0x27DEF8);
        if (rd32(ram, sel + kQuiet) == 0) {
            out(0x222F60, {0});
            out(0x222EF0, {0});
        }
        out(0x1E4FB0, {0});
        break;
    case 2:
        if (out(0x1E67B8, {sel, players}) != 0 && out(0x2025C0, {0}) != 0 && out(0x2025C0, {1}) != 0)
            state(3);
        out(0x1E5808, {sel, players, 0});
        break;
    case 3:
        add(ram, sel + kWait, -1);
        if (word(ram, sel + kWait) < 0)
            state(4);
        break;
    case 4:
        out(0x1E69D8, {sel, players});
        out(0x27DFA8);
        out(0x222F80, {~0u, 0x78, 0});
        out(0x197888, {4, 0});
        break;
    default: break;
    }
    if (s32(out(0x197A28)) > 1) {
        out(0x1E5240, {sel, players});
        if (ram[kGame + 5] != 0)
            out(0x1E5248);
    }
}

} // namespace t4r::fight
