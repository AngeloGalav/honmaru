// Fighter-object init 0x1BA088 / 0x259E00 (fight/fighter_init.h). Implemented from the facts in
// docs/specs/fighter_setup.md §2.4.

#include "fight/fighter_init.h"

#include "base/ee_float.h"
#include "sdk/atan2.h"

namespace t4r::fight {

namespace {
const FighterInitHooks* g_h = nullptr; // for the moveset setup's hook adapter
u32 ms_adapter(std::span<u8> ram, u32 addr, const u32* args, u32 n) { return g_h->call(ram, addr, args, n); }

u32 dir_block(ByteSpan ram, u32 a, u32 b) {
    return s32(a) < s32(rd32(ram, b)) ? b + rd32(ram, b + 8 * a + 4) : 0;
}
bool lt(u32 a, u32 b) { return ee::compare(a, b) < 0; }
} // namespace

void fighter_place(std::span<u8> ram, u32 f, u32 start, const FighterInitHooks& h) {
    const u32 x = rd32(ram, start);
    wr32(ram, f + 0x14, x);
    wr32(ram, f + 0x00, x);
    wr32(ram, f + 0xE00, x);
    const u32 z = rd32(ram, start + 8);
    wr32(ram, f + 0x08, z);
    wr32(ram, f + 0x14, z); // sic: +0x14 again, +0x1C is left alone
    wr32(ram, f + 0xE08, z);
    if (h.call(ram, 0x25C028, nullptr, 0) == 0) {
        wr32(ram, f + 4, rd32(ram, start + 4));
        return;
    }
    if (rd32(ram, f + 0x4C) == 6) {
        const u32 pos = f + 0xE00;
        const u32 fl = h.call(ram, 0x189D18, &pos, 1);
        const u32 p = rd32(ram, f + 0xF0C);
        wr32(ram, p + 0x58, ee::add(rd32(ram, start + 4), fl));
        wr32(ram, f + 4, 0);
        wr32(ram, f + 0xE04, ee::add(rd32(ram, p + 0x58), rd32(ram, 0x355DCC)));
    } else {
        wr32(ram, rd32(ram, f + 0xF0C) + 0x58, 0);
        wr32(ram, f + 0xE04, rd32(ram, start + 4));
        wr32(ram, f + 4, rd32(ram, start + 4));
    }
    h.call(ram, 0x199D88, &f, 1);
}

void fighter_objects(std::span<u8> ram, u32 f, u32 data, u32 data2, u32 ext, u32 scratch,
                     const FighterInitHooks& h) {
    g_h = &h;
    const MovesetSetupHooks mh{ms_adapter};
    const s32 n = s32(rd32(ram, data));
    const u32 D = rd32(ram, 0x1B33B08 + 8);
    u32 dd = D ? rd32(ram, D + 0x4C) : 0;
    wr32(ram, 0x35781C, u32(n));
    u32 blk[64] = {};
    const u32 who = f ? f : scratch;
    for (s32 i = 0; i < n; i++) {
        blk[i & 63] = dir_block(ram, u32(i), data);
        const u32 b2 = dir_block(ram, u32(i), data2);
        moveset_setup(ram, who, blk[i & 63], b2, ext, mh);
        wr32(ram, 0x35EE40 + 4 * u32(i), blk[i & 63]);
    }
    if (f) {
        wr32(ram, 0x3560E4, 0);
        const u32 PI = rd32(ram, 0x355050), TAU = rd32(ram, 0x355054), NPI = rd32(ram, 0x355058);
        const u32 SC = rd32(ram, 0x35505C);
        for (s32 j = 0; j < s32(rd32(ram, 0x3560E0)); j++, f += 0xF20, dd += 0x70) {
            const u32 v = rd32(ram, dd + 0x64);
            s32 set = v == 0 ? 0 : s32(v) < 10 ? 1 : s32(v) > 29 ? 3 : 2;
            if (!(set < n))
                set = 0;
            const u32 hm = blk[set];
            wr32(ram, f + 0x58, hm);
            wr32(ram, f + 0xB8, hm);
            wr32(ram, f + 0x54, hm);
            static constexpr u32 kDst[8] = {0xEBC, 0xEC0, 0xEAC, 0xEB0, 0xED4, 0xED8, 0xEE4, 0xEE8};
            for (u32 k = 0; k < 8; k++)
                wr32(ram, f + kDst[k], rd32(ram, hm + 0x17C + 4 * k));
            wr32(ram, f + 0x50, v);
            wr32(ram, f + 0x4C, rd16(ram, hm));
            fighter_place(ram, f, dd + 0x30, h);
            // Start angles, radians -> 16-bit turns. Each step wraps by and divides by its own
            // constant (all 2*pi in the program).
            const u32 wrap[3] = {TAU, rd32(ram, 0x355060), rd32(ram, 0x355064)};
            const u32 dvs[3] = {rd32(ram, 0x355060), rd32(ram, 0x355064), TAU};
            s32 r[3];
            for (u32 k = 0; k < 3; k++) {
                u32 x = rd32(ram, dd + 0x40 + 4 * k);
                if (lt(PI, x))
                    x = ee::sub(x, wrap[k]);
                else if (lt(x, NPI))
                    x = ee::add(x, wrap[k]);
                if (lt(x, 0))
                    x = ee::add(x, TAU);
                r[k] = ee::to_int(ee::div(ee::mul(x, SC), dvs[k]));
            }
            wr16(ram, f + 0xC, u16(r[0]));
            wr16(ram, f + 0xE, u16(r[1]));
            wr16(ram, f + 0x7E, u16(r[1]));
            wr16(ram, f + 0x10, u16(r[2]));
            wr32(ram, rd32(ram, f + 0xF0C) + 0x54, sdk::atan2f(ee::neg(rd32(ram, f)), ee::neg(rd32(ram, f + 8))));
            const u32 mode = rd32(ram, f + 0x4C);
            if (mode < 3 && mode != 0)
                wr32(ram, 0x3560E4, rd32(ram, 0x3560E4) + 1);
        }
    }
    const u32 row = 0x2B12B0 + 16 * rd32(ram, 0x357D5C);
    wr32(ram, 0x3560E8, rd32(ram, row));
    wr32(ram, 0x3560EC, rd32(ram, row + 4));
    wr32(ram, 0x357814, rd32(ram, row + 8));
    wr32(ram, 0x357818, rd32(ram, row + 12));
    wr32(ram, 0x357460, 0);
    wr32(ram, 0x357464, 0);
}

} // namespace t4r::fight
