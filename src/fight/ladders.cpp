// The ladders (J8.5), ported from docs/specs/modes.md §5.

#include "fight/ladders.h"

#include <initializer_list>
#include <vector>

namespace t4r::fight {

namespace {

constexpr u32 kStages = 0x36C578;    // u32 per fight
constexpr u32 kOpponents = 0x36C5A0; // {slot, costume} per fight
constexpr u32 kThird = 0x36C5E8;     // u8 per fight, story only
constexpr u32 kPools = 0x30F2D0;     // {count, stages*} per place
constexpr u32 kGone = 0xFFFFFFFF;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0);
    }
};

// What every ladder starts with: the first fight, no wins, and who plays.
void ladder_reset(std::span<u8> ram, const Out& out, u32 game) {
    wr32(ram, 0x2A8C2C, 1);
    for (u32 a : {0x2A8C28, 0x2A8C30, 0x2A8C34, 0x2A8C38})
        wr32(ram, a, 0);
    out(0x1DECD8, {game});
}

} // namespace

void ladder_arcade(std::span<u8> ram, StepCall call, u32 game, u32 file) {
    const Out out{ram, call};
    if (ram[game + 0xE] != 0) // a ladder is already running
        return;
    ladder_reset(ram, out, game);
    out(0x1E7AA8, {file, ram[game + 0x24]});
    out(0x1E7240, {ram[game + 0x24]});
    out(0x1BE528);
}

void ladder_story(std::span<u8> ram, StepCall call, u32 game, u32 file) {
    const Out out{ram, call};
    if (ram[game + 0xE] != 0)
        return;
    ladder_reset(ram, out, game);
    out(0x1DE7F8);
    const u32 fights = out(0x1DEA48, {file});
    ram[game + 0x24] = u8(fights);
    const u32 fixed = out(0x1DEA80, {file});
    out(0x1E76B8, {file, fights, fixed, out(0x1DEAB0, {file})});
    out(0x1E73E8, {fights, out(0x1DEB10, {file})});
    out(0x1E7C10, {file, fights, out(0x1DEAE0, {file})});
    ram[game + 0x1A] = 0;
}

void ladder_force(std::span<u8> ram, StepCall call, u32 game, u32 file) {
    const Out out{ram, call};
    if (ram[game + 0xE] != 0)
        return;
    ladder_reset(ram, out, game);
    out(0x1E7AD0, {file, ram[game + 0x24]});
    out(0x1E73B8, {ram[game + 0x24]});
}

u32 costume_not_barred(std::span<const u8> ram, u32 list, s32 count, u32 slot, u32 costume) {
    for (s32 i = 0; i < count; i++, list += 2)
        if (ram[list] == slot)
            return (ram[list + 1] >> (costume & 31) & 1) == 0;
    return 1;
}

u32 slots_open(std::span<u8> ram, StepCall call, s32 count, u32 left, u32 to, u32 rule) {
    const Out out{ram, call};
    u32 n = 0;
    for (s32 i = 0; i < count; i++) {
        const u32 slot = rd32(ram, left + 4 * u32(i)); // i itself, or gone
        if (slot == kGone)
            continue;
        if (rule == 0 && out(0x1E2DD8, {slot}) == 0)
            continue;
        if (rule == 1 && out(0x1E9E28, {slot}) == 0)
            continue;
        if (rule == 2 && (out(0x1E9E60, {slot}) == 0 || i == 16))
            continue;
        wr32(ram, to + 4 * n++, u32(i));
    }
    return n;
}

