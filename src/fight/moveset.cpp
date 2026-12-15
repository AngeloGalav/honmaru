#include "fight/moveset.h"

namespace t4r::fight {

u32 moveset_indirect(ByteSpan ram, u32 header, u32 i) { return rd32(ram, header + 0x14 + i * 4); }

u32 move_attr_entry(ByteSpan ram, u32 record) {
    u32 e = rd32(ram, record + 0x18);
    for (;;) {
        u16 key = u16(rd32(ram, rd32(ram, e)));
        if (key == 0x107 || key == 0)
            return e;
        e += 12;
    }
}

u32 move_hit_condition(std::span<u8> ram, u32 attacker, u32 defender, u32 record,
                       HitRequirement req_pass) {
    u32 entry = rd32(ram, record + 0x18);
    wr16(ram, attacker + 0x32c, 0);
    for (;;) {
        u32 req = rd32(ram, entry);
        bool all = true;
        u16 flag18 = 0, flage9 = 0;
        u16 id = rd16(ram, req);
        while (id != 0x107) {
            if (all) {
                all = req_pass(ram, req, attacker, defender);
                id = rd16(ram, req); // the original re-reads the id after each evaluation
            }
            req += 4;
            if (id == 0x18)
                flag18 = 1;
            bool is_e9 = id == 0xe9;
            id = rd16(ram, req);
            if (is_e9)
                flage9 = 1;
        }
        if (all) {
            wr16(ram, defender + 0x32e, flag18);
            wr16(ram, defender + 0x32c, flage9);
            wr16(ram, attacker + 0x152, u16(rd16(ram, entry + 4) & 0x3fff));
            return entry;
        }
        entry += 12;
    }
}

u32 moveset_record(ByteSpan ram, u32 fighter, u32 id) {
    if ((id & 0x8000) == 0) {
        u32 base;
        if (s32(id) < s32(rd32(ram, rd32(ram, fighter + 0xb8) + 0x120))) {
            base = rd32(ram, rd32(ram, fighter + 0xb8) + 0x11c);
        } else if (s32(rd32(ram, rd32(ram, rd32(ram, fighter + 0x60) + 0xb8) + 0x120)) <
                   s32(rd32(ram, rd32(ram, fighter + 0x54) + 0x120))) {
            base = rd32(ram, rd32(ram, fighter + 0x54) + 0x11c);
        } else {
            base = rd32(ram, rd32(ram, rd32(ram, fighter + 0x60) + 0x54) + 0x11c);
        }
        return base + id * 0x34;
    }
    u32 own = rd32(ram, fighter + 0x54);
    return rd32(ram, own + 0x11c) + moveset_indirect(ram, own, id & 0xffff7fffu) * 0x34;
}

u32 moveset_record_alt(ByteSpan ram, u32 fighter, u32 id) {
    if (id & 0x8000)
        id = moveset_indirect(ram, rd32(ram, fighter + 0x54), id & 0xffff7fffu);
    return rd32(ram, rd32(ram, fighter + 0x54) + 0x11c) + id * 0x34;
}

u32 bank_entry_u16(ByteSpan ram, u32 bank, u32 idx) {
    // The clamping: idx outside [0, u16@(bank+2)) becomes 0 (the beql and the bgez both zero it).
    const u32 i = (s32(idx) >= 0 && s32(idx) < s32(rd16(ram, bank + 2))) ? idx : 0u;
    if (bank & 1) return 0;
    const u32 w4 = rd16(ram, bank + 4), w6 = rd16(ram, bank + 6);
    if (w4 < w6 || w4 >= 0x101) return 0;
    return rd16(ram, bank + (rd32(ram, bank + 4 * i + 8) & ~1u));
}

} // namespace t4r::fight
