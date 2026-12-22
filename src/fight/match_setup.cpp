// Mode 4's first states (J8.5), ported from docs/specs/fight_states.md.

#include "fight/match_setup.h"

#include <initializer_list>

namespace t4r::fight {

namespace {

constexpr u32 kGame = 0x2A8BF8;
constexpr u32 kFighters = 0x2A9420;
constexpr u32 kBarredCostumes = 0x3566C8; // three {slot, costume mask}
constexpr u32 kTeamUse = 0x2A8C7C;        // how often each slot was drawn for a team

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0);
    }
};

u32 fighter(std::span<const u8> ram, u32 i) { return rd32(ram, kFighters + 4 * i); }

// The single player's opponent, taken from the ladder's current fight.
void ladder_opponent_set(std::span<u8> ram, const Out& out, u32 game, u32 own) {
    const u32 file = out(0x1E7AF8, {own, rd32(ram, game + 0x30)});
    out(0x1E50A0, {ram[game + 0x2A], file});
    out(0x1E50B8, {ram[game + 0x2A], out(0x1E4E30)});
}

// How many of the sorted {id, use} pairs are at most `spread` above the least used one.
u32 near_least(std::span<const u8> ram, u32 list, u32 n, u32 spread) {
    if (n == 0)
        return 0;
    const u32 limit = rd32(ram, list + 4) + spread;
    if (limit < rd32(ram, list + 4)) // the sum wrapped
        return 0;
    u32 k = 1;
    while (k < n && rd32(ram, list + 8 * k + 4) <= limit)
        k++;
    return k;
}

// Remembers the last four picks in a ring: its place, then the four words.
void ring_push(std::span<u8> ram, u32 ring, u32 v) {
    s32 at = s32(rd32(ram, ring)) + 1;
    if (at >= 4)
        at = 0;
    wr32(ram, ring, u32(at));
    wr32(ram, ring + 4 + 4 * u32(at), v);
}

// Drops the last four picks from a mask of candidates.
u32 without_ring(std::span<const u8> ram, u32 ring, u32 mask, u32 none) {
    for (u32 i = 0; i < 4; i++)
        if (const u32 v = rd32(ram, ring + 4 + 4 * i); v != none)
            mask &= ~(1u << (v & 31));
    return mask;
}

} // namespace

void fight_mode(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x1DE0E8) != 0)
        return;
    u32 state = out(0x197A28);
    while (out(rd32(ram, 0x30D320 + 4 * state), {kGame}) != 0)
        state = out(0x197A38); // the state just asked for runs in the same frame
}

u32 fight_state_match(std::span<u8> ram, StepCall call, u32 game) {
    const Out out{ram, call};
    out(0x1A8F30);
    const u32 file = out(0x1E5070, {ram[game + 0x29]});
    switch (rd32(ram, game)) { // the ladder, unless one is running
    case 0: case 5: out(0x1E8950, {game, file}); break;
    case 1: out(0x1E6FE0); break;
    case 2: out(0x1E9438, {game, file}); break;
    case 4: out(0x1E8F80, {game}); break;
    case 6: out(0x1E98E8, {game}); break;
    case 9: out(0x1E9728, {game, file}); break;
    case 10: out(0x1E71E0); break;
    default: break;
    }
    ram[game + 0xE] = 1;
    if (out(0x19AAA8) == 0)
        out(0x1DECD8, {game});
    switch (rd32(ram, game)) { // the fight to play now
    case 0: case 5: out(0x1E89C8, {game}); break;
    case 2: out(0x1E9510, {game}); break;
    case 3: out(0x1E8E18, {game}); break;
    case 4: out(0x1E9090, {game}); break;
    case 6: out(0x1E98F0, {game}); break;
    case 9: out(0x1E9798, {game}); break;
    default: break;
    }
    if (out(0x19AAA8) == 0) {
        for (u32 p = 0; p < 2; p++) {
            wr16(ram, fighter(ram, p) + 0x48, u16(out(0x1E5070, {p})));
            ram[fighter(ram, p) + 0x4A] = u8(out(0x1E5088, {p}));
        }
        if (rd32(ram, game) == 2) // the story can ask for another costume in this fight
            wr16(ram, fighter(ram, ram[game + 0x29]) + 0x48, u16(out(0x1E95A0, {game})));
    } else { // a replay: its own characters and stage
        const u32 r = out(0x19AAC8);
        for (u32 p = 0; p < 2; p++) {
            wr16(ram, fighter(ram, p) + 0x48, rd16(ram, r + 0x1C0 + 2 * p));
            ram[fighter(ram, p) + 0x4A] = 0;
        }
        out(0x197A88, {rd16(ram, r + 0x1C8)});
    }
    out(0x197A18, {2});
    return 1;
}

