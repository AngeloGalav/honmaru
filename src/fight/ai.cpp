#include "fight/ai.h"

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

s32 ai_step_direction(std::span<u8> ram, u32 ai) {
    const u32 seq = rd32(ram, ai + 0xC);
    if (seq == 0)
        return 0;
    const u16 step = rd16(ram, ai + 0x10);
    wr16(ram, ai + 0x10, u16(step + 1));
    // The original compares the NEW counter (sign-extended halfword) against the limit, while
    // the entry offset uses the old counter times 4.
    if (s32(int16_t(u16(step + 1))) >= s32(rd16(ram, seq + 2)))
        wr32(ram, ai + 0xC, 0);
    const s32 off = s32(int16_t(step)) * 4; // the original's sll 16 / sra 14
    const u32 entry = rd32(ram, seq + 4) + u32(off);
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
    if (flags & 4)
        bits |= 0x40;
    if (flags & 8)
        bits |= 0x20;
    bits |= rd16(ram, 0x30C4D0 + code * 2);
    wr16(ram, ai + 6, u16(bits));
    return 1;
}

} // namespace t4r::fight
