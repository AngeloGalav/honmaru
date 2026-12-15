#include "fight/damage.h"

#include <climits>

namespace t4r::fight {
namespace {

// R5900 integer div: truncates toward zero; /0 gives n < 0 ? 1 : -1, INT_MIN / -1 gives INT_MIN
// (the harness models the same quirks, tools/diffharness/ee_mmi.cpp).
s32 ee_div(s32 n, s32 d) {
    if (d == 0)
        return n < 0 ? 1 : -1;
    if (n == INT_MIN && d == -1)
        return INT_MIN;
    return n / d;
}

// The original's `sll v, 16; sra v, 16` pair: keep the low signed halfword.
s16 low16(s32 v) { return s16(v); }

// The original's fn_0025C028: "just left mode 4 through mode 9" (the replay path).
bool replay_mode(ByteSpan ram) { return rd32(ram, 0x2a8bf8) == 9 && rd32(ram, 0x357d38) == 4; }

} // namespace

void hit_apply_damage(std::span<u8> ram, u32 defender, u32 attacker, u32 slot) {
    s32 d = s16(rd16(ram, attacker + 0x152)); // raw damage, the walk's entry+4 & 0x3fff
    wr16(ram, slot + 0x24, u16(d));
    if (rd8(ram, slot + 0x29)) {              // special cases: zero or chip
        d = rd8(ram, slot + 0x2a) ? low16(ee_div(d, 10) + 2) : 0;
    } else {
        bool counter_base = rd8(ram, slot + 0x2d) != 0; // the original's s4
        if (counter_base)
            d = low16(d + ((d + (d < 0 ? 1 : 0)) >> 1)); // d + d/2 (arithmetic shift)
        if (rd8(ram, slot + 0x2c)) { // counter-hit term
            s32 ddef = s16(rd16(ram, defender + 0x152));
            s32 a2 = low16(3 * (ddef < 0 ? -ddef : ddef) / 10);
            if (s16(rd16(ram, defender + 0x2c8)) == 0 && rd32(ram, attacker + 0x2c8) == 0) {
                u32 rec30 = rd8(ram, rd32(ram, defender + 0xc0) + 0x30); // first active frame
                s32 frame = s16(rd16(ram, defender + 0x94));
                s32 a1 = (rec30 != 0 && s32(rec30) >= frame) ? s32(rec30) : frame;
                a2 = low16(ee_div(s32(ee_div(3 * a2, 10) * frame), a1));
            }
            d = low16(a2 + ee_div(s32(d * 12), 10));
        }
        if (rd8(ram, slot + 0x2e)) { // the percentage scale (80 % or 40 %)
            s32 mult;
            if (!replay_mode(ram))
                mult = s16(rd16(ram, defender + 0x15a)) == 0 ? 0x50 : 0x28;
            else if (rd32(ram, defender + 0x4c) != 0 || rd8(ram, defender + 0x19d) != 0)
                mult = 0x50;
            else
                mult = s16(rd16(ram, defender + 0x15a)) == 0 ? 0x50 : 0x28;
            d = low16(ee_div(s32(d * mult), 100));
            if (rd32(ram, 0x2a8bf8) == 7 && !counter_base)
                wr32(ram, 0x2af288,
                     rd32(ram, s16(rd16(ram, defender + 0x15a)) == 0 ? 0x354cdc : 0x354ce0));
        }
    }
    wr16(ram, slot + 0x26, u16(d + rd16(ram, slot + 0x26)));
}

s32 damage_health_adjust(ByteSpan ram, u32 f) {
    // g(x): the beql's delay slot loads +0x152 only when +0x28A is zero, and the branch
    // target then reads v0/a1 — so the term is +0x28A, falling back to +0x152 when zero.
    auto g = [ram](u32 x) {
        const s32 v = s16(rd16(ram, x + 0x28A));
        return v == 0 ? s32(s16(rd16(ram, x + 0x152))) : v;
    };
    const u32 s = rd8(ram, f + 0x26C);
    s32 a1 = s == 2 ? g(f) : s == 3 ? -g(f) : 0;
    if (s16(rd16(ram, f + 0x14C)) < 0) {  // bgez: a non-negative +0x14C returns here
        const u32 opp = rd32(ram, f + 0x60);
        if (rd8(ram, opp + 0x26C) == 1) a1 += g(opp);
    }
    return a1;
}

} // namespace t4r::fight
