#include "fight/ai.h"

#include <algorithm>
#include <vector>

#include "base/ee_float.h"
#include "fight/bones.h"
#include "fight/body.h"
#include "fight/demo.h"
#include "fight/moveset.h"
#include "fight/requirements.h"
#include "sdk/atan2.h"
#include "sdk/cvt.h"
#include "sdk/rand.h"
#include "sdk/trig.h"

namespace t4r::fight {

s32 ai_round_gate(ByteSpan ram, u32 self) {
    if (rd32(ram, self + 0x6D0) != 1)
        return 0;
    // The original's divu by 24 with movn on the remainder: 1 exactly when the remainder is 0.
    return rd32(ram, 0x35601C) % 24 == 0 ? 1 : 0;
}

u32 ai_self_334_nonzero(ByteSpan ram, u32 self) {
    return rd32(ram, self + 0x334) > 0 ? 1 : 0; // the original's sltu $v0, $zero, ...
}

s32 ai_update_buttons(std::span<u8> ram, u32 ai) {
    if (s32(rd32(ram, ai + 0x68)) >= 0)
        wr16(ram, ai + 0x6, 0x4000);
    else if (s32(rd32(ram, ai + 0x64)) < 0)
        wr16(ram, ai + 0x6, 0);
    else
        wr16(ram, ai + 0x6, u16(rd16(ram, ai + 0x8) & 0xF000));
    return 1;
}

s32 ai_queue_scan(std::span<u8> ram, u32 ai, const std::function<s32(u32 entry, u32 ai)>& cb) {
    u32 entry = kAiQueue;
    s32 fired = 0;
    // The original is a do-while that re-reads AI+0xA4 after every round; a callback that
    // shrinks the count therefore stops the scan early, and this loop follows it.
    for (s32 i = 0; i < s32(rd32(ram, ai + 0xA4)); i++) {
        if (rd16(ram, entry) == 0 && cb(entry, ai) != 0) {
            wr16(ram, entry, 1);
            fired++;
        }
        entry += 12;
    }
    wr32(ram, ai + 0xA8, rd32(ram, ai + 0xA8) + u32(fired));
    return fired;
}

s32 ai_queue_nth_fired(ByteSpan ram, u32 ai, s32 p) {
    // The original branches away on != : equal values scan up from 0, others scan down.
    const bool forward = u32(rd16(ram, ai + 4) & 1) == rd32(ram, ai);
    const s32 n = s32(rd32(ram, ai + 0xA4));
    s32 left = p;
    if (forward) {
        for (s32 i = 0; i < n; i++)
            if (s16(rd16(ram, kAiQueue + 12 * u32(i))) > 0 && --left < 0)
                return i;
    } else {
        for (s32 i = n - 1; i >= 0; i--)
            if (s16(rd16(ram, kAiQueue + 12 * u32(i))) > 0 && --left < 0)
                return i;
    }
    return -1;
}

void ai_direction_entry_word(std::span<u8> ram, u32 ai, u32 entry) {
    const u16 dir = rd16(ram, entry);
    u32 code = (dir & 0x2) != 0 ? 1 : 0; // the movn chain: the highest set bit 1..9 wins
    if (dir & 0x4)
        code = 2;
    if (dir & 0x8)
        code = 3;
    if (dir & 0x10)
        code = 4;
    if (dir & 0x20)
        code = 5;
    if (dir & 0x40)
        code = 6;
    if (dir & 0x80)
        code = 7;
    if (dir & 0x100)
        code = 8;
    if (dir & 0x200)
        code = 9;
    const u16 flags = rd16(ram, entry + 2);
    u32 bits = (flags & 1) << 7;
    if (flags & 2)
        bits |= 0x10;
    // The original tests bits 2 and 3 with `bnel ..., +1` whose delay slot holds the OR: a
    // branch-likely skips its delay slot when not taken, so the OR rides the bit.
    if (flags & 4)
        bits |= 0x40;
    if (flags & 8)
        bits |= 0x20;
    bits |= rd16(ram, 0x30C4D0 + code * 2);
    wr16(ram, ai + 6, u16(bits));
}

s32 ai_step_direction(std::span<u8> ram, u32 ai) {
    const u32 seq = rd32(ram, ai + 0xC);
    if (seq == 0)
        return 0;
    const u16 step = rd16(ram, ai + 0x10);
    wr16(ram, ai + 0x10, u16(step + 1));
    const u16 limit = rd16(ram, seq + 2);
    const u32 base = rd32(ram, seq + 4); // the original reads it before the store below
    // The original compares the NEW counter (sign-extended halfword) against the limit, while
    // the entry offset uses the old counter times 4.
    if (s32(int16_t(u16(step + 1))) >= s32(limit))
        wr32(ram, ai + 0xC, 0);
    const s32 off = s32(int16_t(step)) * 4; // the original's sll 16 / sra 14
    ai_direction_entry_word(ram, ai, base + u32(off));
    return 1;
}

s32 ai_install_direction(std::span<u8> ram, u32 ai, u32 seq) {
    wr16(ram, ai + 0x10, 1);
    const u16 limit = rd16(ram, seq + 2);
    const u32 base = rd32(ram, seq + 4); // the lw rides the bne delay slot: read before the store
    // The original branches on != : a one-entry sequence is fully applied now and not kept,
    // anything longer is installed at AI+0xC for ai_step_direction to walk.
    wr32(ram, ai + 0xC, limit == 1 ? 0 : seq);
    ai_direction_entry_word(ram, ai, base);
    return 0;
}

u32 ai_set_timer_44(std::span<u8> ram, u32 ai, s32 v) {
    wr32(ram, ai + 0x54, u32(v + 0x28));
    wr32(ram, ai + 0x48, 0);
    wr32(ram, ai + 0x44, u32(v));
    return ai; // the original's v0 is the AI block address it loaded from the global
}

s32 ai_fire_action(std::span<u8> ram, u32 ai, u32 self, u32 id, u32 flags, u32 payload) {
    const u32 id16 = id & 0xFFFF;
    const u32 flags16 = flags & 0xFFFF; // the andi rides the beqz delay slot: always runs
    if (((id16 + 0x7FFF) & 0xFFFF) < 2) { // id16 0x8001 / 0x8002
        ai_install_direction(ram, ai, id16 == 0x8001 ? 0x356190 : 0x356198);
        wr32(ram, ai + 0x84, payload);
        return -1;
    }
    if (id16 > 0x8004) {
        // The original's lui 0xFFFB / ori 0xFFD8 is -0x40028: the sequence header is
        // tablebase + 8*(id - 0x8005).
        const u32 seq = rd32(ram, rd32(ram, self + 0x58) + 0x12C) + (id16 * 8 - 0x40028);
        ai_install_direction(ram, ai, seq);
        wr32(ram, ai + 0x84, payload);
        return -1;
    }
    // The button word: the original scans the bit table at 0x30C4F0 (u16 1<<i) from i = 8 down
    // (bit 9 peeled off in front) and looks the d-pad word up at 0x30C508 + 2*i - the same
    // table as 0x30C4D0. No bit hit reads 0x30C508[0] = 0.
    u32 code = 0;
    if (id16 & 0x200) {
        code = 9;
    } else {
        for (u32 i = 8; i >= 1; --i)
            if (id16 & (1u << i)) {
                code = i;
                break;
            }
    }
    u32 word = rd16(ram, 0x30C508 + 2 * code);
    // The staging: the original walks flags bits 0..3 through a shift register (a1/t0), and
    // each set bit ORs the halfword at 0x356188 + 2*i.
    u32 stage = 0;
    for (u32 i = 0; i < 4; ++i)
        if ((flags16 >> i) & 1)
            stage |= rd16(ram, 0x356188 + 2 * i);
    word |= stage;
    word &= 0xFFFF;
    wr16(ram, ai + 6, u16(word));
    wr32(ram, ai + 0x84, payload);
    return s32(word);
}

s32 ai_action_notify(std::span<u8> ram, u32 ai, u32 payload) {
    if (rd32(ram, payload + 8) & 0x00400000) // the original's lui 0x40 mask: bit 22
        wr32(ram, ai + 0xF4, rd32(ram, ai + 0xF4) + 1);
    if (rd8(ram, payload + 0x30) == 0)
        return 0;
    const u32 r = sdk::rand_lcg(ram);
    const s32 base = s16(rd16(ram, ai + 0x33C));
    const s32 delta = s16(rd16(ram, ai + 0x33C + 2 * ((r & 3) + 1)));
    wr32(ram, ai + 0x5C, 0xFFFFFFFF);
    wr32(ram, ai + 0x8C, u32(base + delta));
    if (s32(rd32(ram, ai + 0x60)) > 0)
        wr32(ram, ai + 0x60, 0xFFFFFFFF);
    wr32(ram, ai + 0x64, 0xFFFFFFFF);
    wr32(ram, ai + 0x54, 0x28);
    wr32(ram, ai + 0x48, 0);
    wr32(ram, ai + 0x44, 0);
    return s32(ai);
}

s32 ai_queue_pick(std::span<u8> ram, u32 ai, u32 self) {
    const s32 count = s32(rd32(ram, ai + 0xA8));
    if (count <= 0)
        return -1;
    const u32 r = sdk::rand_lcg(ram); // drawn before the state word is read
    const u32 state = rd32(ram, 0x3569D8);
    wr32(ram, 0x3569D8, state * 5 + 3);
    const s32 rp = s32((r + state) & 0x7FFF);
    const s32 prod = s32(u32(count) * u32(rp)); // the R5900 mult writes rd = low 32 bits
    const s32 p = prod >= 0 ? prod : prod + 0x7FFF;
    const s32 idx = ai_queue_nth_fired(ram, ai, p >> 15);
    if (idx < 0)
        return -1;
    const u32 e = kAiQueue + 12 * u32(idx);
    const u32 desc = rd32(ram, e + 8);
    const u32 payload = rd32(ram, e + 4);
    ai_fire_action(ram, ai, self, rd16(ram, desc), rd16(ram, desc + 2), payload);
    ai_action_notify(ram, ai, payload);
    return idx;
}

s32 ai_prob_callback(std::span<u8> ram, u32 ai, u32 self, u32 slot,
                     const std::function<s32(u32 ai, u32 ptr)>& cb) {
    if (s32(rd32(ram, ai + 0xC4)) >= 0)
        return 0;
    const u32 ptr = rd32(ram, ai + slot);
    if (ptr == 0)
        return 0;
    if (!(s32(sdk::rand_lcg(ram) & 0xFFF) < s32(s16(rd16(ram, ai + 0x374)))))
        return 0;
    const s32 res = cb(ai, ptr); // the original jalrs the slot's pointer with a0 = AI
    if (res == -2)
        return 1;
    if (res == -1)
        return 0;
    if (res == -3) {
        if (s32(rd32(ram, ai + 0xA8)) <= 0)
            return 0;
        return ai_queue_pick(ram, ai, self) >= 0 ? 1 : 0;
    }
    // The original's fall-through: values below -3 and above -1 alike land on the button write.
    wr16(ram, ai + 6, u16(res));
    if (res == 0x2000 || res == 0x8000)
        ai_set_timer_44(ram, ai, 0x10);
    return 1;
}

u32 ai_self88_arm(std::span<u8> ram, u32 ai, u32 self) {
    if (s16(rd16(ram, self + 0x88)) != 0)
        return 0;
    wr32(ram, ai + 0x54, 0x28);
    wr32(ram, ai + 0x64, 0xFFFFFFFFu);
    wr32(ram, ai + 0x48, 0);
    wr32(ram, ai + 0x44, 0);
    return (rd32(ram, ai + 0x330) ^ 0x217u) == 0 ? 0x8000u : 0xC000u;
}

s32 ai_scan_1400_pick(std::span<u8> ram, u32 ai, u32 self) {
    if (rd8(ram, self + 0x176) == 0 || s32(rd32(ram, ai + 0xA4)) <= 0)
        return 0;
    const s32 hits = ai_queue_scan(ram, ai, [&](u32 entry, u32) {
        return s32(rd32(ram, rd32(ram, entry + 8) + 0xC) & 0x1400u);
    });
    if (hits <= 0)
        return 0;
    ai_queue_pick(ram, ai, self);
    return 1;
}

s32 ai_countdown_268(std::span<u8> ram, u32 ai, u32 self) {
    if (rd32(ram, ai + 0x268) == 0)
        return 0;
    const s32 n = s32(rd32(ram, ai + 0x26C)) - 1;
    wr32(ram, ai + 0x26C, u32(n));
    if (n != -1) {
        // The clear at 0x1D3508 rides the bltzl at 0x1D3504: it runs when the new count is
        // negative (branch taken), and a nonnegative count leaves AI+0x268 in place.
        if (n < 0)
            wr32(ram, ai + 0x268, 0);
        return 1;
    }
    const u32 r = ai_self88_arm(ram, ai, self);
    wr32(ram, ai + 0x268, 0);
    if (r == 0)
        return 0;
    wr16(ram, ai + 6, u16(r));
    return 1;
}

s32 ai_scan_always_pick(std::span<u8> ram, u32 ai, u32 self) {
    if (rd32(ram, ai + 0x78) == 0 || rd32(ram, ai + 0xA4) == 0)
        return 0;
    const s32 diff = s32(rd8(ram, rd32(ram, self + 0xC0) + 0x30)) - s32(s16(rd16(ram, self + 0x94)));
    // The scan runs when the 0x298 test passes, or when AI+0x18 >= 3 (that branch lands on
    // the scan directly), else only when lh(self+0x88) == 2.
    const bool scan = s32(rd32(ram, ai + 0x298)) < diff || s32(rd32(ram, ai + 0x18)) >= 3 ||
                      s16(rd16(ram, self + 0x88)) == 2;
    if (scan) {
        if (ai_queue_scan(ram, ai, [](u32, u32) { return 1; }) > 0 &&
            ai_queue_pick(ram, ai, self) >= 0)
            wr32(ram, ai + 0x8C, 0xFFFFFFFFu);
    }
    return 1;
}

namespace {

// The walk shared by the three collectors (0x1CBA60/0x1CBB98/0x1CBD98): self+0x58 =
// self+0xB8, then the entry list at lw(lw(AI+0x80)+0xC): stride 0x14, u16 id at +0, 0x8000
// terminates. An id of 0x8003 expands to lbu(entry+0x12) sub-entries at
// lw(lw(self+0x58)+0x10C) + lhu(entry+8) (stride 0x14); any other id is a single sub-entry,
// the entry itself. visit(sub) returns true when the collector is full and the walk stops.
template <class F>
void ai_move_list_walk(std::span<u8> ram, u32 ai, u32 self, F&& visit) {
    wr32(ram, self + 0x58, rd32(ram, self + 0xB8));
    u32 entry = rd32(ram, rd32(ram, ai + 0x80) + 0xC);
    while (rd16(ram, entry) != 0x8000) {
        u32 sub = entry;
        u32 count = 1;
        if (rd16(ram, entry) == 0x8003) {
            count = rd8(ram, entry + 0x12);
            // The +8 field is a sub-entry index: the original's mult writes rd = LO on the
            // R5900, so the byte offset is lhu(entry+8) * 0x14.
            sub = rd32(ram, rd32(ram, self + 0x58) + 0x10C) + 0x14 * rd16(ram, entry + 8);
        }
        for (u32 i = 0; i < count; i++)
            if (visit(sub + 0x14 * i))
                return;
        entry += 0x14;
    }
}

} // namespace

namespace {

// The 75 context state ids for which 0x1C50B8 returns 1: 37 pairs {b, b+1} plus the lone
// 0xAA9F. Sorted; the original reaches the same answer with a binary-search switch.
constexpr u16 kStateIdSet[] = {
    0x3F0,  0x3F1,  0x3F4,  0x3F5,  0x103D, 0x103E, 0x1041, 0x1042, 0x1CB0, 0x1CB1, 0x1CB4,
    0x1CB5, 0x295C, 0x295D, 0x2960, 0x2961, 0x38CF, 0x38D0, 0x38D3, 0x38D4, 0x404E, 0x404F,
    0x4052, 0x4053, 0x4C34, 0x4C35, 0x4C38, 0x4C39, 0x589D, 0x589E, 0x58A1, 0x58A2, 0x63F7,
    0x63F8, 0x63FB, 0x63FC, 0x7068, 0x7069, 0x706C, 0x706D, 0x7BA1, 0x7BA2, 0x7BA5, 0x7BA6,
    0x8790, 0x8791, 0x8794, 0x8795, 0x93E8, 0x93E9, 0x93EC, 0x93ED, 0xA031, 0xA032, 0xA035,
    0xA036, 0xAA9D, 0xAA9E, 0xAA9F, 0xABA9, 0xABAA, 0xABAD, 0xABAE, 0xB7F0, 0xB7F1, 0xB7F4,
    0xB7F5, 0xC408, 0xC409, 0xC40C, 0xC40D, 0xCFCD, 0xCFCE, 0xCFD1, 0xCFD2,
};

} // namespace

u32 ai_state_id_in_set(std::span<u8> ram, u32 self) {
    const u16 id = rd16(ram, rd32(ram, self + 0xC0) + 0x14);
    return std::binary_search(std::begin(kStateIdSet), std::end(kStateIdSet), id) ? 1 : 0;
}

u32 ai_state_pair_hit(ByteSpan ram, u32 a0, u32 a1) {
    const u16 id0 = rd16(ram, rd32(ram, a0 + 0xC0) + 0x14);
    if (u16(id0 + 0x30A1) < 2) return 1;  // the original's wrap test: id0 is 0xCF5F or 0xCF60
    for (const u16 k : {0xCF95u, 0xCF96u, 0xCF6Au, 0xCF6Cu, 0xCFA0u, 0xCFA2u})
        if (id0 == k) return 1;
    const u16 id1 = rd16(ram, rd32(ram, a1 + 0xC0) + 0x14);  // read only on this path
    return (id1 == 0x1C34 || id1 == 0x1C37) ? 1 : 0;
}

u32 ai_speed_state(std::span<u8> ram, u32 a0, u32 a1) {
    wr32(ram, a0 + 0x118, rd32(ram, a0 + 0x118) - 1);
    const u32 f3 = rd32(ram, a0 + 0x100);
    const u32 or6 = rd32(ram, a1) | 0xF0u;
    wr32(ram, a1, or6);  // the bc1f delay slot: always stored
    if (ee::compare(0x41800000u, f3) < 0) {  // 16.0 < f3
        wr32(ram, a0, 3);
        return 3;
    }
    // x² + z²: the add is the bc1t's delay slot — a normal branch, so it runs either way.
    const u32 f0 = ee::add(ee::mul(rd32(ram, a0 + 0x50), rd32(ram, a0 + 0x50)),
                           ee::mul(rd32(ram, a0 + 0x58), rd32(ram, a0 + 0x58)));
    if (ee::compare(0x40800000u, f3) < 0) {  // 4.0 < f3: the bc1t jumps to the store
        wr32(ram, a0, 2);
        return 2;
    }
    if (ee::compare(0x41800000u, f0) < 0) {  // 16.0 < x² + z²
        wr32(ram, a0, 2);
        return 2;
    }
    return or6;  // dirty v0: the OR'd a1 word, as the original leaves it
}

u32 ai_self88_arm_2(std::span<u8> ram, u32 ai, u32 self) {
    if (s16(rd16(ram, self + 0x88)) != 0)
        return 0;
    wr32(ram, ai + 0x54, 0x28);
    wr32(ram, ai + 0x64, 0xFFFFFFFFu);
    wr32(ram, ai + 0x48, 0);
    wr32(ram, ai + 0x44, 0);
    const u32 w330 = rd32(ram, ai + 0x330);
    return (w330 == 0x217u || w330 == 0x31Fu || w330 == 0x412u) ? 0x8000u : 0xC000u;
}

u32 ai_move_flag_test(std::span<u8> ram, u32 record, u32 idx, u32 extra) {
    u32 flags = rd32(ram, record + 8) & 0xFFFF0000u;
    if ((flags & 0x001C0000u) == 0)
        flags |= 0x000C0000u;
    // The original's mult a2, a0 (rd = a0) zeroes a0 when a2 == 0 (R5900 mult writes rd):
    // the table index is idx + 6*extra.
    return (flags & rd32(ram, 0x2B4F00 + 4 * (idx + 6 * extra))) != 0 ? 1 : 0;
}

s32 ai_collect_12c(std::span<u8> ram, u32 ai, u32 self) {
    s32 n = 0;
    ai_move_list_walk(ram, ai, self, [&](u32 sub) {
        const u32 rec = moveset_record(ram, self, rd16(ram, sub + 8));
        if ((rd32(ram, rec + 0x28) & 0x00100000u) == 0)
            return false;
        wr32(ram, ai + 0x12C + 4 * u32(n), sub);
        return ++n == 4;
    });
    wr32(ram, ai + 0x128, u32(n));
    return n;
}

s32 ai_collect_14c(std::span<u8> ram, u32 ai, u32 self) {
    const u32 fp = sdk::rand_lcg(ram) & 0xFFFu;
    s32 n = 0;
    ai_move_list_walk(ram, ai, self, [&](u32 sub) {
        const u32 rec = moveset_record(ram, self, rd16(ram, sub + 8));
        const u32 f8 = rd32(ram, rec + 8), f4 = rd32(ram, rec + 4);
        if (rd32(ram, ai + 0x294) != 0 && (f8 & 0x00400000u) != 0)
            return false;
        if ((f8 & 0x00200000u) == 0 && (f4 & 0x00080000u) == 0) {
            if ((f8 & 0x00400000u) == 0)
                return false;
            if (s32(sdk::rand_lcg(ram) & 0xFFFu) >= s32(s16(rd16(ram, ai + 0x34E))))
                return false;
        }
        if ((f4 & 0x00020000u) != 0)
            return false;
        // The lbu gate only rejects when the byte is set, lh(self+0x40) is 0 and fp >= 0xD;
        // a zero byte lands on the a0 = 1 path and still reaches the flag test.
        if (rd8(ram, rec + 0x1D) != 0 && s16(rd16(ram, self + 0x40)) == 0 && fp >= 0xD)
            return false;
        if (ai_move_flag_test(ram, rec, rd32(ram, ai + 0x18), 0) == 0)
            return false;
        wr32(ram, ai + 0x14C + 4 * u32(n), sub);
        return ++n == 0x30;
    });
    wr32(ram, ai + 0x148, u32(n));
    return n;
}

s32 ai_collect_220(std::span<u8> ram, u32 ai, u32 self) {
    if (rd32(ram, ai + 0x214) != 0) {
        wr32(ram, ai + 0x214, 0);
        return 0;
    }
    wr32(ram, ai + 0x24C, 0);
    s32 n = 0;
    ai_move_list_walk(ram, ai, self, [&](u32 sub) {
        if (rd8(ram, sub + 0x10) != 1 || rd8(ram, sub + 0x11) != rd8(ram, sub + 0x12))
            return false;
        const u32 rec = moveset_record(ram, self, rd16(ram, sub + 8));
        if ((rd32(ram, rec + 0x28) & 0x00100000u) != 0 &&
            s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x380))))
            return false;
        wr32(ram, ai + 0x220 + 4 * u32(n), sub);
        if (rd8(ram, sub + 0x11) < 0x3Cu && rd32(ram, ai + 0x24C) < rd8(ram, sub + 0x11))
            wr32(ram, ai + 0x24C, rd8(ram, sub + 0x11));
        return ++n == 10;
    });
    wr32(ram, ai + 0x21C, u32(n));
    return n;
}

namespace {

// The gate classes of the original's 0x1C8FA8 switch (ai.md "Queue fill"). The original is a
// binary-search switch over the gate value; the classes say how the move is accepted.
enum class MoveGate { kAlways, kNever, kLtCC, kLt199, kAndA0, kAnd70, kAi3C4 };

MoveGate ai_move_gate(u16 v) {
    switch (v) {
    case 0xE8: case 0xE9: case 0xEA: case 0xCDC: case 0xCDD: case 0xCDE:
    case 0x18D2: case 0x18D3: case 0x18D4: case 0x24DD: case 0x24DE: case 0x24DF:
    case 0x2597: case 0x2599: case 0x259A: case 0x30EE: case 0x30EF: case 0x30F0:
    case 0x3CE1: case 0x3CE2: case 0x3CE3: case 0x48D8: case 0x48D9: case 0x48DA:
    case 0x54DD: case 0x54DE: case 0x54DF: case 0x60D0: case 0x60D1: case 0x60D2:
    case 0x6CE9: case 0x6CEA: case 0x6CEB: case 0x6CEC: case 0x6CED: case 0x6CEE:
    case 0x84D8: case 0x84D9: case 0x84DA: case 0x90E3: case 0x90E4: case 0x90E5:
    case 0x9D07: case 0x9D08: case 0x9D09: case 0xA8D7: case 0xA8D8: case 0xA8D9:
    case 0xB4DB: case 0xB4DC: case 0xB4DD: case 0xC0F1: case 0xC0F2: case 0xC0F3:
    case 0xCCD8: case 0xCCD9: case 0xCCDA: case 0xCD72: case 0xCD73: case 0xCD75:
        return MoveGate::kLtCC;
    case 0x126: case 0x138: case 0xD3A: case 0xD44: case 0x1923: case 0x193B:
    case 0x251A: case 0x252F: case 0x312F: case 0x3147: case 0x3D24: case 0x3D38:
    case 0x491E: case 0x492D: case 0x5531: case 0x559E: case 0x6119: case 0x6129:
    case 0x6D4F: case 0x6D6A: case 0x7916: case 0x7927: case 0x8524: case 0x8528:
    case 0x914F: case 0x9160: case 0x9D44: case 0x9D55: case 0xA914: case 0xA91F:
    case 0xB528: case 0xB531: case 0xC16A: case 0xC17A: case 0xCD2D: case 0xCD40:
        return MoveGate::kAi3C4;
    case 0x306: case 0xF8F: case 0x1C04: case 0x274C: case 0x385F: case 0x3F34:
    case 0x4B85: case 0x5801: case 0x6351: case 0x6F91: case 0x86E5: case 0x934C:
    case 0x9F80: case 0xAB02: case 0xB752: case 0xC34E: case 0xCEE1:
        return MoveGate::kLt199;
    case 0xF7: case 0xF8: case 0xF9: case 0x18A: case 0x9D0C: case 0x9D19:
    case 0x9D1A: case 0x9D28: case 0xA8F7:
        return MoveGate::kAndA0;
    case 0x310F:
        return MoveGate::kAnd70;
    case 0xFC: case 0x3D61: case 0x9D1B:
        return MoveGate::kNever;
    default:
        return MoveGate::kAlways;
    }
}

// Evaluate a gate class, drawing a rand exactly when the class says to.
bool gate_class_pass(std::span<u8> ram, u32 ai, MoveGate gate) {
    switch (gate) {
    case MoveGate::kNever:
        return false;
    case MoveGate::kLtCC:
        return (sdk::rand_lcg(ram) & 0xFFFu) < 0xCCu;
    case MoveGate::kLt199:
        return (sdk::rand_lcg(ram) & 0xFFFu) < 0x199u;
    case MoveGate::kAndA0:
        return (sdk::rand_lcg(ram) & 0xA0u) == 0;
    case MoveGate::kAnd70:
        return (sdk::rand_lcg(ram) & 0x70u) != 0;
    case MoveGate::kAi3C4:
        return rd32(ram, ai + 0x3C4) != 0 && (sdk::rand_lcg(ram) & 0xFFFu) < 0x400u;
    case MoveGate::kAlways:
        return true;
    }
    return true;
}

// Evaluate the gate class of the sub-entry's gate value
// `(lhu sub+8 + lh(self+0x40) * 0xC00 + 1) & 0xFFFF`, drawing as the class says. Shared by
// the two queue fills (0x1C8FA8 and 0x1C7130), whose switch trees are identical (verified by
// walking all four copies of 0x1C7130 against the 0x1C8FA8 table).
bool move_gate_pass(std::span<u8> ram, u32 ai, u32 self, u32 sub) {
    const u16 v =
        u16(rd16(ram, sub + 8) + s32(s16(rd16(ram, self + 0x40))) * 0xC00 + 1);
    return gate_class_pass(ram, ai, ai_move_gate(v));
}

// The gate tree of 0x1C56E0 (0x1C578C..0x1C5DE8) is the same table as the queue fills'
// (0x1C8FA8 / 0x1C7130): walking all 65536 values of the original's binary search against
// ai_move_gate found no difference, so ai_move_candidates_1c56e0 reuses move_gate_pass.

} // namespace

s32 ai_move_candidates_1c56e0(std::span<u8> ram, u32 ai, u32 self, u32 core, u32 out,
                              ReqEval eval) {
    wr32(ram, self + 0x58, rd32(ram, self + 0xB8));
    u32 entry = rd32(ram, rd32(ram, self + 0xC0) + 0xC);
    s32 count = 0;
    for (;;) {
        const u16 head = rd16(ram, entry);
        if (head == 0x8000)
            return count;
        u32 sub = entry;
        u32 n = 1;
        if (head == 0x8003) {
            n = rd8(ram, entry + 0x12);
            sub = rd32(ram, rd32(ram, self + 0x58) + 0x10C) +
                  u32(rd16(ram, entry + 8)) * 0x14;
        }
        for (u32 i = 0; s32(i) < s32(n); ++i) {
            if (move_gate_pass(ram, ai, self, sub) &&
                req_list_all(ram, sub, self, core, eval) != 0) {
                wr32(ram, out + 4 * u32(count), sub);
                if (++count == 6)
                    return count;
            }
            sub += 0x14;
        }
        entry += 0x14;
    }
}