u32 step_script_next(std::span<u8> ram) {
    const u32 at = rd32(ram, 0x356270); // 0x36C140's (code, value) pairs, menus.md §10.2
    ram[0x357880] = ram[at];
    ram[0x357881] = ram[at + 1];
    wr32(ram, 0x356270, at + 2);
    return ram[0x357880];
}

u32 fight_state_step(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 next = out(0x1DEA00); // the codes of the script are the states themselves
    out(0x197DA8, {0});
    out(0x22A980, {0});
    out(0x224C38);
    out(0x214610, {out(0x1978A0)});
    out(0x197A18, {next});
    return 1;
}

void match_character_set(std::span<u8> ram, StepCall call, u32 f, u32 file) {
    const Out out{ram, call};
    wr16(ram, f + 0x48, u16(file));
    wr16(ram, f + 0x42, u16(out(0x1E2DE8, {f})));
    if (out(0x19AAA8) == 0) {
        u32 moves;
        if (rd16(ram, f + 0x42) == 0x12) // the one who copies others: a random one
            moves = out(0x1E3020, {f, u32(rd32(ram, kGame) == 9 && rd16(ram, f + 0x3C) != ram[0x2A8C21])});
        else
            moves = out(0x1E2E08, {f});
        wr16(ram, f + 0x40, u16(moves));
    }
    wr32(ram, f + 0x44, out(0x1E2E40, {f}));
}

void match_characters(std::span<u8> ram, StepCall call, u32 game) {
    const Out out{ram, call};
    for (u32 p = 0; p < 2; p++) {
        u32 file = rd16(ram, fighter(ram, p) + 0x48);
        const u32 kind = rd32(ram, kGame);
        if (ram[game + 0x27] == 1 && (kind == 2 || kind == 0 || kind == 5) && out(0x197BF0, {p}) != 0 &&
            rd32(ram, game + 0x30) == 7) {
            // The eighth fight against slot 13 has its own files for two of the player's costumes.
            const u32 own = out(0x1E5070, {ram[game + 0x29]});
            if (out(0x1E2FA0, {out(0x1E7AF8, {own, rd32(ram, game + 0x30)})}) == 13)
                file = file == 0x3C ? 0x3E : file == 0x3D ? 0x3F : file;
        }
        out(0x1DF020, {fighter(ram, p), file});
        ram[fighter(ram, p) + 0x19B] = 0;
    }
}

// ---- the fight of each kind ------------------------------------------------------------------------------

void match_attract(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kSlots = 0x36C520, kStages = 0x36C4B8; // what is left to show, kept between demos
    const u32 stages = sp, open = sp + 0x70;
    u32 slot = 0;
    for (u32 p = 0; p < 2; p++) {
        s32 n = s32(out(0x1E6E68, {21, kSlots, open, 0}));
        if (n == 0) { // all shown: start over, without the first fighter
            out(0x1E6E20, {21, kSlots});
            out(0x1E6E50, {19, kSlots});
            out(0x1E6E50, {20, kSlots});
            if (p == 1)
                out(0x1E6E50, {slot, kSlots});
            n = s32(out(0x1E6E68, {21, kSlots, open, 0}));
        }
        slot = rd32(ram, open + 4 * u32(s32(out(0x2A2538)) % n));
        out(0x1E6E50, {slot, kSlots});
        const s32 costumes = s32(out(0x1E2F10, {slot}));
        u32 costume = u32(s32(out(0x2A2538)) % costumes);
        if (out(0x1E2DA0, {out(0x1E2F50, {slot, costume})}) == 0)
            costume = out(0x1E4D98, {slot, costume, 1});
        out(0x1E50A0, {p, out(0x1E2F50, {slot, costume})});
        out(0x1E50B8, {p, out(0x1E4E30)});
    }
    s32 n = s32(out(0x1E6E68, {26, kStages, stages, 2}));
    if (n == 0) {
        out(0x1E6E20, {26, kStages});
        n = s32(out(0x1E6E68, {26, kStages, stages, 2}));
    }
    out(0x197A88, {rd32(ram, stages + 4 * u32(s32(out(0x2A2538)) % n))});
    out(0x1E6E50, {out(0x197A98), kStages});
    wr32(ram, 0x3578B0, rd32(ram, 0x3578B0) + 1);
}

