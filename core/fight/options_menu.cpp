#include "fight/options_menu.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

constexpr u32 kPages = 0x2B9DF0;   // 15 pages of 0x18 bytes (menus.md §3)
constexpr u32 kPage = 0x357898;    // u8: the page shown (gp - 0x52D8)
constexpr u32 kK = 0x1E34C20;      // page 0's block
constexpr u32 kStep = 0x357700;    // the entrance's frame t (gp - 0x5470)
constexpr u32 kEntranceDone = 0x3576A8; // gp - 0x54C8
constexpr u32 kHelp = 0x35769C;    // gp - 0x54D4

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

void sfx(const Out& out, u32 n) { out(0x2248A0, {n, 0, 0x100}); }

s32 bit(u32 w, int b) { return s32((w >> b) & 1); }

s32 wrap(s32 lo, s32 v, s32 hi) { return v < lo ? hi : (v > hi ? lo : v); } // 0x22B4A8

// An unsigned integer as the compiler converts it: halved (keeping the low bit) and doubled when bit 31
// is set.
u32 u2f(u32 x) {
    if (s32(x) >= 0)
        return ee::from_int(s32(x));
    const u32 h = ee::from_int(s32((x >> 1) | (x & 1)));
    return ee::add(h, h);
}

u32 obj(const Out& out, u32 L, u32 id) { return out(0x2358F8, {L, id}); }

void show(std::span<u8> ram, u32 o, u16 v) { wr16(ram, o + 0x52, v); }

u32 page_at(u32 pg) { return kPages + 0x18 * pg; }
u32 item_target_byte(std::span<const u8> ram, u32 page, u32 k) {
    return ram[rd32(ram, rd32(ram, page) + 0x18 * k)];
}

} // namespace

void options_frame(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 p = rd32(ram, 0x356030) | rd32(ram, 0x356034);
    const u32 e = rd32(ram, 0x356028) | rd32(ram, 0x35602C);
    out(0x273780, {out(0x197A28)});
    switch (out(0x197A28)) {
    case 0:
        out(0x27DCA0);
        out(0x27DCF0);
        out(0x197A18, {1});
        break;
    case 1:
        if (out(0x27DCD0) != 0 && out(0x27DDB0) != 0) {
            out(0x197550, {0});
            out(0x279130);
            out(0x22A980, {0});
            ram[kPage] = 0;
            out(0x197A18, {2});
        }
        break;
    case 2:
        ram[kPage] = 0;
        out(0x1E17B0, {page_at(0), e, p});
        out(0x273998);
        out(0x273920, {1});
        out(0x278160, {0});
        break;
    case 3: {
        ram[kPage] = 1;
        out(0x1E17B0, {page_at(1), e, p});
        const u32 pg = page_at(ram[kPage]);
        out(0x273FC8, {item_target_byte(ram, pg, 0), item_target_byte(ram, pg, 1), item_target_byte(ram, pg, 2),
                       item_target_byte(ram, pg, 3), item_target_byte(ram, pg, 4), item_target_byte(ram, pg, 5),
                       item_target_byte(ram, pg, 6)});
        out(0x273FA0, {1});
        break;
    }
    case 4: {
        ram[kPage] = 2;
        out(0x1E17B0, {page_at(2), e, p});
        const u32 pg = page_at(ram[kPage]);
        out(0x274E00, {item_target_byte(ram, pg, 0), item_target_byte(ram, pg, 1), item_target_byte(ram, pg, 2),
                       item_target_byte(ram, pg, 3)});
        out(0x274D98, {1});
        break;
    }
    case 5:
        ram[kPage] = 3;
        if (out(0x1E2970, {page_at(3)}) == 0) {
            sfx(out, 8);
            out(0x279130);
            out(0x197A18, {2});
        }
        out(0x276708, {0x36C2B8});
        out(0x276648, {1});
        break;
    case 6:
        ram[kPage] = 4;
        if (e & 0x90) {
            sfx(out, 8);
            out(0x197A18, {2});
        }
        out(0x278160, {1});
        out(0x2786A8);
        out(0x277F00, {1});
        break;
    case 7:
        ram[kPage] = 5;
        out(0x1E22B8, {page_at(5), e, p});
        out(0x2759B0);
        out(0x275988, {1});
        break;
    case 8:
        ram[kPage] = 6;
        out(0x1E17B0, {page_at(6), e, p});
        out(0x2776A0, {0, 0, item_target_byte(ram, page_at(ram[kPage]), 2)});
        out(0x277610, {1});
        break;
    case 9:
        out(0x196F60, {2});
        return;
    default:
        break;
    }
    out(0x1E1468, {page_at(ram[kPage])});
    if (ram[kPage] != 3)
        return;
    const u32 u = out(0x197558);
    for (u32 i = 0; i < 2; i++) {
        const u32 a = out(0x1E2950, {i, u});
        const u32 b = out(0x1E2930, {i, u});
        if (s32(out(0x221580, {i})) == -1) {
            ram[page_at(a) + 5] = 0;
            out(0x275EF0, {i, 1});
        } else {
            out(0x276558, {i});
            out(0x1E1468, {page_at(a)});
            out(0x276560, {page_at(a) + 5});
            out(0x1E1468, {page_at(b)});
            out(0x276630, {ram[page_at(b) + 5]});
            out(0x275EF0, {i, 0});
        }
    }
}