s32 ai_candidate_pick_1c5e68(std::span<u8> ram, u32 ai, u32 self, u32 core, u32 buf,
                             ReqEval eval) {
    const s32 f4 = s32(rd32(ram, ai + 0xF4));
    if (f4 < 0)
        return s32(ai);
    if (!(f4 < s32(s16(rd16(ram, ai + 0x346))) - 1))
        return 0;
    if (!(s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x34C)))))
        return 0;
    const s32 count = ai_move_candidates_1c56e0(ram, ai, self, core, buf, eval);
    if (count <= 0) {
        wr32(ram, ai + 0x11C, 0xFFFFFFFFu);
        wr32(ram, ai + 0x120, 0);
        wr32(ram, ai + 0xF4, 0xFFFFFFFFu);
        return s32(ai);
    }
    wr32(ram, ai + 0xF4, u32(f4 + 1));
    const u32 context = rd32(ram, self + 0xC0);
    const u32 r = sdk::rand_lcg(ram);
    wr32(ram, ai + 0x100, context);
    const u32 g = rd32(ram, 0x3569D8);
    wr32(ram, 0x3569D8, u32(g * 5u + 3u));
    // mult writes LO both to HI/LO and to rd: prod = ((rand + g) & 0x7FFF) * count, 32-bit.
    const s32 prod = s32(u32((r + g) & 0x7FFFu) * u32(count));
    const s32 biased = prod >= 0 ? prod : prod + 0x7FFF;
    const u32 ptr = rd32(ram, buf + 4 * u32(biased >> 15));
    const s32 code = s32(rd8(ram, ptr + 0x10)) + 1;
    wr32(ram, ai + 0x11C, u32(code));
    wr32(ram, ai + 0x120, ptr);
    return code;
}

u16 ai_move_select_1c47e0(std::span<u8> ram, u32 ai, u32 self, u32 buf) {
    wr32(ram, self + 0x58, rd32(ram, self + 0xB8));
    u32 entry = rd32(ram, rd32(ram, self + 0xC0) + 0xC);
    s32 count = 0;
    bool full = false;
    while (!full && rd16(ram, entry) != 0x8000) {
        u32 sub = entry;
        u32 n = 1;
        if (rd16(ram, entry) == 0x8003) {
            n = rd8(ram, entry + 0x12);
            sub = rd32(ram, rd32(ram, self + 0x58) + 0x10C) + u32(rd16(ram, entry + 8)) * 0x14;
        }
        for (u32 i = 0; s32(i) < s32(n); ++i) {
            bool accept = false;
            const s32 frame = s32(s16(rd16(ram, self + 0x94)));
            if (s32(rd8(ram, sub + 0x10)) <= frame && frame <= s32(rd8(ram, sub + 0x11)) &&
                move_gate_pass(ram, ai, self, sub))
                accept = req_list_has(ram, sub, 0x5C) != 0 ||
                         req_list_has(ram, sub, 0x5A) != 0 ||
                         req_list_has(ram, sub, 0x5B) != 0 ||
                         req_list_has(ram, sub, 0x5D) != 0;
            if (accept) {
                wr32(ram, buf + 4 * u32(count), sub);
                if (++count == 16) {
                    full = true;
                    break;
                }
            }
            sub += 0x14;
        }
        entry += 0x14;
    }
    if (count <= 0)
        return 0;
    const u32 sel = rd32(ram, buf + 4 * u32(sdk::rand_pick(ram, count)));
    if (req_list_has(ram, sel, 0x5C) != 0)
        return 3;
    if (req_list_has(ram, sel, 0x5A) != 0)
        return 1;
    if (req_list_has(ram, sel, 0x5B) != 0)
        return 2;
    const u16 head = rd16(ram, sel);
    if (req_list_has(ram, sel, 0x5D) == 0)
        return head;
    if (head < 0x8005)
        return u16(rd16(ram, sel + 2) & 0xF);
    ai_install_direction(ram, ai,
                         rd32(ram, rd32(ram, self + 0x58) + 0x12C) + u32(head) * 8u - 0x40028u);
    return 0x8005;
}

s32 ai_move_request_1c5f68(std::span<u8> ram, u32 ai, u32 self, u32 core, u32 buf,
                           ReqEval eval) {
    if (s16(rd16(ram, self + 0x14C)) == 0 && ai_state_set_1c54b8(ram, core) == 0 &&
        ai_state_set_1c5538(ram, self) == 0) {
        wr32(ram, ai + 0x11C, 0xFFFFFFFFu);
        wr32(ram, ai + 0x120, 0);
        wr32(ram, ai + 0x100, 0);
        wr32(ram, ai + 0xF4, 0);
        return 0;
    }
    wr32(ram, ai + 0x54, 0x28);
    wr32(ram, ai + 0x48, 0);
    wr32(ram, ai + 0x44, 0);
    wr32(ram, ai + 0x64, 0xFFFFFFFFu);
    const bool changed = rd32(ram, self + 0xC0) != rd32(ram, ai + 0x100);
    if (s16(rd16(ram, self + 0x14C)) > 0) {
        if (changed)
            ai_candidate_pick_1c5e68(ram, ai, self, core, buf, eval);
        if (s32(s16(rd16(ram, self + 0x94))) == s32(rd32(ram, ai + 0x11C))) {
            const u32 ptr = rd32(ram, ai + 0x120);
            ai_fire_action(ram, ai, self, rd16(ram, ptr), rd16(ram, ptr + 2),
                           moveset_record_alt(ram, self, 0));
        } else {
            wr16(ram, ai + 6, 0);
        }
        return 1;
    }
    if (ai_state_set_1c54b8(ram, core) != 0) {
        if (ai_state_window_1c5588(ram, core) == 0) {
            wr16(ram, ai + 6, 0);
            return 1;
        }
        const u32 code = u32(ai_state_pick_1c55f0(ram, ai, core));
        if (code != 0)
            ai_fire_action(ram, ai, self, 0, code, 0);
        else
            wr16(ram, ai + 6, 0);
        return 1;
    }
    if (ai_state_set_1c5538(ram, self) != 0) {
        const s32 x = s32(s16(rd16(ram, ai + 0x34A))) + 0x28;
        s32 y = s32(s16(rd16(ram, ai + 0x34A))) + 0x1027;
        if (-1 < x)
            y = x;
        if (!(s32(sdk::rand_lcg(ram) & 0xFFFu) < x - ((y >> 12) << 12)))
            return 1;
        if ((rd32(ram, 0x35601C) & 1u) != 0)
            return 1;
        const s32 r = s32(sdk::rand_lcg(ram));
        s32 t = r + 3;
        if (-1 < r)
            t = r;
        const s32 m = r - ((t >> 2) << 2);
        u32 code;
        if (m == 1)
            code = 5;
        else if (m < 2) {
            if (m != 0)
                return 1;
            code = 1;
        } else if (m == 2)
            code = 2;
        else {
            if (m != 3)
                return 1;
            code = 6;
        }
        ai_fire_action(ram, ai, self, 0, code, 0);
        return 1;
    }
    if (!changed) {
        wr16(ram, ai + 6, 0);
        return 1;
    }
    wr32(ram, ai + 0xF4, rd32(ram, ai + 0xF4) - 1);
    const u32 context = rd32(ram, self + 0xC0);
    const u32 r = sdk::rand_lcg(ram);
    wr32(ram, ai + 0x100, context);
    if (!(s32(r & 0xFFFu) < s32(s16(rd16(ram, ai + 0x34A)))))
        return 1;
    const u32 code = ai_move_select_1c47e0(ram, ai, self, buf);
    if (code == 0x8005)
        return 1;
    if (code != 0)
        ai_fire_action(ram, ai, self, 0, code & 0xFFFFu, 0);
    else
        wr16(ram, ai + 6, 0);
    return 1;
}

s32 ai_queue_fill(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval) {
    s32 count = 0;
    u32 out = kAiQueue;
    ai_move_list_walk(ram, ai, self, [&](u32 sub) {
        const s32 frame = s16(rd16(ram, self + 0x94));
        if (frame < s32(rd8(ram, sub + 0x10)) || s32(rd8(ram, sub + 0x11)) < frame)
            return false;
        const u16 gate_v =
            u16(rd16(ram, sub + 8) + s32(s16(rd16(ram, self + 0x40))) * 0xC00 + 1);
        bool ok;
        switch (ai_move_gate(gate_v)) {
        case MoveGate::kNever:
            ok = false;
            break;
        case MoveGate::kLtCC:
            ok = (sdk::rand_lcg(ram) & 0xFFFu) < 0xCCu;
            break;
        case MoveGate::kLt199:
            ok = (sdk::rand_lcg(ram) & 0xFFFu) < 0x199u;
            break;
        case MoveGate::kAndA0:
            ok = (sdk::rand_lcg(ram) & 0xA0u) == 0;
            break;
        case MoveGate::kAnd70:
            ok = (sdk::rand_lcg(ram) & 0x70u) != 0;
            break;
        case MoveGate::kAi3C4:
            ok = rd32(ram, ai + 0x3C4) != 0 && (sdk::rand_lcg(ram) & 0xFFFu) < 0x400u;
            break;
        case MoveGate::kAlways:
            ok = true;
            break;
        }
        if (ok && req_list_all(ram, sub, self, core, eval) == 0)
            ok = false;
        if (!ok)
            return false;
        if (count >= 0xB4)
            return true; // the original aborts the whole walk at 180 accepted moves
        const u32 rec = moveset_record(ram, self, rd16(ram, sub + 8));
        wr32(ram, out + 4, rec); // lands even when the 0x800000 test below drops the entry
        if ((rd32(ram, rec + 4) & 0x00800000u) == 0) {
            wr16(ram, out, 0);
            wr32(ram, out + 8, sub);
            count++;
            out += 0xC;
        }
        return false;
    });
    return count;
}

s32 ai_queue_cancel(std::span<u8> ram, u32 ai, const std::function<s32(u32 entry)>& cb) {
    s32 fired = 0;
    u32 entry = kAiQueue;
    // The original re-reads AI+0xA4 after every round.
    for (s32 i = 0; i < s32(rd32(ram, ai + 0xA4)); i++) {
        if (s32(s16(rd16(ram, entry))) >= 0 && cb(entry) != 0) {
            const s32 old = s32(s16(rd16(ram, entry)));
            wr16(ram, entry, 0xFFFFu);
            if (old > 0)
                fired++;
        }
        entry += 0xC;
    }
    wr32(ram, ai + 0xA8, rd32(ram, ai + 0xA8) - u32(fired));
    return fired;
}

s32 ai_queue_fill_2(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval,
                    const std::function<s32(u32 entry, u32 ptr)>& cancel) {
    // Drawn once here: while nonzero, the first accepted sub-entry whose record equals
    // lw AI+0x88 is skipped once and the value clears.
    u32 skip = sdk::rand_lcg(ram) & 7u;
    wr32(ram, self + 0x58, rd32(ram, self + 0xB8));
    u32 out = kAiQueue;
    s32 count = 0;

    // Store one accepted sub-entry; true means the queue was already full (180) and the
    // walk aborts. The record lands at queue+4 even when the 0x00800000 test drops it
    // (the original's lui $v1,0x80 = 0x00800000, bit 23, not bit 31).
    auto accept = [&](u32 sub) -> bool {
        if (count >= 0xB4)
            return true;
        const u32 rec = moveset_record(ram, self, rd16(ram, sub + 8));
        wr32(ram, out + 4, rec);
        if ((rd32(ram, rec + 4) & 0x00800000u) != 0)
            return false;
        if (skip != 0 && rec == rd32(ram, ai + 0x88)) {
            skip = 0;
            return false;
        }
        wr16(ram, out, 0);
        count++;
        wr32(ram, out + 8, sub);
        out += 0xC;
        return false;
    };
    // Frame-window variant (first list): gate then requirement list, like ai_queue_fill.
    auto check_frame = [&](u32 sub) -> bool {
        const s32 frame = s16(rd16(ram, self + 0x94));
        if (frame < s32(rd8(ram, sub + 0x10)) || s32(rd8(ram, sub + 0x11)) < frame)
            return false;
        return move_gate_pass(ram, ai, self, sub) &&
               req_list_all(ram, sub, self, core, eval) != 0;
    };
    // Chained-list variant: lbu sub+0x10 < 2 replaces the frame window.
    auto check_flag = [&](u32 sub) -> bool {
        if (rd8(ram, sub + 0x10) >= 2)
            return false;
        return move_gate_pass(ram, ai, self, sub) &&
               req_list_all(ram, sub, self, core, eval) != 0;
    };

    // Walk one entry table; *term gets the 0x8000 terminator entry. True when the queue
    // filled up.
    auto walk = [&](u32 table, bool frame_window, u32* term) -> bool {
        u32 entry = table;
        while (rd16(ram, entry) != 0x8000) {
            if (rd16(ram, entry) == 0x8003) {
                const u32 base = rd32(ram, rd32(ram, self + 0x58) + 0x10C) +
                                 0x14 * rd16(ram, entry + 8);
                const u32 nsub = rd8(ram, entry + 0x12);
                for (u32 i = 0; i < nsub; i++) {
                    const u32 sub = base + 0x14 * i;
                    if ((frame_window ? check_frame(sub) : check_flag(sub)) && accept(sub))
                        return true;
                }
            } else if ((frame_window ? check_frame(entry) : check_flag(entry)) &&
                       accept(entry)) {
                return true;
            }
            entry += 0x14;
        }
        *term = entry;
        return false;
    };

    u32 term = 0;
    if (!walk(rd32(ram, rd32(ram, ai + 0x80) + 0xC), true, &term)) {
        // The terminator entry can chain a second list: its +8 move id maps to a record
        // whose own list is scanned when the frame lies in the terminator's +0x10..+0x11
        // window and the record is not lw self+0xC0.
        const s32 frame = s16(rd16(ram, self + 0x94));
        if (!(frame < s32(rd8(ram, term + 0x10)) || s32(rd8(ram, term + 0x11)) < frame)) {
            const u32 rec = moveset_record(ram, self, rd16(ram, term + 8));
            if (rec != rd32(ram, self + 0xC0)) {
                const u32 saved = rd32(ram, self + 0xB8);
                if ((rd16(ram, term + 8) & 0x8000u) != 0) {
                    wr32(ram, self + 0xB8, rd32(ram, self + 0x54));
                    wr32(ram, self + 0x58, rd32(ram, self + 0x54));
                } else {
                    wr32(ram, self + 0x58, saved);
                }
                u32 term2 = 0;
                walk(rd32(ram, rec + 0xC), false, &term2);
                wr32(ram, self + 0xB8, saved);
            }
        }
    }
    const u32 cancel_ptr = rd32(ram, ai + 0xB4);
    if (cancel_ptr != 0) {
        wr32(ram, ai + 0xA4, u32(count));
        count -= ai_queue_cancel(ram, ai, [&](u32 e) { return cancel(e, cancel_ptr); });
    }
    return count;
}

s32 ai_collect_and_fill(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval,
                        const std::function<s32(u32 entry, u32 ptr)>& cancel) {
    s32 ret = 0;
    wr32(ram, ai + 0xA8, 0);
    wr32(ram, ai + 0xA4, 0);
    if (rd32(ram, ai + 0x14) != 0) {
        wr32(ram, ai + 0x80, rd32(ram, self + 0xC0));
        wr32(ram, ai + 0x258, 0);
        wr32(ram, ai + 0x70, u32(s16(rd16(ram, self + 0x94))));
        wr32(ram, ai + 0x26C, 0);
        wr32(ram, ai + 0x268, 0);
        if (s32(rd32(ram, ai + 0x124)) > 0) {
            if (ai_collect_12c(ram, ai, self) > 0) {
                ret = 1;
                wr16(ram, ai + 6, rd16(ram, ai + 8) & 0xF000u);
            } else {
                wr32(ram, ai + 0x124, 0);
                wr32(ram, ai + 0x128, 0);
            }
        } else if (s32(rd32(ram, ai + 0x144)) > 0) {
            if (ai_collect_14c(ram, ai, self) > 0) {
                ret = 1;
                wr16(ram, ai + 6, rd16(ram, ai + 8) & 0xF000u);
            } else {
                wr32(ram, ai + 0x144, 0);
                wr32(ram, ai + 0x148, 0);
            }
        } else if (rd32(ram, ai + 0x78) == 0) {
            if (rd8(ram, rd32(ram, self + 0xC0) + 0x30) == 0) {
                wr32(ram, ai + 0xF8, 0);
                wr32(ram, ai + 0x21C, 0);
                wr32(ram, ai + 0x148, 0);
                wr32(ram, ai + 0x128, 0);
                wr32(ram, ai + 0x218, 0);
                wr32(ram, ai + 0x144, 0);
                wr32(ram, ai + 0x124, 0);
            } else if (ai_collect_220(ram, ai, self) > 0) {
                ret = 1;
                wr32(ram, ai + 0x218, rd32(ram, ai + 0x218) + 1);
                wr16(ram, ai + 6, rd16(ram, ai + 8) & 0xF000u);
            } else {
                wr32(ram, ai + 0x218, 0);
                wr32(ram, ai + 0x21C, 0);
            }
        }
    }
    // The original stores lh self+0x94 into AI+0x70 in the fill call's delay slot, before
    // the call runs; the fill's return lands in AI+0xA4 through the plain bnez's delay slot
    // (so always).
    wr32(ram, ai + 0x70, u32(s16(rd16(ram, self + 0x94))));
    const s32 filled = ai_queue_fill_2(ram, ai, self, core, eval, cancel);
    wr32(ram, ai + 0xA4, u32(filled));
    if (s32(rd32(ram, ai + 0x34)) < 0xDD)
        return ret;
    if (ai_queue_scan(ram, ai, [](u32, u32) { return 1; }) <= 0)
        return ret;
    // lw AI+0x430 in {3, 4} with lw AI+0x18 > 0 returns the leaf result; every other
    // combination runs ai_queue_pick and returns 1.
    if ((rd32(ram, ai + 0x430) - 3u) < 2u && s32(rd32(ram, ai + 0x18)) > 0)
        return ret;
    ai_queue_pick(ram, ai, self);
    return 1;
}

namespace {

// The self+0x17F block shared by the two paths of the original's 0x1CFEE0.
s32 button_arm_17f(std::span<u8> ram, u32 ai, u32 self) {
    if (rd8(ram, self + 0x17F) == 0) {
        if (rd32(ram, ai + 0x90) == 0)
            return 0;
        wr16(ram, ai + 0x6, u16(rd16(ram, ai + 0x8) & 0xF000u));
        return 1;
    }
    const u32 v = ai_self88_arm_2(ram, ai, self);
    if (v == 0)
        return 0;
    const u32 gate = (rd32(ram, ai + 0x320) & 0x01000000u) != 0 ? ai + 0x356 : ai + 0x3A4;
    if (s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, gate)))) {
        wr16(ram, ai + 0x6, u16(v));
        return 1;
    }
    return 0;
}

} // namespace

s32 ai_fill_and_pick(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval) {
    if (rd16(ram, ai + 0x320) != 0x7402 ||
        rd8(ram, rd32(ram, self + 0xC0) + 0x30) != 0 || ai_state_id_in_set(ram, self) != 0)
        return 0;
    wr32(ram, ai + 0x54, 0x28);
    wr32(ram, ai + 0x48, 0);
    wr32(ram, ai + 0x44, 0);
    wr32(ram, ai + 0x64, 0xFFFFFFFFu);
    wr32(ram, ai + 0xA8, 0);
    wr32(ram, ai + 0x80, rd32(ram, self + 0xC0)); // the original's call delay slot
    const s32 count = ai_queue_fill(ram, ai, self, core, eval);
    wr32(ram, ai + 0xA4, u32(count));
    if (count <= 0) {
        wr16(ram, ai + 0x6, 0);
        return 1;
    }
    if (s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x39E)))) {
        // The original's 0x1CAE88 callback: always 0, so this branch never fires in practice.
        if (ai_queue_scan(ram, ai, [](u32, u32) { return 0; }) > 0) {
            wr32(ram, ai + 0x8C, 0xFFFFFFFFu);
            wr32(ram, ai + 0xDC, 1);
            wr32(ram, ai + 0xD8, 1);
            ai_queue_pick(ram, ai, self);
            return 1;
        }
    }
    if (s32(sdk::rand_lcg(ram) & 0xFFFu) >= s32(s16(rd16(ram, ai + 0x39C)))) {
        wr16(ram, ai + 0x6, 0);
        return 1;
    }
    if (ai_queue_scan(ram, ai,
                      [&](u32 entry, u32) {
                          return s32(rd32(ram, rd32(ram, entry + 8) + 0xC) & 0x400u);
                      }) > 0) {
        ai_queue_pick(ram, ai, self);
        return 1;
    }
    wr16(ram, ai + 0x6, 0);
    return 1;
}

s32 ai_button_arm(std::span<u8> ram, u32 ai, u32 self, u32 core) {
    // The b != 0 path's bnel delay slot reloads v0 = AI+0x9C before the beqz at 0x1CFF34,
    // so every surviving path runs the AI+0x9C test.
    if (s32(rd32(ram, ai + 0x94)) < 0) {
        const u32 b = rd8(ram, rd32(ram, core + 0xC0) + 0x30);
        if (b != 0 && s32(b - 30) >= s32(s16(rd16(ram, core + 0x94))))
            return 0;
    }
    if (rd32(ram, ai + 0x9C) == 0)
        return button_arm_17f(ram, ai, self);
    if (rd32(ram, ai + 0x90) == 0) {
        const u32 v = ai_self88_arm(ram, ai, self);
        if (v == 0)
            return 0;
        wr16(ram, ai + 0x6, u16(v));
        return 1;
    }
    return button_arm_17f(ram, ai, self);
}

void ai_frame_tick(std::span<u8> ram, u32 ai, u32 self, u32 context) {
    const u32 w320 = rd32(ram, ai + 0x320);
    const u32 payload = rd32(ram, ai + 0x84);
    wr32(ram, ai + 0x4C, ((w320 & 0x205) == 1) ? 1u : 0u);
    if (payload != 0 && s32(rd32(ram, ai + 0x64)) < 0) {
        const u32 rearm = rd8(ram, payload + 0x1D);
        if (rearm != 0)
            wr32(ram, ai + 0x64, rearm);
    }
    if (s32(rd32(ram, ai + 0x64)) >= 0)
        wr32(ram, ai + 0x64, rd32(ram, ai + 0x64) - 1);
    for (const u32 off : {0x44u, 0x54u, 0x7Cu, 0x60u, 0x5Cu, 0x58u, 0xC4u, 0xC8u, 0x310u})
        if (s32(rd32(ram, ai + off)) >= 0)
            wr32(ram, ai + off, rd32(ram, ai + off) - 1);
    wr32(ram, ai + 0x2A8, rd32(ram, ai + 0x29C));
    if (rd32(ram, ai + 0x9C) != 0 && rd32(ram, ai + 0xA0) != rd32(ram, self + 0xC0)) {
        wr32(ram, ai + 0x9C, 0);
        wr32(ram, ai + 0xA0, 0);
    }
    const u32 a1 = w320 & 0xFFFF;
    if (rd32(ram, ai + 0x50) != 0) {
        wr32(ram, ai + 0x50, (a1 == 0x1052 || a1 == 0x3029) ? 1u : 0u);
        if (rd32(ram, ai + 0x50) == 0)
            wr32(ram, ai + 0xEC, 0);
    } else {
        // With AI+0x50 clear the original runs the same 0x1052/0x3029 compare (the beqz
        // lands on the second beq with v0 = 0x1052 from the first delay slot) and always
        // clears AI+0xEC. The lbu 0x254 probe belongs to the other path, with a1 = self.
        wr32(ram, ai + 0x50, (a1 == 0x1052 || a1 == 0x3029) ? 1u : 0u);
        wr32(ram, ai + 0xEC, 0);
    }
    if (rd8(ram, self + 0x254) != 0) {
        wr32(ram, ai + 0x54, 0x28);
        wr32(ram, ai + 0x64, 0xFFFFFFFFu);
        for (const u32 off : {0xF8u, 0x48u, 0x44u, 0x218u, 0x124u, 0x144u})
            wr32(ram, ai + off, 0);
    }
    if (rd8(ram, self + 0x259) != 0 && s32(rd32(ram, ai + 0x1C)) < 3)
        wr32(ram, ai + 0x7C, 0x1E);
    if (rd8(ram, context + 0x259) != 0 && s32(rd32(ram, ai + 0x18)) < 2 &&
        s32(sdk::rand_lcg(ram) & 0xFFF) < s32(s16(rd16(ram, ai + 0x35A))))
        wr32(ram, ai + 0x8C, rd32(ram, ai + 0x8C) - 3);
    if (s32(sdk::rand_lcg(ram) & 0xFFF) >= s32(s16(rd16(ram, ai + 0x380))) &&
        s32(rd32(ram, self + 0x6BC)) < s32(rd32(ram, ai + 0x38))) {
        wr32(ram, ai + 0x8C, rd32(ram, ai + 0x8C) - 3);
        const u32 c = rd32(ram, context + 0xC0);
        const u32 old0 = rd32(ram, ai + 0x27C);
        const u32 old4 = rd32(ram, ai + 0x280);
        wr32(ram, ai + 0x284, old4);
        wr32(ram, ai + 0x280, old0);
        wr32(ram, ai + 0x27C, c);
        wr32(ram, ai + 0x288, (c == old0 && c == old4) ? 1u : 0u);
    }
    wr32(ram, ai + 0x38, rd32(ram, self + 0x6BC));
    if (rd8(ram, self + 0x254) == 0)
        return;
    const u32 mode = rd32(ram, 0x2A8BF8);
    if (mode == 1 || mode == 0xA)
        return;
    wr32(ram, ai + 0x54, 0x28);
    wr32(ram, ai + 0x64, 0xFFFFFFFFu);
    wr32(ram, ai + 0x48, 0);
    wr32(ram, ai + 0x44, 0);
    const u32 t1 = u16(rd16(ram, ai + 0x356) + 0xA);
    const u32 t2 = u16(rd16(ram, ai + 0x35A) + 0xA);
    const s32 h358 = s16(rd16(ram, ai + 0x358));
    const s32 h35C = s16(rd16(ram, ai + 0x35C));
    wr16(ram, ai + 0x356, u16(t1));
    // The beqz at 0x1C3D8C skips `daddu a1, t1`, so a1 is t1 only when s16(t1) < lh
    // AI+0x358; the re-store at 0x1C3DAC rides the beqz at 0x1C3DA8 (plain branch: its
    // delay slot always runs) and overwrites AI+0x356 with that register either way. The
    // store at 0x1C3DBC rides the beqz at 0x1C3DB8 and writes t2, or lh AI+0x35C when the
    // `daddu v1, t2` at 0x1C3DB0 was skipped.
    const bool c1 = s16(t1) < h358;
    const bool c2 = s16(t2) < h35C;
    wr16(ram, ai + 0x356, c1 ? u16(t1) : u16(h358));
    wr16(ram, ai + 0x35A, c2 ? u16(t2) : u16(h35C));
    if (s32(rd32(ram, ai + 0x2B0)) <= 0)
        return;
    const u32 b1 = u16(rd16(ram, ai + 0x364) + 0x28);
    const u32 b2 = u16(rd16(ram, ai + 0x360) + 0x14);
    const s32 h366 = s16(rd16(ram, ai + 0x366));
    const s32 h362 = s16(rd16(ram, ai + 0x362));
    const bool c3 = s16(b1) < h366;
    const bool c4 = s16(b2) < h362;
    // Same shape: the beqz at 0x1C3DEC skips `daddu a0, a1` and the beqz at 0x1C3E08 skips
    // `daddu v1, a2`; the always-run delay-slot stores at 0x1C3E0C/0x1C3E14 then write those
    // stale halfwords over the bumps.
    wr16(ram, ai + 0x364, c3 ? u16(b1) : u16(h366));
    wr16(ram, ai + 0x360, c4 ? u16(b2) : u16(h362));
}

s32 ai_move_list_has_req(std::span<u8> ram, u32 self, u32 id) {
    wr32(ram, self + 0x58, rd32(ram, self + 0xB8));
    u32 entry = rd32(ram, rd32(ram, self + 0xC0) + 0xC);
    if (rd16(ram, entry) == 0x8000)
        return 0;
    for (;;) {
        u32 base;
        u32 count;
        if (rd16(ram, entry) == 0x8003) {
            base = rd32(ram, rd32(ram, self + 0x58) + 0x10C) + 0x14 * rd16(ram, entry + 8);
            count = rd8(ram, entry + 0x12);
        } else {
            base = entry;
            count = 1;
        }
        // count == 0 just skips this entry's probe and moves to the next one.
        for (u32 i = 0; i < count; i++)
            if (req_list_has(ram, base + 0x14 * i, u16(id)) != 0)
                return 1;
        entry += 0x14;
        if (rd16(ram, entry) == 0x8000)
            return 0;
    }
}

namespace {

// The original's 0x1CA2F8 queue-scan callback: the same routine as ai_entry_test_1ca2f8,
// reached through the scan's callback pointer, so it delegates to that verified port.
s32 decide_cb_2f8(std::span<u8> ram, u32 ai, u32 entry) {
    return ai_entry_test_1ca2f8(ram, ai, entry);
}

// The original's 0x1CA478 queue-scan callback.
s32 decide_cb_478(std::span<u8> ram, u32 entry) {
    const u32 w = rd32(ram, rd32(ram, entry + 4) + 8);
    return ((w & 0xFFFFu) == 0x10Fu || (w & 0x10000u) != 0) ? 1 : 0;
}

// The original's 0x1CA8F8 queue-scan callback: the same routine as ai_entry_test_1ca8f8,
// so it delegates to that verified port.
s32 decide_cb_8f8(std::span<u8> ram, u32 entry) { return ai_entry_test_1ca8f8(ram, entry); }

// The post-scan tail at 0x1D12F0 shared by the three scan cases.
s32 decide_post_scan(std::span<u8> ram, u32 ai, u32 self) {
    if (s32(rd32(ram, ai + 0xA8)) > 0) {
        if (ai_queue_pick(ram, ai, self) < 0)
            return 1;
        wr32(ram, ai + 0x310, 0x32);
        return 1;
    }
    if (s32(rd32(ram, ai + 0x318)) < 0xB4 || ((rd16(ram, ai + 4) >> 1) & 7) != 0) {
        wr16(ram, ai + 6, 0);
        return 1;
    }
    wr16(ram, ai + 6, 0x1000);
    return 1;
}

// The tail at 0x1D11BC..0x1D1344: the code in `code` picks a queue-scan callback (or a
// direct button word) through the mask table at 0x30C3B0 (1 << idx for idx 0..5) and the
// jump table at 0x30C3E0 indexed by mask - 1.
s32 decide_tail(std::span<u8> ram, u32 ai, u32 self, s32 code) {
    if (code == 0x80) {
        wr16(ram, ai + 6, 0);
        return 0;
    }
    if ((u32(code) & 0x3Fu) == 0) {
        wr16(ram, ai + 6, 0);
        return 1;
    }
    for (;;) {
        const u32 mask = rd32(ram, 0x30C3B0 + 8 * u32(sdk::rand_pick(ram, 6)));
        if ((u32(code) & mask) == 0)
            continue;
        switch (mask - 1) {
        case 0x00:
            wr16(ram, ai + 6, 0x1000);
            return 1;
        case 0x01: {
            const bool low = (rd16(ram, ai + 4) & 7) != 0;
            const s32 a = s32(s16(rd16(ram, ai + 0x41C))), b = s32(s16(rd16(ram, ai + 0x41E)));
            if (s32(s16(rd16(ram, ai + 0x418))) != 0 && a != b)
                wr16(ram, ai + 6, u16(b < a ? 0x80 : 0x4080));
            else
                wr16(ram, ai + 6, u16(low ? 0x80 : 0x4080));
            return 1;
        }
        case 0x03:
            wr16(ram, ai + 6, 0x8000);
            return 1;
        case 0x07:
            ai_queue_scan(ram, ai,
                          [&](u32 entry, u32) { return decide_cb_2f8(ram, ai, entry); });
            break;
        case 0x0F:
            ai_queue_scan(ram, ai, [&](u32 entry, u32) { return decide_cb_478(ram, entry); });
            break;
        case 0x1F:
            ai_queue_scan(ram, ai, [&](u32 entry, u32) { return decide_cb_8f8(ram, entry); });
            break;
        default:
            break; // the table maps every other mask straight to the post-scan tail
        }
        return decide_post_scan(ram, ai, self);
    }
}

} // namespace

