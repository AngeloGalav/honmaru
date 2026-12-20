// The movement phase tail, ported from the facts in docs/specs/status_flag_scan.md (the
// original's 0x220D00). Every callee is already ported, so this is pure C++: the two local
// words, the per-player mask build, the extra-slot OR loop and the flag dispatch.

#include "fight/status_flag_scan.h"

#include "fight/frame.h"

namespace t4r::fight {

void status_flag_scan(std::span<u8> ram) {
    u32 local[2] = {0, 0}; // the memset(sp, 0, 8)
    for (u32 i = 0; i < 2; i++) // the store index is s2 − i, computed before i++
        local[1 - i] = flow_record_fighter_flag_kinds(ram, rd32(ram, 0x2A9420 + i * 4), s32(i));
    if (rd32(ram, 0x2A8BF8) == 9) { // the game mode
        const s32 count = s32(rd32(ram, 0x3560E0)); // 0x1B9DF8; the slt is signed
        for (s32 i = 0; i < count; i++) {
            const u32 r = flow_record_fighter_flag_kinds(
                ram, rd32(ram, 0x2A9420 + u32(i + 2) * 4), 2); // 0x1B9E08(i), a1 = 2
            local[0] |= r;
            local[1] |= r;
        }
    }
    for (u32 s1 = 0; s1 < 2; s1++) {
        if (flow_port_is_player(ram, s1) == 0) // the beqz lands on the s1++
            continue;
        // The seven tests in the original's order. The mask only ever holds 0x1|0x2|0x4|0x8|
        // 0x10 (flow_record_fighter_flag_kinds), so the 0x40 and 0x20 arms are dead in the
        // original too — ported literally.
        struct Test {
            u32 bit;
            u32 kind;
        };
        static constexpr Test table[] = {
            {0x40, 0x1B}, {0x01, 4}, {0x02, 5}, {0x04, 6}, {0x08, 8}, {0x10, 9}, {0x20, 7}};
        for (const Test& t : table)
            if (local[s1] & t.bit)
                flow_record_kind_for_players(ram, s32(s1), t.kind);
    }
}

} // namespace t4r::fight
