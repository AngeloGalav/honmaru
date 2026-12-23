// The front end's post-load hooks (J8.5), ported from docs/specs/layout2d.md §7.

#include "fight/front_hooks.h"

#include <array>
#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

constexpr u32 kTexts = 0x1CE50E0; // help texts: string, length, position
constexpr u32 kEffects = 0x1CE5E10, kSingle = 0x1CE5E50; // object lists: +0x28 count, +0x30 pointers
constexpr u32 kFrame = 0x1CE5E90, kPanels = 0x1CE5ED0;
constexpr u32 kRowsA = 0x1CE5F10, kRowsB = 0x1CE5F50, kRowsC = 0x1CE5F90, kRowsD = 0x1CE5FD0;
constexpr u32 kPos = 0x1CE6010;      // twelve positions of 0x10 bytes
constexpr u32 kLines = 0x1CE60B0;    // three screen lines
constexpr u32 kScroll = 0x1CE5D20;   // two records of 0x50 bytes, then the scroll box's words
constexpr u32 kBoxes[2] = {0x1CE5C80, 0x1CE5CD0};

void copy_quad(std::span<u8> ram, u32 to, u32 from) {
    for (u32 k = 0; k < 16; k += 4)
        wr32(ram, to + k, rd32(ram, from + k));
}

// The VU's minimum and maximum compare the words as sign and magnitude.
s64 order(u32 v) { return (v >> 31) ? -s64(v & 0x7FFFFFFF) - 1 : s64(v); }

void widen(std::span<u8> ram, u32 lo, u32 hi, u32 at_lo, u32 at_hi) {
    for (u32 k = 0; k < 16; k += 4) {
        const u32 a = rd32(ram, at_lo + k), b = rd32(ram, at_hi + k);
        if (order(a) < order(rd32(ram, lo + k)))
            wr32(ram, lo + k, a);
        if (order(b) > order(rd32(ram, hi + k)))
            wr32(ram, hi + k, b);
    }
}

void append(std::span<u8> ram, u32 list, u32 cap, u32 obj) {
    const u32 n = rd32(ram, list + 0x28);
    if (n >= cap)
        return;
    wr32(ram, list + 0x30 + 4 * n, obj);
    wr32(ram, list + 0x28, n + 1);
}

} // namespace

void help_texts_loaded(std::span<u8> ram, StepCall call, u32 kind, u32 record) {
    constexpr u32 kFirst[] = {0, 0x13, 0x95, 0xA1, 0xDF, 0xE3, 0xE5};
    const Out out{ram, call};
    if (kind == 9) { // no text of its own: eight more entries that repeat others
        for (u32 i = 0; i < 8; i++) {
            const u32 from = kTexts + 12 * u32(s32(s16(rd16(ram, 0x329670 + 2 * i))));
            for (u32 k = 0; k < 12; k += 4)
                wr32(ram, 0x1CE5BCC + 12 * i + k, rd32(ram, from + k));
        }
        return;
    }
    if (kind >= std::size(kFirst))
        return;
    const s32 n = s32(out(0x257D70, {record}));
    for (s32 i = 0; i < n; i++) {
        const u32 to = kTexts + 12 * (kFirst[kind] + u32(i));
        const u32 text = out(0x257D48, {u32(i), record});
        wr32(ram, to, text);
        u32 len = 0;
        while (text != 0) {
            const u8 c = ram[text + len];
            if (out(0x1EC678, {c}) != 0)
                len += 2;
            else if (c == 5 || c == 0)
                break;
            else
                len++;
        }
        wr32(ram, to + 4, len);
        wr32(ram, to + 8, len);
    }
}

void layout_object_bounds(std::span<u8> ram, StepCall call, u32 obj, u32 lo, u32 hi, u32 sp) {
    const Out out{ram, call};
    const u32 matrix = obj + 0x10, tmp = sp + 0x20;
    u32 group = obj + 0x60;
    u32 v = rd32(ram, group + 8);
    out(0x1D5750, {lo, matrix, v + 0x10});
    copy_quad(ram, hi, lo);
    for (s32 n = s32(rd32(ram, group)) - 1; n > 0; n--) {
        v += 0x40;
        out(0x1D5750, {tmp, matrix, v + 0x10});
        widen(ram, lo, hi, tmp, tmp);
    }
    // The original starts over with the first group, so the last one never counts.
    for (s32 left = s32(rd32(ram, obj + 0xC)) - 1; left > 0; left--) {
        v = rd32(ram, group + 8);
        out(0x1D5750, {sp, matrix, v + 0x10});
        copy_quad(ram, sp + 0x10, sp);
        for (s32 n = s32(rd32(ram, group)) - 1; n > 0; n--) {
            v += 0x40;
            out(0x1D5750, {tmp, matrix, v + 0x10});
            widen(ram, sp, sp + 0x10, tmp, tmp);
        }
        widen(ram, lo, hi, sp, sp + 0x10);
        u32 next = rd32(ram, group + 8);
        for (s32 n = s32(rd32(ram, group)); n > 0; n--)
            next += (rd32(ram, next + 4) << 4) + 0x30;
        group = next;
    }
}