s32 ai_frame_decide(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval) {
    if (rd8(ram, self + 0x261) != 0 || (rd32(ram, ai + 0x320) & 0x404u) == 0 ||
        ai_state_id_in_set(ram, self) != 0) {
        // Every gate exit reaches the b at 0x1D0E20, whose delay slot (0x1D0E24) always runs.
        wr32(ram, ai + 0x318, 0);
        wr32(ram, ai + 0x40, 0);
        return 0;
    }
    if (s32(rd32(ram, ai + 0x310)) < 0)
        wr32(ram, ai + 0x314, 0);
    else
        wr32(ram, ai + 0x314, rd32(ram, ai + 0x314) + 1);

    if (ai_move_list_has_req(ram, self, 0x51) != 0) {
        wr32(ram, ai + 0x40, 1);
        const s32 v = s32(rd32(ram, ai + 0x98)) - 1;
        wr32(ram, ai + 0x98, u32(v)); // the bgez's delay slot: the store always runs
        if (v >= 0) {
            wr16(ram, ai + 6, 0);
            return 1;
        }
        const u32 r = sdk::rand_lcg(ram) & 3u;
        wr16(ram, ai + 6, 0x10);
        wr32(ram, ai + 0x98, u32(s32(s16(rd16(ram, ai + 0x334 + 2 * r)))));
        return 1;
    }

    wr32(ram, ai + 0xA8, 0);
    wr32(ram, ai + 0x80, rd32(ram, self + 0xC0)); // the fill call's delay slot
    const s32 count = ai_queue_fill(ram, ai, self, core, eval);
    wr32(ram, ai + 0xA4, u32(count)); // the bgtz's delay slot: stored on every count
    if (count <= 0) {
        wr16(ram, ai + 6, 0);
        return 1;
    }
    const s32 c318 = s32(rd32(ram, ai + 0x318)) + 1;
    wr32(ram, ai + 0x40, 1);
    wr32(ram, ai + 0x54, 0x28);
    wr32(ram, ai + 0x64, 0xFFFFFFFFu);
    wr32(ram, ai + 0xC4, 0x10);
    wr32(ram, ai + 0x48, 0);
    wr32(ram, ai + 0x44, 0);
    wr32(ram, ai + 0x318, u32(c318)); // the bnez's delay slot: stored even when saturating
    if (c318 >= 0xB4)
        return decide_tail(ram, ai, self, 0x3F);

    // The gate ladder at 0x1D0F0C. First block: with lw AI+0x32C & 0x200000 set and
    // lbu ctx+0x30 clear the original jumps straight to the core+0x94 test, skipping the
    // 0x607 and AI+0x328 tests; passing the core+0x94 test (lh core+0x94 < lbu ctx+0x31)
    // writes AI+6 = 0 and returns 1.
    const u32 ctx = rd32(ram, core + 0xC0);
    const bool low94 = s32(s16(rd16(ram, core + 0x94))) < s32(rd8(ram, ctx + 0x31));
    const bool second = ((rd32(ram, ai + 0x32C) & 0x200000u) != 0 && rd8(ram, ctx + 0x30) == 0)
                            ? !low94
                            : (rd32(ram, ai + 0x330) != 0x607 ||
                               (rd32(ram, ai + 0x328) & 0x10000u) != 0 || !low94);
    if (!second) {
        wr16(ram, ai + 6, 0);
        return 1;
    }
    // Second block: lw AI+0x32C & 0x100000 leaves the code at its initial 0x80.
    if (rd32(ram, ai + 0x32C) & 0x100000u)
        return decide_tail(ram, ai, self, 0x80);

    if (rd8(ram, ctx + 0x30) == 0) {
        // 0x1D10E0.
        if (s32(rd32(ram, ai + 0x18)) >= 3) {
            wr32(ram, ai + 0x40, 0);
            const u32 r = sdk::rand_lcg(ram) & 0xFFFu;
            return decide_tail(ram, ai, self, r > 0x198 ? 3 : 7);
        }
        if ((rd16(ram, ai + 4) & 1) != rd32(ram, ai))
            return decide_tail(ram, ai, self, 0);
        wr32(ram, ai + 0x40, 0); // the bgez's delay slot: stored on both paths
        if (s32(rd32(ram, ai + 0x8C)) >= 0) {
            const u32 r = sdk::rand_lcg(ram) & 0xFFFu;
            return decide_tail(ram, ai, self, r > 0x198 ? 3 : 7);
        }
        if ((sdk::rand_lcg(ram) & 0x3Fu) != 0) {
            const u32 r = sdk::rand_lcg(ram) & 0xFFFu;
            return decide_tail(ram, ai, self, r > 0x198 ? 3 : 7);
        }
        if (s32(rd32(ram, ai + 0x18)) < 2)
            return decide_tail(ram, ai, self, 0x38);
        const u32 r = sdk::rand_lcg(ram) & 0xFFFu;
        return decide_tail(ram, ai, self, r > 0x198 ? 3 : 7);
    }

    const bool hi94 = s32(rd8(ram, ctx + 0x31)) < s32(s16(rd16(ram, core + 0x94)));
    if (s32(rd32(ram, ai + 0x298)) < 0xC && !hi94) {
        // 0x1D0FF4: lw AI+0x330 == 0x10F or lw AI+0x328 & 0x10000 goes to 0x1D1010.
        if (rd32(ram, ai + 0x330) != 0x10F && (rd32(ram, ai + 0x328) & 0x10000u) == 0) {
            const s32 x = s32(rd32(ram, ai + 0x1C));
            if (x >= 3) {
                wr32(ram, ai + 0x40, 0);
                return decide_tail(ram, ai, self, 1);
            }
            if (x < 2 || s32(rd32(ram, ai + 0x2C)) < 0xB) {
                const u32 r = sdk::rand_lcg(ram) & 0xFu;
                wr32(ram, ai + 0x40, 0);
                return decide_tail(ram, ai, self, r == 0 ? 0 : 3);
            }
            wr32(ram, ai + 0x40, 0);
            return decide_tail(ram, ai, self, 1);
        }
        // 0x1D1010.
        if ((rd16(ram, ai + 4) & 1) != rd32(ram, ai))
            return decide_tail(ram, ai, self, 0);
        wr32(ram, ai + 0x40, 0); // the jal's delay slot
        if ((sdk::rand_lcg(ram) & 2u) != 0 && s32(rd32(ram, ai + 0x18)) < 2)
            return decide_tail(ram, ai, self, 0x38);
        if (rd8(ram, ctx + 0x1D) == 0 && s32(s16(rd16(ram, self + 0x82))) < 0x4001 &&
            (rd32(ram, ai + 0x32C) & 0x200000u) == 0)
            return decide_tail(ram, ai, self, 4);
        return decide_tail(ram, ai, self, (sdk::rand_lcg(ram) & 0x3Fu) != 0 ? 2 : 4);
    }

    // 0x1D0FD4 (lw AI+0x298 >= 0xC) and the both-true fall-through share this tail.
    if (s32(rd32(ram, ai + 0x18)) >= 2)
        return decide_tail(ram, ai, self, 0);
    wr32(ram, ai + 0x40, 0);
    return decide_tail(ram, ai, self, (rd32(ram, ai + 0x32C) & 2u) != 0 ? 0x38 : 0x28);
}

s32 ai_behavior_1d0028(std::span<u8> ram, u32 ai, u32 self, u32 core) {
    if (rd32(ram, ai + 0x74) != 0)
        return 0;
    const u32 ctx = rd32(ram, core + 0xC0);
    // The head (0x1D0040-0x1D00F0) either returns or falls into the shared tail at
    // 0x1D00F4; the tail reloads lh(self+0x82), so no carried value matters.
    if (rd8(ram, ctx + 0x1D) != 0 && s32(rd32(ram, ai + 0x1C)) < 2) {
        if (s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x382)))) {
            if (s32(s16(rd16(ram, self + 0x82))) < 0x4000) {
                // The beqz at 0x1D00A0 is plain: its delay slot v1 = 0x6000 runs either way.
                if (s32(rd32(ram, ai + 0x2C)) < -10) {
                    wr16(ram, ai + 6, 0x6000);
                    return 1;
                }
            }
            const s32 d =
                s32(u32(rd8(ram, ctx + 0x1E)) - u32(s32(s16(rd16(ram, core + 0x94)))));
            if (d >= 0x15 && s32(s16(rd16(ram, self + 0x82))) >= 0x4001) {
                wr16(ram, ai + 6, 0x2000);
                return 1;
            }
        }
    }

    // The shared tail at 0x1D00FC. The 0x1001 chain also runs when lh(self+0x82) < 0x6001.
    if (s32(s16(rd16(ram, self + 0x82))) >= 0x6001 && s32(rd32(ram, ai + 0x1C)) < 2) {
        if (rd8(ram, core + 0x261) != 0) {
            wr16(ram, ai + 6, 0); // the b's delay slot at 0x1D0128 (beql not taken)
            return 1;
        }
        if (rd32(ram, ai + 0x294) != 0) {
            wr16(ram, ai + 6,
                 ((rd16(ram, ai + 4) & 1) == rd32(ram, ai)) ? u16(0x4040) : u16(0x4020));
            return 1;
        }
        if (!(s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x380))))) {
            wr32(ram, ai + 0x8C, 0xFFFFFFFEu);
            return 0;
        }
        if (s32(s16(rd16(ram, self + 0x40))) != 7) {
            wr16(ram, ai + 6, 0x2000);
            return 1;
        }
        wr16(ram, ai + 6,
             s32(s16(rd16(ram, self + 0x82))) < 0x4000 ? u16(0x2000) : u16(0x8000));
        return 1;
    }

    // The 0x1001 chain at 0x1D01C8.
    if (s32(s16(rd16(ram, self + 0x82))) < 0x1001)
        return 0;
    if (!(s32(sdk::rand_lcg(ram)) < s32(s16(rd16(ram, self + 0x82)))))
        return 0;
    if (s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x380))))
        return 0;
    ai_set_timer_44(ram, ai, 8);
    if (s32(s16(rd16(ram, self + 0x40))) == 7) {
        wr16(ram, ai + 6,
             s32(s16(rd16(ram, self + 0x82))) < 0x4000 ? u16(0x2000) : u16(0x8000));
        return 1;
    }
    if (rd32(ram, ai + 0x29C) != 0 && (sdk::rand_lcg(ram) & 7u) == 0) {
        wr16(ram, ai + 6, u16(ai_self88_arm(ram, ai, self)));
        return 1;
    }
    if (s32(rd32(ram, ai + 0x1C)) >= 3) {
        wr16(ram, ai + 6, 0x2000);
        return 1;
    }
    wr16(ram, ai + 6, (sdk::rand_lcg(ram) & 1u) ? u16(0x8000) : u16(0x2000));
    return 1;
}

s32 ai_behavior_1d35c0(std::span<u8> ram, u32 ai) {
    if (s32(rd32(ram, ai + 0xC4)) >= 0)
        return 0;
    if (rd32(ram, ai + 0xAC) == 0)
        return 0;
    // The draw at 0x1D35E8 feeds the rand & 0xFFF < lh AI+0x374 gate; the comparison only
    // selects among arms of the mapping below the constant -1 leaf, all of which return 0.
    sdk::rand_lcg(ram);
    return 0;
}

s32 ai_behavior_1d2cc8(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval) {
    if (s32(rd32(ram, ai + 0x258)) < 1)
        return 0;
    const u32 entry = rd32(ram, ai + 0x25C);
    const s32 frame = s16(rd16(ram, self + 0x94));
    if (frame < s32(rd8(ram, entry + 0x10)) || s32(rd8(ram, entry + 0x11)) < frame) {
        wr32(ram, ai + 0x258, 0);
        return 0;
    }
    // The switch tree over (lhu entry+8 + lh self+0x40 * 0xC00 + 1) & 0xFFFF is the same
    // gate table as the queue fills (walked value-by-value against ai_move_gate), so the
    // shared helper applies; then the entry's requirement list gates the same way.
    if (move_gate_pass(ram, ai, self, entry) && req_list_all(ram, entry, self, core, eval)) {
        if (s32(s16(rd16(ram, self + 0x82))) >= 0x2000) {
            wr32(ram, ai + 0x258, 0);
            return 0;
        }
        const u32 rec = moveset_record(ram, self, rd16(ram, rd32(ram, ai + 0x25C) + 8));
        const u32 sub = rd8(ram, rec + 0x30);
        if (sub == 0 || s32(sub) <= s32(rd32(ram, ai + 0x298))) {
            if (frame < s32(rd32(ram, ai + 0x264)))
                return 1; // fires nothing, keeps AI+0x258
            const u32 e = rd32(ram, ai + 0x25C);
            ai_fire_action(ram, ai, self, rd16(ram, e), rd16(ram, e + 2), rd32(ram, ai + 0x260));
            ai_action_notify(ram, ai, rd32(ram, ai + 0x260));
            wr32(ram, ai + 0x258, 0);
            return 1;
        }
    }
    wr32(ram, ai + 0x258, 0);
    return 0;
}

bool ai_state_set_1c54b8(std::span<u8> ram, u32 core) {
    const u32 x = rd16(ram, rd32(ram, core + 0xC0) + 0x14);
    if (x <= 0xCF53)
        return x >= 0xCF41 || x == 0xCF3F;
    if (x == 0xCF75)
        return true;
    if (x < 0xCF75 || x > 0xCF89)
        return false;
    return x >= 0xCF77;
}

bool ai_state_set_1c5538(std::span<u8> ram, u32 self) {
    const u32 i = rd16(ram, rd32(ram, self + 0xC0) + 0x14) - 0xCF3Fu;
    if (i >= 0x47u)
        return false;
    return i == 0 || i == 6 || i == 11 || i == 16 || i == 54 || i == 60 || i == 65 || i == 70;
}

bool ai_state_window_1c5588(std::span<u8> ram, u32 core) {
    if (rd16(ram, core + 0x94) - 8u >= 9u)
        return false;
    const u32 i = rd16(ram, rd32(ram, core + 0xC0) + 0x14) - 0xCF41u;
    if (i >= 0x49u)
        return false;
    // The ROM table's 1-entries: four blocks of four at 0 and at 0x36, gaps every fifth.
    return (i <= 3 || (i >= 5 && i <= 8) || (i >= 10 && i <= 13) || (i >= 15 && i <= 18)) ||
           (i >= 0x36 && i <= 0x39) || (i >= 0x3B && i <= 0x3E) || (i >= 0x40 && i <= 0x43) ||
           (i >= 0x45 && i <= 0x48);
}

s32 ai_state_pick_1c55f0(std::span<u8> ram, u32 ai, u32 core) {
    const s32 half = s32(s16(rd16(ram, ai + 0x34A))) / 2; // the +sign/>>1 sequence truncates
    if (s32(sdk::rand_lcg(ram) & 0xFFFu) < half) {
        const u32 i = rd16(ram, rd32(ram, core + 0xC0) + 0x14) - 0xCF41u;
        switch (i) {
        case 0x00: case 0x02: case 0x05: case 0x07: case 0x0A: case 0x0C: case 0x0F: case 0x10:
        case 0x36: case 0x38: case 0x3B: case 0x3D: case 0x40: case 0x42: case 0x45: case 0x46:
            return (sdk::rand_lcg(ram) & 0xFFFu) < 0x400u ? 10 : 2;
        case 0x01: case 0x03: case 0x06: case 0x08: case 0x0B: case 0x0D: case 0x11: case 0x12:
        case 0x37: case 0x39: case 0x3C: case 0x3E: case 0x41: case 0x43: case 0x47: case 0x48:
            return (sdk::rand_lcg(ram) & 0xFFFu) < 0x400u ? 5 : 1;
        default:
            return 0;
        }
    }
    if ((sdk::rand_lcg(ram) & 0xFFFu) >= 0x28u)
        return 0;
    return (rd32(ram, 0x35601C) & 1u) ? 2 : 1;
}

s32 ai_state_set_1c53c8(std::span<u8> ram, u32 core) {
    const u16 x = rd16(ram, rd32(ram, core + 0xC0) + 0x14);
    return x == 0xB4 || x == 0xB7;
}

s32 ai_state_set_1c5470(std::span<u8> ram, u32 core) {
    const u16 x = rd16(ram, rd32(ram, core + 0xC0) + 0x14);
    return x == 0xA95F || x == 0xA95B || x == 0xA95E || x == 0x9DD6 || x == 0x9DD4;
}

s32 ai_mode_gate_1d0da0(std::span<u8> ram, u32 ai) {
    const u16 mode = rd16(ram, ai + 0x328);
    if (mode != 0 && mode != 0x607)
        return 1;
    return s32(rd32(ram, ai + 0x2A0)) > 0 ? 1 : 0;
}

s32 ai_context_count_1d3528(std::span<u8> ram, u32 ai, u32 core) {
    if (demo_active(ram))
        return 0;
    const u32 mode = rd32(ram, 0x2A8BF8);
    if (mode == 7 || mode == 8)
        return 0;
    const u32 context = rd32(ram, core + 0xC0);
    if (rd8(ram, context + 0x30) == 0)
        return 0;
    s32 count = 0;
    for (s32 i = 0; i < 0x14; i++)
        if (rd32(ram, ai + 0x2C0 + 4 * u32(i)) == context)
            count++;
    return count;
}

s32 ai_direction_pick_1d2ae0(std::span<u8> ram, u32 ai, u32 self, u32 core, s32 param) {
    if (param == -1) {
        const s32 self_dist = s32(rd32(ram, self + 0xDA8));
        const s32 core_dist = s32(rd32(ram, core + 0xDA8));
        const u32 dist16 = rd16(ram, core + 0x80);
        if (rd32(ram, ai + 0x40C) != 0 || rd32(ram, ai + 0x410) != 0) {
            param = s32(s16(rd16(ram, ai + 0x41C))) < s32(s16(rd16(ram, ai + 0x41E))) ? 0 : 1;
        } else if (u32(dist16 - 0x101u) >= 0x7EFFu) {
            if (u32((dist16 + 0x7FFFu) & 0xFFFFu) < 0x7EFEu)
                param = 1;
            else
                param = s32((sdk::rand_lcg(ram) >> 4) & 1u);
        } else {
            param = 0;
        }
        if (core_dist < self_dist)
            param = 1 - param;
    }
    ai_install_direction(ram, ai, u32(param) * 8u + 0x30C520u);
    wr32(ram, ai + 0x64, 0xFFFFFFFFu);
    wr32(ram, ai + 0x54, 0x28);
    wr32(ram, ai + 0x48, 0);
    wr32(ram, ai + 0x44, 0);
    return -1; // the original leaves v0 = -1 from the AI+0x64 store
}

s32 ai_entry_test_1cac98(std::span<u8> ram, u32 entry) {
    if (rd16(ram, rd32(ram, entry + 8)) == 0x8002)
        return 0;
    return (rd32(ram, rd32(ram, entry + 4) + 4) & 0xFFFFu) == 0x1052 ? 1 : 0;
}

s32 ai_entry_test_1cacc8(std::span<u8> ram, u32 entry) {
    const u32 sub = rd32(ram, entry + 4);
    return (rd32(ram, sub + 4) & 1u) == 1u && rd8(ram, sub + 0x30) == 0 ? 1 : 0;
}

s32 ai_entry_test_1cad48(std::span<u8> ram, u32 entry) {
    return rd16(ram, rd32(ram, entry + 8)) == 0x8002 ? 1 : 0;
}

s32 ai_queue_behaviour_1cafc0(std::span<u8> ram, u32 ai, u32 self, u32 core) {
    if (sdk::fptoui_sat(rd32(ram, 0x357858)) > 0xB86u)
        return 0;
    const auto scan_cacc8 = [&](u32 e, u32) { return ai_entry_test_1cacc8(ram, e); };
    const auto scan_cac98 = [&](u32 e, u32) { return ai_entry_test_1cac98(ram, e); };
    const auto scan_cad48 = [&](u32 e, u32) { return ai_entry_test_1cad48(ram, e); };
    // The shared tail: the count stands unless lw AI+0x2C <= -71, where a low lw AI+0x1C
    // replaces it with a fresh test_1cad48 scan.
    const auto tail = [&](s32 n) {
        if (s32(rd32(ram, ai + 0x2C)) >= -70)
            return n;
        return s32(rd32(ram, ai + 0x1C)) < 3 ? ai_queue_scan(ram, ai, scan_cad48) : n;
    };
    // The guard staging shared by states 0x31F and 0x10F.
    const auto stage_guard = [&] {
        wr32(ram, ai + 0x268, 1);
        const u32 context = rd32(ram, core + 0xC0);
        const s32 d = s32(rd8(ram, context + 0x30)) - s32(s16(rd16(ram, core + 0x94)));
        if (d > 4)
            wr32(ram, ai + 0x26C, u32(sdk::rand_pick(ram, d - 4) + 4));
        else if (d > 0)
            wr32(ram, ai + 0x26C, u32(sdk::rand_pick(ram, 4)));
        else
            wr32(ram, ai + 0x26C, 0);
    };
    if (rd32(ram, ai + 0x2AC) != 0) {
        s32 n = 0;
        if (rd32(ram, ai + 0x330) != 0x217 && rd32(ram, ai + 0x3C4) != 0)
            n = ai_queue_scan(ram, ai, scan_cacc8);
        if (s32(rd32(ram, ai + 0x1C)) < 3)
            return n;
        return n + ai_queue_scan(ram, ai, scan_cad48);
    }
    if (rd32(ram, ai + 0x29C) == 0)
        return tail(0);
    const u32 state = rd32(ram, ai + 0x330);
    if (state == 0x31F) {
        if (sdk::rand_pick(ram, 0x3FFF) == 0) {
            stage_guard();
            return -1;
        }
        return tail(ai_queue_scan(ram, ai, scan_cac98));
    }
    if (state < 0x320) {
        if (state == 0x10F) {
            if (s32(rd32(ram, ai + 0x1C)) >= 3)
                return tail(ai_queue_scan(ram, ai, scan_cad48));
            stage_guard();
            if (!demo_active(ram))
                return -1;
            if (ai_state_set_1c5470(ram, core) == 0)
                return -1;
            if ((sdk::rand_lcg(ram) & 7u) == 0)
                wr32(ram, ai + 0x26C, 0);
            return -1;
        }
        if (state == 0x217)
            return tail(ai_queue_scan(ram, ai, scan_cac98));
        return tail(0);
    }
    if (state == 0x412) {
        const u16 c8 = rd16(ram, self + 0xC8);
        if (c8 == 0x2821 || c8 == 0x3029)
            return tail(ai_queue_scan(ram, ai, scan_cacc8));
        s32 n = ai_queue_scan(ram, ai, scan_cac98);
        s32 v;
        bool via_3c4;
        if ((sdk::rand_lcg(ram) & 0xFFFu) % 50u == 0) {
            v = s32(rd32(ram, ai + 0x3C4));
            via_3c4 = true;
        } else {
            const s32 c = ai_context_count_1d3528(ram, ai, core);
            const s32 r = s32(sdk::rand_lcg(ram));
            if (r % 2 + 5 - s32(rd32(ram, ai + 0x3C4)) < c) {
                v = s32(rd32(ram, ai + 0x3C4));
                via_3c4 = true;
            } else {
                v = s32(rd32(ram, ai + 0x1C));
                via_3c4 = false;
            }
        }
        if (via_3c4) {
            if (v != 0)
                n += ai_queue_scan(ram, ai, scan_cacc8);
            v = s32(rd32(ram, ai + 0x1C));
        }
        if (v >= 3)
            n += ai_queue_scan(ram, ai, scan_cad48);
        return tail(n);
    }
    if (state == 0x706) {
        s32 n = ai_queue_scan(ram, ai, scan_cacc8);
        if (s32(rd32(ram, ai + 0x1C)) >= 3)
            n += ai_queue_scan(ram, ai, scan_cad48);
        return tail(n);
    }
    return tail(0);
}

s32 ai_flag_hit_1c9f58(std::span<u8> ram, u32 sub, u32 idx, u32 sel) {
    u32 mask = rd32(ram, sub + 8) & 0xFFFF0000u;
    if ((mask & 0x1C0000u) == 0)
        mask |= 0xC0000u;
    return (mask & rd32(ram, 0x2B4F00u + 4u * idx + 0x18u * sel)) != 0 ? 1 : 0;
}

u32 ai_req_chain_first_1a43a0(std::span<u8> ram, u32 self, u32 core, u32 sub, ReqEval eval) {
    u32 node = rd32(ram, sub + 0x18);
    for (;;) {
        const u32 reqs = rd32(ram, node);
        bool ok = true;
        for (u32 req = reqs; rd16(ram, req) != 0x107; req += 4)
            if (ok)
                ok = eval(ram, req, self, core);
        if (ok)
            return node;
        node += 0xC;
    }
}

s32 ai_entry_test_1caaa8(std::span<u8> ram, u32 ai, u32 self, u32 core, u32 entry,
                         ReqEval eval) {
    const u32 sub = rd32(ram, entry + 4);
    if ((rd32(ram, sub + 8) & 0x400000u) != 0)
        return 0;
    const u32 node = ai_req_chain_first_1a43a0(ram, self, core, sub, eval);
    if (s32(s16(rd16(ram, node + 4))) <= 0)
        return 0;
    const u32 flags = rd32(ram, sub + 4);
    if ((flags & 0x00800000u) != 0)
        return 0;
    const u32 byte30 = rd8(ram, sub + 0x30);
    if (byte30 == 0)
        return 0;
    if (rd8(ram, sub + 0x1D) != 0 && (flags & 0x8000000u) == 0)
        return 0;
    if (!(s32(byte30) < s32(rd32(ram, ai + 0x298))))
        return 0;
    if ((flags & 0x20000u) != 0)
        return 0;
    return ai_flag_hit_1c9f58(ram, sub, rd32(ram, ai + 0x18), 0);
}

s32 ai_queue_scan_1d1ee8(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval) {
    return ai_queue_scan(ram, ai, [&](u32 e, u32) {
        return ai_entry_test_1caaa8(ram, ai, self, core, e, eval);
    });
}

s32 ai_self_scripted_1b3f80(std::span<u8> ram, u32 self) {
    // The original's callees 0x197A28 / 0x1BB590 are plain global getters.
    if (rd32(ram, 0x357D44) == 0x13)
        return 1;
    if (rd32(ram, 0x357830) == 0x15)
        return 1;
    if (rd32(ram, 0x3577F8) == self)
        return 1;
    // The block is lw 0x2A9420 when its byte 0x19D is 0, else lw 0x2A9424.
    const u32 g = rd32(ram, 0x2A9420);
    const u32 blk = rd8(ram, g + 0x19Du) != 0 ? rd32(ram, 0x2A9424) : g;
    return rd32(ram, blk + 0x68u) == self ? 1 : 0;
}

s32 ai_context_gate_1c5088(std::span<u8> ram) {
    // The original reads self from the global 0x35617C, it takes no argument.
    const u32 self = rd32(ram, 0x35617C);
    const u32 x = rd16(ram, rd32(ram, self + 0xC0) + 0x14);
    if (x > 0xAA9Fu)
        return 0;
    return x > 0xAA9Cu ? 1 : 0;
}

static s32 ai_tail_1d1f08(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval);
static s32 ai_rand_1d1f08(std::span<u8> ram, u32 ai, u32 self, u32 core);

s32 ai_behavior_1d1f08(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval) {
    if (demo_active(ram)) {
        if (s32(s16(rd16(ram, ai + 0x428))) >= 0x1C71 && rd32(ram, ai + 0x42C) == 0)
            return 0;
        if (s16(rd16(ram, core + 0x14C)) != 0)
            return 0;
    }
    if (rd16(ram, self + 0x2E4) < 0x5Au && ai_self_scripted_1b3f80(ram, self) == 0)
        return 0;
    // 0x1C53C8 runs unless AI+0x29C != 0 with AI+0x2B0 >= 0 and lw AI+0x1C < 4.
    if ((rd32(ram, ai + 0x29C) == 0 || s32(rd32(ram, ai + 0x2B0)) < 0 ||
         s32(rd32(ram, ai + 0x1C)) >= 4) &&
        ai_state_set_1c53c8(ram, core) == 0)
        return 0;
    if (demo_active(ram) && ai_state_set_1c5470(ram, core) != 0)
        return 0;
    if (rd32(ram, ai + 0xDC) == 0 &&
        !(s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x360)))))
        return ai_tail_1d1f08(ram, ai, self, core, eval);
    const s32 n298 = s32(rd32(ram, ai + 0x298));
    if (n298 < 2 || n298 >= 0x1E)
        return ai_tail_1d1f08(ram, ai, self, core, eval);
    if (ai_queue_scan_1d1ee8(ram, ai, self, core, eval) > 0 &&
        ai_queue_pick(ram, ai, self) >= 0)
        return 1;
    return ai_tail_1d1f08(ram, ai, self, core, eval);
}