void match_arcade(std::span<u8> ram, StepCall call, u32 game) {
    const Out out{ram, call};
    if (ram[game + 0x27] != 1) // two players: they chose
        return;
    ladder_opponent_set(ram, out, game, out(0x1E5070, {ram[game + 0x29]}));
    out(0x197AA8, {out(0x1E7B78, {rd32(ram, game + 0x30)})});
}

void match_story(std::span<u8> ram, StepCall call, u32 game) {
    const Out out{ram, call};
    const u32 own = out(0x1E5070, {ram[game + 0x29]});
    if (out(0x19AAA8) == 0)
        out(0x1DE990, {game, own, rd32(ram, game + 0x30)}); // this fight's line of the story's script
    ladder_opponent_set(ram, out, game, own);
    out(0x197AA8, {out(0x1E7B78, {rd32(ram, game + 0x30)})});
}

void match_force(std::span<u8> ram, StepCall call, u32 game) {
    const Out out{ram, call};
    ladder_opponent_set(ram, out, game, out(0x1E5070, {ram[game + 0x29]}));
    out(0x197A88, {out(0x1E7B78, {rd32(ram, game + 0x30)})});
}

void match_team(std::span<u8> ram, StepCall call, u32 game) {
    const Out out{ram, call};
    // A side: eight files, then +8 the member on stage, +9 the next one, +0xA picked, +0xC the size.
    for (u32 p = 0; p < 2; p++) {
        const u32 side = game + 0x69 + 13 * p;
        const u8 next = ram[side + 9];
        if (next == ram[side + 8])
            continue;
        ram[side + 8] = next;
        out(0x1972A0, {p});
        out(0x1E50A0, {p, ram[side + next]});
        ram[game + 0x15 + p] = 0;
    }
    out(0x197A88, {out(0x1E86D8, {game, ram[game + 0x68]})});
    s32 level = 0;
    if (ram[game + 0x27] == 1) { // the CPU gets harder with its last two members
        const u32 side = game + 0x69 + 13 * ram[game + 0x2A];
        const s32 base = s32(out(0x197B18)) + 2;
        level = base + s32(out(0x20E038, {4}));
        const u32 on = ram[side + 9], size = ram[side + 0xC];
        level += on + 2 == size ? 1 : on + 1 == size ? 3 : 0;
        level = level > 7 ? 7 : level;
    }
    wr32(ram, game + 0x44, u32(level));
}

void match_survival(std::span<u8> ram, StepCall call, u32 game) {
    const Out out{ram, call};
    const u32 own = out(0x1E5070, {ram[game + 0x29]});
    wr32(ram, game + 0x4C, out(0x1EA418, {own, rd32(ram, game + 0x50)}));
    const u32 file = out(0x1E8368, {game, own, rd32(ram, game + 0x30)});
    const u32 cpu = ram[game + 0x2A];
    out(0x1E50A0, {cpu, file});
    out(0x1972A0, {cpu});
    out(0x197A88, {out(0x1E8558, {game, rd32(ram, game + 0x30)})});
}

// ---- their parts -----------------------------------------------------------------------------------------

u32 story_costume(std::span<u8> ram, StepCall call, u32 file, u32 fight) {
    const Out out{ram, call};
    const u32 slot = out(0x1E2FA0, {file});
    u32 costume = out(0x1E2F80, {file});
    const s32 costumes = s32(out(0x1E2F30, {slot}));
    const u32 mask = ram[0x36C5E8 + fight];
    const auto allowed = [&] { return (mask >> (costume & 31) & 1) != 0; };
    if (allowed())
        return file;
    if (costumes >= 4) // costumes 0/2 and 1/3 go together
        costume ^= 2;
    while (!allowed())
        costume = out(0x22B4A8, {0, costume + 1, u32(costumes - 1)});
    return out(0x1E2F50, {slot, costume});
}