void menu_frame_loaded(std::span<u8> ram, StepCall call, u32 L, u32 sp) {
    const Out out{ram, call};
    wr32(ram, 0x3573A0, L);
    if (L == 0)
        return;
    for (u32 list : {kPanels, kFrame, kEffects, kRowsA, kRowsB, kRowsC, kRowsD})
        wr32(ram, list + 0x28, 0);

    // The six columns: 1, 2, 4 and 5 sit 78 to the left of the one before.
    std::array<u32, 6> x;
    for (u32 i = 0; i < 6; i++)
        x[i] = rd32(ram, 0x329990 + 4 * i);
    for (u32 i : {1u, 2u, 4u, 5u})
        x[i] = ee::sub(x[i - 1], ee::from_host(78.0f));

    // Every object to its column; some rise 26 too, and the hidden ones get alpha 0.
    const u32 objs = L + 0x30;
    s32 n = s32(rd32(ram, L + 0x28));
    for (s32 i = 0; i < n; i++) {
        const u32 o = rd32(ram, objs + 4 * u32(i));
        int column = -1;
        bool rise = false;
        switch (rd32(ram, o + 0x54)) {
        case 0x12C: case 0x130: case 0x190: column = 0; rise = true; break;
        case 0x12D: case 0x132: case 0x191: column = 1; rise = true; break;
        case 0x136: case 0x13A: case 0x193: column = 3; rise = true; break;
        case 0x137: case 0x13C: case 0x194: column = 4; rise = true; break;
        case 0x12F: column = 0; break;
        case 0x131: column = 1; break;
        case 0x139: column = 3; break;
        case 0x13B: column = 4; break;
        case 0x12E: case 0x133: case 0x134: case 0x138: case 0x13D: case 0x13E: case 0x192: case 0x195:
            wr32(ram, o + 0x5C, 0);
            break;
        default: break;
        }
        if (column >= 0)
            out(0x249E08, {o}, {x[size_t(column)]});
        if (rise)
            out(0x249E28, {o}, {ee::from_host(-26.0f)});
    }

    // Then each goes to a list by its id, or stays in the layout's own.
    const u32 lo = sp, hi = sp + 0x10;
    u32 dy = 0, left = 0; // f32: the list's vertical shift, its left edge
    const auto bounds = [&](u32 o) { out(0x236AE8, {o, lo, hi}); };
    const auto line = [&](u32 y) { return u32(0xE0 - ee::to_int(y)); };
    const auto keep = [&](u32 slot, u32 o) { copy_quad(ram, kPos + 0x10 * slot, o + 0x40); };
    n = s32(rd32(ram, L + 0x28));
    wr32(ram, L + 0x28, 0);
    for (s32 i = 0; i < n; i++) {
        const u32 o = rd32(ram, objs + 4 * u32(i));
        const s32 id = s32(rd32(ram, o + 0x54));
        switch (id) {
        case 0: case 1: append(ram, kFrame, 2, o); break;
        case 2: case 3: case 4: case 6: append(ram, kPanels, 4, o); break;
        case 5: wr32(ram, 0x3573A4, o); break;
        case 7:
            bounds(o);
            wr32(ram, 0x3573A8, o);
            dy = ee::add(dy, rd32(ram, lo + 4));
            break;
        case 0x12C: {
            bounds(o);
            wr32(ram, kLines, line(rd32(ram, hi + 4)));
            keep(1, o);
            const u32 px = rd32(ram, kPos + 0x10), py = rd32(ram, kPos + 0x14);
            const auto fx = [&](u32 at) { return ee::sub(ee::from_int(s32(rd32(ram, at))), px); };
            const auto fy = [&](u32 at) { return ee::sub(ee::neg(ee::from_int(s32(rd32(ram, at)))), py); };
            for (u32 b : kBoxes) { // two corners of each box, relative to this object
                wr32(ram, b + 0x40, fx(b));
                wr32(ram, b + 0x44, fy(b + 4));
                wr32(ram, b + 0x48, fx(b + 0x20));
                wr32(ram, b + 0x4C, fy(b + 0x24));
            }
            left = ee::sub(px, ee::mul(ee::sub(rd32(ram, hi), rd32(ram, lo)), ee::from_host(0.5f)));
            append(ram, kRowsA, 4, o);
            break;
        }
        case 0x12F: case 0x130: case 0x190: append(ram, kRowsA, 4, o); break;
        case 0x12D:
            keep(2, o);
            wr32(ram, o + 0x54, 0x12C);
            append(ram, kRowsB, 4, o);
            break;
        case 0x131: case 0x132: case 0x191: append(ram, kRowsB, 4, o); break;
        case 0x12E: keep(3, o); break;
        case 0x136: {
            bounds(o);
            const u32 y = line(rd32(ram, hi + 4));
            wr32(ram, kLines + 4, y);
            wr32(ram, kScroll + 0xD0, y);
            keep(3, o);
            wr32(ram, o + 0x54, 0x12C);
            append(ram, kRowsC, 4, o);
            break;
        }
        case 0x139: case 0x13A: case 0x193: append(ram, kRowsC, 4, o); break;
        case 0x137:
            bounds(o);
            keep(4, o);
            wr32(ram, o + 0x54, 0x12C);
            append(ram, kRowsD, 4, o);
            break;
        case 0x13B: case 0x13C: case 0x194: append(ram, kRowsD, 4, o); break;
        case 0x138:
            bounds(o);
            dy = ee::sub(dy, rd32(ram, lo + 4));
            wr32(ram, kScroll + 0xD4, line(rd32(ram, lo + 4)));
            keep(5, o);
            break;
        case 0x133: case 0x134: case 0x13D: case 0x13E: case 0x192: case 0x195: break;
        case 0x1F4: append(ram, kSingle, 1, o); break;
        case 0x1F6: append(ram, kEffects, 1, o); break;
        default: {
            const u32 k = rd32(ram, L + 0x28);
            wr32(ram, objs + 4 * k, o);
            wr32(ram, L + 0x28, k + 1);
        }
        }
    }

    const u32 shift = u32(ee::to_int(dy));
    wr32(ram, kScroll + 0xD4, rd32(ram, kScroll + 0xD4) - shift);
    wr32(ram, kScroll + 0xD0, rd32(ram, kScroll + 0xD0) - shift);
    wr32(ram, kScroll + 0x24, kRowsA);
    wr32(ram, kScroll + 0x74, kRowsC);
    for (u32 at : {0xB8u, 0xC8u, 0xD8u, 0xE0u})
        wr32(ram, kScroll + at, 0xFFFFFFFF);
    wr32(ram, kScroll + 0xDC, 0);
    const u32 two = ee::from_host(2.0f); // one step further along each pair of positions
    out(0x1D4ED8, {kPos, kPos + 0x10, kPos + 0x20}, {two});
    out(0x1D4ED8, {kPos + 0x50, kPos + 0x40, kPos + 0x30}, {two});
    wr32(ram, kLines + 8, 2 * rd32(ram, kLines + 4) - rd32(ram, kLines));
    for (u32 i = 0; i < 4; i++) { // the four rows again, from the left edge
        const u32 to = kPos + 0x60 + 0x10 * i;
        copy_quad(ram, to, kPos + 0x20 + 0x10 * i);
        wr32(ram, to, left);
        wr32(ram, to + 4, ee::add(rd32(ram, to + 4), dy));
    }
}

