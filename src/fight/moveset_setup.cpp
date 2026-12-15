// The moveset setup 0x19FA08 (fight/moveset_setup.h). Implemented from the facts in
// docs/specs/fighter_setup.md §2.3.

#include "fight/moveset_setup.h"

#include "fight/frame.h"
#include "fight/moveset.h"

namespace t4r::fight {

namespace {
// 0x257D48: block a of a block directory, or 0 past its count.
u32 dir_block(ByteSpan ram, u32 a, u32 b) {
    return s32(a) < s32(rd32(ram, b)) ? b + rd32(ram, b + 8 * a + 4) : 0;
}
} // namespace

void moveset_setup(std::span<u8> ram, u32 f, u32 h, u32 data, u32 ext, const MovesetSetupHooks& hk) {
    wr32(ram, f + 0x58, h);
    wr32(ram, f + 0xB8, h);
    wr32(ram, f + 0x54, h);
    if (rd16(ram, h + 2) != 0)
        return;
    const u32 B = h + 0x1A0;
    auto rel = [&](u32 o) { wr32(ram, h + o, B + rd32(ram, h + o)); };
    auto p = [&](u32 o) { return rd32(ram, h + o); };
    auto n = [&](u32 o) { return s32(rd32(ram, h + o)); };
    for (u32 o : {0x0Cu, 0x10Cu, 0x114u, 0x11Cu, 0x124u, 0x12Cu, 0x134u, 0x04u, 0x08u, 0x10u, 0xDCu, 0xE4u,
                  0xECu, 0xF4u, 0xFCu, 0x104u, 0x13Cu, 0x144u, 0x14Cu, 0x154u, 0x15Cu, 0x164u, 0x16Cu})
        rel(o);
    const u32 names = B + rd32(ram, h + 0x174); // the motion directory, relocated below as well
    u32 blk[5];
    for (u32 i = 0; i < 5; i++)
        blk[i] = dir_block(ram, i, data);
    for (u32 o : {0x174u, 0x17Cu, 0x184u, 0x18Cu, 0x194u})
        rel(o);
    for (u32 i = 0; i < 5; i++)
        wr32(ram, h + 0x178 + 8 * i, blk[i]);
    wr32(ram, f + 0x4C, rd16(ram, h));

    // The move records (0x34 bytes).
    for (s32 i = 0; i < n(0x120); i++) {
        const u32 r = p(0x11C) + 0x34 * u32(i);
        wr32(ram, r + 0x18, p(0xEC) + rd32(ram, r + 0x18) * 0xC);
        if (rd16(ram, h) < 8) {
            u32 w = rd32(ram, r);
            u32 base = names;
            if (w & 0x4000) {
                w &= 0xFFFF3FFF;
                wr32(ram, r, w);
                base = blk[0];
            } else if (w & 0x8000) {
                w &= 0xFFFF3FFF;
                wr32(ram, r, w);
                base = ext;
            }
            const u32 v = rd32(ram, base + w * 4 + 8) >> 1;
            if (v <= 0xEFFFFFFF) {
                w = base + v * 2;
                wr32(ram, r, w);
            }
            ram[r + 0x1C] = ram[w];
        }
        wr32(ram, r + 0xC, p(0x104) + rd32(ram, r + 0xC) * 0x14);
        const u32 a24 = rd32(ram, r + 0x24);
        wr32(ram, r + 0x24, a24 == 0xFFFFFFFF ? 0 : p(0x114) + a24 * 8);
        const u32 a20 = rd32(ram, r + 0x20);
        wr32(ram, r + 0x20, a20 == 0xFFFFFFFF ? 0 : p(0x124) + a20 * 2);
    }
    wr32(ram, f + 0xEC0, blk[1]);
    wr32(ram, f + 0xEBC, p(0x17C));
    wr32(ram, f + 0xEB0, blk[2]);
    wr32(ram, f + 0xEAC, p(0x184));
    wr32(ram, f + 0xED8, blk[3]);
    wr32(ram, f + 0xED4, p(0x18C));
    wr32(ram, f + 0xEE8, blk[4]);
    wr32(ram, f + 0xEE4, p(0x194));

    const u32 words = p(0xE4);
    for (u32 tab : {0x104u, 0x10Cu})
        for (s32 i = 0; i < n(tab + 4); i++) {
            const u32 e = p(tab) + 0x14 * u32(i);
            ram[e + 0x13] = rd32(ram, e) == 0;
            wr32(ram, e + 4, words + rd32(ram, e + 4) * 4);
        }
    for (s32 i = 0; i < n(0xF0); i++) {
        const u32 e = p(0xEC) + 0xC * u32(i);
        wr32(ram, e, words + rd32(ram, e) * 4);
        wr32(ram, e + 8, p(0xDC) + rd32(ram, e + 8) * 0x50);
    }
    for (s32 i = 0; i < n(0x130); i++) {
        const u32 e = p(0x12C) + 8 * u32(i);
        wr32(ram, e + 4, p(0x134) + rd32(ram, e + 4) * 4);
    }
    for (s32 i = 0; i < n(0xE0); i++) {
        const u32 e = p(0xDC) + 0x50 * u32(i);
        for (u32 k = 0; k < 7; k++)
            wr32(ram, e + 4 * k, p(0xF4) + rd32(ram, e + 4 * k) * 0xC);
    }
    for (s32 i = 0; i < n(0xF8); i++) {
        const u32 e = p(0xF4) + 0xC * u32(i);
        wr32(ram, e + 8, p(0xFC) + rd32(ram, e + 8) * 2);
    }
    for (s32 i = 0; i < n(0x158); i++) {
        const u32 e = p(0x154) + 0x38 * u32(i);
        for (u32 k = 0; k < 10; k++)
            wr32(ram, e + 4 * k, B + rd32(ram, e + 4 * k));
    }
    for (s32 i = 0; i < n(0x148); i++) {
        const u32 e = p(0x144) + 0x14 * u32(i);
        wr32(ram, e + 0x10, p(0x14C) + rd32(ram, e + 0x10) * 4);
    }
    wr32(ram, h + 0x19C, hk.call(ram, 0x1B2348, &f, 1));
    if (hk.call(ram, 0x25C028, nullptr, 0) != 0 && rd32(ram, moveset_record_alt(ram, f, 0x8020) + 0x18) != 0) {
        for (s32 i = 0; i < n(0x120); i++) {
            const u32 e = p(0x11C) + 0x34 * u32(i);
            if (rd32(ram, e + 8) != 0 || ((rd32(ram, e + 4) >> 11) & 0x1F) - 0xE >= 2 ||
                (rd32(ram, e + 0x28) & 0x10020) != 0x20)
                continue;
            const u32 s = moveset_record_alt(ram, f, 0x8020);
            wr32(ram, e + 8, rd32(ram, s + 8));
            wr32(ram, e + 0x18, rd32(ram, s + 0x18));
            for (u32 k = 0; k < 4; k++)
                ram[e + 0x2C + k] = ram[s + 0x2C + k];
            wr16(ram, e + 0x32, 0);
            ram[e + 0x30] = 1;
            ram[e + 0x31] = ram[e + 0x1C] >> 1;
        }
    }
    wr16(ram, h + 2, 1);
}

void player_set_moveset(std::span<u8> ram, u32 i, u32 ms) {
    const u32 f = rd32(ram, 0x2A9420 + 4 * i);
    for (const u32 off : {0x58u, 0xB8u, 0x54u}) wr32(ram, f + off, ms);
    // The eight hand banks, in the original's read order.
    static constexpr u32 kSrc[] = {0x17Cu, 0x180u, 0x184u, 0x188u, 0x18Cu, 0x190u, 0x194u, 0x198u};
    static constexpr u32 kDst[] = {0xEBCu, 0xEC0u, 0xEACu, 0xEB0u, 0xED4u, 0xED8u, 0xEE4u, 0xEE8u};
    for (u32 k = 0; k < 8; k++) wr32(ram, f + kDst[k], rd32(ram, ms + kSrc[k]));
}

u32 flow_set_moveset_25_slot_1f(std::span<u8> ram) {
    if (rd32(ram, 0x1B33A90) == 0) return 0;
    const u32 ms = buffer_table_get(ram, 0x25);  // the jal 0x205CE8(0x25)
    player_set_moveset(ram, 1, ms);             // the jal 0x20B160(1, ms)
    const u32 f = rd32(ram, 0x2A9424);
    const u32 h = u32(s16(rd16(ram, f + 0x40)));  // the lh in the second jal's delay slot
    slot_set_10_30_and_1c_20_3(ram, 0x1F, h, buffer_table_get(ram, 0x25));  // the jal 0x201E38
    return 1;
}

} // namespace t4r::fight
