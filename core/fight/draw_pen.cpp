#include "fight/draw_pen.h"

#include "fight/draw_nodes.h"

#include <cstddef>
#include <new>
#include <type_traits>

namespace t4r::fight {

namespace {
struct Pen {
    gs::FlatLook look;
    u32 known = 0;
};
T4R_THREAD_LOCAL Pen s_pen;
struct Last { // the last flat things: more like them join them as long as the list ends with their mark
    u32 number = ~0u, end = 0;
};
T4R_THREAD_LOCAL Last s_last;
} // namespace

void pen_reset() { s_pen = {}, s_last = {}; }

void pen_register(u32 reg, u64 value) {
    switch (reg) {
    case 0x07: s_pen.look.texture = value, s_pen.known |= 1; break;
    case 0x09: s_pen.look.edges = value, s_pen.known |= 2; break;
    case 0x43: s_pen.look.blend = value, s_pen.known |= 4; break;
    case 0x48: s_pen.look.test = value, s_pen.known |= 8; break;
    case 0x15: s_pen.look.linear = value >> 5 & 1, s_pen.known |= 16; break;
    default: break;
    }
}

void pen_registers(ByteSpan ram, u32 at, u32 n) {
    for (; n > 0; n--, at += 16)
        pen_register(rd32(ram, at + 8), rd64(ram, at));
}

namespace {
bool pen_knows(u32 prim) {
    const u32 needs = prim & 0x10 ? 31 : 12; // all of them, or the blend and the test
    return draw_models() && (s_pen.known & needs) == needs;
}
} // namespace

bool pen_triangles(std::span<u8> ram, u32 prim, std::span<const gs::FlatCorner> corners) {
    if (!pen_knows(prim))
        return false;
    s_pen.look.prim = prim;
    return corners.empty() || pen_draw_as(ram, s_pen.look, corners);
}

bool pen_draw(std::span<u8> ram, u32 prim, std::span<const gs::FlatCorner> corners, u32 hidden) {
    if (!pen_knows(prim) || corners.size() > 32)
        return false;
    s_pen.look.prim = prim;
    // Only what is put there is ever looked at: 96 corners made ready for each small shape cost more than the shape.
    static_assert(std::is_trivially_copyable_v<gs::FlatCorner>);
    alignas(gs::FlatCorner) std::byte room[96 * sizeof(gs::FlatCorner)];
    gs::FlatCorner* const out = reinterpret_cast<gs::FlatCorner*>(room);
    size_t n = 0;
    const auto put = [&](const gs::FlatCorner& c) { new (out + n++) gs::FlatCorner(c); };
    const u32 type = prim & 7;
    if (type == 4) { // a strip
        for (size_t k = 2; k < corners.size(); k++)
            if (!(hidden >> k & 1))
                put(corners[k - 2]), put(corners[k - 1]), put(corners[k]);
    } else {
        for (const gs::FlatCorner& c : corners)
            put(c);
    }
    if (n == 0)
        return true;
    return pen_draw_as(ram, s_pen.look, {out, n});
}

bool pen_more(std::span<const gs::FlatCorner> corners) {
    gs::ModelSink* const to = draw_models();
    if (!to || s_last.number == ~0u || s_last.end != draw_list_at())
        return false;
    to->owner(gs::ModelSink::kFlat);
    const bool is = to->more_flat(s_last.number, s_pen.look, corners);
    to->owner(0);
    return is;
}

bool pen_draw_as(std::span<u8> ram, const gs::FlatLook& look, std::span<const gs::FlatCorner> corners) {
    gs::ModelSink* const to = draw_models();
    if (!to)
        return false;
    to->owner(gs::ModelSink::kFlat);
    if (s_last.number != ~0u && s_last.end == draw_list_at() && to->more_flat(s_last.number, look, corners))
        return to->owner(0), true;
    const u32 number = to->add_flat(look, corners);
    to->owner(0);
    if (number == ~0u)
        return false;
    draw_model_mark(ram, number);
    s_last = {number, draw_list_at()};
    return true;
}

} // namespace t4r::fight