u32 pad_icons_build(std::span<u8> ram, StepCall call, u32 data) {
    constexpr u32 kSets = 0x36B550, kSize = 0x230; // five sets: a packet, its picture, its cells' place
    const auto out = [&](u32 addr, u32 a, u32 b = 0) {
        const u32 args[2] = {a, b};
        return call(ram, addr, args, 2, nullptr, 0);
    };
    if (data != 0) {
        const u32 tim = data + rd32(ram, data + 4);
        if (out(0x1EE290, tim) == 0x324D4954)
            if (const u32 pictures = out(0x1EE2C8, tim); rd16(ram, pictures + 6) == 5) {
                for (u32 i = 0; i < 5; i++) {
                    const u32 set = kSets + kSize * i, cells = rd32(ram, 0x30CE80 + 4 * i);
                    const u32 pic = out(0x1EE2D0, pictures, i);
                    wr32(ram, set + 0x20C, pic);
                    out(0x1DCC00, pic);
                    wr32(ram, set + 0x208, cells);
                    wr32(ram, set + 0x204, cells);
                    for (u32 k = 0; k < 16; k++)
                        ram[set + 0x210 + k] = 0;
                    wr32(ram, set + 0x220, set + 0x210);
                }
                wr32(ram, 0x356264, 1);
                return 0;
            }
    }
    for (u32 i = 0; i < 5; i++)
        for (u32 k : {0x20Cu, 0x204u, 0x208u})
            wr32(ram, kSets + kSize * i + k, 0);
    return 1;
}

} // namespace t4r::fight
