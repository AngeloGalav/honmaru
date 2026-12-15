#include "fight/opponent.h"

#include "base/ee_float.h"
#include "fight/fighters.h"
#include "sdk/atan2.h"

namespace t4r::fight {

namespace {

// The candidate list both pickers walk (sp[0..count] in the originals): the list entry
// (fighter+0x3E+1)&1 of 0x2A9420 first, then base + k*0xF20 for k = 0..count-1.
u32 candidate(ByteSpan ram, u32 fighter, u32 base, u32 i) {
    if (i == 0)
        return rd32(ram, 0x2A9420 + (u32(rd16(ram, fighter + 0x3E) + 1) & 1) * 4);
    return base + (i - 1) * 0xF20;
}

// The gates both pickers apply (0x1B3238..0x1B32E0 / 0x1B3030..0x1B30B4): u8 +0x19B set;
// s32 +0x6BC >= 1; mode in {0, 6}; not the stored opponent; and not (u16 +0x2E4 < 60 with
// float +0xE04 at least 1000.0 above the fighter's AND float +0x20C below rise_limit). The
// 1500.0 c.lt.s at 0x1B32D0/0x1B30A4 is live: its addiu v1 = 1 sits in the bc1tl delay slot,
// nullified when the test fails (branch-likely), so +0x20C >= rise_limit still qualifies.
bool candidate_ok(ByteSpan ram, u32 fighter, u32 cand, u32 stored, u32 rise_limit) {
    if (rd8(ram, cand + 0x19B) == 0)
        return false;
    if (s32(rd32(ram, cand + 0x6BC)) < 1)
        return false;
    const u32 mode = rd32(ram, cand + 0x4C);
    if (mode != 0 && mode != 6)
        return false;
    if (cand == stored)
        return false;
    if (rd16(ram, cand + 0x2E4) < 60) {
        const u32 rise = ee::sub(rd32(ram, cand + 0xE04), rd32(ram, fighter + 0xE04));
        if (ee::compare(rise, 0x447A0000) >= 0 &&
            ee::compare(rd32(ram, cand + 0x20C), rise_limit) < 0)
            return false;
    }
    return true;
}

// s16(atan2(int dx, int dz) * scale) from one fighter's anchor (+0xE00/+0xE08) to another's.
s32 anchor_angle(ByteSpan ram, u32 from, u32 to, u32 scale) {
    const s32 dx = ee::to_int(ee::sub(rd32(ram, to + 0xE00), rd32(ram, from + 0xE00)));
    const s32 dz = ee::to_int(ee::sub(rd32(ram, to + 0xE08), rd32(ram, from + 0xE08)));
    return s16(ee::to_int(ee::mul(sdk::atan2f(ee::from_int(dx), ee::from_int(dz)), scale)));
}

} // namespace

u32 opponent_context_ptr(ByteSpan ram, u32 f) {
    return rd32(ram, s16(rd16(ram, f + 0x3C)) != 0 ? 0x2A9420u : 0x2A9424u);
}

u32 fighter_list_base(ByteSpan ram) {
    const u32 g = rd32(ram, 0x357468);
    const u32 t = rd32(ram, g + 0x7A4);
    if (t != 0)
        return rd32(ram, t + 0x04);
    const u32 v = rd32(ram, g + 0x1754);
    if (v != 0)
        return v;
    return rd32(ram, 0x2A9424);
}

u32 opponent_fallback_pick(ByteSpan ram, u32 fighter) {
    const u32 stored = rd32(ram, fighter + 0x68);
    const u32 base = fighter_at(ram, 0);
    const s32 count = s32(fighter_count(ram));
    // Initial best: pointer fn @ 0x25C0C0(), value the float global 0x3560C8 (FLT_MAX in the
    // running game). Candidates come from fn @ 0x1B9E08(0), not from the initial pointer.
    // A count <= 0 makes the original loop on the caller's a1 — unspecified; return the
    // initial best there.
    u32 best = fighter_list_base(ram);
    u32 best_val = rd32(ram, 0x3560C8);
    const u32 rise_limit = rd32(ram, 0x354F7C);
    for (s32 i = 0; count >= 1 && i <= count; i++) {
        const u32 cand = candidate(ram, fighter, base, u32(i));
        if (!candidate_ok(ram, fighter, cand, stored, rise_limit))
            continue;
        if (ee::compare(rd32(ram, cand + 0x20C), best_val) < 0) {
            best_val = rd32(ram, cand + 0x20C);
            best = cand;
        }
    }
    return best;
}

u32 opponent_pick(ByteSpan ram, u32 fighter) {
    const u32 stored = rd32(ram, fighter + 0x68);
    const s32 ref = anchor_angle(ram, fighter, stored, rd32(ram, 0x354F80));
    const u32 base = fighter_at(ram, 0);
    const s32 count = s32(fighter_count(ram));
    const u32 rise_limit = rd32(ram, 0x354F84);
    u32 best_delta = 0xFFFF;
    u32 pick = 0;
    // The loop runs count+1 times whenever count >= 0 (s4 = count+1), so count = 0 still
    // tests sp[0].
    for (s32 i = 0; count >= 0 && i <= count; i++) {
        const u32 cand = candidate(ram, fighter, base, u32(i));
        if (!candidate_ok(ram, fighter, cand, stored, rise_limit))
            continue;
        if (ee::compare(rd32(ram, cand + 0x20C), 0x44FA0000) > 0) // +0x20C > 2000.0
            continue;
        // bltzl nullifies its delay slot when not taken (branch-likely semantics), so the ~
        // applies only to negative deltas: v1 = |delta| - 1 for delta < 0, v1 = delta else,
        // and the winner minimises that absolute difference.
        const s32 delta =
            s16(u16(anchor_angle(ram, fighter, cand, rd32(ram, 0x354F88))) - u16(ref));
        const u32 v1 = u32(delta < 0 ? ~delta : delta) & 0xFFFF;
        if (v1 < 0x3FFF && v1 < best_delta) {
            best_delta = v1;
            pick = cand;
        }
    }
    return pick != 0 ? pick : opponent_fallback_pick(ram, fighter);
}

void opponent_pending_swap(std::span<u8> ram, u32 fighter) {
    // Bit 19 (lui 0x8 = 0x00080000) of the reaction record's flag word defers the swap; a null
    // reaction record skips that test (the beqz lands on the global load with a3 = 0).
    u32 defer = 0;
    const u32 rec = rd32(ram, fighter + 0x334);
    if (rec != 0)
        defer = rd32(ram, rec + 0x28) & 0x00080000;
    const u32 g = rd32(ram, 0x3577FC);
    if (g == 0)
        return;
    if (rd32(ram, rd32(ram, fighter + 0xC0) + 0x28) & 0x00080000)
        return;
    if (defer != 0)
        return;
    const u32 cls = rd16(ram, fighter + 0x324) & 0x3C00;
    if (cls == 0x1C00 || cls == 0x1800)
        return; // the global stays pending
    if (rd8(ram, g + 0x19B) != 0 && rd16(ram, g + 0x27E) < 60)
        wr32(ram, fighter + 0x68, g);
    else
        wr32(ram, fighter + 0x68, opponent_pick(ByteSpan(ram), fighter));
    wr32(ram, 0x3577FC, 0);
}

} // namespace t4r::fight
