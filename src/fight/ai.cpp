#include "fight/ai.h"

#include "sdk/rand.h"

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
                     const std::function<s32(u32 ai)>& cb) {
    if (s32(rd32(ram, ai + 0xC4)) >= 0)
        return 0;
    if (rd32(ram, ai + slot) == 0)
        return 0;
    if (!(s32(sdk::rand_lcg(ram) & 0xFFF) < s32(s16(rd16(ram, ai + 0x374)))))
        return 0;
    const s32 res = cb(ai);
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

} // namespace t4r::fight