void options_navigate(std::span<u8> ram, StepCall call, u32 page, u32 e, u32 p) {
    const Out out{ram, call};
    if (out(0x231730) != 0)
        return;
    const u8 old = ram[page + 5];
    const s32 d = bit(p, 13) - bit(p, 15);
    const u8 c = u8(wrap(0, s32(old) + (bit(p, 14) - bit(p, 12)), s32(ram[page + 4]) - 1));
    ram[page + 5] = c;
    if (c != old) {
        sfx(out, 0xB);
        ram[page + 6] = 0;
        ram[page + 7] = 0;
    }
    const u32 I = rd32(ram, page) + 0x18 * ram[page + 5];
    const s8 type = s8(ram[I + 0x10]);
    if (type == 4) {
        out(0x1E1680, {page, I, u32(d)});
    } else if (type == 3 || type == 9) {
        if (type == 3)
            out(0x1E1710, {page, I, u32(d)});
        if (ram[page + 6] != 0)
            out(0x1E1680, {page, I, u32(-d)});
    }
    const u32 k = u32(s32(s8(u8(ram[I + 0x10] - 1))));
    if ((e & 0xF0) == 0 || k > 9)
        return;
    switch (k + 1) {
    case 1: // submenu
        sfx(out, 8);
        out(0x197A18, {ram[I + 8]});
        out(0x279130);
        break;
    case 2:
        sfx(out, 8);
        ram[rd32(ram, I)] = ram[I + 8];
        break;
    case 5:
        sfx(out, 8);
        out(rd32(ram, I + 4), {0});
        break;
    case 9: // DEFAULT
        if (ram[page + 6] == 0) {
            sfx(out, 0xB);
            ram[page + 6] = 1;
        } else if (ram[page + 7] == 0) {
            sfx(out, 0xB);
            ram[page + 6] = 0;
        } else {
            sfx(out, 8);
            out(0x1E15D0, {page});
        }
        break;
    case 10: // EXIT
        sfx(out, 8);
        out(0x197A18, {ram[I + 8]});
        ram[page + 5] = 0;
        break;
    default:
        break;
    }
}

u32 options_slider(std::span<u8> ram, StepCall call, u32 I, s32 d) {
    const Out out{ram, call};
    const u32 t = rd32(ram, I);
    s64 v = s64(s32(u32(ram[t]) + u32(d)));
    if (v < 0)
        v = 0;
    const s64 n = s8(ram[I + 0x11]);
    if (n <= v)
        v = n - 1;
    if (u64(v) == ram[t])
        return 0;
    sfx(out, 0xB);
    ram[t] = u8(v);
    if (const u32 fn = rd32(ram, I + 4))
        out(fn, {u32(v)});
    return 1;
}

