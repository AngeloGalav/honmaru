#include "fight/record_scan.h"

#include "base/ee_float.h"
#include "fight/body.h"     // fighter_fill_29c_neg1
#include "fight/fighters.h" // fighter_count, fighter_at

namespace t4r::fight {
namespace {

constexpr u32 kTracked0 = 0x2A9420; // the two tracked objects the frame flow keeps (spec §1)
constexpr u32 kTracked1 = 0x2A9424;
constexpr u32 kGate35601C = 0x35601C; // gp - 0x6B54: bit 0 gates the kind-4 effect pair
constexpr u32 kFighterStride = 0xF20;

// The 0x23C178 pair (spec §2/§4): the stage block's two float triples at +0x22C0 and +0x2B30,
// each cvt.w.s-truncated into the s32 words at [sp, sp + 0xC) — the three s16 words at
// sp + 0x10..0x14 are zeroed once before the first call — and passed back to the callee at a1.
void effect_pair(std::span<u8> ram, u32 stage, u32 kind, u32 sp, RecordCall call) {
    stage = phys(stage); // the original reads the stage floats through the interpreter's alias
    wr16(ram, sp + 0x10, 0);
    wr16(ram, sp + 0x12, 0);
    wr16(ram, sp + 0x14, 0);
    const u32 a[2] = {kind, sp};
    for (const u32 base : {0x22C0u, 0x2B30u}) {
        wr32(ram, sp + 0x00, u32(ee::to_int(rd32(ram, stage + base + 0x00))));
        wr32(ram, sp + 0x04, u32(ee::to_int(rd32(ram, stage + base + 0x04))));
        wr32(ram, sp + 0x08, u32(ee::to_int(rd32(ram, stage + base + 0x08))));
        call(ram, 0x23C178, a, 2, nullptr, 0);
    }
}

// One pass of the wide scan (spec §4): walk the 8-byte record rows until the u16-0 terminator and
// feed the rows whose header matches frame `s0` to 0x1C1240. A header test that fails only skips
// the row — the scan always advances to the next row (the original's shared advance at 0x1C2A38).
// The shape is the original's control flow: a 0x4000 row calls once its start frame is reached
// (0x1C29E4); a 0x2000 row calls until its end frame passed (0x1C29F0 → 0x1C2A04); plain rows
// reach the 0x8000/equality test at 0x1C2A0C.
void scan_wide(std::span<u8> ram, u32 list, s32 s0, u32 f, u32 flag, RecordCall call) {
    for (u32 entry = list; rd16(ram, entry) != 0; entry += 8) {
        const u32 header = rd16(ram, entry);
        bool do_call = false;
        if (header & 0x4000)
            do_call = s0 >= s32(header & 0xBFFF); // from-frame row: reached?
        else if (header & 0x2000)
            do_call = s32(header & 0xDFFF) >= s0; // until-frame row: not passed?
        else if (!(header & 0x8000) && u32(s0) == header)
            do_call = true; // exact-frame row
        if (do_call) {
            const u32 a[3] = {entry + 2, f, flag};
            call(ram, 0x1C1240, a, 3, nullptr, 0);
        }
    }
}

// One pass of the 0x8000 scan (spec §5): only the rows flagged 0x8000 with (header & 0x7FFF) == s0
// are fed to 0x1C1240; every other row is skipped and the scan continues.
void scan_flagged(std::span<u8> ram, u32 list, s32 s0, u32 f, u32 flag, RecordCall call) {
    for (u32 entry = list; rd16(ram, entry) != 0; entry += 8) {
        const u32 header = rd16(ram, entry);
        if ((header & 0x8000) && s32(header & 0x7FFF) == s0) {
            const u32 a[3] = {entry + 2, f, flag};
            call(ram, 0x1C1240, a, 3, nullptr, 0);
        }
    }
}

} // namespace

void record_scan_worker(std::span<u8> ram, u32 f, u32 flag, u32 sp, RecordCall call) {
    const u32 list = rd32(ram, phys(rd32(ram, f + 0xC0)) + 0x24); // the move bank's record rows
    s32 s2 = s16(rd16(ram, f + 0x94));
    s32 s4 = s16(rd16(ram, f + 0x98));
    if (flag == 0)
        wr16(ram, f + 0x320, 0); // the bnez at 0x1C281C skips only this store
    if (rd32(ram, f + 0x4C) == 0 && flag != 0) {
        if (s16(rd16(ram, f + 0x2C8)) != 0)
            effect_pair(ram, rd32(ram, phys(rd32(ram, f + 0xF08)) + 0x18C), 3, sp, call);
        else if (s16(rd16(ram, f + 0x2CA)) != 0 && (rd32(ram, kGate35601C) & 1) != 0)
            effect_pair(ram, rd32(ram, phys(rd32(ram, f + 0xF08)) + 0x18C), 4, sp, call);
    }
    if (rd8(ram, f + 0x19B) == 0 || list == 0)
        return; // the gate at 0x1C2958: every path lands here with the u8@f+0x19B reload

    // Phase 1 (spec §4): replay frames s0 down to s4 + 1 against the wide record list.
    if (rd8(ram, f + 0x260) != 0)
        s4 = s16(s4 - 1); // the counter ticks down
    s32 s0 = s2;
    if (s2 < s4 && s32(rd32(ram, f + 0xCC)) < 0) {
        const s32 t = s2;
        s2 = s4;
        s4 = t;
        s0 = s2;
    }
    while (s4 < s0) {
        const u32 l = rd32(ram, phys(rd32(ram, f + 0xC0)) + 0x24);
        scan_wide(ram, l, s0, f, flag, call);
        s0 = s2 - 1; // s2 = s0 - 1 in the branch delay slots; s0 = s2 after the pass
        s2 = s0;
    }

    // Phase 2 (spec §5): the same countdown from s16@f+0x9C against the 0x8000 rows, with the
    // counter replaced by s16@f+0x9E (the beqz delay slot at 0x1C2A68 — it runs on both paths).
    s4 = s16(rd16(ram, f + 0x9E));
    if (rd8(ram, f + 0x260) != 0)
        s4 = s16(s4 - 1);
    s0 = s2 = s16(rd16(ram, f + 0x9C));
    while (s4 < s0) {
        const u32 l = rd32(ram, phys(rd32(ram, f + 0xC0)) + 0x24);
        scan_flagged(ram, l, s0, f, flag, call);
        s0 = s2 - 1;
        s2 = s0;
    }
}

void record_scan_pump(std::span<u8> ram, u32 which, RecordCall call) {
    const s32 count = s32(fighter_count(ram));
    u32 fighter = fighter_at(ram, 0); // the jal 0x1B9E08 runs with a0 = 0, whatever `which` is
    if (which == 0) {
        fighter_fill_29c_neg1(ram, rd32(ram, kTracked0));
        fighter_fill_29c_neg1(ram, rd32(ram, kTracked1));
    }
    // The worker goes out through the dispatcher, as the original's jal does: its 0x90 frame must
    // be claimed, so the effect pair's parameter block and every nested call land at the
    // original's absolute stack addresses (the task chain reads slots only those frames touched).
    u32 a[2] = {rd32(ram, kTracked0), which};
    call(ram, 0x1C27E8, a, 2, nullptr, 0);
    a[0] = rd32(ram, kTracked1);
    call(ram, 0x1C27E8, a, 2, nullptr, 0);
    for (s32 i = 0; i < count; i++, fighter += kFighterStride) {
        a[0] = fighter;
        call(ram, 0x1C27E8, a, 2, nullptr, 0);
    }
}

} // namespace t4r::fight