static s32 ai_tail_1d1f08(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval) {
    // 0x1D2034: unless lw AI+0x74 is 0 with the mode gate holding and (AI+0xE8 set or the
    // rand under lh AI+0x364) and lh core+0x82 >= 0x5000, the 0x1C5088 gate decides
    // between the queue behaviour and the 0x1D20EC tail.
    bool to_queue = true;
    if (rd32(ram, ai + 0x74) == 0 && ai_mode_gate_1d0da0(ram, ai) != 0) {
        const bool rand_ok = rd32(ram, ai + 0xE8) != 0 ||
                             s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x364)));
        if (rand_ok)
            to_queue = s32(s16(rd16(ram, core + 0x82))) < 0x5000 ||
                       ai_context_gate_1c5088(ram) != 0;
        else
            to_queue = ai_context_gate_1c5088(ram) != 0;
    } else {
        to_queue = ai_context_gate_1c5088(ram) != 0;
    }
    if (!to_queue)
        return ai_rand_1d1f08(ram, ai, self, core);
    const s32 s0 = ai_queue_behaviour_1cafc0(ram, ai, self, core);
    if (s0 > 0 && ai_queue_pick(ram, ai, self) >= 0)
        return 1;
    if (s0 != 0 && s32(rd32(ram, ai + 0x3C4)) < 3)
        return 1;
    wr16(ram, ai + 6, u16(ai_self88_arm(ram, ai, self)));
    return 1;
}

static s32 ai_rand_1d1f08(std::span<u8> ram, u32 ai, u32 self, u32 core) {
    if (!(s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x35E)))))
        return 0;
    const u32 n298 = rd32(ram, ai + 0x298);
    if (n298 - 9u >= 3u || s32(s16(rd16(ram, self + 0x82))) >= 0x4000 ||
        (rd32(ram, ai + 0x320) & 0x00400000u) != 0) // the original's lui 0x40: bit 22
        return 0;
    if (s32(rd32(ram, ai + 0x1C)) < 2)
        return 0; // the bnez at 0x1D2150 carries v0 = 0 in its (always-run) delay slot
    ai_direction_pick_1d2ae0(ram, ai, self, core, -1);
    wr32(ram, ai + 0x8C, rd32(ram, ai + 0x8C) - 10u);
    return 1; // the branch skips the v0 = 0: v0 keeps the 1 loaded before the decrement
}


s32 ai_move_select_1ce380(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval) {
    if (s32(rd32(ram, ai + 0x124)) <= 0)
        return 0;
    if (demo_active(ram)) {
        if (s32(s16(rd16(ram, ai + 0x428))) >= 0x1C71 && rd32(ram, ai + 0x42C) == 0)
            return 0;
        if (s16(rd16(ram, core + 0x14C)) != 0)
            return 0;
    }
    if (rd16(ram, self + 0x2E4) < 0x5Au && ai_self_scripted_1b3f80(ram, self) == 0)
        return 0;
    // Collect the action-list entries whose frame window holds lh self+0x94, whose move id
    // passes the gate and whose requirement list holds. The list lives on the original's stack.
    std::vector<u32> picked;
    for (u32 i = 0; i < rd32(ram, ai + 0x128); i++) {
        const u32 entry = rd32(ram, ai + 0x12C + 4 * i);
        const s32 frame = s32(s16(rd16(ram, self + 0x94)));
        if (frame < s32(rd8(ram, entry + 0x10)) || s32(rd8(ram, entry + 0x11)) < frame)
            continue;
        const u32 id = u16(rd16(ram, entry + 8) +
                           u32(s32(s16(rd16(ram, self + 0x40))) * 0xC00u) + 1u);
        if (gate_class_pass(ram, ai, ai_move_gate(u16(id))) &&
            req_list_all(ram, entry, self, core, eval) != 0)
            picked.push_back(entry);
    }
    // An empty list resets and returns 0 (the blez at 0x1CEB0C lands past the self+0x82 test
    // with v0 = 0), so that test only runs when something was collected.
    if (picked.empty() || s32(s16(rd16(ram, self + 0x82))) >= 0x2000) {
        wr32(ram, ai + 0x124, 0);
        wr32(ram, ai + 0x13C, 1);
        wr32(ram, ai + 0x128, 0);
        return 0;
    }
    const u32 r = sdk::rand_lcg(ram);
    if (s32(r & 0xFFFu) >= s32(s16(rd16(ram, ai + 0x36A)))) {
        wr16(ram, ai + 6, u16(rd16(ram, ai + 8) & 0xF000u));
        return 1; // the bnez delay slot 0x1CEB58 set v0 = 1 before the fall-through
    }
    // The pick draws its own rand (the gate-pass branch lands on a fresh 0x2A2538 call),
    // so it is exactly sdk::rand_pick.
    const u32 entry = picked[u32(sdk::rand_pick(ram, s32(picked.size())))];
    const u32 rec = moveset_record(ram, self, rd16(ram, entry + 8));
    const u32 b30 = rd8(ram, rec + 0x30);
    if (b30 != 0) {
        if (s32(s16(rd16(ram, ai + 0x368))) < s32(rd32(ram, ai + 0x124)) + 1) {
            wr32(ram, ai + 0x124, 0);
            wr32(ram, ai + 0x128, 0);
            wr32(ram, ai + 0x13C, 1);
            return 0;
        }
        wr32(ram, ai + 0x124, rd32(ram, ai + 0x124) + 1u); // the sw at 0x1CEBE4 is a delay slot
        if (s32(rd32(ram, ai + 0x298)) < s32(b30)) {
            wr32(ram, ai + 0x124, 0);
            wr32(ram, ai + 0x128, 0);
            wr32(ram, ai + 0x13C, 1);
            return 0;
        }
    }
    // Fire: the record is looked up again (the original calls 0x1A0250 twice more), the
    // action fires with the entry's own id/flags halfwords and the record as payload, and
    // the notify runs on the second record.
    const s32 fired = ai_fire_action(ram, ai, self, rd16(ram, entry), rd16(ram, entry + 2), rec);
    (void)fired;
    const u32 rec2 = moveset_record(ram, self, rd16(ram, entry + 8));
    ai_action_notify(ram, ai, rec2);
    return 1;
}


// The original's 0x1CE298(rec): a rand-gated record check shared by 0x1CEC80 and 0x1CF5C8.
// Draw 1: (r & 0xFFF) < lh AI+0x380 → 0. Draw 2: (r & 0x1F) == 0 → 0. With
// a = lw AI+0x18: a < 2 with lw AI+0x7C >= 0 → 1; a >= 4 → 1. Else 1 when lw AI+0x32C
// has bit 4 set, lbu core+0x261 == 0, lw rec+8 has no bit 0x10000 and lhu rec+4 is
// neither 0x10F nor 0x51F (the bnel at 0x1CE348 carries s1 = 1 in its taken delay
// slot); otherwise the tail at 0x1CE350 runs, which every jump path reaches with v1 =
// self, so it returns 1 exactly when lh self+0x82 >= 0x3801.
u32 ai_rec_gate_1ce298(std::span<u8> ram, u32 ai, u32 self, u32 core, u32 rec) {
    if (s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x380))))
        return 0;
    if ((sdk::rand_lcg(ram) & 0x1Fu) == 0)
        return 0;
    const s32 a = s32(rd32(ram, ai + 0x18));
    if (a < 2 && s32(rd32(ram, ai + 0x7C)) >= 0)
        return 1;
    if (a >= 4)
        return 1;
    if ((rd32(ram, ai + 0x32C) & 4u) != 0 && rd8(ram, core + 0x261) == 0 &&
        (rd32(ram, rec + 8) & 0x10000u) == 0) {
        const u16 h = rd16(ram, rec + 4);
        if (h != 0x10Fu && h != 0x51Fu)
            return 1;
    }
    return s32(s16(rd16(ram, self + 0x82))) >= 0x3801 ? 1 : 0;
}

s32 ai_move_select_1cec80(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval) {
    if (s32(rd32(ram, ai + 0x144)) <= 0)
        return 0;
    if (demo_active(ram)) {
        if (s32(s16(rd16(ram, ai + 0x428))) >= 0x1C71 && rd32(ram, ai + 0x42C) == 0)
            return 0;
        if (s16(rd16(ram, core + 0x14C)) != 0)
            return 0;
    }
    if (rd16(ram, self + 0x2E4) < 0x5Au && ai_self_scripted_1b3f80(ram, self) == 0)
        return 0;
    // The same collect loop as 0x1CE380 (identical switch classifier) on the
    // AI+0x144/0x148/0x14C list.
    std::vector<u32> picked;
    for (u32 i = 0; i < rd32(ram, ai + 0x148); i++) {
        const u32 entry = rd32(ram, ai + 0x14C + 4 * i);
        const s32 frame = s32(s16(rd16(ram, self + 0x94)));
        if (frame < s32(rd8(ram, entry + 0x10)) || s32(rd8(ram, entry + 0x11)) < frame)
            continue;
        const u32 id = u16(rd16(ram, entry + 8) +
                           u32(s32(s16(rd16(ram, self + 0x40))) * 0xC00u) + 1u);
        if (gate_class_pass(ram, ai, ai_move_gate(u16(id))) &&
            req_list_all(ram, entry, self, core, eval) != 0)
            picked.push_back(entry);
    }
    // Empty list, or a non-empty one with lh self+0x82 >= 0x2000: clear the list, return 0.
    if (picked.empty() || s32(s16(rd16(ram, self + 0x82))) >= 0x2000) {
        wr32(ram, ai + 0x148, 0);
        wr32(ram, ai + 0x144, 0);
        return 0;
    }
    // One draw picks directly (no separate rand gate here).
    const u32 entry = picked[u32(sdk::rand_pick(ram, s32(picked.size())))];
    const u32 rec = moveset_record(ram, self, rd16(ram, entry + 8));
    if (rd32(ram, rec + 8) & 0x200000u)
        wr32(ram, ai + 0x144, rd32(ram, ai + 0x144) + 1u);
    const u32 b30 = rd8(ram, rec + 0x30);
    if (b30 != 0) {
        // Every failure path reaches the tail with v1 = lhu AI+8: the likely branches
        // carry the lhu in their taken delay slots.
        const auto clear_and_one = [&](u32 button) {
            wr16(ram, ai + 6, u16(button & 0xF000u));
            wr32(ram, ai + 0x144, 0);
            wr32(ram, ai + 0x148, 0);
            return 1;
        };
        if (s32(rd32(ram, ai + 0x298)) < s32(b30))
            return clear_and_one(rd16(ram, ai + 8));
        if (s32(s16(rd16(ram, ai + 0x36C))) < s32(rd32(ram, ai + 0x144)))
            return clear_and_one(rd16(ram, ai + 8));
        if (s32(rd32(ram, ai + 0x250)) >= s32(rd32(ram, ai + 0x254)))
            return clear_and_one(rd16(ram, ai + 8));
        if (ai_rec_gate_1ce298(ram, ai, self, core, rec) != 0)
            return clear_and_one(rd16(ram, ai + 8));
    }
    // Fire. Unless lw rec+4 has bit 0x80000, a draw (r & 0xFFF) < lh AI+0x36E must hold;
    // a failing gate clears the list first but fires anyway.
    if ((rd32(ram, rec + 4) & 0x80000u) == 0 &&
        s32(sdk::rand_lcg(ram) & 0xFFFu) >= s32(s16(rd16(ram, ai + 0x36E)))) {
        wr32(ram, ai + 0x148, 0);
        wr32(ram, ai + 0x144, 0);
    }
    ai_fire_action(ram, ai, self, rd16(ram, entry), rd16(ram, entry + 2), rec);
    ai_action_notify(ram, ai, moveset_record(ram, self, rd16(ram, entry + 8)));
    return 1;
}

s32 ai_move_select_1cf5c8(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval) {
    if (s32(rd32(ram, ai + 0x218)) < 0)
        return 0;
    if (demo_active(ram)) {
        if (s32(s16(rd16(ram, ai + 0x428))) >= 0x1C71 && rd32(ram, ai + 0x42C) == 0)
            return 0;
        if (s16(rd16(ram, core + 0x14C)) != 0)
            return 0;
    }
    if (rd16(ram, self + 0x2E4) < 0x5Au && ai_self_scripted_1b3f80(ram, self) == 0)
        return 0;
    // The same collect loop as 0x1CE380 on the AI+0x218/0x21C/0x220 list.
    std::vector<u32> picked;
    for (u32 i = 0; i < rd32(ram, ai + 0x21C); i++) {
        const u32 entry = rd32(ram, ai + 0x220 + 4 * i);
        const s32 frame = s32(s16(rd16(ram, self + 0x94)));
        if (frame < s32(rd8(ram, entry + 0x10)) || s32(rd8(ram, entry + 0x11)) < frame)
            continue;
        const u32 id = u16(rd16(ram, entry + 8) +
                           u32(s32(s16(rd16(ram, self + 0x40))) * 0xC00u) + 1u);
        if (gate_class_pass(ram, ai, ai_move_gate(u16(id))) &&
            req_list_all(ram, entry, self, core, eval) != 0)
            picked.push_back(entry);
    }
    // Empty list, or a non-empty one with lh self+0x82 >= 0x2000: clear the list, return 0.
    if (picked.empty() || s32(s16(rd16(ram, self + 0x82))) >= 0x2000) {
        wr32(ram, ai + 0x21C, 0);
        wr32(ram, ai + 0x218, 0);
        return 0;
    }
    const u32 r = sdk::rand_lcg(ram);
    if (s32(r & 0xFFFu) >= s32(s16(rd16(ram, ai + 0x372)))) {
        wr16(ram, ai + 6, u16(rd16(ram, ai + 8) & 0xF000u));
        return 1; // the bnez delay slot 0x1CFD98 set v0 = 1 before the fall-through
    }
    const u32 entry = picked[u32(sdk::rand_pick(ram, s32(picked.size())))];
    const u32 rec = moveset_record(ram, self, rd16(ram, entry + 8));
    if (rd8(ram, rec + 0x30) != 0) {
        if (s32(rd32(ram, ai + 0x218)) >= s32(s16(rd16(ram, ai + 0x370))) ||
            s32(rd32(ram, ai + 0x250)) >= s32(rd32(ram, ai + 0x254)) ||
            s32(rd32(ram, ai + 0x298)) < s32(rd8(ram, rec + 0x30)) ||
            ai_rec_gate_1ce298(ram, ai, self, core, rec) != 0) {
            wr32(ram, ai + 0x21C, 0);
            wr32(ram, ai + 0x218, 0);
            return 0;
        }
    }
    ai_fire_action(ram, ai, self, rd16(ram, entry), rd16(ram, entry + 2), rec);
    ai_action_notify(ram, ai, moveset_record(ram, self, rd16(ram, entry + 8)));
    return 1;
}

void ai_set_target_1c3440(std::span<u8> ram, u32 ai, u32 a0, u32 a1) {
    wr32(ram, ai + 0x44, a0);
    wr32(ram, ai + 0x48, a1);
    wr32(ram, ai + 0x54, a0 + 0x3Cu); // the jr delay slot 0x1C3454
}

s32 ai_pair_list_hit_1c2c38(ByteSpan ram, u32 a0, u32 a1) {
    for (u32 p = rd32(ram, a0 + 0x24); p != 0; p += 8) {
        if (rd16(ram, p) == 0)
            return 0;
        if (rd16(ram, p + 2) == a1)
            return 1;
    }
    return 0;
}

s32 ai_context_pair_hit_1c2d38(ByteSpan ram, u32 arg) {
    return ai_pair_list_hit_1c2c38(ram, rd32(ram, arg + 0xC0), 0x8049);
}

s32 ai_queue_hit_8022_1c2c78(ByteSpan ram, u32 core) {
    const u32 list = rd32(ram, rd32(ram, core + 0xC0) + 0x24);
    if (list == 0)
        return 1;
    if (s16(rd16(ram, core + 0x14C)) == 0)
        return 1;
    for (u32 a1 = list;;) {
        if (rd16(ram, a1) == 0) // the entry marker (0x1C2CF0)
            return 1;
        // The command gate (0x1C2CA0): (cmd + 0x7FDE) & 0xFFFF < 4, i.e. 0x8022..0x8025.
        // An out-of-range command advances the list (the beql at 0x1C2CAC takes its
        // delay slot) and never reaches the threshold tests.
        if (((rd16(ram, a1 + 2) + 0x7FDE) & 0xFFFF) >= 4) {
            a1 += 8; // 0x1C2CB0
            continue;
        }
        const s32 f = s16(rd16(ram, core + 0x94));
        const s32 mark = s32(rd16(ram, a1));
        if (s16(rd16(ram, core + 0x14A)) < 0) {
            if (mark < f)
                return 0;
            a1 += 8; // 0x1C2CE8, the bnez delay slot
        } else {
            if (f < mark)
                return 0;
            a1 += 8; // 0x1C2CD0, the beqz delay slot
        }
    }
}

u32 ai_rec_flags_1caf08(std::span<u8> ram, u32 obj) {
    const u32 self = rd32(ram, 0x35617C);
    const u32 ai = rd32(ram, 0x356178);
    const u32 rec = moveset_record(ram, self, rd16(ram, obj + 8));
    const u32 f4 = rd32(ram, rec + 4);
    // lbu rec+0x1D != 0 with bit 19 of f4 set jumps straight to the lbu rec+0x30 test
    // (the bnel at 0x1CAF38 targets 0x1CAF58), so every path demands lbu rec+0x30 != 0
    // and only the bit-19-clear path first needs bit 21 of lw rec+8.
    if (rd8(ram, rec + 0x1D) != 0 && (f4 & 0x80000u) == 0 &&
        (rd32(ram, rec + 8) & 0x200000u) == 0)
        return 0;
    if (rd8(ram, rec + 0x30) == 0)
        return 0;
    if (rd32(ram, rec + 8) & 0x400000u)
        return 0; // lui 0x40 = 0x400000, bit 22
    if (f4 & 0x20000u)
        return 0; // the bnez delay slot 0x1CAF7C already reset v0 to 0
    // The 0x1C9F58 call passes a0 = rec (stale from 0x1CAF20), not the AI block - only
    // a1 comes from the AI global via the delay slot. A hit returns 1 (the bnez delay
    // slot 0x1CAF94 sets v0 = 1), and so does bit 16 of f4 (delay slot 0x1CAFA4).
    if (ai_flag_hit_1c9f58(ram, rec, rd32(ram, ai + 0x18), 0) != 0)
        return 1;
    return (f4 & 0x10000u) != 0 ? 1 : 0;
}

s32 ai_rec_gate_1cae90(std::span<u8> ram, u32 ptr) {
    const u32 obj = rd32(ram, ptr + 8);
    if (rd8(ram, obj + 0x10) != 1)
        return 0;
    const u32 b11 = rd8(ram, obj + 0x11);
    const u32 b12 = rd8(ram, obj + 0x12);
    if (b12 >= b11)
        return 0;
    if (b12 == 1)
        return 0;
    if (b11 == 0xFF)
        return 0; // the beq delay slot 0x1CAED0 resets v0 = a2 = 0 before the jump
    return ai_rec_flags_1caf08(ram, obj) != 0 ? 1 : 0;
}

s32 ai_entry_test_1cad30(ByteSpan ram, u32 entry) {
    return rd16(ram, rd32(ram, entry + 8)) == 0x8001u ? 1 : 0;
}

s32 ai_entry_test_1ca990(ByteSpan ram, u32 entry) {
    if ((rd32(ram, rd32(ram, entry + 4) + 8) & 0x400000u) == 0)
        return 0;
    return ((rd32(ram, rd32(ram, entry + 8)) & 0x8200u) ^ 0x200u) != 0 ? 1 : 0;
}

s32 ai_entry_test_1ca958(ByteSpan ram, u32 entry) {
    if ((rd32(ram, rd32(ram, entry + 4) + 8) & 0x400000u) == 0)
        return 0;
    return (rd32(ram, rd32(ram, entry + 8)) & 0xBFE0u) == 0 ? 1 : 0;
}

s32 ai_entry_test_1cab78(std::span<u8> ram, u32 ai, u32 entry, ReqEval eval) {
    const u32 self = rd32(ram, 0x35617C);
    const u32 core = rd32(ram, 0x356180);
    const u32 sub = rd32(ram, entry + 4);
    if (rd32(ram, sub + 8) & 0x400000u)
        return 0;
    const u32 node = ai_req_chain_first_1a43a0(ram, self, core, sub, eval);
    if (s32(s16(rd16(ram, node + 4))) <= 0)
        return 0;
    const u32 flags = rd32(ram, sub + 4);
    if (flags & 0x800000u)
        return 0;
    const u32 byte30 = rd8(ram, sub + 0x30);
    if (byte30 == 0)
        return 0;
    if (rd16(ram, sub + 8) == 0x412)
        return 0;
    if (!(s32(byte30) < s32(rd32(ram, ai + 0x298))))
        return 0;
    if (flags & 0x20000u)
        return 0;
    return ai_flag_hit_1c9f58(ram, sub, rd32(ram, ai + 0x18), 0);
}

s32 ai_queue_scan_1cb4f0(std::span<u8> ram, u32 ai, ReqEval eval) {
    const u32 pick = (s32(sdk::rand_lcg(ram)) >> 1) & 0xFFFu;
    const s32 mode = s32(rd32(ram, ai + 0x18));
    s32 count = 0;
    if ((mode == 2 && pick < 0x20u) || (mode == 3 && pick < 0x400u))
        count += ai_queue_scan(ram, ai,
                               [&](u32 e, u32) { return ai_entry_test_1cad30(ram, e); });
    const u32 self = rd32(ram, 0x35617C);
    const u32 core = rd32(ram, 0x356180);
    if (rd32(ram, ai + 0x32C) & 1u)
        count += ai_queue_scan(
            ram, ai, [&](u32 e, u32) { return ai_entry_test_1cab78(ram, ai, e, eval); });
    else
        count += ai_queue_scan(ram, ai, [&](u32 e, u32) {
            return ai_entry_test_1caaa8(ram, ai, self, core, e, eval);
        });
    return count;
}

s32 ai_queue_scan_1cb440(std::span<u8> ram, u32 ai, ReqEval eval) {
    // The bnez at 0x1CB458 sends mode < 2 to the rand gate; mode >= 2 returns 0.
    if (s32(rd32(ram, ai + 0x18)) >= 2)
        return 0;
    const auto scan958 = [&] {
        return ai_queue_scan(ram, ai,
                             [&](u32 e, u32) { return ai_entry_test_1ca958(ram, e); });
    };
    if (s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x34E)))) {
        const s32 count = ai_queue_scan(
            ram, ai, [&](u32 e, u32) { return ai_entry_test_1ca990(ram, e); });
        if (count > 0) {
            wr32(ram, ai + 0xF8, 1);
            return count;
        }
        if (s32(rd32(ram, ai + 0x18)) >= 2) {
            wr32(ram, ai + 0xF8, 1);
            return count;
        }
    }
    return scan958();
}

s32 ai_queue_pick_1cb7e8(std::span<u8> ram, u32 ai, u32 self) {
    // The function's three draws are inline second-LCG picks (0x1CB838/0x1CB940/0x1CB9BC),
    // not calls to 0x20E038: like sdk::rand_pick but the movn fixup keys on the product's
    // sign (slt $v1, -1, rd after the mult3 at 0x1CB848), so a negative count (the simple
    // branch's lbu rec+0x11 - frame) behaves differently from sdk::rand_pick.
    const auto pick = [&](s32 n) {
        const s32 r = s32(sdk::rand_lcg(ram));
        const s32 g = s32(rd32(ram, 0x3569D8));
        const s32 p = s32(u32(n) * u32((r + g) & 0x7FFF)); // mult3: rd = LO
        wr32(ram, 0x3569D8, u32(g * 5 + 3));
        return ((s32(-1) < p) ? p : p + 0x7FFF) >> 15;
    };
    const s32 n = s32(rd32(ram, ai + 0xA8));
    if (n <= 0)
        return -1;
    const s32 idx = ai_queue_nth_fired(ram, ai, pick(n));
    if (idx < 0)
        return -1;
    const u32 e = kAiQueue + 12u * u32(idx);
    const auto fire = [&] {
        const u32 p = rd32(ram, e + 8);
        ai_fire_action(ram, ai, self, rd16(ram, p), rd16(ram, p + 2), rd32(ram, e + 4));
        ai_action_notify(ram, ai, rd32(ram, e + 4));
    };
    if (ai_rec_gate_1cae90(ram, e) == 0) {
        fire();
        return idx;
    }
    if (s32(sdk::rand_lcg(ram) & 0xFFFu) >= s32(s16(rd16(ram, ai + 0x3A6)))) {
        fire();
        return idx;
    }
    const u32 rec = rd32(ram, e + 8);
    const s32 frame = s32(s16(rd16(ram, self + 0x94)));
    wr32(ram, ai + 0x258, 1);
    wr16(ram, ai + 6, 0);
    if (s32(rd8(ram, rec + 0x12)) < frame) {
        wr32(ram, ai + 0x264, u32(pick(s32(rd8(ram, rec + 0x11)) - frame)));
    } else {
        // Both +0x11/+0x12 differences read the action descriptor (a3 = lw(e+8) at
        // 0x1CB924/0x1CB94C): the sum adds the halfword difference twice - once directly
        // (0x1CB970) and once as the pick's count (0x1CB964).
        const s32 h_rec = (s32(rd8(ram, rec + 0x11)) - s32(rd8(ram, rec + 0x12))) >> 1;
        wr32(ram, ai + 0x264,
             u32(s32(rd8(ram, rec + 0x12)) - frame + 1 + h_rec + pick(h_rec)));
    }
    wr32(ram, ai + 0x25C, rd32(ram, e + 8));
    wr32(ram, ai + 0x260, rd32(ram, e + 4));
    return idx;
}

s32 ai_move_check_1cc0e8(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval,
                         u32 move_id) {
    // The gate value formula and the class table are the queue fills' (verified by walking
    // both copies of the binary search against ai_move_gate for all 65536 values).
    const auto gate_pass = [&](u32 s1) {
        const u16 v =
            u16(rd16(ram, s1 + 8) + s32(s16(rd16(ram, self + 0x40))) * 0xC00 + 1);
        return gate_class_pass(ram, ai, ai_move_gate(v));
    };
    const u32 s6 = move_id & 0xFFFFu;
    u32 s7 = 0, s5 = 0;
    wr32(ram, self + 0x58, rd32(ram, self + 0xB8));
    u32 s0 = rd32(ram, rd32(ram, self + 0xC0) + 0xC);
    u32 v1 = rd16(ram, s0);
    u32 s1 = 0, s4 = 0, s3 = 0;
    if (v1 == 0x8000)
        goto K; // the entry marker goes straight to the list-end check
    goto J;
J: // 0x1CC13C: current list entry at s0, id in v1.
    s4 = 1;
    if (v1 != 0x8003) {
        s1 = s0;
    } else {
        s4 = rd8(ram, s0 + 0x12);
        s1 = rd32(ram, rd32(ram, self + 0x58) + 0x10C) + rd16(ram, s0 + 8) * 0x14u;
    }
C: // 0x1CC170: scan s4 table entries from s1.
    if (s4 == 0)
        goto D;
    s0 += 0x14;
loop: // 0x1CC180.
    {
        const u32 rec = moveset_record(ram, self, rd16(ram, s1 + 8));
        if (rd16(ram, rec + 0x14) != s6) {
            s3 += 1; // the bnel at 0x1CC190 carries s3 += 1 when taken
            goto E;
        }
        const s32 frame = s16(rd16(ram, self + 0x94));
        if (frame < s32(rd8(ram, s1 + 0x10))) {
            s5 = 0; // the delay slot at 0x1CC1A8
            goto Ep;
        }
        if (s32(rd8(ram, s1 + 0x11)) < frame)
            goto Ep; // s5 keeps its previous value here
        if (!gate_pass(s1))
            goto Ep;
        s5 = req_list_all(ram, s1, self, core, eval) != 0;
    }
Ep: // 0x1CC850.
    s3 += 1;
    if (s5 != 0) { // H: 0x1CC86C - found and allowed.
        s7 = 1;
        v1 = rd16(ram, s0);
        if (v1 != 0x8000)
            goto J;
        goto K;
    }
E: // 0x1CC858.
    if (s3 < s4) {
        s1 += 0x14;
        goto loop;
    }
    v1 = rd16(ram, s0); // the delay slot at 0x1CC868
    if (v1 != 0x8000)
        goto J;
    goto K;
D: // 0x1CC874: advance to the next list entry.
    s0 += 0x14;
    v1 = rd16(ram, s0);
    if (v1 != 0x8000)
        goto J;
K: // 0x1CC888: list end.
    if (s7 != 0)
        return s32(s7);
    {
        const u32 rec = moveset_record(ram, self, rd16(ram, s0 + 8));
        if (rec == rd32(ram, self + 0xC0))
            return 0;
        const s32 frame = s16(rd16(ram, self + 0x94));
        if (frame < s32(rd8(ram, s0 + 0x10)))
            return 0;
        if (s32(rd8(ram, s0 + 0x11)) < frame)
            return 0;
        const u32 fp = rd32(ram, self + 0xB8);
        if (rd16(ram, s0 + 8) & 0x8000u) {
            wr32(ram, self + 0xB8, rd32(ram, self + 0x54));
            wr32(ram, self + 0x58, rd32(ram, self + 0x54)); // delay slot 0x1CC8EC
            wr32(ram, self + 0x58, fp);
        } else {
            wr32(ram, self + 0x58, 0); // v0 = 0 from the andi at 0x1CC8D4
        }
        wr32(ram, self + 0x58, rd32(ram, self + 0xB8));
        // Second half (0x1CC904): same scan over the record's own list, with an extra
        // lbu s1+0x10 == 1 test and exits that restore self+0xB8 = fp.
        s0 = rd32(ram, rec + 0xC);
        v1 = rd16(ram, s0);
        if (v1 == 0x8000) { // the beql at 0x1CC90C carries the sw when taken
            wr32(ram, self + 0xB8, fp);
            return s32(s7);
        }
    J2: // 0x1CC918.
        s4 = 1;
        if (v1 != 0x8003) {
            s1 = s0;
        } else {
            s4 = rd8(ram, s0 + 0x12);
            s1 = rd32(ram, rd32(ram, self + 0x58) + 0x10C) + rd16(ram, s0 + 8) * 0x14u;
        }
    C2: // 0x1CC948.
        if (s4 == 0)
            goto D2;
        s0 += 0x14;
    loop2: // 0x1CC958.
        {
            const u32 rec2 = moveset_record(ram, self, rd16(ram, s1 + 8));
            if (rd16(ram, rec2 + 0x14) != s6) {
                s3 += 1;
                goto E2;
            }
            if (rd8(ram, s1 + 0x10) != 1) {
                s3 += 1;
                goto E2;
            }
            const s32 frame2 = s16(rd16(ram, self + 0x94));
            if (frame2 < s32(rd8(ram, s1 + 0x10))) {
                s5 = 0;
                goto E2p;
            }
            if (s32(rd8(ram, s1 + 0x11)) < frame2)
                goto E2p;
            if (!gate_pass(s1))
                goto E2p;
            s5 = req_list_all(ram, s1, self, core, eval) != 0;
        }
    E2p: // 0x1CD038.
        s3 += 1;
        if (s5 != 0) { // H2: 0x1CD054 - check the current entry's marker first.
            s7 = 1;
            v1 = rd16(ram, s0);
            if (v1 != 0x8000)
                goto J2;
            wr32(ram, self + 0xB8, fp);
            return s32(s7);
        }
    E2: // 0x1CD040.
        if (s3 < s4) {
            s1 += 0x14;
            goto loop2;
        }
        v1 = rd16(ram, s0); // the delay slot at 0x1CD050
        if (v1 != 0x8000)
            goto J2;
        wr32(ram, self + 0xB8, fp);
        return s32(s7);
    D2: // 0x1CD05C.
        s0 += 0x14;
        v1 = rd16(ram, s0);
        if (v1 != 0x8000)
            goto J2;
        wr32(ram, self + 0xB8, fp);
        return s32(s7);
    }
}

