#include "fight/reaction.h"

#include "fight/moveset.h"

namespace t4r::fight {
namespace {

// The original's 0x1A0B28: the queued move (fighter+0x334) is a real attack whose active window
// the defender is inside — record+0x30 set, fighter+0x322 + 1 < record+0x31, record+0x1c >= +0x31.
bool queued_in_window(ByteSpan ram, u32 fighter) {
    u32 rec = rd32(ram, fighter + 0x334);
    u32 rec31 = rd8(ram, rec + 0x31);
    if (rd8(ram, rec + 0x30) == 0)
        return false;
    if (!(s16(rd16(ram, fighter + 0x322)) + 1 < s32(rec31)))
        return false;
    return !(rd8(ram, rec + 0x1c) < rec31);
}

} // namespace

u16 reaction_class(std::span<u8> ram, u32 fighter, u16 key) {
    s32 s0 = s16(key);
    if ((s0 & 0x3c00) == 0x400) {
        u32 low = u32(s0) & 0x3f;
        if (queued_in_window(ram, fighter)) {
            if (low >= 2 && low < 5)
                return u16(s0);
            s0 = s16((s0 & ~0x3f) | 2);
        } else if (low >= 2 && low < 5) {
            s0 = 0x193;
        }
    }
    u32 low = u32(s0) & 0x3f;
    if (low >= 2 && (low < 5 || low == 0xb) && rd8(ram, rd32(ram, fighter + 0x334) + 0x30) == 0)
        s0 = 0x193;
    return u16(s0);
}

void reaction_indirect(std::span<u8> ram, u32 defender) {
    wr16(ram, defender + 0x158, 0);
    s32 dir = s16(rd16(ram, defender + 0x88));
    s32 idx;
    if ((s32(rd32(ram, defender + 0xc8)) >> 9) & 1) {
        s16 v = 0;
        if (dir < 3) {
            if (dir > 0)
                v = 5;
            else if (dir == 0)
                v = 2;
        } else if (dir == 3)
            v = 2;
        wr16(ram, defender + 0x158, u16(v));
        if (s16(rd16(ram, defender + 0x15a)) == 0)
            wr8(ram, defender + 0x331, 1);
        idx = v;
    } else {
        s16 v = s16(dir == 1 ? 4 : dir == 3 ? 3 : 0);
        wr16(ram, defender + 0x158, u16(v));
        idx = v;
    }
    wr16(ram, defender + 0x328, rd16(ram, 0x30A6B0 + 2 * idx));
}

void reaction_pick(std::span<u8> ram, u32 defender, u32 attacker) {
    wr32(ram, defender + 0x330, 0);
    u32 react = rd32(ram, defender + 0x338);
    u32 c8 = rd32(ram, defender + 0xc8);
    bool have_id = false;
    u16 id = 0;
    if (rd8(ram, defender + 0x256)) { // block column, checked first (inferred: block)
        wr16(ram, defender + 0x324, reaction_class(ram, defender, 0x17));
        id = rd16(ram, react + ((c8 & 2) == 0 ? 0x4a : 0x48));
        have_id = true;
    } else if (rd8(ram, defender + 0x261) == 0 && (c8 & 0x400) == 0) {
        if (c8 & 0x200) {
            wr16(ram, defender + 0x324, reaction_class(ram, defender, 0x19));
            id = rd16(ram, react + 0x4e);
            have_id = true;
        } else if (c8 & 4) {
            wr16(ram, defender + 0x324, reaction_class(ram, defender, 0x19));
            id = rd16(ram, react + 0x4c);
            have_id = true;
        } else {
            bool alt = rd8(ram, defender + 0x25a) != 0; // the +0x38/+0x3a column at direction 0
            s32 dir = s16(rd16(ram, defender + 0x88));
            u16 key;
            u16 on_bit, off_bit; // picked by c8 bit 1 (crouch/stand column, inferred)
            switch (dir) {
            case 0:
                key = alt ? 0x1a : 0x5b;
                on_bit = alt ? 0x38 : 0x34;
                off_bit = alt ? 0x3a : 0x36;
                break;
            case 1:
                key = 0x5d;
                on_bit = 0x3c;
                off_bit = 0x3e;
                break;
            case 2:
                key = 0x5c;
                on_bit = 0x44;
                off_bit = 0x46;
                break;
            case 3:
                key = 0x5e;
                on_bit = 0x40;
                off_bit = 0x42;
                break;
            default:
                key = 0;
                on_bit = off_bit = 0;
                break;
            }
            if (key == 0) {
                id = rd16(ram, defender + 0x328); // no key: keep the current id
            } else {
                wr16(ram, defender + 0x324, reaction_class(ram, defender, key));
                id = rd16(ram, react + ((c8 & 2) != 0 ? on_bit : off_bit));
            }
            have_id = true;
        }
    } else { // the +0x1d/+0x1e window or c8 bit 0x400: the indirect path
        wr16(ram, defender + 0x324, reaction_class(ram, defender, 0x2318));
        if (s16(rd16(ram, defender + 0x32c)) == 0) {
            reaction_indirect(ram, defender); // writes the id at defender+0x328
        } else {
            s32 dir = s16(rd16(ram, defender + 0x88));
            u32 off;
            switch (dir) {
            case 0:
                off = (c8 & 0x200) ? 0x36 : 0x34;
                break;
            case 1:
                off = (c8 & 0x200) ? 0x3e : 0x3c;
                break;
            case 2:
                off = (c8 & 0x200) ? 0x46 : 0x44;
                break;
            case 3:
                off = (c8 & 0x200) ? 0x42 : 0x40;
                break;
            default:
                off = 0xffffffff;
                break;
            }
            id = off == 0xffffffff ? rd16(ram, defender + 0x328) : rd16(ram, react + off);
            have_id = true;
        }
    }
    if (have_id)
        wr16(ram, defender + 0x328, id);
    u16 fin = rd16(ram, defender + 0x328);
    wr16(ram, defender + 0x32a, u16(fin >> 15));
    wr16(ram, defender + 0x322, rd16(ram, defender + 0x94));
    wr32(ram, defender + 0x334, moveset_record(ram, defender, fin));
}

void reaction_whiff(std::span<u8> ram, u32 fighter) {
    wr16(ram, fighter + 0x328, 0x8019);
    const u32 rec = moveset_record(ram, fighter, 0x8019);
    wr16(ram, fighter + 0x94, 1);
    wr16(ram, fighter + 0x322, 1);
    wr32(ram, fighter + 0x334, rec); // the original stores this in the class call's delay slot
    const u16 cls = reaction_class(ram, fighter, 0x40);
    wr8(ram, fighter + 0x257, 1);
    wr16(ram, fighter + 0x324, cls);
    wr16(ram, fighter + 0x32a, 1); // 0x8019 >> 15
    wr8(ram, fighter + 0x331, 0);
    wr8(ram, fighter + 0x330, 0);
    wr8(ram, fighter + 0x332, 0);
    wr8(ram, fighter + 0x333, 0);
    wr8(ram, fighter + 0x256, 0);
    wr16(ram, fighter + 0x156, 0);
}

} // namespace t4r::fight
