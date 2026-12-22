// The frame's display list (J8.6), from docs/specs/draw_pass.md §1.

#include "fight/draw_list.h"

namespace t4r::fight {

namespace {
thread_local u32 s_at = kDrawList;
}

u32 draw_list_at() { return s_at; }
void draw_list_set(u32 at) { s_at = at; }

void draw_send(std::span<u8> ram, const void* from, u32 qwords) {
    const u8* p = static_cast<const u8*>(from);
    while (qwords) {
        const u32 n = std::min(qwords, (kDrawListEnd - s_at) / 16);
        std::memcpy(ram.data() + s_at, p, 16 * n);
        p += 16 * n, qwords -= n, s_at += 16 * n;
        if (s_at == kDrawListEnd)
            s_at = kDrawList;
    }
}

void draw_send_ram(std::span<u8> ram, u32 from, u32 qwords) { draw_send(ram, ram.data() + (from & 0x1FFFFFFF), qwords); }

void draw_send_tag(std::span<u8> ram, u32 tag) {
    const u32 word = rd32(ram, tag), id = word >> 28 & 7;
    const bool elsewhere = id == 0 || id == 3 || id == 4;
    draw_send_ram(ram, elsewhere ? rd32(ram, tag + 4) : tag + 16, word & 0xFFFF);
}

} // namespace t4r::fight
