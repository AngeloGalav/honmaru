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

} // namespace t4r::fight
