// The drawing of the options' pages (J8.8), ported from docs/specs/menus.md §3.5, §3.6.

#include "fight/options_draw.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kOne = 0x3F800000, kPanels = 0x3576A8;
// The page of records.
constexpr u32 kDraw = 0x1E36BA1, kPage = 0x3576C8, kScroll = 0x3576CC, kStill = 0x357C84, kAll = 0x1E34E00;
constexpr u32 kLists[5] = {0x1E366B0, 0x1E361C0, 0x1E35CD0, 0x1E357E0, 0x1E352F0}, kHeads[5] = {0xC355, 0x9C45, 0x7535, 0x4E25, 5};

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    u32 find(u32 list, u32 id) const { return (*this)(0x2358F8, {list, id}); }
    void add(u32 at, F v) const { wr32(ram, at, (F::raw(rd32(ram, at)) + v).bits); }
    void placed(u32 o, u32 matrix) const { (*this)(0x2367E8, {o, matrix}); }
    void panels(u32 first) const { // four slides of the frame around a page
        (*this)(0x24CC60, {}, {kOne});
        const auto one = [&](u32 at, u32 what) { (*this)(0x24CD40, {at, what}, {kOne}); };
        one(first + 0xC0, 2);
        one(first + 0x40, 3);
        one(first + 0x80, 4);
        if (rd32(ram, kPanels) == 1)
            one(first, 6);
    }
};

F aside(u32 page) { return F::raw(ee::from_int(4 - s32(page))) * F(640.0f); }

} // namespace

void options_page_draw(std::span<u8> ram, StepCall call, u32 k, u32 file, u32 title, float lower, u32 sp) {
    const Out out{ram, call};
    if (ram[k + 9] != 1 || out(0x201A88, {file}) == 0)
        return;
    out.panels(0x1E349A0);
    const u32 list = rd32(ram, k + 4);
    if (const u32 o = out.find(list, 900); o != 0)
        wr16(ram, o + 0x52, 0);
    for (u32 i = 0; i < rd32(ram, list + 0x28); i++) {
        const u32 o = rd32(ram, list + 0x30 + 4 * i), id = rd32(ram, o + 0x54);
        if (id == title) {
            out.placed(o, 0x1E34920);
        } else if (id == title + 2) {
            u32 at = 0x1E34960;
            if (lower != 0) {
                out(0x1D5990, {sp, at});
                at = sp;
                wr32(ram, sp + 0x34, (F::raw(rd32(ram, sp + 0x34)) - F(lower)).bits);
            }
            out.placed(o, at);
        } else {
            out(0x236EB8, {o});
        }
    }
    ram[k + 9] = 0;
}

void layout_object_depth(std::span<u8> ram, u32 depth, u32 o) {
    u32 part = o + 0x60;
    for (s32 parts = s32(rd32(ram, o + 0xC)); parts > 0; parts--) {
        u32 piece = rd32(ram, part + 8);
        for (s32 n = s32(rd32(ram, part)); n > 0; n--, piece += 0x30 + 16 * rd32(ram, piece + 4))
            wr32(ram, piece + 0x2C, depth);
        part = piece;
    }
}

void records_object(std::span<u8> ram, StepCall call, u32 aside, u32 id, u32 list, u32 sp) {
    const Out out{ram, call};
    const u32 o = out.find(list, id);
    if (o == 0)
        return;
    out(0x1D5990, {sp, o + 0x10});
    out.add(sp + 0x30, F::raw(aside));
    if (rd16(ram, o + 0x52) == 1)
        out.placed(o, sp);
}

void records_heads(std::span<u8> ram, StepCall call, u32 page, u32 own, u32 all, u32 sp) {
    const Out out{ram, call};
    const F by = aside(page);
    const auto show = [&](u32 list, u32 id, u32 axis, F more) {
        const u32 o = out.find(list, id);
        wr16(ram, o + 0x52, 1);
        out(0x1D5990, {sp, o + 0x10});
        out.add(sp + axis, more);
        out.placed(o, sp);
    };
    show(all, 7, 0x30, by);
    if (page > 4)
        return;
    for (u32 id = 10000; id < 10004; id++)
        out(0x27B2B0, {id, all}, {by.bits});
    show(own, kHeads[page], 0x38, F(4.0f));
}