s32 ai_entry_test_1ca2d8(ByteSpan ram, u32 entry) {
    const u32 sub = rd32(ram, entry + 4);
    return s32((rd32(ram, sub + 0x28) & 0x7FFFFFFF) & 0x100000);
}

s32 ai_entry_test_1cad60(ByteSpan ram, u32 entry) {
    const u32 sub = rd32(ram, entry + 4);
    return s32(rd32(ram, sub + 4) & 0x20000);
}

s32 ai_entry_test_1ca9c8(ByteSpan ram, u32 entry) {
    const u32 sub = rd32(ram, entry + 4);
    const u32 x = rd32(ram, sub + 8);
    if ((x & 0x10000) == 0 && (x & 0xFFFF) != 0x51F)
        return 0;
    return (x & 0x400000) == 0 ? 1 : 0; // sltiu v0, 1 tests v0 == 0
}

s32 ai_entry_test_1caa08(ByteSpan ram, u32 entry) {
    const u32 sub = rd32(ram, entry + 4);
    const u32 x = rd32(ram, sub + 8);
    if ((x & 0x10000) == 0 && (x & 0xFFFF) != 0x51F && (x & 0xFFFF) != 0x10F)
        return 0;
    return (x & 0x400000) == 0 ? 1 : 0;
}

s32 ai_entry_test_1caa50(ByteSpan ram, u32 entry) {
    const u32 sub = rd32(ram, entry + 4);
    if (req_list_has(ram, rd32(ram, sub + 0xC), 0x55) == 0)
        return 0;
    return (rd32(ram, sub + 8) & 0x400000) == 0 ? 1 : 0;
}

// The original's 0x1C9FA8(sub, sel): classify the move lhu sub+8 against the state
// word lw AI+0x32C. Both selectors pass when (state & 0xFFFF) == 0x7402, else with
// state bit 10 on 0x412/0x217/0x31F, else with bit 2 on 0x10F/0x51F; selector 0 then
// passes on 0x217 (bit 0) or 0x10F (bit 1), selector 1 on 0x217/0x10F (bit 0) or
// 0x10F/0x217/0x412 (bit 1); anything else returns 0, as does any other selector.
// The compiler inlined one body per selector (entries 0x1C9FD0 for sel 0, 0x1CA054
// for sel 1) and shares the bit-2 tail at 0x1CA010.
s32 ai_move_state_class_1c9fa8(std::span<u8> ram, u32 ai, u32 sub, u32 sel) {
    const u32 id = rd16(ram, sub + 8);
    if (sel > 1)
        return 0;
    const u32 st = rd32(ram, ai + 0x32C);
    if ((st & 0xFFFF) == 0x7402)
        return 1;
    if (st & 0x400)
        return (id == 0x412 || id == 0x217 || id == 0x31F) ? 1 : 0;
    if (st & 4)
        return (id == 0x10F || id == 0x51F) ? 1 : 0; // shared tail reloads 0x51F
    if (sel == 0) {
        if (st & 1)
            return id == 0x217 ? 1 : 0;
        if (st & 2)
            return id == 0x10F ? 1 : 0;
        return 0;
    }
    if (st & 1)
        return (id == 0x217 || id == 0x10F) ? 1 : 0;
    if (st & 2)
        return (id == 0x10F || id == 0x217 || id == 0x412) ? 1 : 0;
    return 0;
}

s32 ai_entry_test_1ca2f8(std::span<u8> ram, u32 ai, u32 entry) {
    const u32 sub = rd32(ram, entry + 4);
    const u32 desc = rd32(ram, entry + 8);
    const u32 w4 = rd32(ram, sub + 4);
    if (rd8(ram, sub + 0x1D) != 0 && (w4 & 0x80000) == 0 &&
        (rd32(ram, sub + 8) & 0x200000) == 0)
        return 0;
    if (rd16(ram, desc) == 0x8001)
        return 1;
    if (rd8(ram, sub + 0x30) == 0)
        return 0;
    if (rd32(ram, sub + 8) & 0x400000)
        return 0;
    if (w4 & 0x20000)
        return 0;
    if (ai_flag_hit_1c9f58(ram, sub, rd32(ram, ai + 0x18), 0) != 0)
        return 1;
    return (w4 & 0x10000) != 0 ? 1 : 0; // the bnez lands on the epilogue with v0 = 1
}

s32 ai_entry_test_1ca3b8(std::span<u8> ram, u32 ai, u32 entry) {
    const u32 sub = rd32(ram, entry + 4);
    const u32 w4 = rd32(ram, sub + 4);
    if (rd8(ram, sub + 0x1D) != 0 && (w4 & 0x80000) == 0 &&
        (rd32(ram, sub + 8) & 0x200000) == 0)
        return 0;
    if (rd8(ram, sub + 0x30) == 0)
        return 0;
    const u32 w8 = rd32(ram, sub + 8);
    if ((w8 & 0xFFFF) == 0x412 || (w8 & 0xFFFF) == 0x706)
        return 0;
    if (w8 & 0x400000)
        return 0;
    if (w4 & 0x20000)
        return 0;
    if (ai_flag_hit_1c9f58(ram, sub, rd32(ram, ai + 0x18), 0) != 0)
        return 1;
    return (w4 & 0x10000) != 0 ? 1 : 0; // the bnez lands on the epilogue with v0 = 1
}

s32 ai_entry_test_1ca4b0(std::span<u8> ram, u32 ai, u32 entry, ReqEval eval) {
    const u32 self = rd32(ram, 0x35617C);
    const u32 core = rd32(ram, 0x356180);
    const u32 sub = rd32(ram, entry + 4);
    const u32 w4 = rd32(ram, sub + 4);
    const u32 node = ai_req_chain_first_1a43a0(ram, self, core, sub, eval);
    if (s32(s16(rd16(ram, node + 4))) <= 0)
        return 0; // blez: only a positive node counter continues the gate
    if (w4 & 0x800000)
        return 0;
    if (rd8(ram, sub + 0x30) == 0)
        return 0; // v0 is the zero from the earlier delay slot; lbu 0x1D is fallthrough only
    if (rd8(ram, sub + 0x1D) != 0)
        return 0;
    if (rd32(ram, sub + 8) & 0x400000)
        return 0;
    if (rd8(ram, sub + 0x30) >= 12)
        return 0;
    if (w4 & 0x20000)
        return 0;
    if (ai_flag_hit_1c9f58(ram, sub, rd32(ram, ai + 0x18), 0) != 0)
        return 1;
    return (w4 & 0x10000) != 0 ? 1 : 0; // here bit 16 set means 1
}

s32 ai_entry_test_1ca590(std::span<u8> ram, u32 ai, u32 entry, ReqEval eval) {
    const u32 self = rd32(ram, 0x35617C);
    const u32 core = rd32(ram, 0x356180);
    const u32 sub = rd32(ram, entry + 4);
    if (rd32(ram, sub + 4) & 0x20000)
        return 0;
    if (rd32(ram, sub + 8) & 0x400000)
        return 0;
    if (rd8(ram, sub + 0x30) == 0)
        return 0;
    if (rd8(ram, sub + 0x1D) != 0)
        return 0;
    const u32 node = ai_req_chain_first_1a43a0(ram, self, core, sub, eval);
    if (s32(s16(rd16(ram, node + 4))) < 0)
        return 0;
    if (rd32(ram, sub + 4) & 0x800000)
        return 0;
    if (ai_flag_hit_1c9f58(ram, sub, rd32(ram, ai + 0x18), 0) == 0)
        return 0;
    const u32 st = rd32(ram, ai + 0x32C);
    const u32 id = rd16(ram, sub + 8);
    if (st & 2)
        return id != 0x412 ? 1 : 0;
    if (st & 1)
        return (id != 0x412 && id != 0x10F) ? 1 : 0;
    if (st & 4)
        return (id != 0x412 && id != 0x217) ? 1 : 0;
    return 1;
}

s32 ai_entry_test_1ca6b8(ByteSpan ram, u32 entry) {
    const u32 sub = rd32(ram, entry + 4);
    const u32 w4 = rd32(ram, sub + 4);
    if ((w4 & 0x80000) == 0)
        return 0;
    if (rd8(ram, sub + 0x1D) != 0)
        return 0;
    return (w4 & 0x20000) == 0 ? 1 : 0;
}

s32 ai_entry_test_1ca6f0(std::span<u8> ram, u32 ai, u32 entry) {
    const u32 sub = rd32(ram, entry + 4);
    if (rd8(ram, sub + 0x30) == 0)
        return 0;
    if (rd8(ram, sub + 0x1D) != 0)
        return 0;
    if (rd32(ram, sub + 8) & 0x400000)
        return 0;
    if (rd32(ram, sub + 4) & 0x20000)
        return 0;
    if (ai_flag_hit_1c9f58(ram, sub, rd32(ram, ai + 0x18), 0) == 0)
        return 0;
    return ai_move_state_class_1c9fa8(ram, ai, sub, 1) != 0 ? 1 : 0;
}

s32 ai_entry_test_1ca788(std::span<u8> ram, u32 ai, u32 entry) {
    const u32 sub = rd32(ram, entry + 4);
    if (rd8(ram, sub + 0x30) == 0)
        return 0;
    if (rd8(ram, sub + 0x1D) != 0)
        return 0;
    const u32 w8 = rd32(ram, sub + 8);
    if ((w8 & 0xFFFF) == 0x412)
        return 0;
    if (w8 & 0x400000)
        return 0;
    if (rd32(ram, sub + 4) & 0x20000)
        return 0;
    if (ai_flag_hit_1c9f58(ram, sub, rd32(ram, ai + 0x18), 0) == 0)
        return 0;
    return ai_move_state_class_1c9fa8(ram, ai, sub, 1) != 0 ? 1 : 0;
}

s32 ai_entry_test_1ca830(std::span<u8> ram, u32 ai, u32 entry, ReqEval eval) {
    const u32 self = rd32(ram, 0x35617C);
    const u32 core = rd32(ram, 0x356180);
    const u32 sub = rd32(ram, entry + 4);
    if (rd8(ram, sub + 0x30) == 0)
        return 0;
    if (rd32(ram, sub + 4) & 0x20000)
        return 0;
    const u32 node = ai_req_chain_first_1a43a0(ram, self, core, sub, eval);
    if (s32(s16(rd16(ram, node + 4))) < 0)
        return 0;
    if (rd32(ram, sub + 4) & 0x800000)
        return 0;
    if (rd32(ram, sub + 8) & 0x400000)
        return 0;
    if (rd8(ram, sub + 0x1D) != 0)
        return 0;
    if (ai_flag_hit_1c9f58(ram, sub, rd32(ram, ai + 0x18), 0) == 0)
        return 0;
    return (rd16(ram, rd32(ram, entry + 8)) & 0x3FE0) == 0 ? 1 : 0;
}

s32 ai_entry_test_1ca8f8(ByteSpan ram, u32 entry) {
    if (rd16(ram, rd32(ram, entry + 8)) == 0x8001)
        return 1;
    const u32 sub = rd32(ram, entry + 4);
    const u32 w4 = rd32(ram, sub + 4);
    if ((w4 & 0x80000) == 0)
        return 0;
    if (rd32(ram, sub + 8) & 0x600000) // lui 0x60 = bits 21 and 22
        return 0;
    return (w4 & 0x20000) == 0 ? 1 : 0;
}

s32 ai_entry_test_1cad88(ByteSpan ram, u32 entry) {
    const u32 sub = rd32(ram, entry + 4);
    if (rd8(ram, sub + 0x30) != 0)
        return 0;
    if (rd8(ram, sub + 0x1D) != 0)
        return 0;
    if (rd32(ram, sub + 4) & 0x20000)
        return 0;
    return 1; // 0x1CAD78 is a stub returning 0; sltu zero, 0 = 1
}

s32 ai_entry_test_1cac38(std::span<u8> ram, u32 ai, u32 entry) {
    const u32 sub = rd32(ram, entry + 4);
    if (rd8(ram, sub + 0x30) == 0)
        return 0;
    const u32 w4 = rd32(ram, sub + 4);
    if ((w4 & 1u) == 0 || (w4 & 0x00020000u) != 0)
        return 0;
    // The difficulty flag test runs but both arms return 1 (0x1C9F58 gives 0/1 and the bnez
    // picks v0 or the addiu 1), so its result is discarded.
    ai_move_flag_test(ram, sub, rd32(ram, ai + 0x18), 0);
    return 1;
}

s32 ai_entry_test_1cade0(ByteSpan ram, u32 entry) {
    const u32 sub = rd32(ram, entry + 4);
    if (rd8(ram, sub + 0x1D) == 0)
        return 0;
    const u32 w4 = rd32(ram, sub + 4);
    if (w4 & 0x20000)
        return 0;
    if ((w4 & 0x80000) != 0 || (rd32(ram, sub + 8) & 0x200000) != 0)
        return 1;
    return 0;
}

s32 ai_entry_test_1cae30(ByteSpan ram, u32 entry) {
    const u32 sub = rd32(ram, entry + 4);
    if (rd8(ram, sub + 0x30) == 0)
        return 0;
    const u32 w4 = rd32(ram, sub + 4);
    if ((w4 & 0x80000) == 0 && (rd32(ram, sub + 8) & 0x200000) == 0)
        return 0;
    return (w4 & 0x20000) == 0 ? 1 : 0;
}

s32 ai_entry_test_1cacf8(ByteSpan ram, u32 entry) {
    const u32 sub = rd32(ram, entry + 4);
    if ((rd32(ram, sub + 8) & 0x10000) == 0)
        return 0;
    if (rd8(ram, sub + 0x1D) != 0)
        return 0;
    return rd8(ram, sub + 0x30) == 0 ? 1 : 0;
}

// The original's 0x1CD318(entry): the move-request cascade the queue behaviours call.
// Reads the AI block from 0x356178, self from 0x35617C and the core from 0x356180.
// s3 starts as `entry` and becomes -1 at several gates (it is the left side of the
// inline LCG compares, where -1 makes the compare always pick the shifted value).
// Every rand gate draws from the game LCG (sdk::rand_lcg); the tail drives the second
// LCG at 0x3569D8 (new state = state * 5 + 3, value = ((r + state) & 0x7FFF) << shift,
// then (s3 < v ? v : v + 0x7FFF) >> 15). Returns a queue-scan count or a small status
// (-1/0) that the callers store in AI+0x5C/0x60.
s32 ai_move_request_1cd318(std::span<u8> ram, u32 entry, ReqEval eval) {
    const auto AI = [&] { return rd32(ram, 0x356178); };
    const auto SELF = [&] { return rd32(ram, 0x35617C); };
    const auto CORE = [&] { return rd32(ram, 0x356180); };
    const auto rnd = [&] { return s32(sdk::rand_lcg(ram)); };
    const auto scan = [&](const std::function<s32(u32, u32)> &cb) {
        return ai_queue_scan(ram, AI(), cb);
    };
    const auto cb_1ca2d8 = [&](u32 e) { return ai_entry_test_1ca2d8(ram, e); };
    using ScanCb = std::function<s32(u32, u32)>;
    const ScanCb cb_1ca2f8 = [&](u32 e, u32) { return ai_entry_test_1ca2f8(ram, AI(), e); };
    const ScanCb cb_1ca3b8 = [&](u32 e, u32) { return ai_entry_test_1ca3b8(ram, AI(), e); };
    const ScanCb cb_1ca4b0 = [&](u32 e, u32) { return ai_entry_test_1ca4b0(ram, AI(), e, eval); };
    const ScanCb cb_1ca590 = [&](u32 e, u32) { return ai_entry_test_1ca590(ram, AI(), e, eval); };
    const ScanCb cb_1ca6b8 = [&](u32 e, u32) { return ai_entry_test_1ca6b8(ram, e); };
    const ScanCb cb_1ca6f0 = [&](u32 e, u32) { return ai_entry_test_1ca6f0(ram, AI(), e); };
    const ScanCb cb_1ca788 = [&](u32 e, u32) { return ai_entry_test_1ca788(ram, AI(), e); };
    const ScanCb cb_1ca830 = [&](u32 e, u32) { return ai_entry_test_1ca830(ram, AI(), e, eval); };
    const ScanCb cb_1ca8f8 = [&](u32 e, u32) { return ai_entry_test_1ca8f8(ram, e); };
    const ScanCb cb_1ca9c8 = [&](u32 e, u32) { return ai_entry_test_1ca9c8(ram, e); };
    const ScanCb cb_1caa08 = [&](u32 e, u32) { return ai_entry_test_1caa08(ram, e); };
    const ScanCb cb_1caa50 = [&](u32 e, u32) { return ai_entry_test_1caa50(ram, e); };
    const ScanCb cb_1cacc8 = [&](u32 e, u32) { return ai_entry_test_1cacc8(ram, e); };
    const ScanCb cb_1cacf8 = [&](u32 e, u32) { return ai_entry_test_1cacf8(ram, e); };
    const ScanCb cb_1cad30 = [&](u32 e, u32) { return ai_entry_test_1cad30(ram, e); };
    const ScanCb cb_1cad48 = [&](u32 e, u32) { return ai_entry_test_1cad48(ram, e); };
    const ScanCb cb_1cad60 = [&](u32 e, u32) { return ai_entry_test_1cad60(ram, e); };
    const ScanCb cb_1cad88 = [&](u32 e, u32) { return ai_entry_test_1cad88(ram, e); };
    const ScanCb cb_1cade0 = [&](u32 e, u32) { return ai_entry_test_1cade0(ram, e); };
    const ScanCb cb_1cae30 = [&](u32 e, u32) { return ai_entry_test_1cae30(ram, e); };

    s32 s3 = s32(entry), s2 = 0, s1 = 0, s0 = 0, v0 = 0, v1 = 0;
    u32 a1 = AI();

    if (rd32(ram, a1 + 0x13C) != 0) {
        ai_queue_cancel(ram, a1, cb_1ca2d8);
        a1 = AI(); // the reload at 0x1CD350
    }
    // 0x1CD354: the AI+0x94 timer gate.
    if (s32(rd32(ram, a1 + 0xB8)) < 0x1A) {
        v0 = s32(rd32(ram, a1 + 0x94)); // the delay slot at 0x1CD360 runs either way
        goto L3B8;
    }
    if ((v0 = s32(rd32(ram, a1 + 0x94))) >= 0)
        goto L3B8;
    if (rd32(ram, a1 + 0x90) != 0) {
        v0 = s32(rd32(ram, a1 + 0x94)); // the bnel delay slot at 0x1CD374
        goto L3B8;
    }
    {
        const u32 ai = AI(); // the reload at 0x1CD380
        const s32 t = s32(rd32(ram, ai + 0x298)) - ((rnd() & 7) + 4);
        wr32(ram, ai + 0x94, u32(t)); // the delay slot at 0x1CD39C runs either way
        if (t < 4)
            wr32(ram, ai + 0x94, 3);
        a1 = ai;
        v0 = s32(rd32(ram, a1 + 0x94));
    }
L3B8: // 0x1CD3B8: a positive timer value ends the call with 0.
    if (v0 > 0)
        return 0; // the delay slot at 0x1CD3BC zeroes v0 before the return
    if (rd32(ram, a1 + 0xDC) != 0) {
        s3 = -1; // the bnel delay slot at 0x1CD3C8
        goto L450;
    }
    if (rd32(ram, a1 + 0xE4) != 0) {
        s3 = -1;
        goto L450;
    }
    if (s32(rd32(ram, a1 + 0xB8)) < 0x1A) {
        v0 = s32(rd32(ram, a1 + 0xBC)); // the delay slot at 0x1CD3E4
        goto L420;
    }
    {
        const s32 r = rnd();
        a1 = AI(); // 0x1CD3F0
        const u32 h = rd16(ram, a1 + 0x380);
        const s32 half = (s32(s16(h)) + s32((h >> 15) & 1)) >> 1;
        if (s32(r & 0xFFF) >= half) {
            s3 = -1;
            goto L450;
        }
        v0 = s32(rd32(ram, a1 + 0xBC));
    }
L420: // 0x1CD420: AI+0xBC in [1, 0x13] and a rand & 0xFFF < s16(AI+0x380).
    if (u32(v0 - 1) >= 0x13u)
        goto L450;
    if (s32(rnd() & 0xFFF) >= s32(s16(rd16(ram, AI() + 0x380)))) {
        s3 = -1;
        goto L450;
    }
L450: // 0x1CD450: the rand gate on AI+0x382, then the context frame window.
    v0 = rnd() & 0xFFF;
    a1 = CORE(); // the delay slot at 0x1CD46C runs either way
    if (v0 < s32(s16(rd16(ram, AI() + 0x382))) && rd8(ram, a1 + 0x261) != 0 &&
        rd16(ram, AI() + 0x32C) != 0x7402) {
        const u32 rec = rd32(ram, a1 + 0xC0);
        const s32 frame = s32(s16(rd16(ram, a1 + 0x94)));
        const s32 lo = s32(rd8(ram, rec + 0x1D));
        const s32 hi = s32(rd8(ram, rec + 0x1E));
        if (!(frame < lo + ((hi - lo) >> 1)) && !(hi < frame) &&
            s32(s16(rd16(ram, SELF() + 0x82))) < 0x4001 && rd32(ram, AI() + 0x18) == 2)
            wr32(ram, AI() + 0x8C, u32(-1));
    }
L4D8: // 0x1CD4D8: the 0x8049 context pair may lower AI+0x8C by 2.
    if (ai_context_pair_hit_1c2d38(ram, CORE()) != 0 && s32(rd32(ram, AI() + 0x18)) < 3 &&
        s32(rnd() & 0xFFF) < s32(s16(rd16(ram, AI() + 0x35A))))
        wr32(ram, AI() + 0x8C, rd32(ram, AI() + 0x8C) - 2);
    v0 = s32(rd32(ram, AI() + 0x32C));
L528: // 0x1CD528: the 0x605/0xFF00000000FF00/0x298 flag clears AI+0xE4.
    {
        bool flag = true;
        if ((u32(v0) & 0x605u) == 0) {
            flag = false;
            if ((rd64(ram, CORE() + 0x260) & 0xFF00000000FF00ull) != 0)
                flag = true;
            else if (s32(rd32(ram, AI() + 0x298)) < 10)
                flag = true;
        }
        if (flag)
            wr32(ram, AI() + 0xE4, 0);
        v0 = s32(rd32(ram, AI() + 0x294));
    }
    if (v0 == 0) {
        v1 = rd16(ram, AI() + 0x32C); // the beql delay slot at 0x1CD57C
        goto L6F4;
    }
    if (rd32(ram, AI() + 0xC0) != 0) {
        v1 = rd16(ram, AI() + 0x32C); // the bnel delay slot at 0x1CD588
        goto L6F4;
    }
    if (rd32(ram, AI() + 0x74) != 0)
        return 0; // s0 = 0 and s2 = 0 on this exit
    {
        const s32 r = rnd();
        s1 = -1;
        const bool g = s32(r & 0xFFF) < s32(s16(rd16(ram, AI() + 0x380)));
        if (s32(s16(rd16(ram, SELF() + 0x82))) < 0x4001) {
            if (g)
                s1 = s3; // the movn delay slot at 0x1CD5CC runs either way
            goto L5FC;
        }
        if (g)
            s1 = s3;
        if ((rnd() & 7) != 0)
            goto L5FC;
        s0 = scan(cb_1cad60);
        s2 = s0; // the delay slot at 0x1CD5F8 runs either way
        if (s0 > 0)
            goto L6E4;
    }
L5FC: // 0x1CD5FC: the rand & 0xFFF selector over the queue-scan callbacks.
    s2 = s0; // the delay slot at 0x1CD600
    if (s1 >= 0)
        goto L6E4;
    {
        const s32 a0r = rnd() & 0xFFF;
        if (a0r < 0x334)
            s0 = s2 = scan(cb_1caa50);
        else if (a0r < 0x3AF) {
            ai_direction_pick_1d2ae0(ram, AI(), SELF(), CORE(), rnd() & 1);
            s2 = -1;
            goto L6E4;
        } else if (a0r < 0x6E2)
            s0 = s2 = scan(cb_1ca9c8);
        else if (a0r < 0x75D && ((rd32(ram, AI() + 0x320) ^ 1) & 1) != 0)
            s0 = s2 = scan(cb_1cacc8);
        else if (a0r < 0x829)
            s0 = s2 = scan(cb_1cad48);
        else if (u32(rd32(ram, AI() + 0x18) - 2) < 2 && a0r < 0x9C3) {
            ai_install_direction(ram, AI(), 0x3561A0);
            s2 = -1;
            goto L6E4;
        } else
            s0 = s2 = scan(cb_1caa08);
    }
L6E4: // 0x1CD6E4.
    return s2 >= 0 ? s2 : -1;
L6F4: // 0x1CD6F4: the 0x7402 state block; v1 = lhu(AI+0x32C).
    if (v1 != 0x7402) {
        v0 = s32(rd32(ram, AI() + 0x60));
        goto L868;
    }
    if (s32(rnd() & 0xFFF) >= s32(s16(rd16(ram, AI() + 0x376))) ||
        (rd32(ram, AI() + 0x32C) & 2) != 0) {
        v0 = s32(rd32(ram, AI() + 0x60));
        goto L868;
    }
    s0 = 0;
    if (s32(rd32(ram, AI() + 0x18)) < 3) {
        if (s32(rd32(ram, AI() + 0x18)) >= 2)
            s0 = scan((rnd() & 0xF) != 0 ? cb_1cad30 : cb_1cacf8);
        goto L7D0;
    }
    if (s32(rd32(ram, AI() + 0x2C)) < 0x33 && (rnd() & 7) == 0)
        s0 = scan(cb_1cad30);
    else {
        s0 = scan(cb_1cad30);
        if (s0 > 0)
            ai_set_target_1c3440(ram, AI(), 0xFA, 2);
    }
L7D0: // 0x1CD7D0.
    if (s32(rd32(ram, AI() + 0x18)) >= 4)
        return 0;
    s2 = s0;
    if (rd32(ram, AI() + 0x2BC) != 0)
        return s2;
    if (s32(rnd() & 0xFFF) < s32(s16(rd16(ram, AI() + 0x380))))
        return s2;
    wr32(ram, AI() + 0x8C, u32(-1));
    if (rd8(ram, CORE() + 0x261) == 0 && s32(rnd() & 0x3F) < 0x20 &&
        rd32(ram, AI() + 0xB4) == 0)
        s0 += scan(cb_1ca788);
    else
        s0 += scan(cb_1ca6f0);
    return s0;
L868: // 0x1CD868: v0 = lw(AI+0x60).
    if (v0 < 0)
        goto L890;
    s2 = scan(cb_1cae30); // the jal at 0x1CD870 takes 0x1CAE30 (lui 0x1D + addiu -0x51D0)
    if (s2 > 0)
        wr32(ram, AI() + 0x60, u32(-1));
    return s2;
L890: // 0x1CD890.
    if (rd32(ram, AI() + 0x2A0) == 0) {
        v0 = s32(rd32(ram, AI() + 0x29C));
        goto L8F4;
    }
    if (rd32(ram, AI() + 0xDC) != 0)
        goto L940;
    if (s32(rnd() & 0xFFF) < s32(s16(rd16(ram, AI() + 0x35A))))
        goto L940;
    if (s3 > 0)
        return s2;
    return scan((rd32(ram, AI() + 0x32C) & 1) != 0 ? cb_1ca3b8 : cb_1ca2f8);
L8F4: // 0x1CD8F4: v0 = lw(AI+0x29C).
    if (rd32(ram, AI() + 0xC0) != 0 || (v0 == 0 && rd32(ram, AI() + 0x2AC) == 0))
        goto L97C;
    if (rd32(ram, AI() + 0xDC) != 0)
        goto L940;
    if (s32(rnd() & 0xFFF) >= s32(s16(rd16(ram, AI() + 0x35A))))
        goto L950;
L940: // 0x1CD940: the jal fn_001CB4F0 return.
    return ai_queue_scan_1cb4f0(ram, AI(), eval);
L950: // 0x1CD950: the same scan-select return as 0x1CD8D0 above.
    if (s3 > 0)
        return s2;
    return scan((rd32(ram, AI() + 0x32C) & 1) != 0 ? cb_1ca3b8 : cb_1ca2f8);
L97C: // 0x1CD97C.
    if (s3 > 0) {
        if (s32(rd32(ram, AI() + 0x18)) >= 3)
            return 0;
        if (s32(rnd() & 0xFFF) < 4 && ((rd32(ram, AI() + 0x320) ^ 1) & 1) != 0) {
            s2 = scan(cb_1cacc8);
            if (s2 > 0)
                return s2;
        }
        return 0;
    }
    if ((v0 = s32(rd32(ram, AI() + 0x5C))) >= 0) {
        s2 = scan(cb_1ca6b8);
        wr32(ram, AI() + 0x5C, u32(-1));
        return s2;
    }
    if (rd32(ram, AI() + 0xE4) != 0 ||
        s32(rnd() & 0xFFF) < s32(s16(rd16(ram, AI() + 0x350)))) {
        s2 = ai_queue_scan_1cb440(ram, AI(), eval);
        if (s2 != 0)
            return s2;
    }
    {
        // 0x1CDA4C: the per-character direction table at 0x30BDD0 + 0x10 * s16(self+0x40).
        const u32 tbl = 0x0030BDD0u + (u32(s32(s16(rd16(ram, SELF() + 0x40)))) << 4);
        s0 = rd32(ram, tbl + 0xC);
        bool installed = false;
        if (s32(rd32(ram, AI() + 0x58)) < 0 && s0 != 0 && rd32(ram, AI() + 0x74) == 0 &&
            ((rd32(ram, AI() + 0x320) ^ 1) & 1) != 0 &&
            rd16(ram, rd32(ram, SELF() + 0xC0) + 0x14) != rd16(ram, s0 + 0xA) &&
            s32(s16(rd16(ram, SELF() + 0x82))) < 0x2001 && rd8(ram, SELF() + 0x261) == 0 &&
            s32(rd32(ram, AI() + 0x18)) < 3 && rd32(ram, AI() + 0x294) == 0) {
            for (;;) {
                const s32 r = rnd() & 0xFFF;
                if (s32(s16(rd16(ram, s0 + rd32(ram, AI() + 0x3C4) * 2))) >= r)
                    break; // the move-check exit at 0x1CDB24
                s0 += 0x10;
                if (s32(s16(rd16(ram, s0))) >= 0)
                    continue;
                goto table_done; // the negative halfword ends the walk at 0x1CDB18
            }
            if (ai_move_check_1cc0e8(ram, AI(), SELF(), CORE(), eval,
                                     rd16(ram, s0 + 0xA)) != 0) {
                ai_install_direction(ram, AI(), rd32(ram, s0 + 0xC));
                wr32(ram, AI() + 0x144, 1); // the jal delay slot stores the 1
                wr32(ram, AI() + 0x58, u32((rnd() & 0xF) + 0x1C));
                installed = true;
            }
        }
        if (installed)
            return -1;
    }
table_done: // 0x1CDB70.
    if (s32(rd32(ram, AI() + 0x18)) < 3 && s32(rnd() & 0x3F) < 0xA &&
        rd8(ram, SELF() + 0x261) == 0 && ((rd32(ram, AI() + 0x320) ^ 1) & 1) != 0)
        return scan(cb_1cacc8);
    if (s32(rnd() & 0x3F) < 0x20)
        return scan((rnd() & 1) != 0 ? cb_1ca8f8 : cb_1ca6f0);
    if (s32(rd32(ram, AI() + 0x5C)) < 0 && s32(rd32(ram, AI() + 0x60)) < 0 &&
        ((rd32(ram, AI() + 0x320) ^ 1) & 1) != 0 && rd8(ram, SELF() + 0x261) == 0 &&
        s32(rnd() & 0xFFF) < 0x198) {
        s2 = scan(cb_1cacc8);
        if (s2 > 0 && rd32(ram, AI() + 0x3C4) != 0) {
            wr32(ram, AI() + 0x8C, u32(-1));
            wr32(ram, AI() + 0x5C, 0x12);
            return s2;
        }
    }
    // These three branches jump into the shared tail at 0x1CDEC0: their scan, then
    // the 0x1CA8F8 scan added on.
    if (s32(rnd() & 0xFFF) < s32(s16(rd16(ram, AI() + 0x352)))) {
        s2 = scan(cb_1ca590);
        s2 += scan(cb_1ca8f8);
        return s2;
    }
    if (s32(rnd() & 0xFFF) < s32(s16(rd16(ram, AI() + 0x354)))) {
        s2 = scan(cb_1ca4b0);
        s2 += scan(cb_1ca8f8);
        return s2;
    }
    if ((rd32(ram, AI() + 0x32C) & 1) != 0 &&
        s32(rnd() & 0xFFF) >= s32(s16(rd16(ram, AI() + 0x380)))) {
        s2 = scan(cb_1ca3b8);
        s2 += scan(cb_1ca8f8);
        return s2;
    }
    if (s32(rnd() & 0x3F) < 0xA) {
        s2 = scan(cb_1ca830);
        s2 += scan(cb_1ca8f8);
        return s2;
    }
    // 0x1CDD38: the second-LCG tail. s3 = -1 makes every movn pick the shifted value.
    if (rd8(ram, SELF() + 0x261) == 0 && s32(rd32(ram, AI() + 0x60)) < 0) {
        const s32 r = rnd();
        s3 = -1;
        const s32 st = s32(rd32(ram, 0x3569D8));
        const s32 t = ((r + st) & 0x7FFF) << 12;
        wr32(ram, 0x3569D8, u32(st * 5 + 3));
        if ((((s3 < t) ? t : t + 0x7FFF) >> 15) < 0x200) {
            s2 = scan(cb_1cade0);
            if (s2 > 0) {
                wr32(ram, AI() + 0x60, 4); // the jal delay slot stores the 4
                s32 acc = 0;
                for (int i = 0; i < 3; ++i) {
                    const s32 st2 = s32(rd32(ram, 0x3569D8));
                    const s32 t2 = ((rnd() + st2) & 0x7FFF) << 2;
                    wr32(ram, 0x3569D8, u32(st2 * 5 + 3));
                    acc += ((s3 < t2) ? t2 : t2 + 0x7FFF) >> 15;
                }
                wr32(ram, AI() + 0x60, u32(acc + 1));
                s2 += scan(cb_1ca8f8);
                return s2;
            }
        }
    }
    {
        const s32 r = rnd();
        const s32 st = s32(rd32(ram, 0x3569D8));
        const s32 t = ((r + st) & 0x7FFF) << 12;
        wr32(ram, 0x3569D8, u32(st * 5 + 3));
        const s32 g = ((s32(-1) < t) ? t : t + 0x7FFF) >> 15;
        s2 = scan(g < 0xA ? cb_1cad88 : cb_1ca2f8);
        s2 += scan(cb_1ca8f8);
        return s2;
    }
}