u32 options_choice(std::span<u8> ram, StepCall call, u32 I, s32 d) {
    const Out out{ram, call};
    u8 v = ram[rd32(ram, I)];
    if (d != 0)
        v = u8(wrap(0, s32(v) + d, s32(s8(ram[I + 0x11])) - 1));
    const u32 t = rd32(ram, I);
    if (v == ram[t])
        return 0;
    sfx(out, 0xB);
    ram[t] = v;
    if (const u32 fn = rd32(ram, I + 4))
        out(fn, {v});
    return 1;
}

void options_defaults(std::span<u8> ram, StepCall call, u32 page) {
    const Out out{ram, call};
    for (s32 i = 0; i < s32(ram[page + 4]); i++) {
        const u32 I = rd32(ram, page) + 0x18 * u32(i);
        if (rd32(ram, I) == 0)
            continue;
        if (ram[I + 0x10] == 9) {
            ram[page + 7] = 0;
            ram[page + 6] = 0;
        } else {
            ram[rd32(ram, I)] = ram[I + 8];
            if (const u32 fn = rd32(ram, I + 4))
                out(fn, {ram[I + 8], rd32(ram, I)});
        }
    }
}

void options_rows(std::span<u8> ram, StepCall call, u32 page) {
    const Out out{ram, call};
    for (s32 u = 0; u < s32(ram[page + 4]); u++) {
        const u32 items = rd32(ram, page);
        if (u32(u) == ram[page + 5]) {
            out(0x2738F0, {u32(u)});
            out(0x273F70, {ram[page + 5]});
            out(0x274D68, {ram[page + 5]});
            out(0x2775E0, {ram[page + 5]});
        }
        const s8 type = s8(ram[items + 0x18 * u32(u) + 0x10]);
        if (type == 6) {
            out(0x2756B0, {ram[page + 6] == 0 ? 1u : 0u});
        } else if (type == 9) {
            if (ram[page + 6] == 0) {
                out(0x276528, {0});
                out(0x274C08, {0});
                out(0x273E38, {0});
            } else {
                out(0x276528, {1});
                out(0x274C08, {1});
                out(0x273E38, {1});
                const u32 v = ram[page + 7] != 0 ? 1 : 0;
                out(0x276540, {v});
                out(0x274C00, {v});
                out(0x273E30, {v});
            }
        }
    }
}

void options_set_row(std::span<u8> ram, u32 B, u32 row) {
    ram[B + 2] = ram[B + 1];
    ram[B + 1] = u8(row);
    ram[B] = ram[B + 2] != u8(row) ? 1 : 0;
}

void options_show_records(std::span<u8> ram, u32 v) {
    for (u32 i = 0; i < rd32(ram, 0x1E34E28); i++)
        wr16(ram, rd32(ram, 0x1E34E30 + 4 * i) + 0x52, u16(v));
}

void options_page0_update(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    if (out(0x201A88, {100}) == 0)
        return;
    if (out(0x2791B0, {kK}) != 0)
        return;
    const u32 L = rd32(ram, kK + 4);
    for (u32 i = 0; i < rd32(ram, L + 0x28); i++)
        show(ram, rd32(ram, L + 0x30 + 4 * i), 1);
    const u32 row = ram[kK + 0xE];
    const u32 o = obj(out, L, 0x6E);
    const u32 r = obj(out, L, rd32(ram, 0x32D6F0 + 4 * row));
    wr32(ram, o + 0x44, ee::sub(rd32(ram, r + 0x44), 0x40C00000u)); // - 6.0
    wr32(ram, o + 0x5C, out(0x2481F8, {ram[kK + 0xD]}));
    for (u32 id = 200; id < 0xCF; id++)
        out(0x2368E8, {obj(out, L, id), 0x2E1EF0});
    out(0x2368E8, {obj(out, L, rd32(ram, 0x32D6F0 + 4 * row)), 0x2E1EE0});
    for (u32 id = 400; id < 0x197; id++) {
        out(0x2368E8, {obj(out, L, id), 0x2E1F00});
        out(0x2368E8, {obj(out, L, 0x196), 0x2E1F20});
    }
    const u32 sel = rd32(ram, 0x32D730 + 4 * row);
    out(0x2368E8, {obj(out, L, sel), 0x2E1F10});
    if (sel == 0x196)
        out(0x2368E8, {obj(out, L, 0x196), 0x2E1F30});
    if (row <= 6)
        wr32(ram, kHelp, 0x13 + row);
    const s32 h = s32(rd32(ram, kHelp));
    if (h != s32(s16(rd16(ram, kK + 0x10)))) {
        out(0x248750, {u32(h), 0});
        wr16(ram, kK + 0x10, u16(rd32(ram, kHelp)));
    }
    // The help text goes through the 0x400-byte buffer at the base of the original's frame (sp).
    out(0x248758, {rd32(ram, kHelp), sp});
    out(0x234710, {0x1E34900, sp, 6, 7});
}

