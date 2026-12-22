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

void draw_register(std::span<u8> ram, u32 reg, u64 value) {
    // 7 and 9 (TEX0_2, CLAMP_2) have a packed form of their own; the others go as address and data.
    const bool own = reg == 7 || reg == 9;
    Packet().w(0x10000002, 0, 0x10000000, 0x50000002).w(1, 0x10000000, own ? reg : 0xE, 0).d(value, own ? 0 : reg).send(ram);
}

void draw_flush(std::span<u8> ram) { Packet().w(0x10000001, 0, 0x10000000, 0x50000001).w(0x8000, 0, 0xF, 0).send(ram); }

void draw_strip(std::span<u8> ram, u32 n, const vec::V4* places, const vec::V4* colours, const vec::V4* sts) {
    Packet p;
    const u32 qwords = 3 * n + 1;
    p.w(0x10000000 | qwords, 0, 0x10000000, 0x50000000 | qwords).w(n & 0x7FFF, 0x312E4000, 0x412, 0);
    u32 off = 0;
    for (u32 k = 0; k < n; k++) {
        vec::V4 at = places[k];
        off = (off & 3) << 1 | u32(at.v[2] >= 0xFFFF1 || at.v[0] >= 0x10000 || at.v[1] >= 0x10000);
        if (off) // a triangle with a corner off the GS's plane is not drawn
            at.v[3] = 0x8000;
        p.v(sts[k]).v(colours[k]).v(at);
    }
    p.send(ram);
}

} // namespace t4r::fight