// The original's 0x1CDF00(): the core's behaviour code 0x12 leaf. Reads the AI block from
// 0x356178, self from 0x35617C and the core from 0x356180. The three inline picks use the
// second LCG at 0x3569D8 (state = state*5 + 3, value = ((rand + state) & 0x7FFF) * n with
// the -1 < p movn fixup, arithmetic >> 15); the fixup never fires for n in {8, 12, 4096}.
s32 ai_behavior_1cdf00(std::span<u8> ram, ReqEval eval) {
    const auto AI = [&] { return rd32(ram, 0x356178); };
    const auto SELF = [&] { return rd32(ram, 0x35617C); };
    const auto CORE = [&] { return rd32(ram, 0x356180); };
    const auto rnd = [&] { return s32(sdk::rand_lcg(ram)); };
    const auto pick = [&](s32 n) {
        const s32 r = rnd();
        const s32 g = s32(rd32(ram, 0x3569D8));
        const s32 p = s32(u32((r + g) & 0x7FFF) * u32(n)); // mult/sll: rd = LO
        wr32(ram, 0x3569D8, u32(g * 5 + 3));
        return ((s32(-1) < p) ? p : p + 0x7FFF) >> 15;
    };

    // 0x1CDF08: the demo prologue.
    if (demo_active(ram)) {
        if (s32(s16(rd16(ram, AI() + 0x428))) >= 0x1C71 && rd32(ram, AI() + 0x42C) == 0)
            return 0;
        if (s32(s16(rd16(ram, CORE() + 0x14C))) != 0)
            return 0;
    }
    // 0x1CDF40: the scripted-self gate (the return-0 target's delay-slot lw is dead).
    if (u32(rd16(ram, SELF() + 0x2E4)) < 0x5Au && ai_self_scripted_1b3f80(ram, SELF()) == 0)
        return 0;

    const u32 ai = AI();
    // 0x1CDF64: with AI+0x430 in {3, 4} a positive AI+0x18 ends the call.
    if (u32(rd32(ram, ai + 0x430) - 3u) < 2u && s32(rd32(ram, ai + 0x18)) > 0)
        return 0;
    const s32 c = s32(rd32(ram, ai + 0x6C));
    if (c > 0) {
        wr32(ram, ai + 0x6C, u32(c - 1));
        wr16(ram, ai + 6, u16(rd16(ram, ai + 8) & 0xF000));
        return 1;
    }
    // 0x1CDFA8: the bnel delay slot makes a1 = lw AI+0x18 live on the continuing path.
    if (s32(rd32(ram, ai + 0x5C)) >= 5) {
        wr16(ram, ai + 6, u16(rd16(ram, ai + 8) & 0xF000));
        return 1;
    }
    const s32 a1 = s32(rd32(ram, ai + 0x18));
    if (a1 >= 4 || rd32(ram, ai + 0x2BC) != 0 ||
        !(s32(rd32(ram, ai + 0x250)) < s32(rd32(ram, ai + 0x254))))
        return 0;
    if (a1 >= 3 && pick(12) != 0)
        return 0;
    if (a1 >= 2 && pick(8) == 0)
        return 0;
    if (rd32(ram, ai + 0x48) != 0) {
        // 0x1CE0AC: v0 = lw AI+0x48 on every path (the bnel delay slot at 0x1CE058).
        if (s32(rd32(ram, ai + 0x94)) > 0) {
            wr16(ram, ai + 6, 0x8000);
            return 1;
        }
        if (rd32(ram, ai + 0x29C) != 0 && s32(rd32(ram, ai + 0x1C)) < 4) {
            wr16(ram, ai + 6, 0x8000);
            return 1;
        }
        if ((rd32(ram, ai + 0x32C) & 4u) != 0 && pick(4096) < 0x100)
            return 0;
        goto request; // the 0x1CE130 fallthrough reloads a0 = AI
    }
request:
    // 0x1CE134: the move request (the delay-slot reload at 0x1CE13C is dead).
    if (ai_move_request_1cd318(ram, rd32(ram, ai + 0x8C), eval) < 0) {
        wr32(ram, ai + 0x64, u32(-1));
        wr32(ram, ai + 0x54, 0x28);
        wr32(ram, ai + 0x48, 0);
        wr32(ram, ai + 0x44, 0);
        return 1;
    }
    {
        const s32 idx = ai_queue_pick_1cb7e8(ram, ai, SELF());
        if (idx < 0)
            return 0;
        const u32 rec = rd32(ram, kAiQueue + 12 * u32(idx) + 4);
        wr32(ram, ai + 0x54, 0x28);
        wr32(ram, ai + 0x64, u32(-1));
        wr32(ram, ai + 0x48, 0);
        wr32(ram, ai + 0x44, 0);
        if ((rd32(ram, rec + 0x28) & 0x7FFFFFFFu) & 0x00100000u) {
            wr32(ram, ai + 0x124, 1);
        } else {
            // The rand paths only ever write AI+0x144 (0x1CE22C); AI+0x124 is written
            // solely on the bit-20 path above.
            if ((rd32(ram, ai + 0x320) & 0x00080000u) != 0 && (rnd() & 0x3F) < 0x20) {
                wr32(ram, ai + 0x144, 1);
            } else if ((rd32(ram, rec + 4) & 0x00080000u) != 0) {
                if ((rnd() & 0x3F) < 0x30)
                    wr32(ram, ai + 0x144, 1);
            }
        }
        // 0x1CE234: the tail. v1 == 0x2821 (the beq at 0x1CE248) and v1 == 0x3029 (the bnel
        // at 0x1CE250 not taken) both store AI+0x6C = 12; every path then stores
        // AI+0x88 = rec only when lbu rec+0x30 != 0 or lw rec+4 has bit 19.
        const u32 h = rd32(ram, ai + 0x84);
        const u32 v1 = h != 0 ? u32(rd16(ram, h + 4)) : 0u;
        if (v1 == 0x2821u || v1 == 0x3029u)
            wr32(ram, ai + 0x6C, 12);
        if (rd8(ram, rec + 0x30) != 0 || (rd32(ram, rec + 4) & 0x00080000u) != 0)
            wr32(ram, ai + 0x88, rec);
        return 1;
    }
}

s32 ai_frame_update_1c6200(std::span<u8> ram) {
    const auto rnd = [&] { return s32(sdk::rand_lcg(ram)); };
    // The inline second-LCG pick (the 0x1CB7E8 form): the movn fixup keys on the product.
    const auto pick = [&](s32 n) {
        const s32 r = rnd();
        const s32 g = s32(rd32(ram, 0x3569D8));
        const s32 p = s32(u32((r + g) & 0x7FFF) * u32(n)); // mult3/sll: rd = LO
        wr32(ram, 0x3569D8, u32(g * 5 + 3));
        return ((s32(-1) < p) ? p : p + 0x7FFF) >> 15;
    };

    const u32 AI = rd32(ram, 0x356178);
    const u32 SELF = rd32(ram, 0x35617C);
    const u32 CORE = rd32(ram, 0x356180);
    const u32 D = rd32(ram, SELF + 0xC0); // own context
    const u32 E = rd32(ram, CORE + 0xC0); // opponent context

    // 0x1C6228: prologue. The entry reloads a3 = AI, a1 = SELF, a0 = 0x7FFFFFFF, a2 = 0x100000.
    wr32(ram, AI + 0xB4, 0);
    if (((rd32(ram, D + 0x28) & 0x7FFFFFFFu) & 0x00100000u) == 0)
        wr32(ram, AI + 0x13C, 0);
    wr32(ram, AI + 0xDC, rd32(ram, AI + 0xD8));
    wr32(ram, AI + 0xE4, rd32(ram, AI + 0xE0));
    wr32(ram, AI + 0xD8, 0);
    wr32(ram, AI + 0xE0, 0);
    if (!(s32(rd32(ram, CORE + 0x6C0)) / 10 < s32(rd32(ram, CORE + 0x6BC)))) {
        wr16(ram, AI + 0x35C, 0);
        wr16(ram, AI + 0x352, 0);
        wr16(ram, AI + 0x354, 0);
        wr16(ram, AI + 0x35A, 0);
    }
    // 0x1C6298: the rand/round gate on AI+0xDC.
    if (!(s32(rnd() & 0xFFFu) < s32(s16(rd16(ram, AI + 0x380)))) &&
        !(s32(s16(rd16(ram, SELF + 0x82))) < 0x2000) &&
        s32(s16(rd16(ram, CORE + 0x82))) < 0x6001 && s32(rd32(ram, AI + 0x1C)) < 3)
        wr32(ram, AI + 0xDC, 1);
    // 0x1C62F4: presence flags and the own-context bookkeeping.
    wr32(ram, AI + 0x14,
         (D != rd32(ram, AI + 0x80) ||
          s32(s16(rd16(ram, SELF + 0x94))) < s32(rd32(ram, AI + 0x70)))
             ? 1u
             : 0u);
    wr32(ram, AI + 0x28C,
         (E != rd32(ram, AI + 0x278) ||
          s32(s16(rd16(ram, CORE + 0x94))) < s32(rd32(ram, AI + 0x290)))
             ? 1u
             : 0u);
    // 0x1C6360: the bnel is likely and targets 0x1C6374, so differing pointers store 0 (the
    // delay slot) and skip the increment; equal pointers skip the delay slot and increment.
    if (rd32(ram, AI + 0x80) == D)
        wr32(ram, AI + 0x34, rd32(ram, AI + 0x34) + 1);
    else
        wr32(ram, AI + 0x34, 0);
    wr32(ram, AI + 0x80, D);
    wr32(ram, AI + 0x70, u32(s16(rd16(ram, SELF + 0x94)))); // delay slot, always
    if (rd32(ram, AI + 0x320) & 0x00400000u) {
        wr32(ram, AI + 0x64, u32(-1));
        wr32(ram, AI + 0x54, 0x28);
        wr32(ram, AI + 0x48, 0);
        wr32(ram, AI + 0x44, 0);
    }
    // 0x1C63B4: own frame counter. The lui-0x8 word is a bit mask, not a pointer: the
    // opponent-counter base is lw CORE+0xC0 = E on every path.
    const u32 df = rd8(ram, D + 0x30);
    if (df != 0) {
        if (s32(df) == s32(s16(rd16(ram, SELF + 0x94))))
            wr32(ram, AI + 0x250, rd32(ram, AI + 0x250) + 1);
    } else if ((rd32(ram, AI + 0x31C) & 0x00080000u) == 0 && rd8(ram, CORE + 0x173) == 0) {
        wr32(ram, AI + 0x250, 0); // beql delay slot, always
    }
    // 0x1C6424: opponent frame counter.
    const u32 ef0 = rd8(ram, E + 0x30);
    if (ef0 != 0) {
        if (s32(ef0) == s32(s16(rd16(ram, CORE + 0x94))))
            wr32(ram, AI + 0x2B0, rd32(ram, AI + 0x2B0) + 1);
    } else if (!(rd32(ram, AI + 0x328) & 0x00080000u) && rd8(ram, SELF + 0x173) == 0) {
        wr32(ram, AI + 0x2B0, u32(-1));
    }
    // 0x1C647C: the wobble angle: sinf of a wrapped accumulator, scaled to AI+0x20.
    const u32 acc = rd32(ram, AI + 0x24) + u32(rnd() & 0x3Fu);
    wr32(ram, AI + 0x24, acc); // delay slot, always
    const u32 a1 = acc & 0xFFFFu;
    const u32 f12 = a1 <= 0x7FFFu
                        ? ee::mul(rd32(ram, 0x355124), ee::from_int(s32(a1)))
                        : ee::mul(rd32(ram, 0x355128), ee::from_int(s32(a1) - 0x10000));
    const s32 h = ee::to_int(ee::mul(sdk::sinf(f12), 0x45800000u)) << 16 >> 16; // (s16)(int)
    const s32 p = s32(u32(h) * 0xC0u); // mult3
    wr32(ram, AI + 0x20, u32(((s32(-1) < p) ? p : p + 0xFFF) >> 12)); // trunc(p / 4096)
    wr32(ram, 0x357858, demo_active(ram) ? rd32(ram, SELF + 0x20C) : rd32(ram, 0x356060));
    const u32 v0 = sdk::fptoui_sat(rd32(ram, 0x357858));
    wr32(ram, AI + 0x2C, u32(s32(v0) - s32(rd32(ram, AI + 0x28))));
    wr32(ram, AI + 0x28, v0); // delay slot, always
    const s32 a2a = s32(v0) - s32(s16(rd16(ram, AI + 0x3C2))) + s32(rd32(ram, AI + 0x20)) - 0x80;
    if (a2a >= s32(s16(rd16(ram, AI + 0x3AC)))) {
        // 0x1C6638: the distance ladder.
        if (a2a < s32(s16(rd16(ram, AI + 0x3AE)))) {
            wr32(ram, AI + 0x30, 0);
            wr32(ram, AI + 0x18, 2);
        } else if (a2a < s32(s16(rd16(ram, AI + 0x3B0)))) {
            wr32(ram, AI + 0x30, 0);
            wr32(ram, AI + 0x18, 3);
        } else if (a2a < s32(s16(rd16(ram, AI + 0x3B2)))) {
            wr32(ram, AI + 0x18, 4);
            wr32(ram, AI + 0x30, u32(s32(rd32(ram, AI + 0x30)) + 4 + pick(2)));
        } else {
            wr32(ram, AI + 0x18, 5);
            wr32(ram, AI + 0x30, u32(s32(rd32(ram, AI + 0x30)) + 5 + pick(3)));
        }
    } else {
        // 0x1C6568: the stillness block (six c.eq.s tests against 0.0).
        const auto is0 = [&](u32 addr) { return ee::compare(rd32(ram, addr), 0u) == 0; };
        // 0x1C65F0 with v0 = lw AI+0x74: the bnez delay slot zeroes AI+0x18; with the pointer
        // zero the flow runs the decrement at 0x1C65F8, branches past the AI+0x18 store at
        // 0x1C6608 (the b at 0x1C6600 targets 0x1C660C) and decrements again at 0x1C661C.
        const auto at_f5f0 = [&] {
            wr32(ram, AI + 0x18, 0);
            if (rd32(ram, AI + 0x74) != 0) {
                wr32(ram, AI + 0x30, 0);
            } else {
                wr32(ram, AI + 0x8C, u32(s32(rd32(ram, AI + 0x8C)) - 2));
                wr32(ram, AI + 0x30, 0);
            }
        };
        // Every nonzero test branches to the AI+0x18 = 0 path (0x1C65EC/0x1C65F0), including
        // CORE+0x6B4 nonzero (the likely delay slot at 0x1C65D0 loads v0 = lw AI+0x74 and
        // lands on the same bnez). Only when the first five are all zero does the flow reach
        // 0x1C65D4 with v0 = CORE (the likely delay slot skipped), testing CORE+0x6B8; zero
        // there stores 1 into AI+0x18.
        const bool all5 = is0(SELF + 0x6B0) && is0(SELF + 0x6B4) && is0(SELF + 0x6B8) &&
                          is0(CORE + 0x6B0) && is0(CORE + 0x6B4);
        if (all5 && is0(CORE + 0x6B8)) {
            // 0x1C6608 with v0 = 1 (the bc1t delay slot at 0x1C65E0).
            wr32(ram, AI + 0x18, 1);
            wr32(ram, AI + 0x30, 0);
            if (rd32(ram, AI + 0x74) == 0)
                wr32(ram, AI + 0x8C, u32(s32(rd32(ram, AI + 0x8C)) - 1));
        } else {
            at_f5f0();
        }
    }
    // 0x1C671C: the common tail.
    if (rd32(ram, AI + 0x74) == 0 || rd8(ram, CORE + 0x261) != 0)
        wr32(ram, AI + 0x8C, u32(s32(rd32(ram, AI + 0x8C)) - 1));
    const u32 v1 =
        sdk::fptoui_sat(demo_active(ram) ? rd32(ram, SELF + 0x20C) : rd32(ram, 0x357858));
    s32 a2 = s32(v1) - s32(s16(rd16(ram, AI + 0x3B6))) + s32(rd32(ram, AI + 0x20));
    if (s32(rd32(ram, AI + 0x2C)) < 0) // movz: the add happens when the slt is false
        a2 += s32(rd32(ram, AI + 0x2C));
    s32 code = 5;
    if (a2 < s32(s16(rd16(ram, AI + 0x3B8))) + 0x80)
        code = 1;
    else if (a2 < s32(s16(rd16(ram, AI + 0x3BA))) + 0x100)
        code = 2;
    else if (a2 < s32(s16(rd16(ram, AI + 0x3BC))) + 0x200)
        code = 3;
    else if (a2 < s32(s16(rd16(ram, AI + 0x3BE))) + 0x280)
        code = 4;
    wr32(ram, AI + 0x1C, u32(code)); // the jal delay slot runs before 0x1C53C8
    if (ai_state_set_1c53c8(ram, CORE) != 0 && code >= 2)
        wr32(ram, AI + 0x1C, u32(code - 1));
    // 0x1C680C: the watch counters. The bnel/beql are likely branches: their zero stores run
    // only when taken, so Ef == 0 with bit 19 of AI+0x32C set increments the stored count.
    const u32 Ef = rd8(ram, E + 0x30);
    if (Ef != 0 || (rd32(ram, AI + 0x32C) & 0x00080000u) == 0)
        wr32(ram, AI + 0x2A0, 0);
    else
        wr32(ram, AI + 0x2A0, rd32(ram, AI + 0x2A0) + 1);
    s32 c29c;
    if (s32(rd32(ram, AI + 0x2A0)) > 0)
        c29c = 1;
    else if (Ef == 0)
        c29c = 0;
    else if (s32(rd8(ram, E + 0x31)) + 1 < s32(s16(rd16(ram, CORE + 0x94))))
        c29c = 0;
    else
        c29c = 1;
    wr32(ram, AI + 0x29C, u32(c29c));
    // 0x1C6884: B8: zero when AI+0x29C is zero (the beqz lands on the zero store), else
    // incremented when lh CORE+0x94 < lbu E+0x30 - 3.
    if (c29c != 0 && s32(s16(rd16(ram, CORE + 0x94))) < s32(Ef) - 3)
        wr32(ram, AI + 0xB8, u32(s32(rd32(ram, AI + 0xB8)) + 1));
    else
        wr32(ram, AI + 0xB8, 0);
    if (df != 0 && s32(rd8(ram, E + 0x31)) + 1 < s32(s16(rd16(ram, CORE + 0x94))))
        wr32(ram, AI + 0xBC, u32(s32(rd32(ram, AI + 0xBC)) + 1));
    else
        wr32(ram, AI + 0xBC, 0);
    if (c29c != 0) {
        if (s32(rd32(ram, AI + 0x94)) > 0)
            wr32(ram, AI + 0x94, u32(s32(rd32(ram, AI + 0x94)) - 1));
    } else {
        wr32(ram, AI + 0x94, u32(-1)); // the b at 0x1C6920 targets the store
    }
    if (c29c == 0 && (rd32(ram, AI + 0x32C) & 0x00200000u)) {
        c29c = 1;
        wr32(ram, AI + 0x29C, 1);
    }
    // AI+0x2A4 (0x1C695C): bit 19 of AI+0x32C set increments the stored count; the beql
    // delay slot zeroes it and skips the increment when clear.
    if (rd32(ram, AI + 0x32C) & 0x00080000u)
        wr32(ram, AI + 0x2A4, rd32(ram, AI + 0x2A4) + 1);
    else
        wr32(ram, AI + 0x2A4, 0);
    // AI+0x2AC: bit 22 of AI+0x328, cleared again when the opponent is mid-move and its
    // second frame byte is below the core frame counter.
    s32 c2ac = 0;
    if (rd32(ram, AI + 0x328) & 0x00400000u)
        c2ac = (Ef == 0 || !(s32(rd8(ram, E + 0x31)) < s32(s16(rd16(ram, CORE + 0x94))))) ? 1 : 0;
    wr32(ram, AI + 0x2AC, u32(c2ac));
    // 0x1C69C0: the AI+0x298 / AI+0xE8 block.
    if (c29c == 0 && c2ac == 0) {
        wr32(ram, AI + 0xE8, 0);
        wr32(ram, AI + 0x298, 999);
    } else if (Ef == 0) {
        // The b at 0x1C6A40 skips the sw zero, 0xE8 at 0x1C6A48: this path leaves AI+0xE8.
        wr32(ram, AI + 0x298,
             u32(s32(rd8(ram, rd32(ram, E + 0xC) + 0x11)) - s32(s16(rd16(ram, CORE + 0x94))) + 1));
    } else if (s32(rd8(ram, E + 0x31)) < s32(s16(rd16(ram, CORE + 0x94)))) {
        c2ac = 0;
        wr32(ram, AI + 0x2AC, 0);
        wr32(ram, AI + 0x298, 997);
        c29c = 0;
        wr32(ram, AI + 0x29C, 0);
    } else {
        const s32 d = s32(Ef) - s32(s16(rd16(ram, CORE + 0x94)));
        if (d < 0x65) {
            wr32(ram, AI + 0x298, u32(d));
        } else {
            c2ac = 0;
            wr32(ram, AI + 0x2AC, 0);
            wr32(ram, AI + 0x298, 998);
            c29c = 0;
            wr32(ram, AI + 0x29C, 0);
        }
    }
    // 0x1C6A50: the anchor bone position.
    u32 s0;
    // The bnez at 0x1C6A58 and the xori at 0x1C6A70 both test the lw 0x4C($v1) value: the
    // node path runs when CORE+0x4C == 6 (the addiu CORE+0xE00 rides the bnez delay slot).
    const u32 ctx4c = rd32(ram, CORE + 0x4C);
    if (ctx4c != 0) {
        s0 = CORE + 0xE00;
        if (ctx4c == 6) {
            const u32 n = node_index(ram, 4);
            s0 = rd32(ram, n + 0x24) + n * 64u + 0x30u;
        }
    } else {
        s0 = rd32(ram, rd32(ram, CORE + 0xF08) + 0x18C) + 0x2B0u;
    }
    const u32 anchor = rd32(ram, s0 + 4);
    wr32(ram, AI + 0x2BC, ee::compare(anchor, rd32(ram, 0x35512C)) <= 0 ? 1u : 0u);
    wr32(ram, AI + 0x2B4, u32(ee::to_int(anchor)));
    // 0x1C6ACC: AI+0xF0.
    if (!(s32(s16(rd16(ram, CORE + 0x82))) < 0x3001) ||
        ((rd32(ram, AI + 0x32C) & 0x00200000u) == 0 && rd32(ram, AI + 0x330) != 0x607 &&
         rd32(ram, AI + 0x330) != 0x706))
        wr32(ram, AI + 0xF0, 0);
    // 0x1C6B0C: the AI+0xE8 draw. The bltzl/beql are likely: with AI+0x7C negative or the
    // code >= 2 the flow jumps to 0x1C6B54, drawing no random and leaving AI+0xE8 alone.
    if (s32(rd32(ram, AI + 0x7C)) >= 0 && s32(rd32(ram, AI + 0x1C)) < 2 &&
        !(s32(rnd() & 0xFFFu) < s32(s16(rd16(ram, AI + 0x380)))))
        wr32(ram, AI + 0xE8, 1);
    // 0x1C6B50: AI+0x294.
    const u32 w32c = rd32(ram, AI + 0x32C);
    wr32(ram, AI + 0x294,
         ((w32c & 0x204u) != 0 && (w32c & 0xFFFFu) != 0x7402u && rd8(ram, CORE + 0x261) == 0)
             ? 1u
             : 0u);
    // 0x1C6B7C: AI+0xC0 / AI+0x2B0.
    const bool m3187 = rd16(ram, E + 0x14) == 0x3187u;
    wr32(ram, AI + 0xC0, m3187 ? 1u : 0u);
    if (m3187)
        wr32(ram, AI + 0x2B0, u32(-1));
    // 0x1C6BA4: the AI+0x90 dispatch.
    const u32 s1 = rd16(ram, AI + 0x320);
    const u32 w = rd32(ram, AI + 0x330);
    u32 v90 = 0;
    if (sdk::fptoui_sat(rd32(ram, 0x357858)) < 0xB87u && rd32(ram, AI + 0xC0) == 0) {
        if (c2ac != 0) {
            v90 = (w != 0x217 && (s1 == 0x2821u || s1 == 0x3029u)) ? 1u : 0u;
        } else if (c29c != 0 && s32(s16(rd16(ram, SELF + 0x82))) < 0x3001) {
            if (w == 0x412)
                v90 = (s1 == 0x2821u || s1 == 0x3029u || s1 == 0x1052u) ? 1u : 0u;
            else if (w == 0x706)
                v90 = (s1 == 0x3029u || s1 == 0x2821u) ? 1u : 0u;
            else if (w == 0x31F)
                v90 = (s1 == 0x3029u || s1 == 0x1052u) ? 1u : 0u;
            else if (w == 0x10F)
                v90 = (s1 == 0x3029u) ? 1u : 0u;
            else if (w == 0x217)
                v90 = (s1 == 0x1052u) ? 1u : 0u;
        }
    }
    wr32(ram, AI + 0x90, v90);
    // 0x1C6D08: the AI+0x68 timer.
    if ((rd32(ram, AI + 0x320) & 1u) == 0) {
        wr32(ram, AI + 0x68, u32(-1));
    } else if (s32(rd32(ram, AI + 0x4C)) > 0) {
        wr32(ram, AI + 0x68, u32(s32(rd32(ram, AI + 0x68)) - 1));
    } else if ((rd32(ram, D + 0x28) & 4u) == 0) {
        wr32(ram, AI + 0x68, u32((rnd() & 7) + (rnd() & 7) + (rnd() & 0xF) + 0x14));
    }
    // 0x1C6D8C: AI+0x74 / AI+0x78.
    const u32 df2 = rd8(ram, D + 0x30);
    wr32(ram, AI + 0x74, df2 != 0 ? 1u : 0u);
    u32 v78 = 0;
    if ((rd32(ram, D + 0x4) & 0x00200000u) && (rd32(ram, D + 0x8) & 0x00200000u))
        v78 = (s32(rd8(ram, D + 0x31)) >= s32(s16(rd16(ram, SELF + 0x94)))) ? 1u : 0u;
    wr32(ram, AI + 0x78, v78);
    // 0x1C6DF0: the context history array.
    if (rd32(ram, AI + 0x28C) != 0 && rd8(ram, E + 0x30) != 0 && (rd32(ram, E + 8) & 0x00400000u) == 0) {
        for (s32 k = 20; k >= 1; k--)
            wr32(ram, AI + 0x2C0 + 4 * u32(k), rd32(ram, AI + 0x2C0 + 4 * u32(k - 1)));
        wr32(ram, AI + 0x2C0, E);
    }
    ai_context_count_1d3528(ram, AI, CORE);
    wr32(ram, AI + 0x278, E);
    if (rd8(ram, SELF + 0x173) != 0)
        wr32(ram, AI + 0x268, 0); // the bnel delay slot runs only when lbu SELF+0x173 != 0
    // 0x1C6E8C: the demo-only aim tail.
    if (!demo_active(ram))
        return 0;
    const u32 x = rd32(ram, CORE + 0x20);
    u32 y;
    if (ee::compare(rd32(ram, 0x355130), x) < 0)
        y = ee::sub(x, rd32(ram, 0x355134));
    else if (ee::compare(x, rd32(ram, 0x355138)) < 0)
        y = ee::add(x, rd32(ram, 0x35513C));
    else
        y = x;
    if (ee::compare(y, 0u) < 0)
        y = ee::add(y, rd32(ram, 0x355140));
    const s32 q = ee::to_int(ee::div(ee::mul(y, rd32(ram, 0x355144)), rd32(ram, 0x355148)));
    const s32 dy = ee::to_int(ee::sub(rd32(ram, SELF + 0xE00), rd32(ram, CORE + 0xE00)));
    const s32 dz = ee::to_int(ee::sub(rd32(ram, SELF + 0xE08), rd32(ram, CORE + 0xE08)));
    const u32 ang = sdk::atan2f(ee::from_int(dy), ee::from_int(dz));
    const s32 s0v = (q << 16 >> 16) - (ee::to_int(ee::mul(ang, rd32(ram, 0x35514C))) << 16 >> 16);
    // The bgez at 0x1C6F88 targets the 0x428 store, so both paths store it: the value when
    // nonnegative, its complement when negative (the sh 0x42A is the branch delay slot).
    wr16(ram, AI + 0x42A, u16(s0v));
    const s32 aim = s32(s16(u16(s0v)));
    wr16(ram, AI + 0x428, u16(aim < 0 ? ~aim : aim));
    // 0x1C6F98: the recorder gate.
    if (rd8(ram, rd32(ram, CORE + 0x68) + 0x27D) >= 0xA) {
        wr16(ram, AI + 0x42A, 0);
        wr16(ram, AI + 0x428, 0);
        return 0;
    }
    static constexpr u32 kIds[] = {0x8001, 0x8004, 0x8005, 0x8006, 0x8007, 0x8008,
                                   0x8009, 0x800A, 0x800B, 0x800C, 0x800D, 0x800E};
    bool matched = false;
    for (const u32 id : kIds) {
        if (moveset_record_alt(ram, CORE, id) == rd32(ram, CORE + 0xC0)) {
            matched = true;
            break;
        }
    }
    if (matched && rd32(ram, CORE + 0x68) == SELF) {
        wr16(ram, AI + 0x42A, 0);
        wr16(ram, AI + 0x428, 0);
        return 0;
    }
    if (rd32(ram, 0x2A8BF8) != 9 || rd32(ram, 0x357D44) != 0x13)
        return 0;
    wr16(ram, AI + 0x42A, 0);
    wr16(ram, AI + 0x428, 0);
    return 0;
}