void records_rows(std::span<u8> ram, StepCall call, u32 page, u32 own, u32 all, s32 scroll, u32 sp) {
    const Out out{ram, call};
    // The mark on the row picked, with its light.
    const u32 row = out.find(all, 0x7E4 + 100 * out(0x277D80)), mark = out.find(all, 0x7E7);
    out(0x1D5990, {sp, mark + 0x10});
    for (u32 k = 0; k < 16; k += 4)
        wr32(ram, sp + 0x30 + k, rd32(ram, row + 0x40 + k));
    out.add(sp + 0x30, aside(page) - F(1.0f));
    const F light = F::raw(out(0x2481F8, {out(0x277D30)}));
    out(0x236A50, {mark}, {(light * F::raw(rd32(ram, 0x355F50)) + F::raw(rd32(ram, 0x355F54))).bits});
    out.placed(mark, sp);
    if (page > 4)
        return;
    // Each page's columns, and for the last two which of a row's bits shows one (0: always).
    struct Column {
        u8 id, bit;
    };
    static constexpr Column kColumns[5][11] = {
        {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {8, 0}, {9, 0}, {10, 0}, {0xFF, 0}, {0xFF, 0}},
        {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}, {7, 0}, {10, 0}, {11, 0}, {12, 0}},
        {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}, {7, 0}, {10, 0}, {11, 0}, {12, 0}},
        {{0, 0}, {1, 0}, {2, 0}, {3, 1}, {4, 0}, {5, 0}, {6, 8}, {7, 4}, {10, 0}, {11, 0}, {12, 0}},
        {{0, 0}, {1, 8}, {2, 4}, {3, 2}, {10, 0x10}, {11, 0x20}, {12, 0}, {13, 0}, {14, 0}, {15, 0}, {0xFF, 0}},
    };
    static constexpr u32 kFirst[5] = {0xC37A, 0x9C68, 0x1860, 0x102C, 0x7F8}, kBits[5] = {0, 0, 0, 0x1E36CB0, 0x1E36CC8};
    const s32 rows = page == 0 ? 21 : 20, top = -scroll / 69;
    const F by = page == 4 ? F::raw(0) : aside(page);
    for (s32 r = std::max(top, 0); r < rows && r <= top + 3; r++) {
        const u32 base = 100 * u32(r);
        const u8 bits = kBits[page] ? ram[kBits[page] + u32(r)] : 0;
        for (const Column& c : kColumns[page])
            if (c.id != 0xFF && (c.bit == 0 || (bits & c.bit) != 0))
                out(0x236EB8, {out.find(own, kFirst[page] + base + c.id)});
        const auto shared = [&](u32 id) { out(0x27B2B0, {base + id, all}, {by.bits}); };
        shared(0x7DA);
        if (r > 8) // two digits
            shared(0x7DB);
        for (u32 id : {0x7DCu, 0x7DDu, 0x7E4u, 0x7E5u})
            shared(id);
        out(0x2368E8, {out.find(all, base + 0x7E6), 0x2E2B60 - 16 * page});
        shared(0x7E6);
        const u32 last = out.find(all, base + 0x7EE);
        out(0x1D5990, {sp, last + 0x10});
        if (page != 4)
            out.add(sp + 0x30, by);
        out.placed(last, sp);
    }
}

void records_draw(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    if (out(0x201A88, {0x6A}) == 0 || ram[kDraw] != 1)
        return;
    const u32 page = rd32(ram, kPage);
    out(0x24CB90, {}, {kOne});
    out.panels(0x1E34B20);
    if (rd32(ram, kStill) == 1) { // the page slides in: its head alone
        if (page < 5) {
            const u32 o = out.find(kLists[page], kHeads[page]);
            wr16(ram, o + 0x52, 1);
            out.placed(o, 0x1E34AA0);
        }
        out(0x235610, {0x1E36C30, out(0x248170)});
        out(0x1D5990, {sp, 0x1E34AE0});
        out.add(sp + 0x30, aside(page));
        if (const u32 o = out.find(kAll, 7); rd16(ram, o + 0x52) == 1)
            out.placed(o, sp);
    } else {
        out(0x278118, {1});
        out(0x235610, {0x1E36C30, out(0x248170)});
        if (page < 5)
            out(0x27B350, {page, kLists[page], kAll});
    }
    out(0x235610, {0x1E36BF0, out(0x248170)});
    out(0x248180, {50, 600, 0x45, 0x161});
    if (page < 5)
        out(0x27B630, {page, kLists[page], kAll, rd32(ram, kScroll)});
    out(0x248180, {0, 0x280, 0, 0x1C0});
    ram[kDraw] = 0;
}

} // namespace t4r::fight