void options_page0_draw(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (ram[kK + 9] != 1 || out(0x201A88, {100}) == 0)
        return;
    const u32 one = 0x3F800000u;
    out(0x24CC60, {}, {one});
    out(0x24CD40, {0x1E34A60, 2}, {one});
    out(0x24CD40, {0x1E349E0, 3}, {one});
    out(0x24CD40, {0x1E34A20, 4}, {one});
    if (rd32(ram, kEntranceDone) == 1)
        out(0x24CD40, {0x1E349A0, 6}, {one});
    const u32 L = rd32(ram, kK + 4);
    if (obj(out, L, 900) != 0)
        show(ram, obj(out, L, 900), 0);
    for (u32 i = 0; i < rd32(ram, L + 0x28); i++) {
        const u32 o = rd32(ram, L + 0x30 + 4 * i);
        const u32 id = rd32(ram, o + 0x54);
        if (id == 5)
            out(0x2367E8, {o, 0x1E34920});
        else if (id == 7)
            out(0x2367E8, {o, 0x1E34960});
        else
            out(0x236EB8, {o});
    }
    ram[kK + 9] = 0;
}

void options_page0_reset(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x201A88, {100}) == 0)
        return;
    out(0x2700C0, {kK, 5, 7, 0x1E34920});
    const u32 L = rd32(ram, kK + 4);
    for (u32 i = 0; i < rd32(ram, L + 0x28); i++)
        show(ram, rd32(ram, L + 0x30 + 4 * i), 0);
    out(0x1E2B30);
}