void team_start(std::span<u8> ram, StepCall call, u32 game) {
    const Out out{ram, call};
    if (ram[game + 0xE] != 0)
        return;
    wr32(ram, game + 0x30, 0);
    wr32(ram, game + 0x34, 0);
    ram[game + 0x68] = 0;
    for (u32 i = 0; i < 16; i++)
        wr16(ram, game + 0x48 + 2 * i, 0);
    for (u32 p = 0; p < 2; p++) {
        const u32 side = game + 0x69 + 13 * p, other = game + 0x69 + 13 * (p ^ 1);
        ram[side + 8] = 0xFF;
        ram[side + 9] = 0;
        if (out(0x197BF0, {p}) == 0) { // the CPU's team is as big as the player's
            ram[side + 0xA] = 0;
            ram[side + 0xC] = ram[other + 0xC];
        }
        out(0x1E7E80, {out(0x197BF0, {p}), side, other});
    }
    out(0x1F0DD8);
}

void team_fill(std::span<u8> ram, StepCall call, u32 human, u32 side, u32 other, u32 sp) {
    const Out out{ram, call};
    const u32 left = sp, chosen = sp + 0x60, open = sp + 0xC0, list = sp + 0x120, worn = sp + 0x1D0;
    const auto choose = [&](u32 slot) {
        wr32(ram, chosen + 4 * slot, slot);
        out(0x1E6E50, {slot, left});
    };
    for (u32 i = 0; i < 21; i++)
        out(0x1E6E50, {i, chosen}); // none yet
    out(0x1E6E20, {21, left});
    out(0x1E6E50, {19, left});
    out(0x1E6E50, {20, left});
    const u32 have = ram[side + 0xA];
    for (u32 i = 0; i < have; i++)
        out(0x1E6E50, {out(0x1E2FA0, {ram[side + i]}), left});

    s32 picked = 0;
    if (human != 0 && ram[side + 0xC] >= 3) { // one of the player's two least used characters
        const s32 n = s32(out(0x1E6E68, {21, left, open, 0}));
        if (n >= 2) {
            for (u32 i = 0; i < u32(n); i++) {
                const u32 slot = rd32(ram, open + 4 * i);
                wr32(ram, list + 8 * i, slot);
                wr32(ram, list + 8 * i + 4, out(0x1EAC90, {slot}));
            }
            picked = 1;
            out(0x22B5D0, {list, u32(n), 1});
            choose(rd32(ram, list + 8 * out(0x20E038, {2})));
        }
    }
    const s32 n = s32(out(0x1E6E68, {21, left, open, 0}));
    for (u32 i = 0; s32(i) < n; i++) {
        const u32 slot = rd32(ram, open + 4 * i);
        wr32(ram, list + 8 * i, slot);
        wr32(ram, list + 8 * i + 4, rd32(ram, kTeamUse + 4 * slot));
    }
    out(0x22B5D0, {list, u32(n), 1});
    const s32 need = s32(ram[side + 0xC]) - s32(ram[side + 0xA]);
    if (s32 k = need - picked; k > 0) { // keep those drawn about as rarely as the last one needed
        const u32 limit = rd32(ram, list + 8 * u32(k - 1) + 4) + 1;
        while (k < n && rd32(ram, list + 8 * u32(k) + 4) <= limit)
            k++;
        for (; k < n; k++)
            out(0x1E6E50, {rd32(ram, list + 8 * u32(k)), left});
    }
    for (; picked < need; picked++) {
        const u32 count = out(0x1E6E68, {21, left, open, 0});
        choose(rd32(ram, open + 4 * out(0x20E038, {count})));
    }

    u32 barred = 0; // the other side's costumes
    for (u32 i = 0; i < ram[other + 0xC]; i++) {
        const u32 file = ram[other + i];
        if (file == 0xFF)
            continue;
        const u32 slot = out(0x1E2FA0, {file});
        const u32 bit = out(0x1E2F80, {file});
        ram[worn + 2 * barred] = u8(slot);
        ram[worn + 2 * barred + 1] = u8(1u << (bit & 31));
        barred++;
    }
    for (u32 i = ram[side + 0xA]; i < ram[side + 0xC]; i++) { // the chosen ones, in random order
        const u32 count = out(0x1E6E68, {21, chosen, open, 0});
        const u32 slot = rd32(ram, open + 4 * out(0x20E038, {count}));
        const s32 costumes = s32(out(0x1E2F30, {slot}));
        u32 costume = out(0x20E038, {u32(costumes)});
        u32 ok = 0;
        for (s32 k = 0; k < costumes; k++) {
            ok = out(0x1E7670, {worn, barred, slot, costume});
            ok &= out(0x1E7670, {kBarredCostumes, 3, slot, costume});
            if (ok != 0)
                break;
            costume = out(0x22B4A8, {0, costume + 1, u32(costumes - 1)});
        }
        ram[side + i] = u8(out(0x1E2F50, {slot, ok != 0 ? costume : 0}));
        out(0x1E6E50, {slot, chosen});
        wr32(ram, kTeamUse + 4 * slot, rd32(ram, kTeamUse + 4 * slot) + 1);
    }
}