void ladder_opponents(std::span<u8> ram, StepCall call, u32 file, s32 fights, u32 fixed, u32 barred, u32 sp) {
    const Out out{ram, call};
    const u32 open = sp, left = sp + 0x60;
    const u32 own = out(0x1E2FA0, {file});
    std::vector<bool> set(256, false); // the places the fixed entries took
    const auto place = [&](u32 i, u32 slot, u32 costume) {
        wr32(ram, kOpponents + 8 * i, slot);
        wr32(ram, kOpponents + 8 * i + 4, costume);
        set[i] = true;
    };

    for (s32 k = 0; k < s32(rd32(ram, fixed)); k++) {
        const u32 e = rd32(ram, fixed + 4) + 3 * u32(k);
        const u32 at = ram[e], mask = ram[e + 2];
        u32 slot = ram[e + 1];
        const s32 costumes = s32(out(mask == 0xFF ? 0x1E2F10 : 0x1E2F30, {slot}));
        u32 costume = out(0x20E038, {u32(costumes)});
        if (costumes < 1) {
            slot = costume = 0;
        } else {
            do // the next costume, from a random one, until the mask allows it
                costume = mask == 0xFF ? out(0x1E4D98, {slot, costume, 1})
                                       : out(0x22B4A8, {0, costume + 1, u32(costumes - 1)});
            while (((mask >> (costume & 31)) & 1) == 0);
        }
        place(at, slot, costume);
    }

    // The other places take the open slots at random, each once.
    out(0x1E6E20, {21, left});
    out(0x1E6E50, {19, left});
    out(0x1E6E50, {20, left});
    for (s32 k = 0; k < s32(rd32(ram, fixed)); k++)
        out(0x1E6E50, {ram[rd32(ram, fixed + 4) + 3 * u32(k) + 1], left});
    for (s32 k = 0; k < s32(rd32(ram, barred)); k++)
        out(0x1E6E50, {ram[rd32(ram, barred + 4) + u32(k)], left});
    out(0x1E6E50, {own, left});
    for (s32 i = 0; i < fights; i++) {
        if (set[size_t(i)])
            continue;
        const u32 n = out(0x1E6E68, {21, left, open, 0});
        const u32 slot = rd32(ram, open + 4 * out(0x20E038, {n}));
        const s32 costumes = s32(out(0x1E2F30, {slot}));
        u32 costume = out(0x20E038, {u32(costumes)});
        u32 ok = 0;
        for (s32 k = 0; k < costumes; k++) {
            const u32 owned = out(0x1E2DA0, {out(0x1E2F50, {slot, costume})});
            ok = owned & out(0x1E7670, {0x3566C8, 3, slot, costume});
            if (ok != 0)
                break;
            costume = out(0x22B4A8, {0, costume + 1, u32(costumes - 1)});
        }
        place(u32(i), slot, ok != 0 ? costume : 0);
        out(0x1E6E50, {slot, left});
    }
}

void ladder_stages(std::span<u8> ram, StepCall call, s32 fights, u32 fixed, u32 sp) {
    const Out out{ram, call};
    const u32 left = sp + 0x70;
    std::vector<bool> set(256, false);
    const u32 list = rd32(ram, fixed + 4);
    const s32 count = s32(rd32(ram, fixed));
    for (s32 k = 0; k < count; k++) {
        const u32 at = ram[list + 3 * u32(k)];
        wr32(ram, kStages + 4 * at, ram[list + 3 * u32(k) + 1]);
        set[at] = true;
    }
    out(0x1E6E20, {26, left});
    out(0x1E6E50, {9, left});
    out(0x1E6E50, {11, left});
    for (s32 k = 0; k < count; k++)
        out(0x1E6E50, {ram[list + 3 * u32(k) + 1], left});
    for (s32 i = 0; i < fights && i < 7; i++) {
        if (set[size_t(i)])
            continue;
        const u32 pool = kPools + 8 * u32(i);
        std::vector<u32> open;
        for (s32 k = 0; k < s32(rd32(ram, pool)); k++) {
            const u32 stage = rd32(ram, rd32(ram, pool + 4) + 4 * u32(k));
            if (rd32(ram, left + 4 * stage) != kGone)
                open.push_back(stage);
        }
        const s32 r = s32(out(0x2A2538));
        const u32 stage = open.empty() ? 0 : open[size_t(r % s32(open.size()))];
        wr32(ram, kStages + 4 * u32(i), stage);
        out(0x1E6E50, {stage, left});
    }
}

void ladder_third_list(std::span<u8> ram, s32 fights, u32 list) {
    for (s32 i = 0; i < fights; i++)
        ram[kThird + u32(i)] = 0xFF;
    for (s32 k = 0; k < s32(rd32(ram, list)); k++) {
        const u32 e = rd32(ram, list + 4) + 3 * u32(k);
        ram[kThird + ram[e]] = ram[e + 2];
    }
}

} // namespace t4r::fight