u32 options_entrance(std::span<u8> ram, StepCall call, u32 K) {
    const Out out{ram, call};
    if (rd32(ram, K + 0x30) == 1) {
        out(0x279130);
        wr32(ram, kStep, 0);
        wr32(ram, K + 0x30, 0);
    }
    if (rd32(ram, kStep) > 0x10) {
        wr32(ram, kEntranceDone, 1);
        return 0;
    }
    const u32 t = rd32(ram, kStep);
    const u32 a = 0xC2880000u, b = 0xC34C0000u; // -68.0, -204.0
    auto common = [&](u32 L, u32 id5, u32 id7) {
        out(0x272EF0, {0, 6, t, id5, L, 0x1E34920}, {a, b});
        out(0x273220, {0, 6, t, id7, L, 0x1E34920}, {0x41000000u}); // 8.0
    };
    switch (out(0x273788)) {
    case 2:
        if (out(0x201A88, {100}) != 0) {
            wr32(ram, 0x1E34994, 0xC3280000u); // -168.0
            common(rd32(ram, 0x1E34C24), 5, 7);
            out(0x273790, {6, 0x10, t});
        }
        break;
    case 3:
        if (out(0x201A88, {0x65}) != 0) {
            wr32(ram, 0x1E34994, 0xC3280000u);
            common(rd32(ram, 0x1E34C74), 5, 7);
            out(0x273E40, {6, 0x10, t});
        }
        break;
    case 4:
        if (out(0x201A88, {0x66}) != 0) {
            wr32(ram, 0x1E34994, 0xC3280000u);
            common(rd32(ram, 0x1E34CC4), 5, 7);
            out(0x274C10, {6, 0x10, t});
        }
        break;
    case 5:
        if (out(0x201A88, {0x67}) != 0) {
            common(rd32(ram, 0x1E34D64), 0x3ED, 0x3EF);
            out(0x276080, {6, 0x10, t});
        }
        break;
    case 6: {
        if (out(0x201A88, {0x6A}) == 0)
            break;
        wr32(ram, 0x1E34B14, 0xC3280000u);
        const u32 sel = rd32(ram, 0x3576C8); // gp - 0x54A8
        static const u32 kL[4] = {0x1E366B0, 0x1E361C0, 0x1E35CD0, 0x1E357E0};
        static const u32 kId[4] = {0xC355, 0x9C45, 0x7535, 0x4E25};
        if (sel < 4) {
            out(0x272EF0, {0, 6, t, kId[sel], kL[sel], 0x1E34AA0}, {0xC2900000u, b});
            out(0x273220, {0, 6, t, 7, 0x1E34E00, 0x1E34AA0}, {0x42800000u});
        } else if (sel == 4) {
            out(0x272EF0, {0, 6, t, 5, 0x1E352F0, 0x1E34AA0}, {0xC2900000u, b});
            out(0x273220, {0, 6, t, 7, 0x1E34E00, 0x1E34AA0}, {0x42800000u});
        }
        out(0x279048, {0, 6, t});
        break;
    }
    case 7:
        if (out(0x201A88, {0x68}) != 0) {
            common(rd32(ram, 0x1E34D14), 5, 7);
            out(0x275760, {6, 0x10, t});
        }
        break;
    case 8:
        if (out(0x201A88, {0x69}) != 0) {
            wr32(ram, 0x1E34994, 0xC3280000u);
            common(rd32(ram, 0x1E34DB4), 5, 7);
            out(0x277488, {6, 0x10, t});
        }
        break;
    default:
        break;
    }
    wr32(ram, kStep, rd32(ram, kStep) + 1);
    wr32(ram, kEntranceDone, 0);
    return 1;
}

void options_panel_matrix(std::span<u8> ram, StepCall call, u32 id, u32 to) {
    const Out out{ram, call};
    out(0x1D5990, {to, obj(out, 0x1CE5ED0, id) + 0x10});
}

void options_take_matrices(std::span<u8> ram, StepCall call, u32 K, u32 a, u32 b, u32 R) {
    const Out out{ram, call};
    const u32 L = rd32(ram, K + 4);
    out(0x1D5990, {R, obj(out, L, a) + 0x10});
    out(0x1D5990, {R + 0x40, obj(out, L, b) + 0x10});
    out(0x24CF90, {R + 0x80});
    out(0x24CFD0, {R + 0xC0});
    out(0x24D010, {R + 0x100});
    out(0x24D050, {R + 0x140});
}

namespace {
void hide_all(std::span<u8> ram, u32 K) {
    const u32 L = rd32(ram, K + 4);
    for (u32 i = 0; i < rd32(ram, L + 0x28); i++)
        show(ram, rd32(ram, L + 0x30 + 4 * i), 0);
}
} // namespace

void options_page_reset(std::span<u8> ram, StepCall call, u32 slot, u32 K) {
    const Out out{ram, call};
    if (out(0x201A88, {slot}) == 0)
        return;
    out(0x2700C0, {K, 5, 7, 0x1E34920});
    hide_all(ram, K);
}

void options_page3_reset(std::span<u8> ram, StepCall call) {
    constexpr u32 K = 0x1E34D60;
    const Out out{ram, call};
    if (out(0x201A88, {0x67}) == 0)
        return;
    out(0x2700C0, {K, 0x3ED, 0x3EF, 0x1E34920});
    if (out(0x201A88, {0x67}) != 0)
        hide_all(ram, K);
    for (u32 id : {0x4B0u, 0x4B1u, 0x4B3u})
        out(0x2368E8, {obj(out, rd32(ram, K + 4), id), 0x2E1EF0});
    wr32(ram, 0x1E34994, 0xC3280000); // -168.0
}

void options_page4_reset(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x201A88, {0x68}) == 0)
        return;
    out(0x2700C0, {0x1E34D10, 5, 7, 0x1E34920});
    hide_all(ram, 0x1E34D10);
    out(0x248750, {0x90, 0});
    out(0x248750, {0x44, 0});
}

