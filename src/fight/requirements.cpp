#include "fight/requirements.h"

namespace t4r::fight {

namespace {

// One {dir, btn} step against one frame of input: buttons k (+0x6CA layout), held direction d
// (+0x6CC) and new direction p (+0x6CE). requirements.md §4.2. Returns the match value.
u32 step_match(u32 dir, u32 btn, u32 k, u32 d, u32 p, bool bypass) {
    const u32 m = dir & 0x87FF;
    if (m != 0) {
        if ((m & 0x400) != 0 && (m & p) == 0)
            return 0;
        if ((m & d) == 0)
            return 0;
    }
    if (bypass)
        return btn == 0 ? 1 : 0;
    if (k == 0x4004)
        return btn == 0 ? 1 : 0;
    switch (btn) {
    case 0: return 1;
    case 0x4000: return (k & 0xF) == 0 ? 1 : 0;
    case 0x4001: return (k & 0xF0) == 0 ? 1 : 0;
    case 0x4002: return k & 0xF;
    case 0x4003: return k & 0xF0;
    default: break;
    }
    u32 pressed = btn & 0xF, held = btn & 0xF0;
    const u32 released = btn & 0xF00;
    u32 kx = k;
    if ((dir & 0x7800) != 0) {
        if (dir & 0x800) pressed |= 0x1000;
        if (dir & 0x1000) pressed |= 0x2000;
        if (dir & 0x2000) held |= 0x4000;
        if (dir & 0x4000) held |= 0x8000;
        if (d & 0x800) kx |= 0x1000;
        if (d & 0x1000) kx |= 0x2000;
        if (d & 0x2000) kx |= 0x4000;
        if (d & 0x4000) kx |= 0x8000;
    }
    if (pressed != 0) {
        if (btn & 0x1000) {
            if ((kx & pressed) == 0)
                return 0;
        } else if (btn & 0x2000) {
            // Each pressed bit must also be held.
            if (pressed & 0x1) held |= 0x10;
            if (pressed & 0x2) held |= 0x20;
            if (pressed & 0x4) held |= 0x40;
            if (pressed & 0x8) held |= 0x80;
            if (pressed & 0x1000) held |= 0x4000;
            if (pressed & 0x2000) held |= 0x8000;
            if ((kx & pressed) == 0)
                return 0;
        } else if ((kx & pressed) != pressed) {
            return 0;
        }
    }
    if (held != 0 && (kx & held) != held)
        return 0;
    if (released == 0)
        return 1;
    return (kx & released) == released ? 1 : 0;
}

// Ring index one frame back (the history ring has 256 slots; non-positive wraps to 255).
s32 ring_back(s32 i) { return i < 1 ? 255 : i - 1; }

// Dash 0x8001 / 0x8002 (requirements.md §4.3): want = 0x40 forward, 0x10 back.
u32 dash_match(ByteSpan ram, u32 fighter, u32 want) {
    if ((rd16(ram, fighter + 0x6CE) & 0x87FF) != want)
        return 0;
    const u32 hist = fighter + 0x8EA;
    auto at = [&](s32 i) { return rd16(ram, hist + 2 * u32(i)) & 0x87FF; };
    s32 i = ring_back(ring_back(s32(rd32(ram, fighter + 0x6DC))));
    if (at(i) != 0x20)
        return 0;
    u32 count = 0x13;
    i = ring_back(i);
    u32 h = at(i);
    while (h == 0x20) {
        count = (count - 1) & 0xFFFF;
        if (count == 0)
            return 0;
        i = ring_back(i);
        h = at(i);
    }
    if (h != want)
        return 0;
    i = ring_back(i);
    h = at(i);
    while (h == want) {
        count = (count - 1) & 0xFFFF;
        if (count == 0)
            return 0;
        i = ring_back(i);
        h = at(i);
    }
    return count != 0 ? 1 : 0;
}

// Command sequence dir >= 0x8005 (requirements.md §4.3), matched backwards through the history.
u32 sequence_match(ByteSpan ram, u32 fighter, u32 dir, bool bypass) {
    const u32 row = rd32(ram, rd32(ram, fighter + 0x58) + 0x12C) + (dir - 0x8005) * 8;
    const u32 n = rd16(ram, row + 2);
    const s32 window = s32(rd16(ram, row + 0)) - 1;
    u32 step = rd32(ram, row + 4) + n * 4 - 4;
    s32 left = s32(n) - 1;
    s32 idx = s32(rd32(ram, fighter + 0x6DC));
    if (rd16(ram, step + 2) == 0) {
        // A last step without buttons is matched from the history, from the current frame.
        idx = u32(idx) > 0xFE ? 0 : idx + 1;
    } else {
        if (step_match(rd16(ram, step), rd16(ram, step + 2), rd16(ram, fighter + 0x6CA),
                       rd16(ram, fighter + 0x6CC), rd16(ram, fighter + 0x6CE), bypass) == 0)
            return 0;
        if (left <= 0)
            return 1;
        step -= 4;
        left -= 1;
    }
    idx = ring_back(idx);
    for (s32 w = window; w > 0; --w) {
        idx = ring_back(idx);
        const u32 k = rd16(ram, fighter + 0x6EA + 2 * u32(idx));
        const u32 d = rd16(ram, fighter + 0x8EA + 2 * u32(idx));
        const u32 p = rd16(ram, fighter + 0xAEA + 2 * u32(idx));
        if (step_match(rd16(ram, step), rd16(ram, step + 2), k, d, p, bypass) != 0) {
            if (left <= 0)
                return 1;
            step -= 4;
            left -= 1;
        } else if ((k & 0xF) != 0) {
            return 0;
        }
    }
    return 0;
}

} // namespace

u32 command_match(ByteSpan ram, u32 fighter, u32 entry) {
    if (rd8(ram, entry + 0x13) != 0)
        return 1;
    const bool bypass =
        s32(rd32(ram, fighter + 0x6D0)) == 1 && (rd32(ram, entry + 0x0C) & 0x40000) == 0;
    const u32 dir = rd16(ram, entry + 0), btn = rd16(ram, entry + 2);
    if (dir < 0x8000)
        return step_match(dir, btn, rd16(ram, fighter + 0x6CA), rd16(ram, fighter + 0x6CC),
                          rd16(ram, fighter + 0x6CE), bypass);
    if (dir > 0x8004)
        return sequence_match(ram, fighter, dir, bypass);
    if (dir == 0x8001)
        return dash_match(ram, fighter, 0x40);
    if (dir == 0x8002)
        return dash_match(ram, fighter, 0x10);
    return 0;
}

void req_class_cache_clear(std::span<u8> ram, u32 fighter) {
    for (u32 i = 0; i < 17; i++)
        wr16(ram, fighter + 0x1A2 + 2 * i, 0);
}

u32 req_list_has(ByteSpan ram, u32 entry, u16 id) {
    for (u32 r = rd32(ram, entry + 4); rd16(ram, r) != 0x107; r += 4)
        if (rd16(ram, r) == id)
            return 1;
    return 0;
}

u32 req_list_positional(ByteSpan ram, u32 entry) {
    for (u32 r = rd32(ram, entry + 4);; r += 4) {
        const u32 id = rd16(ram, r);
        if (id == 0x107)
            return 0;
        if (id >= 0xEB && (id & 0x8000) == 0)
            return 1;
    }
}

u32 req_list_has_condition(ByteSpan ram, u32 entry) {
    for (u32 r = rd32(ram, entry + 4);; r += 4) {
        const u32 id = rd16(ram, r);
        if (id == 0x107)
            return 0;
        if (id >= 0xF9 && (id & 0x8000) == 0)
            return 1;
    }
}

u32 req_list_all(std::span<u8> ram, u32 entry, u32 a, u32 b, ReqEval eval) {
    u32 ok = 1;
    for (u32 r = rd32(ram, entry + 4); rd16(ram, r) != 0x107; r += 4)
        if (ok)
            ok = eval(ram, r, a, b) ? 1 : 0;
    return ok;
}

} // namespace t4r::fight