u32 least_used_stage(std::span<u8> ram, StepCall call, u32 game, u32 fight, u32 history, u32 spread, u32 sp) {
    const Out out{ram, call};
    // The first four fights use stages 0..5, later ones 0..9.
    const u32 mask = without_ring(ram, game + history, s32(fight) < 4 ? 0x3F : 0x3FF, 26);
    const u32 use = game + history + 0x14;
    u32 n = 0;
    for (u32 i = 0; i < 26; i++)
        if (mask >> i & 1) {
            wr32(ram, sp + 8 * n, i);
            wr32(ram, sp + 8 * n + 4, rd32(ram, use + 4 * i));
            n++;
        }
    out(0x22B5D0, {sp, n, 1});
    const u32 stage = rd32(ram, sp + 8 * out(0x20E038, {near_least(ram, sp, n, spread)}));
    wr32(ram, use + 4 * stage, rd32(ram, use + 4 * stage) + 1);
    ring_push(ram, game + history, stage);
    return stage;
}

u32 survival_rank(std::span<u8> ram, StepCall call, u32 file, u32 wins) {
    const Out out{ram, call};
    const u32 table = 0x36D7D0 + 0xF0 * out(0x1E2FA0, {file});
    for (u32 i = 0; i < 20; i++)
        if (rd32(ram, table + 12 * i) < wins)
            return i + 1;
    return 0;
}

u32 slot_use(std::span<u8> ram, StepCall call, u32 slot) {
    const u32 r = Out{ram, call}(0x1EAB50) + u32(s32(slot) % 19) * 0x10 + 0x34;
    return rd32(ram, r) + rd32(ram, r + 8) + rd32(ram, r + 0xC);
}

u32 slots_by_use(std::span<u8> ram, StepCall call, u32 game, u32 to, u32 mask, s32 by) {
    const Out out{ram, call};
    u32 n = 0;
    for (u32 i = 0; i < 21; i++) {
        if ((mask >> i & 1) == 0)
            continue;
        const u32 use = by == 1   ? rd32(ram, game + 0x84 + 4 * i)
                        : by == 2 ? rd32(ram, game + 0x68 + 4 * i)
                                  : out(0x1EAC90, {i});
        wr32(ram, to + 8 * n + 4, use);
        wr32(ram, to + 8 * n, i);
        n++;
    }
    out(0x22B5D0, {to, n, 1});
    return n;
}

u32 survival_opponent(std::span<u8> ram, StepCall call, u32 game, u32 own, u32 fight, u32 sp) {
    const Out out{ram, call};
    const u32 list = sp, worn = sp + 0xB0;
    const u32 mask = without_ring(ram, game + 0x54, s32(fight) < 8 ? 0x341DB : 0x7FFFF, 21);
    const u32 n = out(0x1E7D70, {game, list, mask, 2});
    const u32 spread = rd32(ram, game + 0x50) < 20 ? 0 : 4;
    const u32 slot = rd32(ram, list + 8 * out(0x20E038, {near_least(ram, list, n, spread)}));
    ring_push(ram, game + 0x54, slot);
    const s32 costumes = s32(out(0x1E2F30, {slot}));
    ram[worn] = u8(out(0x1E2FA0, {own}));
    ram[worn + 1] = u8(1u << (out(0x1E2F80, {own}) & 31));
    u32 costume = out(0x20E038, {u32(costumes)});
    u32 ok = 0;
    for (s32 k = 0; k < costumes; k++) {
        ok = out(0x1E7670, {worn, 1, slot, costume});
        ok &= out(0x1E7670, {kBarredCostumes, 3, slot, costume});
        if (ok != 0)
            break;
        costume = out(0x22B4A8, {0, costume + 1, u32(costumes - 1)});
    }
    return out(0x1E2F50, {slot, ok != 0 ? costume : 0});
}

} // namespace t4r::fight