void options_page6_reset(std::span<u8> ram, StepCall call) {
    constexpr u32 K = 0x1E36B98, R = 0x1E34AA0, kView = 0x3576C8;
    static const u32 kTitles[5] = {0xC355, 0x9C45, 0x7535, 0x4E25, 5}; // the title object of each view
    const Out out{ram, call};
    if (out(0x201A88, {0x6A}) == 0)
        return;
    if (const u32 view = rd32(ram, kView); view < 5)
        out(0x2700C0, {K, kTitles[view], 7, R});
    wr32(ram, R + 0x38, ee::add(rd32(ram, R + 0x38), 0x40800000)); // + 4.0
    hide_all(ram, K);
    wr32(ram, kView, 4);
    wr32(ram, 0x357C84, 1);
    for (u32 a = 0x3576CC; a <= 0x3576E0; a += 4)
        wr32(ram, a, 0);
}

void options_pads_reset(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 set = out(0x197558);
    for (u32 p = 0; p < 2; p++) {
        ram[page_at(out(0x1E2950, {p, set})) + 5] = 0;
        out(0x26FF80, {p, 0});
    }
}

void options_reset_pages(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    static const u32 kBlocks[7] = {0x1E34C50, 0x1E34CA0, 0x1E34CF0, 0x1E34D90, 0x1E34D40, 0x1E34DE0, 0x1E36BC8};
    static const u32 kResets[7] = {0x273858, 0x273EE0, 0x274CD8, 0x276418, 0x2756B8, 0x277550, 0x277D98};
    for (int i = 0; i < 7; i++) {
        wr32(ram, kBlocks[i], 1);
        out(kResets[i]);
    }
    out(0x197660, {0xF});
}

void options_slide(std::span<u8> ram, StepCall call, u32 a, u32 b, u32 lo, u32 hi, u32 t, u32 id, u32 L, u32 R) {
    const Out out{ram, call};
    if (obj(out, L, id) == 0)
        return;
    show(ram, obj(out, L, id), 1);
    if (t < lo || hi < t)
        return;
    const u32 q = ee::div(ee::sub(a, b), ee::sub(u2f(hi), u2f(lo)));
    wr32(ram, R + 0x30, ee::add(ee::mul(q, ee::sub(u2f(t), u2f(lo))), b));
}

void options_grow(std::span<u8> ram, StepCall call, u32 a, u32 lo, u32 hi, u32 t, u32 id, u32 L, u32 R) {
    const Out out{ram, call};
    show(ram, obj(out, L, id), 1);
    if (t < lo || hi < t)
        return;
    const u32 u = u2f(t - lo), w = u2f(hi - lo);
    wr32(ram, R + 0x54, ee::div(ee::mul(a, u), w));
    for (u32 off : {0xD4u, 0x114u, 0x154u})
        wr32(ram, R + off, ee::div(u, w));
}

void options_reveal(std::span<u8> ram, StepCall call, u32 lo, u32 hi, u32 t) {
    const Out out{ram, call};
    if (t < lo || hi < t)
        return;
    const s32 i = (s32(t - lo) * 6) / s32(hi - lo);
    const u32 L = rd32(ram, kK + 4);
    show(ram, obj(out, L, 5), 1);
    show(ram, obj(out, L, 7), 1);
    show(ram, obj(out, L, rd32(ram, 0x32D6D0 + 4 * u32(i + 1))), 1);
    show(ram, obj(out, L, rd32(ram, 0x32D6B0 + 4 * u32(i))), 1);
}

void options_panel(std::span<u8> ram, StepCall call, u32 a, u32 R, u32 i) {
    const Out out{ram, call};
    const u32 x = out(0x248160);
    const u32 y = out(0x248170);
    out(0x235610, {x, y});
    out(0x24CA18);
    out(0x235968, {0x1CE5ED0}, {a});
    out(0x2367E8, {obj(out, 0x1CE5ED0, i), R});
}

} // namespace t4r::fight
