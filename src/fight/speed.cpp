#include "fight/speed.h"

#include "base/ee_float.h"
#include "fight/moveset.h"
#include "fight/move_setup.h"
#include "sdk/rand.h"

namespace t4r::fight {

void speed_mode_schedule(std::span<u8> ram, u32 fighter) {
    if (rd32(ram, fighter + 0x4C) != 0)
        return;
    const u32 rec = rd32(ram, fighter + 0xC0);
    const u32 flags = rd32(ram, rec + 0x28);
    const ee::F mode = ee::F::raw(rd32(ram, fighter + 0xEB4));

    if (flags & 0x20) {
        if (rd16(ram, fighter + 0xEB8) != 0 || mode != ee::F::raw(0x40400000)) {
            wr16(ram, fighter + 0xEBA, 4);
            wr32(ram, fighter + 0xEB4, 0x40400000); // 3.0
            wr16(ram, fighter + 0xEB8, 0);
        }
        return;
    }
    // The bit-0x4 test is on move-record word +0x4 (the lw runs in the beql delay slot), not
    // on the flags word; flag bit 0x20000000 forces the third branch instead.
    if ((rd32(ram, rec + 0x04) & 0x04) && (flags & 0x20000000) == 0) {
        if (rd16(ram, fighter + 0xEB8) != 0 || mode != ee::F::raw(0x40800000)) {
            wr16(ram, fighter + 0xEBA, 4);
            wr32(ram, fighter + 0xEB4, 0x40800000); // 4.0
            wr16(ram, fighter + 0xEB8, 0);
        }
        return;
    }
    if (rd16(ram, fighter + 0xEB8) == 0 &&
        (mode == ee::F::raw(0x3F800000) || mode == ee::F::raw(0x40000000))) // 1.0 or 2.0
        return;
    wr16(ram, fighter + 0xEB8, 0);
    wr32(ram, fighter + 0xEB4, 0x3F800000); // 1.0
    wr16(ram, fighter + 0xEBA, 4);
    // The original draws after the three stores (the +0xEBA store is the jal delay slot) and
    // takes the signed remainder; the draw is never negative.
    wr16(ram, fighter + 0x2D2, u16(sdk::rand_lcg(ram) % 60));
}

u32 speed_mode_countdown(std::span<u8> ram, u32 fighter) {
    const u32 mode = rd32(ram, fighter + 0x4C);
    if (mode != 0)  // the bnez at 0x1B0ED4 leaves v0 = mode
        return mode;
    const u32 gate = rd16(ram, fighter + 0xEB8);
    if (gate != 0) {  // add the move-speed scale to +0xEB4 (only when the gate is set)
        const ee::F cur = ee::F::raw(rd32(ram, fighter + 0xEB4));
        wr32(ram, fighter + 0xEB4, (cur + ee::F::raw(move_speed_scale_f(ram))).bits);
    }
    // bank_entry_u16(a0, idx): with bit 0x4000 the gate selects +0xEB0 and the index is the gate
    // masked to 14 bits (the b at 0x1B0F14 jumps straight to the jal, so its delay-slot
    // `andi a1, a1, 0x3FFF` runs); without it the beql path re-reads the full gate at 0x1B0F1C
    // as the index and uses +0xEAC.
    const bool hi = (gate & 0x4000) != 0;
    const u32 bankptr = hi ? rd32(ram, fighter + 0xEB0) : rd32(ram, fighter + 0xEAC);
    const u32 idx = hi ? (gate & 0x3FFF) : gate;
    const u32 bank = bank_entry_u16(ram, bankptr, idx);
    if (ee::int_to_f(s32(bank)) < ee::F::raw(rd32(ram, fighter + 0xEB4))) {  // c.lt.s
        wr16(ram, fighter + 0xEB8, 0);
        wr32(ram, fighter + 0xEB4, 0x3F800000);  // 1.0
        wr16(ram, fighter + 0xEBA, 3);           // the jal delay slot stores v0 = 3
        wr16(ram, fighter + 0x2D2, u16(sdk::rand_lcg(ram) % 60));
    }
    if (rd16(ram, fighter + 0xEBA) != 0)  // decrement the +0xEBA counter when nonzero
        wr16(ram, fighter + 0xEBA, u16(rd16(ram, fighter + 0xEBA) - 1));
    if ((rd32(ram, 0x2A8BF8) ^ 0xA) == 0)  // the 0x2A8BF8 == 0xA early return
        return 0;
    const u32 gate2 = rd16(ram, fighter + 0xEB8);
    if (gate2 != 0)  // the bnel at 0x1B0F94 returns with v0 = the gate
        return gate2;
    const ee::F eb4 = ee::F::raw(rd32(ram, fighter + 0xEB4));
    if (eb4 == ee::F::raw(0x3F800000)) {  // settled 1.0: count +0x2D2 down
        const u16 dec = u16(rd16(ram, fighter + 0x2D2) - 1);
        wr16(ram, fighter + 0x2D2, dec);  // the bgez delay slot always stores the decrement
        if (s16(dec) >= 0)
            return dec;
        wr16(ram, fighter + 0x2D2, 3);
        wr32(ram, fighter + 0xEB4, 0x40000000);  // 2.0
        wr16(ram, fighter + 0xEB8, 0);
        wr16(ram, fighter + 0xEBA, 3);
        return 3;
    }
    if (eb4 == ee::F::raw(0x40000000)) {  // settled 2.0: count +0x2D2 down
        const u16 dec = u16(rd16(ram, fighter + 0x2D2) - 1);
        wr16(ram, fighter + 0x2D2, dec);
        if (s16(dec) >= 0)
            return dec;
        wr16(ram, fighter + 0xEB8, 0);
        wr16(ram, fighter + 0xEBA, 0);
        wr32(ram, fighter + 0xEB4, 0x3F800000);  // 1.0 (the jal delay slot)
        const u32 r = sdk::rand_lcg(ram);
        wr16(ram, fighter + 0x2D2, u16(r % 60));
        return r;
    }
    return 0;  // neither 1.0 nor 2.0: v0 is the (zero) gate
}

void speed_smooth(std::span<u8> ram, u32 fighter) {
    const u32 state = rd32(ram, 0x357830);
    const bool blend = state == 4 || state == 5 || state == 6 || state == 8 || state == 9 ||
                       (state >= 0xE && state <= 0x10) || (state >= 0x12 && state <= 0x14);
    const s32 mode = s16(rd16(ram, fighter + 0x14C));
    if (mode == 0 || !blend) {
        // Plain lerp: +0xDB8 = +0xDBC·k + +0xDB0·(1 − k), k = int +0xDC0 / 10.0.
        const u32 k = ee::div(ee::from_int(s32(rd32(ram, fighter + 0xDC0))), 0x41200000);
        wr32(ram, fighter + 0xDB4, rd32(ram, fighter + 0xDB0));
        const u32 v = ee::add(ee::mul(rd32(ram, fighter + 0xDBC), k),
                              ee::mul(rd32(ram, fighter + 0xDB0), ee::sub(0x3F800000, k)));
        wr32(ram, fighter + 0xDB8, v);
        return;
    }
    // Context blend: 0.8/0.2 toward the fighter when its +0xDB0 is below the context's,
    // 0.2/0.8 otherwise (weights are RAM floats 0x355DA4..0x355DB0). The context is
    // *(0x2A9420) when s16 fighter+0x3C != 0 and *(0x2A9424) when it is zero (movn at
    // 0x182808 clears the 4).
    const u32 ctx = rd32(ram, 0x2A9420 + (s16(rd16(ram, fighter + 0x3C)) != 0 ? 0u : 4u));
    const u32 own = rd32(ram, fighter + 0xDB0);
    const bool below = ee::compare(own, rd32(ram, ctx + 0xDB0)) < 0;
    const u32 f20 =
        ee::add(ee::mul(own, rd32(ram, below ? 0x355DA4u : 0x355DACu)),
                ee::mul(rd32(ram, ctx + 0xDB0), rd32(ram, below ? 0x355DA8u : 0x355DB0u)));
    if (mode < 0) {
        wr32(ram, fighter + 0xDB8, f20);
        wr32(ram, fighter + 0xDB4, rd32(ram, rd32(ram, fighter + 0x64) + 0xDB0));
        wr32(ram, fighter + 0xDC0, 10);
        wr32(ram, fighter + 0xDBC, f20);
        return;
    }
    wr32(ram, fighter + 0xDB4, own);
    const u32 id = rd16(ram, rd32(ram, fighter + 0xC0) + 0x14);
    if (id != 0x562C && id != 0x562E) {
        wr32(ram, fighter + 0xDB8, f20);
        wr32(ram, fighter + 0xDC0, 10);
        wr32(ram, fighter + 0xDBC, f20);
        return;
    }
    if (s16(rd16(ram, ctx + 0x42)) != 0xB) {
        // +0xDB8 keeps its old value; +0xDBC takes it (the lwc1/swc1 pair at 0x182A04).
        wr32(ram, fighter + 0xDC0, 10);
        wr32(ram, fighter + 0xDBC, rd32(ram, fighter + 0xDB8));
        return;
    }
    // t = clamp((fighter+0xA4 − 56.0) · 0.125, 0.0, 1.0); +0xDB8 = (1 − t)·1.15 + own·t.
    u32 t = ee::mul(ee::sub(rd32(ram, fighter + 0xA4), 0x42600000), 0x3E000000);
    if (ee::compare(t, 0u) < 0)
        t = 0;
    if (ee::compare(0x3F800000u, t) < 0)
        t = 0x3F800000;
    const u32 v = ee::add(ee::mul(ee::sub(0x3F800000u, t), rd32(ram, 0x355DB4)), ee::mul(own, t));
    wr32(ram, fighter + 0xDB8, v);
    wr32(ram, fighter + 0xDC0, 10);
    wr32(ram, fighter + 0xDBC, v);
}

bool move_id_is_562c_562e(ByteSpan ram, u32 fighter) {
    const u32 id = rd16(ram, rd32(ram, fighter + 0xC0) + 0x14);
    return id == 0x562C || id == 0x562E;
}

} // namespace t4r::fight
