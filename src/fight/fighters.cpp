#include "fight/fighters.h"

#include "fight/demo.h"

namespace t4r::fight {

u32 fighter_count(ByteSpan ram) { return rd32(ram, 0x3560E0); }

u32 fighter_count_refresh(std::span<u8> ram) {
    const u32 r = rd32(ram, 0x1B33B10);  // the callee 0x20CAB8(1) = flow_get_1b33b08(1)
    const u32 n = r != 0 ? rd32(ram, r + 0x48) : 0;
    wr32(ram, 0x3560E0, n);
    return n;
}

u32 fighter_at(ByteSpan ram, u32 i) { return rd32(ram, 0x2A9420 + (i + 2) * 4); }

void fighter_extra_set_6d0(std::span<u8> ram, u32 v) {
    u32 f = fighter_at(ByteSpan(ram), 0);
    const s32 n = s32(rd32(ram, 0x3560E0));  // the jal 0x1B9DF8
    for (s32 i = 0; i < n; i++, f += 0xF20) wr32(ram, f + 0x6D0, v);  // the blez skips n <= 0
}

void fighters_clear_25c_25e(std::span<u8> ram) {
    for (u32 i = 0; i < 2; i++) {  // both fighters: clear the three bytes
        const u32 f = rd32(ram, 0x2A9420 + 4 * i);
        ram[f + 0x25C] = 0;
        ram[f + 0x25E] = 0;
        ram[f + 0x25D] = 0;
    }
    for (u32 i = 0; i < 2; i++) {  // a queued frame (lh +0x14C) flags the fighter and opponent
        const u32 f = rd32(ram, 0x2A9420 + 4 * i);
        if (s32(s16(rd16(ram, f + 0x14C))) != 0) {
            ram[f + 0x25E] = 1;
            ram[rd32(ram, f + 0x64) + 0x25E] = 1;  // the opponent pointer
        }
    }
    const s32 n = s32(fighter_count(ByteSpan(ram)));  // the jal 0x1B9DF8
    u32 v1 = fighter_at(ByteSpan(ram), 0);            // the jal 0x1B9E08
    for (s32 i = 0; i < n; i++, v1 += 0xF20) {  // and clear them on every fighter in play
        ram[v1 + 0x25C] = 0;
        ram[v1 + 0x25E] = 0;
        ram[v1 + 0x25D] = 0;
    }
}

void fighter_reset_3a8_pairs(std::span<u8> ram, u32 f) {
    const u32 c4c = rd32(ram, f + 0x4C);
    if (c4c == 0) {
        const u32 table = rd32(ram, 0x2AFD70 + 4 * u32(s32(s16(rd16(ram, f + 0x42)))));
        for (u32 k = 0; k < 14; k++) {  // the bnez loop, 14 rounds
            const s32 h = s32(s16(rd16(ram, table + 2 * k)));
            wr32(ram, f + 0x3AC + 20 * k, u32(h));
            wr32(ram, f + 0x3A8 + 20 * k, u32(h * h));  // the 3-operand mult a1 = a0·a0
        }
    } else if (c4c < 8) {
        // The xori/beqz at 0x1AEBB0 tests the sltiu result, which is 0 on this path: the
        // branch never fires and the constants always fill.
        for (u32 k = 0; k < 14; k++) {
            wr32(ram, f + 0x3AC + 20 * k, 500);
            wr32(ram, f + 0x3A8 + 20 * k, 0x3D090);
        }
    }
}

void fighter_copy_140_to_144_if_demo(std::span<u8> ram, u32 f, u32 g) {
    if (!demo_active(ByteSpan(ram))) return;
    const u32 v = rd32(ram, f + 0x140);
    if (v == 0) return;
    if (rd32(ram, f + 0x4C) != 0) return;
    if (rd8(ram, f + 0x19D) >= 1) wr32(ram, g + 0x144, v);  // the sltiu/bnel pair on the u8
}

void fighter_extra_pos_copy(std::span<u8> ram) {
    u32 f = fighter_at(ByteSpan(ram), 0);
    for (u32 i = 0, n = rd32(ram, 0x3560E0); s32(n) > 0 && i < n; i++, f += 0xF20) {
        const u32 a = rd32(ram, f + 0x0), b = rd32(ram, f + 0x8);
        wr32(ram, f + 0xE00, a);
        wr32(ram, f + 0xE08, b);
        wr32(ram, f + 0x14, b);
    }
}

u32 fighter_clear_edc_ee0_ee2(std::span<u8> ram, u32 f, u32 a1) {
    if (s16(rd16(ram, f + 0x42)) != 9 || a1 != 0) {  // the act-4 case takes this path too
        wr16(ram, f + 0xEE2, 0);
        wr16(ram, f + 0xEE0, 0);
        wr32(ram, f + 0xEDC, 0);
        return 9;
    }
    if (rd16(ram, f + 0xEE0) != 2) return 1;
    wr16(ram, f + 0xEE2, 0);
    wr16(ram, f + 0xEE0, 1);
    wr32(ram, f + 0xEDC, 0);
    return 1;
}

void fighter_set_ef4_clear_ef8_f00_f04(std::span<u8> ram, u32 f) {
    // The four beq's all land on the a1 = 8 (their delay slots set v0, which the ori then
    // overwrites); the bnel's taken path keeps a1 = 0 and xori's the state, so the movz fires
    // only for state 0x13, where a1 becomes 0 | 2.
    const u32 v = rd32(ram, f + 0x44);
    u32 a1 = 0;
    if (v == 5 || v == 7 || v == 8 || v == 0xA || v == 0x15)
        a1 = 8;
    else if (v == 0x13)
        a1 = 2;
    wr32(ram, f + 0xF04, 0);
    wr32(ram, f + 0xEF4, a1);
    wr32(ram, f + 0xEF8, 0);
    wr32(ram, f + 0xF00, 0);
}

u32 fighter_set_670_act(std::span<u8> ram, u32 f, u32 act) {
    wr32(ram, f + 0x670, 0x3F800000);  // 1.0f — the swc1 rides the range test's delay slot
    const u32 i = act - 2;             // sltiu: the jump table covers act 2..0x15
    if (i >= 0x14) return 0;           // the beqz leaves for the return; v0 is the sltiu result
    if (rd32(ram, 0x30A6C0 + 4 * i) != 0x1B2240)
        return 0x30A6C0;  // the table's return branch; v0 is left at the table's base address
    // The check block at 0x1B2240: every branch's delay slot loads the *next* compare constant,
    // so v0 on return is that constant, not the one that matched.
    const s32 id = s16(rd16(ram, f + 0x48));
    switch (id) {
        case 0x41: wr32(ram, f + 0x670, 0); return 0x3C;
        case 0x3C: wr32(ram, f + 0x670, 0); return 0x3E;
        case 0x3E: wr32(ram, f + 0x670, 0); return 0x20;
        case 0x20: wr32(ram, f + 0x670, 0); return 0x21;
        case 0x21: wr32(ram, f + 0x670, 0); return 0x21;
        default: return 0x21;  // the bne leaves for the return without storing
    }
}

} // namespace t4r::fight
