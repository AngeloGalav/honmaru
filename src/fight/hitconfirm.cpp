#include "fight/hitconfirm.h"

#include "fight/demo.h"
#include "fight/hittest.h"

namespace t4r::fight {

namespace {

// The original's 0x1A4C48: append to the three-entry list at fighter+0x104; dropped when full.
void list_push(std::span<u8> ram, u32 fighter, u32 value) {
    for (u32 i = 0; i < 3; i++)
        if (rd32(ram, fighter + 0x104 + i * 4) == 0) {
            wr32(ram, fighter + 0x104 + i * 4, value);
            return;
        }
}

// The original's 0x1A4C90.
bool list_has(ByteSpan ram, u32 fighter, u32 value) {
    for (u32 i = 0; i < 3; i++)
        if (rd32(ram, fighter + 0x104 + i * 4) == value)
            return true;
    return false;
}

// The two-slot hit register scan (slot 0 at +0x544, slot 1 at +0x574, free when the flag byte at
// +0x56c / +0x59c is 0). Returns 0 when both are busy. a1_out mirrors the original's $a1 after
// the scan (0 for slot 0, 2 for slot 1): the hit consumer feeds that stale value to demo_bit on
// one path, so the bit tested depends on which slot was free.
u32 slot_scan(ByteSpan ram, u32 def, s32* a1_out) {
    if (rd8(ram, def + 0x56C) == 0) {
        if (a1_out)
            *a1_out = 0;
        return def + 0x544;
    }
    if (a1_out)
        *a1_out = 2;
    return rd8(ram, def + 0x59C) == 0 ? def + 0x574 : 0u;
}

// The common tail at 0x1A5CC8 (the original reaches it with the attacker's move record in $v0).
void tail(std::span<u8> ram, u32 att, u32 def) {
    const u32 rec = rd32(ram, att + 0xC0);
    if (s32(rd8(ram, rec + 0x31)) == s32(s16(rd16(ram, att + 0x94))) && rd8(ram, att + 0x174) == 0)
        wr8(ram, att + 0x259, 1);
    if (rd8(ram, def + 0x25D) == 0 || !demo_active(ram))
        return;
    const u32 att2 = rd32(ram, def + 0x250); // the attacker this defender already holds
    if (list_has(ram, att2, def))
        return;
    const u32 slot = slot_scan(ram, def, nullptr);
    if (slot == 0)
        return;
    list_push(ram, att2, def);
    wr8(ram, def + 0x255, 1);
    wr8(ram, def + 0x173, 1);
    wr8(ram, def + 0x254, 1);
    wr32(ram, slot, att2);
    wr8(ram, slot + 0x28, 1);
}

} // namespace

void hit_confirm(std::span<u8> ram, u32 att, u32 def) {
    s32 a1 = 0;
    const u32 slot = slot_scan(ram, def, &a1);
    if (slot == 0) {
        tail(ram, att, def);
        return;
    }

    if (rd32(ram, att + 0x4C) == 0) {
        // The second bit test runs with $a1 = 0: the original sets $a1 = 1 only in the call's
        // own delay slot, and Ghidra reads that as an argument.
        if (!demo_active(ram)) {
            if (!demo_bit(ram, 0x40, a1) || !demo_bit(ram, 0x40, 0)) { // a1 is the stale slot value
                tail(ram, att, def);
                return;
            }
        } else if (rd32(ram, def + 0x4C) != 0) {
            if (!demo_bit(ram, 0x40, s16(rd16(ram, att + 0x3C)))) {
                tail(ram, att, def);
                return;
            }
        } else {
            if (!demo_bit(ram, 0x40, s16(rd16(ram, att + 0x3C))) || !demo_bit(ram, 0x40, 0)) {
                tail(ram, att, def);
                return;
            }
        }
    } else if (rd32(ram, att + 0x4C) == 6 && demo_active(ram)) {
        const u32 att_anim = rd8(ram, att + 0x170), def_anim = rd8(ram, def + 0x170);
        const bool busy = rd32(ram, def + 0x4C) != 0;
        if (busy ? (att_anim == 10 && def_anim == 10) : (att_anim == 10 || def_anim == att_anim)) {
            tail(ram, att, def);
            return;
        }
    }

    if (demo_active(ram) && s16(rd16(ram, def + 0x14C)) != 0) {
        tail(ram, att, def);
        return;
    }
    if (list_has(ram, att, def)) {
        tail(ram, att, def);
        return;
    }

    const u16 id = rd16(ram, att + 0x154);
    if (id == 0x10F && rd8(ram, def + 0x171) == 0x13) { // a grab-like move vs a specific state
        const u32 rec = rd32(ram, def + 0xC0);
        const s32 v = s16(rd16(ram, def + 0x94));
        if (v >= s32(rd8(ram, rec + 0x1D)) && v <= s32(rd8(ram, rec + 0x1E)) - 5) {
            tail(ram, att, def);
            return;
        }
        if (rd8(ram, def + 0x261) != 0) {
            tail(ram, att, def);
            return;
        }
    }

    u16 gate = id;
    if (rd8(ram, def + 0x17F) == 2)
        gate |= 1;
    if ((gate & rd16(ram, def + 0xC8) & 7) != 0 && hit_test(ram, att, def, slot + 4)) {
        list_push(ram, att, def);
        wr8(ram, att + 0x174, 1);
        wr8(ram, att + 0x258, 1);
        wr8(ram, def + 0x173, 1);
        wr8(ram, def + 0x254, 1);
        wr8(ram, slot + 0x28, 1);
        wr32(ram, slot, att);
        if (rd8(ram, att + 0x170) == 10) {
            wr8(ram, def + 0x195, u8(rd8(ram, att + 0x195) + 1));
            if (demo_active(ram))
                demo_hit_event(ram);
            wr16(ram, def + 0x2E6, rd16(ram, att + 0x2E6));
        } else {
            wr16(ram, def + 0x2E6, u16(rd32(ram, 0x35601C) % 0xFFFF));
        }
        if (s16(rd16(ram, att + 0x152)) != 0 || rd8(ram, def + 0x261) != 0)
            wr16(ram, def + 0x2AC, 4);
    }
    tail(ram, att, def);
}

void fighter_reset_hit_slots(std::span<u8> ram, u32 f) {
    for (const u32 off : {0x258u, 0x259u, 0x254u, 0x255u}) wr8(ram, f + off, 0);
    for (u32 i = 0; i < 2; i++) {
        const u32 e = f + 0x544 + 0x30 * i;
        wr8(ram, e + 0x2F, 0);  // the loop's branch delay slot
        wr32(ram, e, f);
        wr16(ram, e + 0x24, 0);
        wr16(ram, e + 0x26, 0);
        for (u32 k = 0x28; k <= 0x2E; k++) wr8(ram, e + k, 0);
    }
}

} // namespace t4r::fight
