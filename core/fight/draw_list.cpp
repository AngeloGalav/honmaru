// The frame's display list (J8.6), from docs/specs/draw_pass.md §1.

#include "fight/draw_list.h"

#include "base/ee_float.h"
#include "fight/draw_nodes.h"
#include "fight/draw_pen.h"

namespace t4r::fight {

namespace {
gs::FlatCorner flat_corner(const vec::V4& place, const vec::V4& colour, const vec::V4* st) {
    gs::FlatCorner c{s32(place.v[0] & 0xFFFF), s32(place.v[1] & 0xFFFF), place.v[2] >> 4 & 0xFFFFFF, (colour.v[0] & 0xFF) | (colour.v[1] & 0xFF) << 8 | (colour.v[2] & 0xFF) << 16 | (colour.v[3] & 0xFF) << 24};
    if (st)
        c.s = ee::to_host(st->v[0]), c.t = ee::to_host(st->v[1]), c.q = ee::to_host(st->v[2]);
    return c;
}
T4R_THREAD_LOCAL u32 s_at = kDrawList, s_most = kDrawList;
T4R_THREAD_LOCAL bool s_open = false;
}

u32 draw_list_at() { return s_at; }
u32 draw_list_most() { return std::max(s_most, s_at); }
void draw_list_set(u32 at) { s_at = at; }
bool draw_list_open() { return s_open; }
void draw_list_open(bool open) {
    s_open = open;
    if (open)
        s_most = kDrawList;
}

void draw_send(std::span<u8> ram, const void* from, u32 qwords) {
    const u8* p = static_cast<const u8*>(from);
    while (qwords) {
        const u32 n = std::min(qwords, (kDrawListEnd - s_at) / 16);
        std::memcpy(ram.data() + s_at, p, 16 * n);
        p += 16 * n, qwords -= n, s_at += 16 * n;
        if (s_at == kDrawListEnd)
            s_at = kDrawList, s_most = kDrawListEnd;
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
    pen_register(reg, value);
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
    if (n <= 32 && draw_models()) {
        gs::FlatCorner c[32];
        u32 hidden = 0;
        for (u32 k = 0; k < n; k++)
            c[k] = flat_corner(places[k], colours[k], &sts[k]), hidden |= u32(p[4 * (3 * k + 4) + 3] == 0x8000) << k;
        if (pen_draw(ram, 0x25C, {c, n}, hidden))
            return;
    }
    p.send(ram);
}

void draw_quad(std::span<u8> ram, const vec::V4* places, const vec::V4* colours, const vec::V4* sts) { draw_polygon(ram, 4, true, places, colours, sts); }

void draw_polygon(std::span<u8> ram, u32 n, bool smooth, const vec::V4* places, const vec::V4* colours, const vec::V4* sts) {
    const auto off = [&](u32 k) { return places[k].v[2] >= 0xFFFF1 || places[k].v[0] >= 0x10000 || places[k].v[1] >= 0x10000; };
    if (off(1) || off(2) || (n == 3 && off(0)))
        return;
    const bool none = off(0), last = n == 4 && off(3);
    u32 regs[2] = {0, 0}, count = 0;
    const auto reg = [&](u32 r) { regs[count / 8] |= r << (4 * (count % 8)), count++; };
    Packet p;
    p.w(0, 0, 0, 0).w(0, 0, 0, 0);
    for (u32 k = 0; k < n; k++) {
        const bool left = (k == 0 && none) || (k == 3 && last);
        if (sts)
            reg(2), p.v(left ? vec::V4{} : sts[k]);
        if (smooth || k == 0)
            reg(1), p.v(left && smooth ? vec::V4{} : colours[k]);
        reg(4);
        p.v(left ? vec::V4{} : places[k]);
        if ((k == 2 && none) || (k == 3 && last)) // not a triangle with the corner left out
            p[4 * p.qwords() - 1] = 0x8000;
    }
    const u32 prim = n | (smooth ? 8 : 0) | (sts ? 0x10 : 0) | 0x240; // triangle or strip, blended, context 2
    if (draw_models()) {
        gs::FlatCorner c[4];
        for (u32 k = 0; k < n; k++)
            c[k] = (k == 0 && none) || (k == 3 && last) ? gs::FlatCorner{} : flat_corner(places[k], colours[smooth ? k : 0], sts ? &sts[k] : nullptr);
        if (pen_draw(ram, prim, {c, n}, u32(none) << 2 | u32(last) << 3))
            return;
    }
    const u32 tag[8] = {0x10000000 | (count + 1), 0, 0x10000000, 0x50000000 | (count + 1), 1, count << 28 | prim << 15 | 0x4000, regs[0], regs[1]};
    for (u32 k = 0; k < 8; k++)
        p[k] = tag[k];
    p.send(ram);
}

} // namespace t4r::fight