u32 ai_state_set_1c53f8(std::span<u8> ram, u32 core) {
    const u32 id = rd16(ram, rd32(ram, core + 0xC0) + 0x14);
    if (id - 0x13Cu < 2u)
        return 1;
    static constexpr u32 kIds[] = {0xB7u,   0x163u,  0x9E0Eu, 0x9E0Fu, 0x91B3u, 0x91B4u,
                                   0x3D70u, 0x3D71u, 0x3685u};
    for (const u32 v : kIds)
        if (id == v)
            return 1;
    return 0;
}

u32 ai_flag_test_1ca0e0(std::span<u8> ram, u32 ai, u32 core, u32 param) {
    // 0x1CA0FC: with lw AI+0x29C clear, or the timer at/over 0xB87, or lh core+0x82 at or
    // over 0x5000, or lw AI+0x90 set, the function returns 0 without testing anything.
    if (rd32(ram, ai + 0x29C) == 0 || sdk::fptoui_sat(rd32(ram, 0x357858)) >= 0xB87u ||
        s32(s16(rd16(ram, core + 0x82))) >= 0x5000 || rd32(ram, ai + 0x90) != 0)
        return 0;
    return ai_move_flag_test(ram, rd32(ram, core + 0xC0), rd32(ram, ai + 0x1C), param);
}

u32 ai_arm_idle_1d2a50(std::span<u8> ram, u32 ai) {
    const u32 v = ((rd16(ram, ai + 4) & 1u) ^ rd32(ram, ai)) == 0u ? 0u : 0x2000u;
    wr32(ram, ai + 0x64, 0xFFFFFFFFu);
    wr32(ram, ai + 0x54, 0x28);
    wr32(ram, ai + 0x48, 0);
    wr32(ram, ai + 0x44, 0);
    return v;
}

namespace {

// The 58 opponent context state ids for which the binary-search tree at 0x1D1734..0x1D1A50
// of 0x1D1360 returns 1 (extracted by running every 16-bit id through the tree). Sorted.
constexpr u16 kStateIdSet_1d1360[] = {
    0x0135, 0x014D, 0x014E, 0x037E, 0x0D53, 0x0D54, 0x0FD4, 0x194C, 0x194D, 0x1C46,
    0x2549, 0x254A, 0x28E3, 0x315B, 0x315C, 0x3899, 0x3D55, 0x3D56, 0x3FE4, 0x493E,
    0x493F, 0x4BC2, 0x555C, 0x555D, 0x5839, 0x613E, 0x613F, 0x6394, 0x6D58, 0x6DA9,
    0x6DAA, 0x6FFA, 0x7933, 0x7934, 0x7B3B, 0x8537, 0x8538, 0x871F, 0x916F, 0x9170,
    0x9382, 0x9D64, 0x9D65, 0x9FB7, 0xA91C, 0xA93E, 0xA93F, 0xAB36, 0xB53F, 0xB540,
    0xB78A, 0xC1BF, 0xC1C0, 0xC3A3, 0xCD5A, 0xCD5B, 0xCF22, 0xCF23,
};

// The per-character row of the table at 0x30BDD0 (16 bytes per character id).
u32 char_row_30bdd0(std::span<u8> ram, u32 self, u32 off) {
    return rd32(ram, 0x30BDD0u + (u32(s32(s16(rd16(ram, self + 0x40)))) << 4) + off);
}

} // namespace

s32 ai_state_pick_1d1360(std::span<u8> ram, u32 ai, u32 self, u32 core) {
    // 0x1D136C: the demo gate (the 0x1C6200 pair, but the < test picks the 0x42C check).
    // Both arms converge at 0x1D1398, so the core+0x14C check runs for every demo frame.
    if (demo_active(ram)) {
        if (s32(s16(rd16(ram, ai + 0x428))) >= 0x1C71 && rd32(ram, ai + 0x42C) == 0)
            return 0;
        if (s16(rd16(ram, core + 0x14C)) != 0)
            return 0;
    }
    if (rd16(ram, self + 0x2E4) < 0x5Au && ai_self_scripted_1b3f80(ram, self) == 0)
        return 0;

    // 0x1D13C8: the state gates. With lw AI+0x2B0 < 0 and lw AI+0xC0 == 0 the 0x1C53C8 gate
    // is skipped and AI+0x94 decides; otherwise a failing 0x1C53C8 needs a demo and the
    // 0x1C5470 gate, or the pick is 0.
    u32 v0;
    if (s32(rd32(ram, ai + 0x2B0)) < 0 && rd32(ram, ai + 0xC0) == 0) {
        v0 = rd32(ram, ai + 0x94); // the beql delay slot reloads AI+0x94
        goto L1414;
    }
    if (ai_state_set_1c53c8(ram, core) != 0) {
        v0 = rd32(ram, ai + 0x94);
        goto L1414;
    }
    if (demo_active(ram) == 0)
        return 0;
    if (ai_state_set_1c5470(ram, core) == 0)
        return 0;
    v0 = rd32(ram, ai + 0x94);
L1414:
    if (v0 != 0) {
        v0 = rd32(ram, ai + 0xF0);
        goto L1430;
    }
    if (rd32(ram, ai + 0x74) != 0) {
        v0 = rd32(ram, ai + 0xF0);
        goto L1430;
    }
    return 2;
L1430:
    if (v0 == 0) {
        if (rd32(ram, ai + 0x29C) == 0)
            return 0;
        if (s32(rd32(ram, ai + 0x1C)) >= 4)
            return 0;
    }
    // 0x1D1454: the opponent stance decides whether AI+0xF0 becomes 2.
    {
        const u32 opp = rd32(ram, core + 0xC0);
        if ((rd8(ram, opp + 0x30) != 0 &&
             s32(rd8(ram, opp + 0x31)) < s32(s16(rd16(ram, core + 0x94)))) ||
            s16(rd16(ram, core + 0x88)) == 2) {
            wr32(ram, ai + 0xF0, 2);
            v0 = 2;
        } else {
            v0 = rd32(ram, ai + 0xF0);
        }
    }
    if (v0 != 0) {
        v0 = rd32(ram, ai + 0xC8);
        goto L1504;
    }
    // 0x1D14A0: states 0x607/0x706, bit 21 of AI+0x32C or the 0x6DB9 state id all take the
    // draw; only with all three clear is the rand draw at 0x1D14DC skipped.
    {
        const u32 st = rd32(ram, ai + 0x330);
        if (st != 0x607u && st != 0x706u && (rd32(ram, ai + 0x32C) & 0x00200000u) == 0 &&
            rd16(ram, rd32(ram, core + 0xC0) + 0x14) != 0x6DB9u) {
            v0 = rd32(ram, ai + 0xC8);
            goto L1504;
        }
    }
    if (s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x374))))
        wr32(ram, ai + 0xF0, 1);
    v0 = rd32(ram, ai + 0xC8);
L1504:
    if (s32(v0) >= 0) {
        v0 = rd32(ram, ai + 0x298);
        goto L1528;
    }
    if (rd32(ram, ai + 0xF0) == 2) {
        v0 = rd32(ram, ai + 0x298);
        goto L1528;
    }
    if (rd32(ram, ai + 0xF0) != 0)
        return 4;
    v0 = rd32(ram, ai + 0x298);
L1528:
    if ((v0 - 8u) < 2u) {
        // 0x1D1534: with AI+0x324 and lbu self+0x261 clear, the 0x30BDD0 row word 0 gates a
        // passing 0x1CA0E0 rand test that returns 6.
        if (rd32(ram, ai + 0x324) == 0 && rd8(ram, self + 0x261) == 0 &&
            char_row_30bdd0(ram, self, 0) != 0 && rd8(ram, core + 0x261) == 0 &&
            ai_flag_test_1ca0e0(ram, ai, core, 0) != 0 &&
            s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x394))))
            return 6;
    }
    if (s16(rd16(ram, self + 0x40)) != 9) {
        v0 = rd32(ram, ai + 0x298);
        goto L1628;
    }
    // 0x1D15C0: character 9 needs lw AI+0x298 in [0x16, 0x1B) with AI+0x324 and
    // lbu self+0x261 clear, then the same 0x1CA0E0 rand gate.
    {
        const s32 n = s32(rd32(ram, ai + 0x298));
        if (n >= 0x1B || n < 0x16 || rd32(ram, ai + 0x324) != 0 ||
            rd8(ram, self + 0x261) != 0) {
            v0 = rd32(ram, ai + 0x298);
            goto L1628;
        }
        if (ai_flag_test_1ca0e0(ram, ai, core, 0) != 0 &&
            s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x394))))
            return 7;
        v0 = rd32(ram, ai + 0x298);
    }
L1628:
    // 0x1D1628: lw AI+0x298 in [4, 0xB) with AI+0x324, both +0x261 bytes clear and a passing
    // 0x1CA0E0 rand gate selects on the state: the 0x412/0x217/0x607/0x706 set checks the
    // 0x30BDD0 row word 4 (return 8), state 0x10F checks word 8 (return 9).
    if ((v0 - 4u) < 7u && rd32(ram, ai + 0x324) == 0 && rd8(ram, self + 0x261) == 0 &&
        rd8(ram, core + 0x261) == 0 && ai_flag_test_1ca0e0(ram, ai, core, 0) != 0 &&
        s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x394)))) {
        u32 st = rd32(ram, ai + 0x330);
        if (st == 0x412u || st == 0x217u || st == 0x607u || st == 0x706u) {
            if (char_row_30bdd0(ram, self, 4) != 0)
                return 8;
            st = rd32(ram, ai + 0x330);
        }
        if (st == 0x10Fu && char_row_30bdd0(ram, self, 8) != 0)
            return 9;
    }
    v0 = rd32(ram, ai + 0x328);
    if ((v0 & 0x00400000u) != 0) {
        // 0x1D172C: the binary-search tree over the opponent context state id.
        if (std::binary_search(std::begin(kStateIdSet_1d1360), std::end(kStateIdSet_1d1360),
                               rd16(ram, rd32(ram, core + 0xC0) + 0x14)) &&
            s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x374))))
            return 1;
        v0 = rd32(ram, ai + 0x328);
    }
    // 0x1D1A84: bit 22 with lw AI+0x298 < 0x1E arms AI+0xE8 = 2 on a passing draw.
    if ((v0 & 0x00400000u) != 0 && s32(rd32(ram, ai + 0x298)) < 0x1E &&
        s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x398)))) {
        wr32(ram, ai + 0xE8, 2);
        return 2;
    }
    // 0x1D1AC4: the watch block.
    if (ai_mode_gate_1d0da0(ram, ai) != 0) {
        if (rd32(ram, ai + 0x90) != 0)
            return 0;
        if (rd32(ram, ai + 0x74) != 0)
            return 0;
        if (rd32(ram, ai + 0xE8) != 0)
            return 2;
        if (s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x356)))) {
            wr32(ram, ai + 0xE8, 5);
            return 2;
        }
        if (ai_context_count_1d3528(ram, ai, core) >= s32(s16(rd16(ram, ai + 0x3A8))) &&
            s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x3AA)))) {
            wr32(ram, ai + 0xE8, 5);
            return 2;
        }
        if (s32(rd32(ram, ai + 0x2A0)) >= 0x1F &&
            s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x358)))) {
            wr32(ram, ai + 0xE8, 5);
            return 2;
        }
    }
    // 0x1D1B9C/0x1D1C18: two demo-gated blocks whose guard - bit 31 of
    // (lw(lw core+0xC0 + 0x28) & 0x7FFFFFFF) - is always clear, so the bodies never run in
    // the original. Ported for fidelity (0x197B18 is the plain getter lw 0x357D68).
    if (demo_active(ram)) {
        const u32 x = rd32(ram, rd32(ram, core + 0xC0) + 0x28);
        if (((x & 0x7FFFFFFFu) & 0x80000000u) != 0 && ai_state_set_1c53f8(ram, core) != 0) {
            sdk::rand_lcg(ram);
            const u32 g = rd32(ram, 0x357D68);
            const u32 d = 17u - g;
            if ((d == 0 ? g : g % d) == 0 && rd32(ram, 0x357D68) != 0) // divu: hi = g on d == 0
                return 2;
        }
    }
    if (demo_active(ram)) {
        const u32 x = rd32(ram, rd32(ram, core + 0xC0) + 0x28);
        if (((x & 0x7FFFFFFFu) & 0x80000000u) != 0 && ai_state_set_1c53f8(ram, core) == 0) {
            sdk::rand_lcg(ram);
            const u32 s0 = rd32(ram, 0x357D68);
            if (u32(6 - s32(s0)) < 4) {
                if ((s0 & 3u) == 0 && rd32(ram, 0x357D68) != 0)
                    return 2;
            } else {
                const u32 d = u32(6 - s32(rd32(ram, 0x357D68)));
                if ((d == 0 ? s0 : s0 % d) == 0 && rd32(ram, 0x357D68) != 0)
                    return 2;
            }
        }
    }
    // 0x1D1CB8: the AI+0x288 draws.
    if (s32(rd32(ram, ai + 0x94)) >= 9 && (sdk::rand_lcg(ram) & 0x1Fu) == 0)
        return 1;
    if (rd32(ram, ai + 0x288) != 0 && (sdk::rand_lcg(ram) & 0xFu) == 0)
        return 1;
    // 0x1D1D00: rand % 2 + 5 - lw AI+0x3C4 < ai_context_count_1d3528.
    {
        const s32 cnt = ai_context_count_1d3528(ram, ai, core);
        const s32 r = s32(sdk::rand_lcg(ram));
        const s32 rem = r - (((r + (r >> 31)) >> 1) << 1); // r mod 2
        if (rem + 5 - s32(rd32(ram, ai + 0x3C4)) < cnt)
            return 1;
    }
    // 0x1D1D40: the 0x27C mirror test, then the rand-gated 0x35C/0x35A checks.
    v0 = rd32(ram, ai + 0xC0);
    if (rd32(ram, core + 0xC0) == rd32(ram, ai + 0x27C) && v0 == 0 &&
        s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x35C))))
        return 1;
    if (v0 != 0) {
        v0 = rd32(ram, ai + 0x2A0);
        goto L1DD4;
    }
    if (s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x35A)))) {
        if (rd32(ram, ai + 0x330) != 0x412u)
            return 1;
        if ((sdk::rand_lcg(ram) & 0x3Fu) == 0)
            return 0xA;
        return 1;
    }
    v0 = rd32(ram, ai + 0x2A0);
L1DD4:
    if (s32(v0) < 0x1F) {
        v0 = rd32(ram, ai + 0x298);
        goto L1E2C;
    }
    if (s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x35C)))) {
        if (rd32(ram, ai + 0x330) != 0x412u)
            return 1;
        if ((sdk::rand_lcg(ram) & 0x3Fu) == 0)
            return 0xA;
        return 1;
    }
    v0 = rd32(ram, ai + 0x298);
L1E2C:
    // 0x1D1E2C: the 0x412 tail.
    if ((v0 - 9u) >= 3u)
        return 0;
    // a0 reaches 0x1D1E5C as lw AI+0x27C when the lh self+0x82 test fails (the delay slot
    // at 0x1D1E48 only reloads v1); with lh self+0x82 < 0x4000 it is the cleared bit 22 of
    // lw AI+0x320.
    {
        const bool go = s32(s16(rd16(ram, self + 0x82))) < 0x4000
                            ? (rd32(ram, ai + 0x320) & 0x00400000u) == 0
                            : rd32(ram, ai + 0x27C) != 0;
        if (!go)
            return 0;
    }
    if (rd32(ram, ai + 0x1C) != 2)
        return 0;
    if (((rd32(ram, ai + 0x320) ^ 1u) & 1u) == 0)
        return 0;
    if (rd8(ram, self + 0x261) != 0)
        return 0;
    if (rd32(ram, ai + 0x74) != 0)
        return 0;
    if (rd32(ram, ai + 0x330) != 0x412u)
        return 0;
    if (s32(sdk::rand_lcg(ram) & 0xFFFu) < s32(s16(rd16(ram, ai + 0x35E))))
        return 5;
    return 0;
}

namespace {

// The AI+0xF0 machine of case 4 (0x1D2384..0x1D2770). `s0` is the fptoui_sat value of the
// f32 global 0x357858; character 4 (s16 core+0x40 == 4) re-keys it by -0x15E. F0 in {1,2}
// or F0-1 >= 8 returns 0; F0-1 >= 2 with s0 >= 0xB87 clears AI+6/AI+0xF0 and returns 1.
// The cases re-test s0 < 0xB87 (e.g. the slti at 0x1D2490) but the gate above makes those
// tests always true, so their false arms are unreachable and not ported.
s32 ai_f0_machine_1d2190(std::span<u8> ram, u32 ai, u32 self, u32 core, s32 s0, ReqEval eval) {
    using ScanCb = std::function<s32(u32, u32)>;
    const ScanCb cb_1ca3b8 = [&](u32 e, u32) { return ai_entry_test_1ca3b8(ram, ai, e); };
    const ScanCb cb_1cad48 = [&](u32 e, u32) { return ai_entry_test_1cad48(ram, e); };
    const ScanCb cb_zero = [](u32, u32) { return 0; }; // 0x1CAD78

    if ((s16(rd16(ram, core + 0x40)) ^ 4) == 0)
        s0 -= 0x15E;
    const u32 f0m1 = rd32(ram, ai + 0xF0) - 1u;
    if (f0m1 < 2u)
        return 0;
    if (s0 >= 0xB87) {
        wr16(ram, ai + 6, 0);
        wr32(ram, ai + 0xF0, 0);
        return 1;
    }
    switch (f0m1) {
    case 2: { // 0x1D23EC: arm the idle timers, then the stance/state split.
        wr32(ram, ai + 0x54, 0x28);
        wr32(ram, ai + 0x48, 0);
        wr32(ram, ai + 0x44, 0);
        wr32(ram, ai + 0x64, 0xFFFFFFFFu);
        const u32 opp = rd32(ram, core + 0xC0);
        if (rd8(ram, opp + 0x30) != 0 &&
            s32(rd8(ram, opp + 0x31)) < s32(s16(rd16(ram, core + 0x94))))
            return 0;
        const s32 n298 = s32(rd32(ram, ai + 0x298));
        if (n298 < 9) {
            wr16(ram, ai + 6, s32(s16(rd16(ram, core + 0x82))) < 0x4000 ? 0x8000 : 0);
            return 1;
        }
        if (n298 < 0x1D) {
            if (s32(rd32(ram, ai + 0x18)) >= 3) {
                if (!(s32(s16(rd16(ram, core + 0x82))) < 0x4000))
                    return 0;
                wr16(ram, ai + 6, 0x8000);
                wr32(ram, ai + 0xF0, 4);
                return 1;
            }
            if (ai_queue_scan(ram, ai, cb_1ca3b8) <= 0)
                return 1;
            wr32(ram, ai + 0x8C, 0xFFFFFFFFu);
            return 0;
        }
        if (s32(rd32(ram, ai + 0x18)) < 3)
            return ai_queue_scan(ram, ai, cb_1ca3b8) > 0 ? 0 : 1;
        wr16(ram, ai + 6, u16(ai_arm_idle_1d2a50(ram, ai))); // the sh runs before the draw
        wr32(ram, ai + 0x8C, sdk::rand_lcg(ram) & 0xFu);
        return 1;
    }
    case 3: { // 0x1D2514: arm the idle timers, then the frame/AI+0x1C gate.
        wr32(ram, ai + 0x64, 0xFFFFFFFFu);
        wr32(ram, ai + 0x54, 0x28);
        wr32(ram, ai + 0x48, 0);
        wr32(ram, ai + 0x44, 0);
        if (!(s32(s16(rd16(ram, core + 0x82))) < 0x4001 ||
              s32(rd32(ram, ai + 0x1C)) < 2)) {
            wr16(ram, ai + 6, 0x2000);
            return 1;
        }
        if (s32(rd32(ram, ai + 0x298)) < 9 || s32(rd32(ram, ai + 0x18)) >= 2) {
            ai_install_direction(ram, ai, 0x356198);
            return 1;
        }
        if (ai_queue_scan(ram, ai, cb_1ca3b8) <= 0)
            return 1;
        wr32(ram, ai + 0x8C, 0xFFFFFFFFu);
        return 0;
    }
    case 4: { // 0x1D25C4: the bit-22/rand-7 guard, then the direction pick.
        if ((rd32(ram, ai + 0x320) & 0x00400000u) != 0) {
            wr16(ram, ai + 6, 0x2000);
            return 0;
        }
        if ((sdk::rand_lcg(ram) & 7u) != 0) {
            wr16(ram, ai + 6, 0x2000);
            return 0;
        }
        if (s32(rd32(ram, ai + 0x298)) < 7) {
            wr16(ram, ai + 6, 0x2000);
            return 0;
        }
        if (s32(s16(rd16(ram, core + 0x82))) >= 0x4000)
            wr32(ram, ai + 0xF0, 3);
        ai_direction_pick_1d2ae0(ram, ai, self, core, -1);
        return 1;
    }
    case 5: { // 0x1D2634: arm the idle timers, then the state-window split.
        wr32(ram, ai + 0x54, 0x28);
        wr32(ram, ai + 0x64, 0xFFFFFFFFu);
        wr32(ram, ai + 0x48, 0);
        wr32(ram, ai + 0x44, 0);
        const s32 n298 = s32(rd32(ram, ai + 0x298));
        if (n298 >= 0x1D) {
            wr16(ram, ai + 6, s32(rd32(ram, ai + 0x1C)) <= 0 ? 0 : 0x8000);
            return 1;
        }
        if (s32(rd32(ram, ai + 0x1C)) < 2 && n298 >= 8) {
            wr32(ram, ai + 0x64, 0x14);
            wr16(ram, ai + 6, 0x3000);
            return 1;
        }
        ai_install_direction(ram, ai, 0x356198);
        return 1;
    }
    case 7: { // 0x1D26B4: the 0x30BDD0 word-0 gate, then the scans and the queue pick.
        if (char_row_30bdd0(ram, self, 0) == 0) {
            wr32(ram, ai + 0xF0, 1);
            return 0;
        }
        wr32(ram, ai + 0x54, 0x28);
        wr32(ram, ai + 0x64, 0xFFFFFFFFu);
        wr32(ram, ai + 0x48, 0);
        wr32(ram, ai + 0x44, 0);
        const s32 n298 = s32(rd32(ram, ai + 0x298));
        if (n298 >= 0x1D) {
            wr16(ram, ai + 6, s32(rd32(ram, ai + 0x1C)) <= 0 ? 0 : 0x8000);
            return 1;
        }
        if (s32(rd32(ram, ai + 0x1C)) >= 3 || n298 >= 8)
            ai_queue_scan(ram, ai, cb_1cad48);
        else
            ai_queue_scan(ram, ai, cb_zero);
        ai_queue_pick(ram, ai, self);
        return 1;
    }
    default:
        return 0; // F0-1 in {0, 1, 6} or >= 8 reach 0x1D276C
    }
}

} // namespace

s32 ai_fight_dispatch_1d2190(std::span<u8> ram, u32 ai, u32 self, u32 core, ReqEval eval) {
    using ScanCb = std::function<s32(u32, u32)>;
    const ScanCb cb_1cacc8 = [&](u32 e, u32) { return ai_entry_test_1cacc8(ram, e); };
    const ScanCb cb_1ca4b0 = [&](u32 e, u32) { return ai_entry_test_1ca4b0(ram, ai, e, eval); };
    const ScanCb cb_1cab78 = [&](u32 e, u32) { return ai_entry_test_1cab78(ram, ai, e, eval); };
    const ScanCb cb_1caaa8 = [&](u32 e, u32) {
        return ai_entry_test_1caaa8(ram, ai, self, core, e, eval);
    };
    const ScanCb cb_1cac38 = [&](u32 e, u32) { return ai_entry_test_1cac38(ram, ai, e); };
    const ScanCb cb_zero = [](u32, u32) { return 0; }; // 0x1CAD78 and 0x1CAD80 are zero stubs

    s32 s0 = 0;
    s32 s1 = 0;

    // The shared tail at 0x1D280C: return the staged flag; when it is set and the scan count
    // is positive, fire a random queue entry and arm the idle timers on success.
    const auto tail_280c = [&]() -> s32 {
        if (s1 == 0)
            return 0;
        if (s0 <= 0)
            return s1;
        if (ai_queue_pick(ram, ai, self) >= 0) {
            wr32(ram, ai + 0x64, 0xFFFFFFFFu);
            wr32(ram, ai + 0x54, 0x28);
            wr32(ram, ai + 0x48, 0);
            wr32(ram, ai + 0x44, 0);
        }
        return s1;
    };

    switch (u32(ai_state_pick_1d1360(ram, ai, self, core))) {
    case 1: {
        // 0x1D2204: scan with 0x1CA4B0 (no watch) or 0x1CAB78/0x1CAAA8 (watch).
        s0 = ai_queue_scan(ram, ai, rd32(ram, ai + 0x29C) != 0
                                             ? ((rd32(ram, ai + 0x330) == 0x607u ||
                                                 rd32(ram, ai + 0x330) == 0x706u ||
                                                 (rd32(ram, ai + 0x32C) & 0x00200001u) != 0)
                                                    ? cb_1cab78
                                                    : cb_1caaa8)
                                             : cb_1ca4b0);
        if (rd32(ram, ai + 0x330) != 0x412u) {
            s1 = s0 > 0 ? 1 : 0;
            return tail_280c();
        }
        s0 += ai_queue_scan(ram, ai, cb_1cac38);
        s1 = s0 > 0 ? 1 : 0;
        return tail_280c();
    }
    case 2: {
        // 0x1D228C: the queue behaviour decides.
        s0 = ai_queue_behaviour_1cafc0(ram, ai, self, core);
        if (s0 == 0) {
            wr16(ram, ai + 6, u16(ai_self88_arm(ram, ai, self)));
            return 1;
        }
        if (s0 != -1) {
            s1 = 1;
            return tail_280c();
        }
        return 1;
    }
    case 4: {
        // 0x1D22C8: with lw AI+0x2BC == 0, stage AI+0xF0 from the timer/state before the
        // switch: state 0x6DB9 arms 5; else lw AI+0x18 >= 3 or a draw under lh AI+0x380
        // picks from the 0x30C460 table, and a failing draw arms 3.
        if (rd32(ram, ai + 0x2BC) != 0)
            return 0;
        const s32 timer = s32(sdk::fptoui_sat(rd32(ram, 0x357858)));
        if (rd32(ram, ai + 0xF0) == 1) {
            if (rd16(ram, rd32(ram, core + 0xC0) + 0x14) == 0x6DB9u) {
                wr32(ram, ai + 0xF0, 5);
            } else {
                bool pick = s32(rd32(ram, ai + 0x18)) >= 3;
                if (!pick)
                    pick = s32(sdk::rand_lcg(ram) & 0xFFFu) <
                           s32(s16(rd16(ram, ai + 0x380)));
                if (pick) {
                    static constexpr u32 kPick[] = {5, 3, 5, 4, 3, 4, 3}; // 0x30C460
                    wr32(ram, ai + 0xF0, kPick[sdk::rand_pick(ram, 7)]);
                } else {
                    wr32(ram, ai + 0xF0, 3);
                }
            }
        }
        return ai_f0_machine_1d2190(ram, ai, self, core, timer, eval);
    }
    case 5:
        ai_direction_pick_1d2ae0(ram, ai, self, core, -1);
        wr32(ram, ai + 0x8C, rd32(ram, ai + 0x8C) - 10u);
        return 1;
    case 6:
    case 7:
        s0 = ai_queue_scan(ram, ai, cb_zero); // 0x1CAD78 / 0x1CAD80 are zero stubs
        s1 = s0 > 0 ? 1 : 0;
        return tail_280c();
    case 8:
        ai_install_direction(ram, ai, char_row_30bdd0(ram, self, 4));
        return 1;
    case 9:
        ai_install_direction(ram, ai, char_row_30bdd0(ram, self, 8));
        return 1;
    case 10:
        s0 = ai_queue_scan(ram, ai, cb_1cacc8);
        if (s0 > 0) {
            wr32(ram, ai + 0x8C, 0xFFFFFFFFu);
            wr32(ram, ai + 0xD8, 1);
            s1 = 1;
        }
        return tail_280c();
    default:
        return 0;
    }
}

s32 ai_reaction_delay_1d02e0(std::span<u8> ram, u32 ai) {
    // 0x1D02EC: one second-LCG draw, a1 = ((rand + state) & 0x7FFF) * 0x1000 >> 15 = x >> 3.
    const s32 a1 = sdk::rand_pick(ram, 0x1000);

    // The 0x1D0588 tail: codes 3 and 6 pass one rand gate vs lh AI+0x380, drawn when
    // lw AI+0x32C has bit 15 or lw AI+0x330 is set; the movn zeroes the code on a hit.
    const auto tail588 = [&](s32 s0) {
        if (s0 != 3 && s0 != 6)
            return s0;
        if ((rd32(ram, ai + 0x32C) & 0x8000u) == 0 && rd32(ram, ai + 0x330) == 0)
            return s0;
        return s32(sdk::rand_lcg(ram) & 0xFFF) >= s32(s16(rd16(ram, ai + 0x380))) ? s0 : 0;
    };
    // The 0x1D0558 tail: codes 3 and 6 first pass the lh AI+0x386 gate (zeroing on a miss).
    const auto tail558 = [&](s32 s0) {
        if (s0 == 3 || s0 == 6)
            s0 = s32(sdk::rand_lcg(ram) & 0xFFF) < s32(s16(rd16(ram, ai + 0x386))) ? s0 : 0;
        return tail588(s0);
    };

    if (s32(rd32(ram, ai + 0x8C)) <= 0x23) {
        // 0x1D0354: the lw AI+0x18 switch, table 0x30C340 = {37C, 37C, 390, 3D8, 3EC, 410}.
        const s32 idx = s32(rd32(ram, ai + 0x18));
        if (u32(idx) >= 6)
            return 0;
        switch (idx) {
        case 0:
        case 1: // 0x1D037C
            return tail588(a1 > 0x13 ? 0 : 3);
        case 2: // 0x1D0390
            if (a1 < 0x7A)
                return tail588(5);
            if (a1 < 0x1EB)
                return tail588(1);
            if (a1 < 0x214)
                return tail588(3);
            return tail588(a1 < s32(s16(rd16(ram, ai + 0x35E))) * 4096 / 1000 ? 8 : 0);
        case 3: // 0x1D03D8
            if (a1 < 0x666)
                return tail588(2);
            return tail588(a1 < 0xB33 ? 1 : 0);
        case 4: // 0x1D03EC
            if (a1 < 0xCC)
                return tail588(2);
            return tail588(a1 > 0x598 ? 1 : 4);
        default: // 5, 0x1D0410: the beqz delay slot arms s0 = 4 for every path but one.
            if (s32(rd32(ram, ai + 0x30)) < 0x2D1 && rd32(ram, ai + 0x294) == 0 && a1 >= 0x11E)
                return tail588(1);
            return tail588(4);
        }
    }
    // 0x1D043C: the lw AI+0x1C switch, table 0x30C360 = {464, 464, 47C, 494, 4E4, 510}.
    const s32 idx = s32(rd32(ram, ai + 0x1C));
    if (u32(idx) >= 6)
        return 0;
    switch (idx) {
    case 0:
    case 1: // 0x1D0464: the 0x1D0550 movn keys on the carried v0 = 0x332.
        return tail558(a1 < 0x199 ? 6 : (a1 > 0x332 ? 0 : 3));
    case 2: // 0x1D047C: the carried v0 is 0x16F here.
        return tail558(a1 < 0x28 ? 2 : (a1 > 0x16F ? 0 : 3));
    case 3: // 0x1D0494
        if (a1 < 0x1EB)
            return tail558(2);
        if (a1 < 0x214)
            return tail558(5);
        if (a1 < 0x218)
            return tail558(3);
        if (a1 < 0x22D)
            return tail558(1);
        if (a1 < 0x241)
            return tail558((rd32(ram, ai + 0x320) & 2u) != 0 ? 8 : 0);
        return tail558(0);
    case 4: // 0x1D04E4
        if (a1 < 0x80)
            return tail558(2);
        if (a1 < 0x90)
            return tail558(5);
        if (a1 < 0xC0)
            return tail558(8);
        return tail558(a1 < 0x3C0 ? 1 : 0);
    default: // 5, 0x1D0510: the beqz delay slot arms s0 = 4 for the first three paths.
        if (s32(rd32(ram, ai + 0x30)) >= 0x2D1 || rd32(ram, ai + 0x294) != 0 || a1 < 0x51)
            return tail558(4);
        if (a1 < 0xCC)
            return tail558(2);
        if (a1 < 0x400)
            return tail558(1);
        return tail558(a1 > 0x5EA ? 0 : 5);
    }
}

u32 ai_side_flag_1d2bb8(std::span<u8> ram, u32 ai, u32 self, u32 core, s32 param) {
    // 0x1D2BE4: the distance flag (delay slot of the bne, always runs).
    const bool closer = s32(rd32(ram, core + 0xDA8)) < s32(rd32(ram, self + 0xDA8));
    u32 v;
    if (param != -1) {
        v = param == 1 ? 0x1000u : 0x4000u;
    } else {
        // The a3 flag. lw AI+0x40C != 0 (0x1D2C0C): a3 = !(lh AI+0x41C < lh AI+0x41E) when
        // they differ (the b at 0x1D2C28 takes the slt delay slot), else a3 = !(lh AI+0x424
        // < lh AI+0x426). lw AI+0x410 != 0 (0x1D2C30): a3 = !(lh AI+0x41C < lh AI+0x41E).
        // Both clear (0x1D2C40): the lhu core+0x80 window test, else rand bit 4.
        u32 a3;
        if (rd32(ram, ai + 0x40C) != 0) {
            const s32 c = s16(rd16(ram, ai + 0x41C)), e = s16(rd16(ram, ai + 0x41E));
            const s32 lo = c != e ? c : s16(rd16(ram, ai + 0x424));
            const s32 hi = c != e ? e : s16(rd16(ram, ai + 0x426));
            a3 = lo < hi ? 0u : 1u;
        } else if (rd32(ram, ai + 0x410) != 0) {
            a3 = s16(rd16(ram, ai + 0x41C)) < s16(rd16(ram, ai + 0x41E)) ? 0u : 1u;
        } else {
            const u32 t0 = rd16(ram, core + 0x80);
            if (u32(t0 - 0x101u) < 0x7EFFu)
                a3 = 0;
            else if (((t0 + 0x7FFFu) & 0xFFFFu) < 0x7EFEu)
                a3 = 1;
            else
                a3 = (sdk::rand_lcg(ram) >> 4) & 1u;
        }
        // 0x1D2C74: 0x1000 when a3 == closer (the s0 == 0 path inverts a3 first), else 0x4000.
        v = (a3 != 0) == closer ? 0x1000u : 0x4000u;
    }
    wr16(ram, ai + 6, u16(v));
    return v;
}

s32 ai_reaction_update_1d05f0(std::span<u8> ram, u32 ai, u32 self, u32 core) {
    const std::function<s32(u32, u32)> cb_1ca6f0 = [&](u32 e, u32) {
        return ai_entry_test_1ca6f0(ram, ai, e);
    };
    const std::function<s32(u32, u32)> cb_1cad30 = [&](u32 e, u32) {
        return ai_entry_test_1cad30(ram, e);
    };
    const std::function<s32(u32, u32)> cb_1cad48 = [&](u32 e, u32) {
        return ai_entry_test_1cad48(ram, e);
    };
    const std::function<s32(u32, u32)> cb_1cad60 = [&](u32 e, u32) {
        return ai_entry_test_1cad60(ram, e);
    };
    const std::function<s32(u32, u32)> cb_1cad88 = [&](u32 e, u32) {
        return ai_entry_test_1cad88(ram, e);
    };
    // 0x1D0600: a non-negative lw AI+0xC4 returns 0 before anything else.
    if (s32(rd32(ram, ai + 0xC4)) >= 0)
        return 0;

    // The 0x1D0658 arm: AI+0x64 = -1, AI+0x54 = 0x28, AI+0x48 = AI+0x44 = 0, then the
    // 0x1D0830 gate sees the fresh 0x28 and returns 0.
    const auto arm_idle = [&] {
        wr32(ram, ai + 0x64, 0xFFFFFFFFu);
        wr32(ram, ai + 0x54, 0x28);
        wr32(ram, ai + 0x48, 0);
        wr32(ram, ai + 0x44, 0);
        return 0;
    };
    // The 0x1D0A7C path: the side flag, then pick(0x14) + 0xE6 arms the 0x1C3440 timer
    // with a1 = 3 (0x1D0A94); 1.
    const auto side_path = [&] {
        ai_side_flag_1d2bb8(ram, ai, self, core, -1);
        ai_set_target_1c3440(ram, ai, s32(sdk::rand_pick(ram, 0x14)) + 0xE6, 3);
        return 1;
    };
    // The 0x1D0C18 tail: fire a random queue entry; 1 iff it did not fail.
    const auto fire_gate = [&] { return ai_queue_pick(ram, ai, self) >= 0 ? 1 : 0; };
    // The 0x1D09CC tail: AI+6 = 0x2000 when lw AI+0x4C <= 0 else 0x6000; 1.
    const auto store_2000_6000 = [&] {
        wr16(ram, ai + 6, u16(s32(rd32(ram, ai + 0x4C)) <= 0 ? 0x2000 : 0x6000));
        return 1;
    };

    // 0x1D0610: a negative lw AI+0x44 goes to the timer gate with v0 = lw AI+0x74. A
    // non-zero one leaves at 0x1D0804, whose delay slot zeroes v0, so it returns 0.
    if (s32(rd32(ram, ai + 0x44)) < 0) {
        if (rd32(ram, ai + 0x74) != 0)
            return 0;
        // 0x1D0808: any non-negative AI+0x68/0x64/0x60/0x54 returns 0 (0x64 twice).
        if (s32(rd32(ram, ai + 0x68)) >= 0 || s32(rd32(ram, ai + 0x64)) >= 0 ||
            s32(rd32(ram, ai + 0x60)) >= 0 || s32(rd32(ram, ai + 0x54)) >= 0)
            return 0;
        // 0x1D0848: the reaction-delay pick, jump table 0x30C380 =
        // {C10, 878, 8B0, AF4, 9E0, A18, AD4, C10, BBC, B58, BF0}.
        const s32 v1 = ai_reaction_delay_1d02e0(ram, ai);
        if (u32(v1) >= 0xB)
            return 0;
        switch (v1) {
        case 1: { // 0x1D0878
            const s32 scan = ai_queue_scan(ram, ai, cb_1cad30);
            if (rd32(ram, ai + 0x3CC) != 0)
                return side_path();
            if (scan > 0) {
                ai_set_timer_44(ram, ai, 0);
                return fire_gate();
            }
            [[fallthrough]];
        }
        case 2: { // 0x1D08B0 (also the 0x1D08B8 re-entry of case 1)
            if (rd32(ram, ai + 0x3CC) != 0)
                return side_path();
            const s32 v = s32(rd32(ram, ai + 0x18));
            if (v < 0 || v > 3)
                ai_set_timer_44(ram, ai, sdk::rand_pick(ram, 15) + 0xF);
            else if (v < 3)
                ai_set_timer_44(ram, ai, sdk::rand_pick(ram, 8) + 4);
            else
                ai_set_timer_44(ram, ai, sdk::rand_pick(ram, 10) + 0xA);
            return store_2000_6000();
        }
        case 3: // 0x1D0AF4
            ai_set_timer_44(ram, ai, sdk::rand_pick(ram, 5) + 0x14);
            wr16(ram, ai + 6, u16(s32(rd32(ram, ai + 0x4C)) <= 0 ? 0x8000 : 0xC000));
            return 1;
        case 4: { // 0x1D09E0
            const s32 scan = ai_queue_scan(ram, ai, cb_1cad30);
            if (rd32(ram, ai + 0x3CC) != 0)
                return side_path();
            if (scan > 0) {
                ai_set_target_1c3440(ram, ai, 0xFA, 2);
                return fire_gate();
            }
            ai_set_timer_44(ram, ai, sdk::rand_pick(ram, 0x14) + 0x28);
            return store_2000_6000();
        }
        case 5: // 0x1D0A18
            if (rd32(ram, ai + 0x3CC) != 0)
                return side_path();
            ai_set_timer_44(ram, ai, sdk::rand_pick(ram, 0x14) + 0x28);
            return store_2000_6000();
        case 6: { // 0x1D0AD4
            if (ai_queue_scan(ram, ai, cb_1cad48) <= 0) {
                ai_set_timer_44(ram, ai, sdk::rand_pick(ram, 5) + 0x14);
                wr16(ram, ai + 6, u16(s32(rd32(ram, ai + 0x4C)) <= 0 ? 0x8000 : 0xC000));
                return 1;
            }
            wr32(ram, ai + 0x54, 0x3C);
            return fire_gate();
        }
        case 8: // 0x1D0BBC
            if (s32(rd32(ram, ai + 0x1C)) < 3 && s32(rd32(ram, ai + 0x298)) < 0xB)
                return fire_gate();
            ai_direction_pick_1d2ae0(ram, ai, self, core, -1);
            return 1;
        case 9: // 0x1D0B58
            if (ai_queue_scan(ram, ai, cb_1cad60) <= 0)
                return 0;
            ai_set_timer_44(ram, ai, sdk::rand_pick(ram, 5) + 0x14);
            return fire_gate();
        case 10: // 0x1D0BF0
            if (s32(rd32(ram, ai + 0x54)) >= 0)
                return fire_gate();
            return ai_queue_scan(ram, ai, cb_1cad88) > 0 ? fire_gate() : 0;
        default: // 0 and 7 -> 0x1D0C10
            return 0;
        }
    }

    // 0x1D0618: with lw AI+0x18 <= 0 the idle timers arm and the gate returns 0.
    if (s32(rd32(ram, ai + 0x18)) <= 0)
        return arm_idle();

    // 0x1D0624: the rand vs lh AI+0x380 gate; a miss needs the 0x1CA0E0(1) flag test.
    if (s32(sdk::rand_lcg(ram) & 0xFFF) >= s32(s16(rd16(ram, ai + 0x380)))) {
        if (ai_flag_test_1ca0e0(ram, ai, core, 1) != 0)
            return arm_idle();
    }

    // 0x1D0678: the AI+0x48 staging machine (a1 = 2).
    const u32 code = rd32(ram, ai + 0x48);
    if (code == 2) {
        if (rd32(ram, ai + 0x3CC) != 0)
            return side_path();
        if (s32(rd32(ram, ai + 0x1C)) >= 3) {
            wr16(ram, ai + 6, 0x2000);
            return 1;
        }
        if (s32(sdk::rand_lcg(ram) & 0xFFF) >= 0x20) {
            wr16(ram, ai + 6, 0x2000);
            return 1;
        }
        wr16(ram, ai + 6, 0x8000);
        wr32(ram, ai + 0x54, 0x28);
        wr32(ram, ai + 0x64, 0xFFFFFFFFu);
        wr32(ram, ai + 0x48, 0);
        wr32(ram, ai + 0x44, 0);
        return 1;
    }
    if (code != 3)
        goto L78C;
    if (s16(rd16(ram, ai + 0x418)) != 0)
        goto L740;
    if (s32(sdk::rand_lcg(ram) & 0xFFF) < 0x20) {
        wr32(ram, ai + 0x54, 0x28);
        wr32(ram, ai + 0x64, 0xFFFFFFFFu);
        wr16(ram, ai + 6, 0);
        wr32(ram, ai + 0x48, 0);
        wr32(ram, ai + 0x44, 0);
        return 1;
    }
L740:
    // 0x1D0740: the lw AI+0x44 < 0x1E window; outside it the direction word is re-installed.
    if (s32(rd32(ram, ai + 0x44)) >= 0x1E) {
        wr16(ram, ai + 6, u16(rd16(ram, ai + 8) & 0xF000));
        return 1;
    }
    if (rd32(ram, ai + 0x414) == 0)
        return side_path();
    if (ai_queue_scan(ram, ai, cb_1ca6f0) <= 0)
        return side_path();
    if (ai_queue_pick(ram, ai, self) < 0)
        return side_path();
    ai_set_timer_44(ram, ai, 0);
    return 1;

L78C:
    // 0x1D078C: the 0x23 / AI+0x1C / rand&0xF gates, then the 0x1CAD30 scan and fire.
    if (0x23 < s32(rd32(ram, ai + 0x8C)) || s32(rd32(ram, ai + 0x1C)) != 2 ||
        (sdk::rand_lcg(ram) & 0xF) != 0) {
        wr16(ram, ai + 6, u16(rd16(ram, ai + 8) & 0xF000));
        return 1;
    }
    if (ai_queue_scan(ram, ai, cb_1cad30) <= 0) {
        wr16(ram, ai + 6, u16(rd16(ram, ai + 8) & 0xF000));
        return 1;
    }
    if (ai_queue_pick(ram, ai, self) < 0) {
        wr16(ram, ai + 6, u16(rd16(ram, ai + 8) & 0xF000));
        return 1;
    }
    ai_set_timer_44(ram, ai, 0);
    return 1;
}

u32 ai_frame_input(std::span<u8> ram, u32 f, u32 state_out, u32 edge_out,
                   const AiCoreCallHooks& h) {
    const u32 port = rd16(ram, f + 0x3E);
    const u32 self = rd32(ram, 0x2A9420 + 4 * port);
    wr32(ram, 0x35617C, self);
    const u32 ai = 0x361060 + 0x480 * port;  // the 3-operand mult writes port·0x480 to a3
    const bool demo = demo_active(ByteSpan(ram));  // the jal 0x25C028
    wr32(ram, 0x356178, ai);         // the delay slot of that call
    u32 ctx = rd32(ram, f + 0x60);
    if (demo && rd32(ByteSpan(ram), self + 0x4C) == 6)
        ctx = rd32(ram, f + 0x68);
    wr32(ram, 0x356180, ctx);  // the delay slot of the AI core call
    h.call(ram, 0x1C3E60, &ctx, 1);
    const u32 nw = rd16(ram, ai + 6), prev = rd16(ram, ai + 8);
    const u32 edge = nw & (nw ^ prev);
    wr16(ram, edge_out, u16(edge));
    wr16(ram, ai + 8, u16(nw));
    wr16(ram, state_out, u16(nw));
    return edge;
}

s32 ai_core_1c3e60(std::span<u8> ram, u32 ai, u32 self, u32 core, u32 buf, ReqEval eval,
                   const std::function<s32(u32 ai, u32 ptr)>& prob_cb,
                   const std::function<s32(u32 entry, u32 ptr)>& cancel) {
    // The opening: the state-id change counter and the context snapshots. The store of the
    // new id rides the beq's delay slot, so it always runs; the ++ only when the id changed.
    wr32(ram, ai + 0x84, 0);
    const u32 old_id = rd32(ram, ai + 0x3C);
    const u32 id = u32(s16(rd16(ram, self + 0x94)));
    wr32(ram, ai + 0x3C, id);
    if (id != old_id)
        wr16(ram, ai + 4, u16(rd16(ram, ai + 4) + 1));
    const u32 sctx = rd32(ram, self + 0xC0), cctx = rd32(ram, core + 0xC0);
    wr32(ram, ai + 0x31C, rd32(ram, sctx + 8));
    wr32(ram, ai + 0x320, rd32(ram, sctx + 4));
    wr32(ram, ai + 0x324, rd16(ram, sctx + 8));
    wr32(ram, ai + 0x328, rd32(ram, cctx + 8));
    wr32(ram, ai + 0x32C, rd32(ram, cctx + 4));
    // The wall scan runs with a0 = self, a1 = AI; the 0x330 store rides its jal delay slot,
    // so it keeps the lhu value loaded before the call, not the call's return.
    wr32(ram, ai + 0x330, rd16(ram, cctx + 8));
    ai_wall_scan(ram, self, ai);

    // The 0x40C flag: any of the 16 scan slots set. The original scans 8 words at 0x3CC,
    // then 8 more at 0x3EC only when the first scan found nothing.
    wr32(ram, ai + 0x40C, 0);
    wr32(ram, ai + 0x410, 0);
    for (const u32 off : {0x418u, 0x41Au, 0x41Cu, 0x41Eu, 0x420u, 0x422u, 0x424u, 0x426u})
        wr16(ram, ai + off, 0);
    bool any = false;
    for (u32 i = 0; i < 8 && !any; i++)
        any = rd32(ram, ai + 0x3CC + 4 * i) != 0;
    if (!any)
        for (u32 i = 0; i < 8 && !any; i++)
            any = rd32(ram, ai + 0x3EC + 4 * i) != 0;
    if (any)
        wr32(ram, ai + 0x40C, 1);

    // The per-frame counters. Each test is a plain if (field) counter++ pair: the beql's
    // delay slot pre-loads the next test's field, and its target is the next test's branch,
    // so the loads feed the following test whichever way the branch goes.
    const auto bump = [&](u32 ctr) { wr16(ram, ai + ctr, u16(rd16(ram, ai + ctr) + 1)); };
    if (rd32(ram, ai + 0x3CC) != 0)
        bump(0x418);
    if (!demo_active(ram)) {
        if (rd32(ram, ai + 0x3E8) != 0)
            bump(0x418);
        if (rd32(ram, ai + 0x3D0) != 0)
            bump(0x418);
    }
    if (rd32(ram, ai + 0x3E0) != 0)
        bump(0x41A);
    if (rd32(ram, ai + 0x3DC) != 0)
        bump(0x41A);
    if (rd32(ram, ai + 0x3D8) != 0)
        bump(0x41A);
    if (rd32(ram, ai + 0x3E8) != 0)
        bump(0x41C);
    if (rd32(ram, ai + 0x3E4) != 0)
        bump(0x41C);
    if (rd32(ram, ai + 0x3E0) != 0)
        bump(0x41C);
    if (rd32(ram, ai + 0x3D0) != 0)
        bump(0x41E);
    if (rd32(ram, ai + 0x3D4) != 0)
        bump(0x41E);
    if (rd32(ram, ai + 0x3D8) != 0)
        bump(0x41E);
    if (rd32(ram, ai + 0x408) != 0)
        bump(0x420);
    if (rd32(ram, ai + 0x3EC) != 0)
        bump(0x420);
    if (rd32(ram, ai + 0x3F0) != 0)
        bump(0x420);
    if (rd32(ram, ai + 0x408) != 0)
        bump(0x422);
    if (rd32(ram, ai + 0x404) != 0)
        bump(0x422);
    if (rd32(ram, ai + 0x400) != 0)
        bump(0x422);
    if (rd32(ram, ai + 0x408) != 0)
        bump(0x424);
    if (rd32(ram, ai + 0x404) != 0)
        bump(0x424);
    if (rd32(ram, ai + 0x400) != 0)
        bump(0x424);
    if (rd32(ram, ai + 0x3F0) != 0)
        bump(0x426);
    if (rd32(ram, ai + 0x3F4) != 0)
        bump(0x426);
    if (rd32(ram, ai + 0x3F8) != 0)
        bump(0x426);

    // The behaviour dispatcher: the first handler that returns nonzero writes its code to
    // the state global 0x356174; when even the last one returns 0 the global keeps its old
    // value (its beqz skips the store).
    if (ai_step_direction(ram, ai) != 0)
        wr32(ram, 0x356174, 0);
    else if (ai_frame_update_1c6200(ram) != 0)
        wr32(ram, 0x356174, 1);
    else if (ai_round_gate(ram, self) != 0)
        wr32(ram, 0x356174, 0x18);
    else if (ai_move_request_1c5f68(ram, ai, self, core, buf, eval) != 0)
        wr32(ram, 0x356174, 2);
    else if (ai_fill_and_pick(ram, ai, self, core, eval) != 0)
        wr32(ram, 0x356174, 3);
    else if (ai_self_334_nonzero(ram, self) != 0)
        wr32(ram, 0x356174, 5);
    else if (ai_frame_decide(ram, ai, self, core, eval) != 0)
        wr32(ram, 0x356174, 4);
    else if (ai_prob_callback(ram, ai, self, 0xAC, prob_cb) != 0)
        wr32(ram, 0x356174, 6);
    else if (ai_behavior_1d35c0(ram, ai) != 0)
        wr32(ram, 0x356174, 0x16);
    else if (ai_prob_callback(ram, ai, self, 0xB0, prob_cb) != 0)
        wr32(ram, 0x356174, 7);
    else if (ai_countdown_268(ram, ai, self) != 0)
        wr32(ram, 0x356174, 0x17);
    else if (ai_button_arm(ram, ai, self, core) != 0)
        wr32(ram, 0x356174, 8);
    else if (ai_collect_and_fill(ram, ai, self, core, eval, cancel) != 0)
        wr32(ram, 0x356174, 0xA);
    else if (ai_scan_1400_pick(ram, ai, self) != 0)
        wr32(ram, 0x356174, 0x16);
    else if (ai_scan_always_pick(ram, ai, self) != 0)
        wr32(ram, 0x356174, 0xB);
    else if (ai_behavior_1d1f08(ram, ai, self, core, eval) != 0)
        wr32(ram, 0x356174, 0xC);
    else if (ai_fight_dispatch_1d2190(ram, ai, self, core, eval) != 0)
        wr32(ram, 0x356174, 0xD);
    else if (ai_move_select_1ce380(ram, ai, self, core, eval) != 0)
        wr32(ram, 0x356174, 0xE);
    else if (ai_move_select_1cec80(ram, ai, self, core, eval) != 0)
        wr32(ram, 0x356174, 0xF);
    else if (ai_move_select_1cf5c8(ram, ai, self, core, eval) != 0)
        wr32(ram, 0x356174, 0x10);
    else if (ai_behavior_1d2cc8(ram, ai, self, core, eval) != 0)
        wr32(ram, 0x356174, 0x15);
    else if (ai_behavior_1d0028(ram, ai, self, core) != 0)
        wr32(ram, 0x356174, 0x11);
    else if (ai_behavior_1cdf00(ram, eval) != 0)
        wr32(ram, 0x356174, 0x12);
    else if (ai_reaction_update_1d05f0(ram, ai, self, core) != 0)
        wr32(ram, 0x356174, 0x13);
    else if (ai_update_buttons(ram, ai) != 0)
        wr32(ram, 0x356174, 0x63);

    ai_frame_tick(ram, ai, self, core);

    // The state history: shift AI+0x430..0x484 up one slot and store the new state, only
    // when it differs from the head and is not 9.
    const u32 state = rd32(ram, 0x356174);
    if (state != rd32(ram, ai + 0x430) && state != 9) {
        for (s32 i = 20; i >= 0; i--)
            wr32(ram, ai + 0x430 + u32(i + 1) * 4, rd32(ram, ai + 0x430 + u32(i) * 4));
        wr32(ram, ai + 0x430, state);
    }
    return 0;
}

} // namespace t4r::fight
