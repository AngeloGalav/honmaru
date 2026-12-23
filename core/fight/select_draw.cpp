// The character select screen's draw helpers, ported from docs/specs/menus.md §9.2.

#include "fight/select_draw.h"

#include <initializer_list>

#include "base/ee_float.h"
#include "sdk/vu0.h"

namespace t4r::fight {

namespace {

constexpr u32 kOne = 0x3F800000u, kZero = 0;
constexpr u32 k244 = 0x43740000u, k306 = 0x43990000u, k128 = 0x43000000u;
constexpr u32 kPlayers = 0x36C340, kSelectRec = 0x36C410, kSeen = 0x3578FC;
constexpr u32 kBaseFrame = 0x397170, kViewFrame = 0x396F70; // the grid frame and the view (§9.3)

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

using Row = u32[4];

} // namespace

void select_frame_tile(std::span<u8> ram, u32 corners, u32 rgb, u32 alpha, u32 sp, StepCall call) {
    (void)sp;
    const Out c{ram, call};
    c(0x1F2830, {0x1B, 0x22, corners, rgb}, {k244, k306, alpha});
}

void select_portrait_quad(std::span<u8> ram, u32 on, u32 kind, u32 pic, u32 corners, u32 alpha, u32 sp,
                          StepCall call) {
    const Out c{ram, call};
    for (u32 k = 0; k < 3; k++)
        ram[sp + k] = ram[0x3568E0 + k];
    if (on == 0 || s32(pic) < 0)
        return;
    u32 flags = 0x21;
    if (kind == 1 && (pic == 0xE || pic == 0x12 || pic == 0xC)) {
        pic = pic == 0xE ? 0x18 : pic == 0x12 ? 0x19 : 0x1A;
        flags = 0x29;
    }
    c(0x1F2830, {pic, flags, corners, sp}, {k244, k306, alpha});
}

void select_seen_update(std::span<u8> ram) {
    u32 mask = rd32(ram, kSeen);
    for (u32 i = 0; i < 2; i++) {
        const u32 rec = kPlayers + 0x68 * i, prev_at = 0x357908 + 4 * i, flag_at = 0x357900 + 4 * i;
        const s32 cur = s8(ram[rec + 0x20]);
        const u32 prev = rd32(ram, prev_at);
        bool check = false;
        if (prev == 3)
            check = (u32(cur - 5) < 4) || cur == 0xE;
        else if (prev == 10)
            check = cur == 0xF;
        else if ((prev >= 5 && prev <= 8) || prev == 0xE) {
            if (cur == 3)
                wr32(ram, flag_at, 0);
        }
        if (check && rd32(ram, flag_at) == 0) {
            const u32 who = rd32(ram, rec);
            if (who != 8) {
                wr32(ram, flag_at, 1);
                mask |= 1u << (who & 31);
                wr32(ram, kSeen, mask);
            }
        }
        wr32(ram, prev_at, u32(cur));
    }
}

void select_seen_clear(std::span<u8> ram) { wr32(ram, kSeen, 0); }

u32 select_seen(std::span<u8> ram, u32 i) { return rd32(ram, kSeen) & (1u << (i & 31)); }

u32 select_entry_by_id(std::span<u8> ram, u32 id) {
    for (u32 k = 0; k < 0x70; k++) {
        const u32 e = 0x30E100 + 0x1C * k;
        if (u32(s32(s16(rd16(ram, e)))) == id)
            return rd32(ram, e + 4);
    }
    return 0x12;
}

u32 select_table_word(std::span<u8> ram, u32 a, u32 b) {
    if (0x14 < s32(a))
        a = 0;
    return rd32(ram, rd32(ram, 0x2BA620 + 12 * a) + 4 * b);
}

u32 select_entry_call(std::span<u8> ram, const u32* args, u32 sp, StepCall call) {
    (void)sp;
    return call(ram, rd32(ram, 0x30E100 + 0x1C * args[0] + 0x18), args, 8, nullptr, 0);
}

u32 select_wrap_x(std::span<u8> ram, u32 f) {
    const u32 a = rd32(ram, 0x355AE0);
    if (ee::compare(a, f) <= 0)
        return ee::add(ee::sub(f, a), rd32(ram, 0x355AE4));
    const u32 cc = rd32(ram, 0x355AE8);
    if (ee::compare(f, cc) <= 0)
        return ee::sub(a, ee::sub(cc, f));
    return f;
}

u32 select_stage_pick(std::span<u8> ram, StepCall call) {
    const Out c{ram, call};
    const s32 m = s32(c(0x1978A0, {}));
    if (m < 8 && 5 < m)
        return rd32(ram, kSelectRec + 0x84);
    const u32 kind = rd32(ram, 0x2A8BF8);
    if (kind == 7 || kind == 8)
        return rd32(ram, kSelectRec + 0x84);
    if (kind != 4 && !(ram[0x2A8C1F] < 2))
        return rd32(ram, kSelectRec + 0x84);
    return c(0x20E038, {c(0x1E9EE8, {c(0x197A98, {})})});
}

u32 select_flag_52(std::span<u8> ram, StepCall call) {
    const Out c{ram, call};
    c(0x201A88, {0x52});
    return rd32(ram, 0x3568D4);
}

void select_set_level(std::span<u8> ram, u32 f, StepCall call) {
    const Out c{ram, call};
    wr32(ram, 0x39B120, c(0x29F110, {}, {ee::mul(f, k128)}));
}

void front_fade_start(std::span<u8> ram, u32 n, u32 r, u32 g, u32 b) {
    if (n == 0)
        return;
    wr32(ram, 0x1CE6620, n);
    wr32(ram, 0x1CE6610, 1);
    const u32 step = ee::div(k128, ee::from_int(s32(n)));
    ram[0x1CE6624] = u8(r);
    ram[0x1CE6625] = u8(g);
    ram[0x1CE6626] = u8(b);
    wr32(ram, 0x1CE6614, 0);
    wr32(ram, 0x1CE661C, 0);
    wr32(ram, 0x1CE6618, step);
}

void select_grid(std::span<u8> ram, u32 p0, u32 p1, u32 sp, StepCall call) {
    const Out c{ram, call};
    constexpr u32 kHalfF = 0x3F000000u, k54 = 0x42580000u, k56 = 0x42600000u, k48 = 0x42400000u,
                  k50 = 0x42480000u, kBase = 0x397170, kView = 0x396F70, kFlags = 0x3578F4;
    auto cosf = [&](u32 a) { return c(0x297988, {}, {a}); };
    auto paused = [&] { return c(0x1A8F70, {}); };
    wr32(ram, sp + 0xC0, p0);
    wr32(ram, sp + 0xC4, p1);
    c(0x1D59D8, {sp});
    c(0x1D5A20, {kBase, sp, kBase + 0x80});
    c(0x1D5958, {kBase, kBase, kBase + 0x90});
    wr32(ram, sp + 0xC8, sp + 0x80);
    const u32 C = rd32(ram, 0x3551BC);
    for (u32 i = 0; i < 20; i++) {
        const u32 S = 0x397850 + 0x190 * i, alpha_at = S + 0x104, scale_at = S + 0x108;
        u32 grey = 0x80;
        // tick: when not paused, phase += step and timer − 1; returns the timer as it stands after.
        auto tick = [&](u32 step_at) {
            if (paused() == 0) {
                const s32 t = s32(rd32(ram, S + 0xF4));
                const u32 ph = ee::add(rd32(ram, S + 0xFC), rd32(ram, step_at));
                wr32(ram, S + 0xF4, u32(t - 1));
                wr32(ram, S + 0xFC, ph);
            }
            return s32(rd32(ram, S + 0xF4));
        };
        switch (rd32(ram, S + 0xF0)) {
        case 0:
            wr32(ram, alpha_at, 0);
            wr32(ram, scale_at, 0);
            wr32(ram, S + 0xF0, 1);
            [[fallthrough]];
        case 1:
            if (rd32(ram, kFlags) & 8) {
                wr32(ram, S + 0xFC, 0);
                wr32(ram, S + 0xF4, 0x10);
                wr32(ram, alpha_at, 0);
                wr32(ram, S + 0xF0, 2);
            }
            break;
        case 2: {
            const u32 pi = rd32(ram, 0x3551AC);
            u32 v = cosf(rd32(ram, S + 0xFC));
            wr32(ram, scale_at, ee::add(ee::mul(ee::add(v, kOne), kHalfF), kOne));
            v = cosf(ee::add(rd32(ram, S + 0xFC), pi));
            wr32(ram, alpha_at, ee::mul(ee::add(v, kOne), kHalfF));
            if (!(tick(0x3551B0) > 0)) {
                wr32(ram, scale_at, kOne);
                wr32(ram, alpha_at, kOne);
                wr32(ram, kFlags, rd32(ram, kFlags) | 0x80000);
                wr32(ram, S + 0xF0, 3);
            }
            break;
        }
        case 3: {
            if (rd32(ram, kFlags) & 0x200) {
                wr32(ram, S + 0xF0, 5);
                break;
            }
            auto picks = [&](u32 p) {
                const s32 st = s8(ram[p + 0x20]);
                return (st == 3 || st == 10) && rd32(ram, p) == i;
            };
            if (picks(p0) || picks(p1))
                grey = 0xA8;
            if (c(0x1F22B0, {i}) != 0) {
                wr32(ram, S + 0xF4, 0x3C);
                wr32(ram, S + 0xF0, 4);
                wr32(ram, S + 0xFC, 0);
            }
            break;
        }
        case 4: {
            if (rd32(ram, kFlags) & 0x200) {
                wr32(ram, S + 0xF0, 5);
                break;
            }
            const u32 v = cosf(rd32(ram, S + 0xFC));
            grey = c(0x29F110, {}, {ee::mul(ee::mul(ee::add(v, kOne), kHalfF), k128)}) + 0x80;
            if (!(grey < 0x100))
                grey = 0xFF;
            if (!(tick(0x3551B4) > 0))
                wr32(ram, S + 0xF0, rd32(ram, S + 0xF0) - 1);
            break;
        }
        case 5:
            wr32(ram, S + 0xF4, 0x1E);
            wr32(ram, S + 0xF0, 6);
            wr32(ram, S + 0xFC, 0);
            [[fallthrough]];
        case 6: {
            const u32 v = cosf(rd32(ram, S + 0xFC));
            wr32(ram, alpha_at, ee::mul(ee::add(v, kOne), kHalfF));
            if (!(tick(0x3551B8) > 0)) {
                wr32(ram, alpha_at, 0);
                wr32(ram, S + 0xF0, 7);
            }
            break;
        }
        default:
            break;
        }
        // The picture.
        const u32 cell = c(0x1E30B8, {i});
        u32 tex;
        if (!(rd16(ram, cell) < 0x15)) {
            tex = 0x19;
            grey = 0x80;
        } else {
            const u32 id = rd16(ram, cell);
            tex = 0x18;
            if (c(0x1E2DA0, {c(0x1E2F50, {id, 0})}) != 0) {
                tex = c(0x24F108, {c(0x1E2FC0, {rd16(ram, cell)})});
                if (tex == 0x14 && c(0x1E2DA0, {c(0x1E2F50, {0xF, 2})}) != 0)
                    tex = 0xF;
            }
        }
        // The cell's matrices.
        c(0x1D59D8, {sp});
        c(0x1D5A20, {S, sp, S + 0x80});
        c(0x1D5958, {S, S, S + 0x90});
        c(0x1D57C0, {sp, kBase, S});
        c(0x1D57C0, {S + 0x40, kView, sp});
        const u32 corners = sp + 0x40;
        // The frame tile.
        u32 k = rd32(ram, scale_at);
        u32 hy = ee::mul(ee::div(ee::mul(k, k56), C), kHalfF);
        u32 hx = ee::mul(ee::mul(k, k54), kHalfF);
        const u32 nx = hx ^ 0x80000000u, ny = hy ^ 0x80000000u;
        const u32 pts[4][2] = {{nx, ny}, {hx, ny}, {nx, hy}, {hx, hy}};
        for (u32 v = 0; v < 4; v++) {
            wr32(ram, sp + 0x80 + 0x10 * v, pts[v][0]);
            wr32(ram, sp + 0x84 + 0x10 * v, pts[v][1]);
            wr32(ram, sp + 0x88 + 0x10 * v, 0);
            wr32(ram, sp + 0x8C + 0x10 * v, kOne);
        }
        c(0x1D5D90, {corners, S + 0x40, sp + 0x80, 4, 1});
        for (u32 v = 0; v < 4; v++)
            wr32(ram, corners + 8 + 0x10 * v, 0xF000);
        c(0x1F2B60, {0x1A, 0x22, corners, 0x80}, {k54, k56, rd32(ram, alpha_at)});
        // The portrait, its points kept in the cell.
        k = rd32(ram, scale_at);
        hy = ee::mul(ee::div(ee::mul(k, k50), C), kHalfF);
        hx = ee::mul(ee::mul(k, k48), kHalfF);
        wr32(ram, S + 0xD0, hx);
        wr32(ram, S + 0xB0, hx);
        wr32(ram, S + 0xC0, hx ^ 0x80000000u);
        wr32(ram, S + 0xA0, hx ^ 0x80000000u);
        wr32(ram, S + 0xD4, hy);
        wr32(ram, S + 0xC4, hy);
        wr32(ram, S + 0xB4, hy ^ 0x80000000u);
        wr32(ram, S + 0xA4, hy ^ 0x80000000u);
        c(0x1D5D90, {corners, S + 0x40, S + 0xA0, 4, 1});
        for (u32 v = 0; v < 4; v++)
            wr32(ram, corners + 8 + 0x10 * v, 0xF000);
        c(0x1F2B60, {tex, 0x21, corners, grey}, {k48, k50, rd32(ram, alpha_at)});
    }
}

void select_panels(std::span<u8> ram, u32 p0, u32 p1, u32 sp, StepCall call) {
    const Out c{ram, call};
    constexpr u32 kHalfF = 0x3F000000u, k207 = 0x434F0000u, kN207 = 0xC34F0000u, k500 = 0x43FA0000u,
                  k320 = 0x43A00000u, kFlags = 0x3578F4;
    auto cosf = [&](u32 a) { return c(0x297988, {}, {a}); };
    wr32(ram, sp + 0x90, p0);
    for (u32 k = 0; k < 3; k++)
        ram[sp + 0x80 + k] = ram[0x3568E0 + k];
    wr32(ram, sp + 0x94, p1);
    const u32 corners = sp + 0x40, rgb0 = sp + 0x80;
    for (u32 i = 0; i < 2; i++) {
        const u32 P = i ? p1 : p0, B = 0x397530 + 0x190 * i;
        const u32 shown_at = B + 0x104, next_at = B + 0x108, a0_at = B + 0x10C, a1_at = B + 0x110;
        u32 shown = 0, pic = 0;
        auto from_file = [&](u32 file) {
            shown = 1;
            pic = c(0x24F0F0, {c(0x1E2FF8, {file})});
        };
        auto from_slot = [&] {
            shown = 1;
            pic = c(0x24F0F0, {c(0x1E2FC0, {rd32(ram, P + 8)})});
            if (pic == 0x14 && c(0x1E2DA0, {c(0x1E2F50, {0xF, 2})}) != 0)
                pic = 0xF;
        };
        const u32 s = u32(s32(s8(u8(ram[P + 0x20] - 2))));
        if (s < 0xE) {
            switch (s) {
            case 0:
            case 1:
                if (c(0x197BF0, {i}) != 0)
                    from_slot();
                break;
            case 8:
                from_slot();
                break;
            case 9:
                if (ram[0x2A8C06] == 1)
                    from_file(u32(s32(s16(rd16(ram, rd32(ram, 0x2A9420 + 4 * i) + 0x48)))));
                break;
            case 7:
                wr32(ram, shown_at, 0xFFFFFFFFu);
                break;
            case 10:
            case 11:
                break;
            default: // 2..6, 12, 13
                from_file(rd32(ram, P + 0x10));
                break;
            }
        }
        if (!(pic < 0x1C))
            pic = 0;
        c(0x1D59D8, {sp});
        c(0x1D5A20, {B, sp, B + 0x80});
        c(0x1D5958, {B, B, B + 0x90});
        c(0x1D57C0, {B + 0x40, 0x396F70, B});
        c(0x1D5D90, {corners, B + 0x40, B + 0xA0, 4, 1});
        for (u32 v = 0; v < 4; v++)
            wr32(ram, corners + 8 + 0x10 * v, 0x300);
        if ((rd32(ram, kFlags) & 0x100) && s32(rd32(ram, B + 0xF0)) < 5)
            wr32(ram, B + 0xF0, 5);
        auto tick = [&](u32 step_at) {
            if (c(0x1A8F70, {}) == 0) {
                const s32 t = s32(rd32(ram, B + 0xF4));
                const u32 ph = ee::add(rd32(ram, B + 0xFC), rd32(ram, step_at));
                wr32(ram, B + 0xF4, u32(t - 1));
                wr32(ram, B + 0xFC, ph);
            }
            return s32(rd32(ram, B + 0xF4));
        };
        // The tile's colour: the panel's own bytes, or the shown picture's (when it has one).
        auto tile_rgb = [&] {
            if (shown == 0 || s32(rd32(ram, shown_at)) < 0)
                return rgb0;
            return c(0x24F120, {rd32(ram, shown_at)});
        };
        const u32 x0 = i == 0 ? kN207 : k207;
        switch (rd32(ram, B + 0xF0)) {
        case 0:
            if (c(0x1F7A50, {}) == 0)
                break;
            wr32(ram, B + 0xF0, 1);
            [[fallthrough]];
        case 1:
            if (rd32(ram, kFlags) & 4) {
                wr32(ram, B + 0xF0, 2);
                wr32(ram, B + 0x98, rd32(ram, 0x355184));
                wr32(ram, B + 0xFC, rd32(ram, 0x355188));
                wr32(ram, B + 0xF4, 0x1E);
                wr32(ram, B + 0x90, 0);
            }
            break;
        case 2: {
            u32 v = cosf(rd32(ram, B + 0xFC));
            wr32(ram, B + 0x90, ee::mul(ee::mul(ee::add(v, kOne), kHalfF), x0));
            v = cosf(ee::add(rd32(ram, B + 0xFC), rd32(ram, 0x35518C)));
            wr32(ram, B + 0x98, ee::add(ee::mul(ee::mul(ee::add(v, kOne), kHalfF), k500), rd32(ram, 0x355190)));
            tick(0x355194);
            v = cosf(rd32(ram, B + 0xFC));
            c(0x1F3BE8, {corners, rgb0}, {ee::mul(ee::add(v, kOne), kHalfF)});
            if (s32(rd32(ram, B + 0xF4)) > 0)
                break;
            wr32(ram, kFlags, rd32(ram, kFlags) | 0x40000);
            wr32(ram, B + 0x90, x0);
            wr32(ram, B + 0x98, rd32(ram, 0x355198));
            wr32(ram, shown_at, 0xFFFFFFFFu);
            wr32(ram, next_at, pic);
            wr32(ram, a0_at, kOne);
            wr32(ram, a1_at, 0);
            wr32(ram, B + 0xF0, 3);
            break;
        }
        case 3: {
            if (c(0x1F7A50, {}) == 0)
                shown = 0;
            c(0x1F3AF0, {shown, i, rd32(ram, shown_at), corners}, {rd32(ram, a0_at)});
            c(0x1F3BE8, {corners, tile_rgb()}, {kOne});
            if (shown == 0 || rd32(ram, shown_at) == pic)
                break;
            if (rd16(ram, c(0x1E30B8, {rd32(ram, P)})) < 0x15) {
                wr32(ram, next_at, pic);
                wr32(ram, a0_at, kOne);
                wr32(ram, a1_at, 0);
                wr32(ram, B + 0xF0, 4);
                wr32(ram, B + 0xF4, 0xC);
                wr32(ram, B + 0xFC, 0);
            } else {
                wr32(ram, shown_at, pic);
            }
            break;
        }
        case 4: {
            u32 v = cosf(rd32(ram, B + 0xFC));
            wr32(ram, a0_at, ee::mul(ee::add(v, kOne), kHalfF));
            v = cosf(ee::add(rd32(ram, B + 0xFC), rd32(ram, 0x35519C)));
            wr32(ram, a1_at, ee::mul(ee::add(v, kOne), kHalfF));
            c(0x1F3AF0, {shown, i, rd32(ram, shown_at), corners}, {rd32(ram, a0_at)});
            c(0x1F3AF0, {shown, i, rd32(ram, next_at), corners}, {rd32(ram, a1_at)});
            c(0x1F3BE8, {corners, c(0x24F120, {rd32(ram, next_at)})}, {kOne});
            if (tick(0x3551A0) > 0)
                break;
            wr32(ram, a0_at, kOne);
            wr32(ram, shown_at, rd32(ram, next_at));
            wr32(ram, a1_at, 0);
            wr32(ram, B + 0xF0, 3);
            break;
        }
        case 5:
            wr32(ram, shown_at, pic);
            wr32(ram, B + 0xFC, rd32(ram, 0x3551A4));
            wr32(ram, B + 0xF4, 0x1E);
            wr32(ram, B + 0xF0, 6);
            [[fallthrough]];
        case 6: {
            c(0x1F3AF0, {shown, i, rd32(ram, shown_at), corners}, {kOne});
            c(0x1F3BE8, {corners, tile_rgb()}, {kOne});
            const u32 v = ee::mul(ee::mul(ee::add(cosf(rd32(ram, B + 0xFC)), kOne), kHalfF), k320);
            wr32(ram, B + 0x90, i == 0 ? ee::sub(kN207, v) : ee::add(v, k207));
            if (tick(0x3551A8) > 0)
                break;
            wr32(ram, B + 0xF0, 7);
            wr32(ram, kFlags, rd32(ram, kFlags) | 0x1000000);
            break;
        }
        default:
            break;
        }
    }
}

void select_cursors(std::span<u8> ram, u32 p0, u32 p1, u32 sp, StepCall call) {
    const Out c{ram, call};
    constexpr u32 kHalfF = 0x3F000000u, k8 = 0x41000000u, k72 = 0x42900000u, kFlags = 0x3578F4;
    auto cell_pos = [](u32 n) { return 0x3978E0 + 0x190 * n; };
    wr32(ram, sp + 0x140, p0);
    wr32(ram, sp + 0x148, sp + 0x50);
    wr32(ram, sp + 0x144, p1);
    for (u32 k = 0; k < 9; k++)
        ram[sp + k] = ram[0x30FDB0 + k];
    c(0x2A23C4, {sp + 0x50, 0, 0x10});
    wr32(ram, sp + 0x5C, kOne);
    const u32 m = sp + 0x10;
    for (u32 i = 0; i < 2; i++) {
        const u32 B = 0x399790 + 0x190 * i, P = i ? p1 : p0;
        if (c(0x1A8F70, {}) == 0) {
            const u32 x = c(0x24F148, {}, {ee::add(rd32(ram, B + 0x88), rd32(ram, 0x3551C0))});
            const u32 ph = ee::add(rd32(ram, B + 0xE0), rd32(ram, 0x3551C4));
            wr32(ram, B + 0x88, x);
            wr32(ram, B + 0xE0, ph);
        }
        if (rd16(ram, P + 0x20) == 0x90A)
            continue;
        const u8 st = ram[P + 0x20];
        if (!(u32(st - 2) < 2) && s8(st) != 10)
            continue;
        u32 shown = 0;
        const u32 state = rd32(ram, B + 0xF0);
        bool follow = state == 1;
        if (state == 0 && (rd32(ram, kFlags) & 0x80000)) {
            const u32 n = rd32(ram, P);
            wr32(ram, B + 0x108, n);
            wr32(ram, B + 0x104, n);
            wr32(ram, B + 0xF0, 1);
            follow = true;
        }
        if (follow) {
            const u32 n = rd32(ram, P);
            shown = 1;
            wr32(ram, B + 0x108, n);
            wr32(ram, B + 0x104, n);
            for (u32 k = 0; k < 4; k++)
                wr32(ram, B + 0x90 + 4 * k, rd32(ram, cell_pos(n) + 4 * k));
        }
        // The cursor frame.
        const u32 size = ee::add(ee::mul(ee::mul(ee::sub(c(0x297B30, {}, {rd32(ram, B + 0xE0)}), kOne), kHalfF), k8),
                                 k72);
        const u32 hy = ee::mul(ee::div(size, rd32(ram, 0x3551C8)), kHalfF), hx = ee::mul(size, kHalfF);
        wr32(ram, B + 0xD0, hx);
        wr32(ram, B + 0xB0, hx);
        wr32(ram, B + 0xC0, hx ^ 0x80000000u);
        wr32(ram, B + 0xA0, hx ^ 0x80000000u);
        wr32(ram, B + 0xD4, hy);
        wr32(ram, B + 0xC4, hy);
        wr32(ram, B + 0xB4, hy ^ 0x80000000u);
        wr32(ram, B + 0xA4, hy ^ 0x80000000u);
        c(0x1D59D8, {m});
        c(0x1D5A20, {B, m, B + 0x80});
        c(0x1D5958, {B, B, B + 0x90});
        c(0x1D57C0, {m, kBaseFrame, B});
        c(0x1D57C0, {B + 0x40, kViewFrame, m});
        c(0x1D5D90, {sp + 0x70, B + 0x40, B + 0xA0, 4, 1});
        for (u32 v = 0; v < 4; v++)
            wr32(ram, sp + 0x78 + 0x10 * v, 0xF000);
        // The marker point, over the target cell.
        const u32 tgt = cell_pos(rd32(ram, B + 0x108));
        for (u32 k = 0; k < 4; k++)
            wr32(ram, sp + 0xB0 + 4 * k, rd32(ram, tgt + 4 * k));
        c(0x1D59D8, {m});
        c(0x1D5A20, {sp + 0xC0, m, B + 0x80});
        c(0x1D5958, {sp + 0xC0, sp + 0xC0, sp + 0xB0});
        c(0x1D57C0, {m, kBaseFrame, sp + 0xC0});
        c(0x1D57C0, {sp + 0x100, kViewFrame, m});
        c(0x1D5D40, {sp + 0x60, sp + 0x100, sp + 0x50, 1});
        wr32(ram, sp + 0x64, rd32(ram, sp + 0x64) + (u32((2 * s32(i) - 1) * 0x16) << 4));
        if (shown == 0)
            continue;
        const bool decided = s8(ram[P + 0x20]) == 10;
        const u32 rgb = decided ? sp + 6 : sp + 3 * i, pic = decided ? 0xE : i == 0 ? 8 : 9;
        c(0x1F2500, {0, 0x22, sp + 0x70, rgb}, {k72, k72, kOne});
        c(0x1F2430, {pic, 1, rd32(ram, sp + 0x60) - 0x6C00, rd32(ram, sp + 0x64) - 0x7200, 0x0FFFFFF0, 0x100, 0x100},
          {kOne});
    }
}

void select_name_plate(std::span<u8> ram, u32 x, u32 y, s32 pic, s32 colour, u32 alpha, u32 sp, StepCall call) {
    const Out c{ram, call};
    constexpr u32 k38 = 0x42180000u;
    for (u32 k = 0; k < 3; k++)
        ram[sp + 0x80 + k] = ram[0x3568E0 + k];
    if (pic < 0 || colour < 0)
        return;
    c(0x1D59D8, {sp});
    c(0x1D5BF0, {sp, sp}, {rd32(ram, x + 0x80)});
    c(0x1D5C60, {sp, sp}, {rd32(ram, x + 0x84)});
    c(0x1D5CD0, {x, sp}, {rd32(ram, x + 0x88)});
    c(0x1D5958, {x, x, x + 0x90});
    c(0x1D59D8, {sp});
    c(0x1D5A20, {y, sp, y + 0x80});
    c(0x1D5958, {y, y, y + 0x90});
    c(0x1D57C0, {sp, x, y});
    c(0x1D57C0, {y + 0x40, kViewFrame, sp});
    // Four corners from the given points, projected to sp+0x40 with the z words set.
    auto project = [&](auto point_at) {
        for (u32 t = 0; t < 4; t++)
            for (u32 w = 0; w < 4; w++)
                wr32(ram, y + 0xA0 + 0x10 * t + 4 * w, rd32(ram, point_at(t) + 4 * w));
        c(0x1D5D90, {sp + 0x40, y + 0x40, y + 0xA0, 4, 1});
        for (u32 v = 0; v < 4; v++)
            wr32(ram, sp + 0x48 + 0x10 * v, 0xF000);
    };
    for (u32 k = 0; k < 6; k++) {
        project([&](u32 t) { return 0x30FEC0 + 0x10 * rd32(ram, 0x310000 + 0x10 * k + 4 * t); });
        const u32 tex = (k == 0 || k == 5) ? 10 : 11;
        c(0x1F2500, {tex, 0x21, sp + 0x40, c(0x24F120, {u32(colour)})}, {rd32(ram, 0x3551CC), k38, alpha});
    }
    project([](u32 t) { return 0x30FF40 + 0x10 * t; });
    c(0x1F2E70, {u32(pic), 0x21, sp + 0x40}, {0x43370000u, 0x41B00000u, alpha});
    project([](u32 t) { return 0x30FFC0 + 0x10 * t; });
    c(0x1F2500, {0xC, 0x21, sp + 0x40, c(0x24F120, {u32(colour)})},
      {rd32(ram, 0x3551D4), k38, ee::mul(alpha, rd32(ram, 0x3551D0))});
    project([](u32 t) { return 0x30FF80 + 0x10 * t; });
    c(0x1F2500, {0xD, 0x21, sp + 0x40, sp + 0x80}, {0x43260000u, 0x42300000u, ee::mul(alpha, 0x3F400000u)});
}

void select_name_plates(std::span<u8> ram, u32 p0, u32 p1, StepCall call) {
    const Out c{ram, call};
    constexpr u32 kHalfF = 0x3F000000u, kFlags = 0x3578F4;
    for (u32 i = 0; i < 2; i++) {
        const u32 P = i ? p1 : p0, Q = 0x399AB0 + 0x190 * i, X = 0x397260 + 0xF0 * i, W = Q + 0x104;
        u32 pic = 0, colour = 0;
        bool go = false, fixed = false;
        auto from_file = [&](u32 f) {
            pic = c(0x24F0D8, {f});
            colour = c(0x24F0F0, {f});
        };
        switch (ram[P + 0x20]) {
        case 2:
        case 3:
            if (c(0x197BF0, {i}) == 0)
                break;
            [[fallthrough]];
        case 10:
            pic = c(0x24F0D8, {c(0x1E2FC0, {rd32(ram, P + 8)})});
            colour = c(0x24F0F0, {c(0x1E2FC0, {rd32(ram, P + 8)})});
            go = true;
            if (pic == 0x14 && c(0x1E2DA0, {c(0x1E2F50, {0xF, 2})}) != 0)
                pic = 0xF;
            break;
        case 4: case 5: case 6: case 7: case 8: case 14: case 15:
            go = fixed = true;
            from_file(c(0x1E2FF8, {rd32(ram, P + 0x10)}));
            break;
        case 11:
            if (ram[0x2A8C06] != 1)
                break;
            go = true;
            from_file(c(0x1E2FF8, {rd32(ram, P + 0x10)}));
            break;
        case 9:
            wr32(ram, W + 0, ~0u);
            wr32(ram, W + 8, ~0u);
            break;
        default:
            break;
        }
        if (!(pic < 0x18))
            pic = 0;
        if (!(colour < 0x1C))
            colour = 0;
        if (!go)
            continue;
        const u32 F = rd32(ram, kFlags);
        auto plate = [&](u32 a, u32 b, u32 t) { c(0x1F4DA8, {X, Q, a, b}, {t}); };
        auto ease = [&](u32 x) { return ee::mul(ee::add(c(0x297988, {}, {x}), kOne), kHalfF); };
        auto tick = [&](u32 step_at) {
            if (c(0x1A8F70, {}) == 0) {
                wr32(ram, Q + 0xF4, rd32(ram, Q + 0xF4) - 1);
                wr32(ram, Q + 0xFC, ee::add(rd32(ram, Q + 0xFC), rd32(ram, step_at)));
            }
            return s32(rd32(ram, Q + 0xF4)) > 0;
        };
        switch (rd32(ram, Q + 0xF0)) {
        case 0:
            if (!(F & 0x10))
                break;
            wr32(ram, W + 0xC, pic);
            wr32(ram, W + 0, ~0u);
            wr32(ram, W + 4, colour);
            wr32(ram, W + 8, ~0u);
            wr32(ram, Q + 0xF0, 1);
            break;
        case 1:
            if (F & 0x200) {
                wr32(ram, W + 0, colour);
                wr32(ram, W + 8, pic);
                plate(pic, colour, kOne);
                wr32(ram, Q + 0xF0, 3);
            } else if (fixed) {
                plate(pic, colour, kOne);
            } else if (!(rd16(ram, c(0x1E30B8, {rd32(ram, P)})) < 0x15)) {
                wr32(ram, W + 8, ~0u);
            } else {
                plate(rd32(ram, W + 8), rd32(ram, W + 0), kOne);
                if (rd32(ram, W + 8) != pic) {
                    wr32(ram, W + 4, colour);
                    wr32(ram, W + 0xC, pic);
                    wr32(ram, Q + 0xF0, 2);
                    wr32(ram, Q + 0xF4, 0xC);
                    wr32(ram, Q + 0xFC, 0);
                }
            }
            break;
        case 2: {
            // The old plate turns away while the new one turns in (about y, X+0x84).
            const u32 k = i ? 0xC : 0, A = rd32(ram, 0x3551D8 + k), B = rd32(ram, 0x3551DC + k);
            const u32 pi = rd32(ram, 0x3551E0 + k);
            auto turn = [&](bool minus, u32 e) {
                const u32 d = ee::mul(e, A), a = minus ? ee::sub(B, d) : ee::add(d, B);
                wr32(ram, X + 0x84, a);
                wr32(ram, X + 0x84, c(0x24F148, {}, {a}));
            };
            turn(i == 0, ease(rd32(ram, Q + 0xFC)));
            plate(rd32(ram, W + 0xC), rd32(ram, W + 4), ease(ee::add(rd32(ram, Q + 0xFC), pi)));
            turn(i != 0, ease(ee::add(rd32(ram, Q + 0xFC), pi)));
            if (s32(rd32(ram, W + 8)) >= 0)
                plate(rd32(ram, W + 8), rd32(ram, W + 0), ease(rd32(ram, Q + 0xFC)));
            if (rd32(ram, kFlags) & 0x200) {
                wr32(ram, Q + 0xF0, 3);
            } else if (!tick(0x3551F0)) {
                wr32(ram, W + 8, rd32(ram, W + 0xC));
                wr32(ram, W + 0, rd32(ram, W + 4));
                wr32(ram, X + 0x84, rd32(ram, i ? 0x3551F8 : 0x3551F4));
                wr32(ram, Q + 0xF0, 1);
            }
            break;
        }
        case 3:
            wr32(ram, Q + 0xF4, 0x1E);
            wr32(ram, Q + 0xF0, 4);
            wr32(ram, Q + 0xFC, 0);
            [[fallthrough]];
        case 4:
            plate(rd32(ram, W + 8), rd32(ram, W + 0), ease(rd32(ram, Q + 0xFC)));
            if (!tick(0x3551FC))
                wr32(ram, Q + 0xF0, 5);
            break;
        default:
            break;
        }
    }
}

void select_headers(std::span<u8> ram, StepCall call) {
    const Out c{ram, call};
    constexpr u32 kHalfF = 0x3F000000u, kFlags = 0x3578F4;
    for (u32 k = 0; k < 3; k++) {
        const u32 S = 0x397020 + 0x34 * k;
        u32 full = k == 0 ? rd32(ram, 0x355200) : kOne;
        auto ease = [&] {
            const u32 e = ee::mul(ee::add(c(0x297988, {}, {rd32(ram, S + 0x30)}), kOne), kHalfF);
            return k == 0 ? ee::mul(e, full) : e;
        };
        // The fade: false once the timer has run out.
        auto fade = [&](u32 step_at) {
            wr32(ram, S + 0x1C, ease());
            if (c(0x1A8F70, {}) == 0) {
                wr32(ram, S + 0x2C, rd32(ram, S + 0x2C) - 1);
                wr32(ram, S + 0x30, ee::add(rd32(ram, S + 0x30), rd32(ram, step_at)));
            }
            return s32(rd32(ram, S + 0x2C)) > 0;
        };
        switch (rd32(ram, S + 0x28)) {
        case 0: {
            static const u32 kInit[3][5] = {{4, 6, 0x1400, 0x4B0, 0x0FFFFFF0},
                                            {7, 6, 0x1400, 0x1C0, 0x0FFFFFF0},
                                            {6, 6, 0x1400, 0x1C0, 0x0FFFFFF0}};
            for (u32 w = 0; w < 5; w++)
                wr32(ram, S + 4 * w, kInit[k][w]);
            if (k == 2)
                wr32(ram, S + 0x14, 0x2800);
            full = k == 0 ? rd32(ram, 0x355204) : kOne;
            wr32(ram, S + 0x1C, 0);
            wr32(ram, S + 0x28, 1);
        }
            [[fallthrough]];
        case 1:
            if (!(rd32(ram, kFlags) & 1))
                break;
            wr32(ram, S + 0x2C, 0x1E);
            wr32(ram, S + 0x30, rd32(ram, 0x355208));
            wr32(ram, S + 0x28, 2);
            [[fallthrough]];
        case 2:
            if (!fade(0x35520C)) {
                wr32(ram, S + 0x1C, full);
                wr32(ram, S + 0x28, 3);
                wr32(ram, kFlags, rd32(ram, kFlags) | 0x10000);
            }
            break;
        case 3:
            if (rd32(ram, kFlags) & 0x200)
                wr32(ram, S + 0x28, 4);
            break;
        case 4:
            wr32(ram, S + 0x2C, 0x1E);
            wr32(ram, S + 0x28, 5);
            wr32(ram, S + 0x30, 0);
            [[fallthrough]];
        case 5:
            if (!fade(0x355210)) {
                wr32(ram, S + 0x1C, 0);
                wr32(ram, S + 0x28, 6);
            }
            break;
        default:
            break;
        }
        c(0x1F2430, {rd32(ram, S), rd32(ram, S + 4), rd32(ram, S + 8), rd32(ram, S + 0xC), rd32(ram, S + 0x10),
                     rd32(ram, S + 0x14), rd32(ram, S + 0x18)},
          {rd32(ram, S + 0x1C)});
    }
}

void select_stage_panel(std::span<u8> ram, u32 p0, u32 p1, u32 sp, StepCall call) {
    const Out c{ram, call};
    constexpr u32 kHalfF = 0x3F000000u, kFlags = 0x3578F4, T = 0x39A8C0, kFrame = 0x397440, kZ = 0x0FFFFFF0;
    constexpr u32 k125 = 0x42FA0000u, k249 = 0x43790000u, k143 = 0x430F0000u, kPulse = 0x3578F0;
    wr32(ram, sp + 0xC8, 0);
    const u32 mode = c(0x1E5220, {});
    if (mode == 0)
        return;
    const u32 side = c(0x1E5200, {});
    wr32(ram, sp + 0xC0, side);
    const u32 P = side ? p1 : p0;
    wr32(ram, sp + 0xC4, P);
    bool flag = false;
    s32 id, pos = 0, n = 0;
    if (mode == 2) {
        id = s32(c(0x197A98, {}));
    } else {
        const u32 list = c(0x1E51C0, {});
        n = s32(c(0x1E51A0, {}));
        const s32 v = s32(c(0x1E50D0, {}));
        pos = v > -1 ? v : 0;
        if (!(pos < n))
            pos = n - 1;
        s32 k = pos;
        if (!(pos < n - 1)) {
            k = s32(c(0x1E51E0, {}));
            flag = true;
            wr32(ram, sp + 0xC8, 1);
        }
        id = s32(rd32(ram, list + 4 * u32(k)));
    }
    if (!(id > -1))
        id = 0;
    if (!(id < 0x11))
        id = 0x10;
    const s32 var = s32(c(0x1E50F0, {}));
    const u32 group = rd32(ram, 0x310064 + 0x14 * u32(id));
    const u32 pic = rd32(ram, 0x310068 + 0x14 * u32(id) + 4 * u32(var));
    // The panel's frame.
    wr32(ram, kFrame + 0x80, rd32(ram, 0x355214));
    wr32(ram, kFrame + 0x84, rd32(ram, side ? 0x35521C : 0x355218));
    wr32(ram, kFrame + 0x88, rd32(ram, side ? 0x355224 : 0x355220));
    wr32(ram, kFrame + 0x90, side ? 0x43680000u : 0xC3680000u);
    wr32(ram, kFrame + 0x94, 0x431B0000u);
    wr32(ram, kFrame + 0x98, rd32(ram, 0x355228));
    c(0x1D59D8, {sp});
    c(0x1D5BF0, {sp, sp}, {rd32(ram, kFrame + 0x80)});
    c(0x1D5C60, {sp, sp}, {rd32(ram, kFrame + 0x84)});
    c(0x1D5CD0, {kFrame, sp}, {rd32(ram, kFrame + 0x88)});
    c(0x1D5958, {kFrame, kFrame, kFrame + 0x90});
    // The state machine (shown choice at T+0x14, next at T+0x24).
    const u32 now[4] = {u32(id), pic, group, u32(var)};
    auto set = [&](u32 at) {
        for (u32 w = 0; w < 4; w++)
            wr32(ram, at + 4 * w, now[w]);
    };
    auto cosf = [&](u32 x) { return c(0x297988, {}, {x}); };
    auto ease = [&](u32 x, u32 m) { return ee::mul(ee::mul(ee::add(cosf(x), kOne), kHalfF), m); };
    auto tick = [&](u32 step_at) {
        if (c(0x1A8F70, {}) == 0) {
            wr32(ram, T + 4, rd32(ram, T + 4) - 1);
            wr32(ram, T + 8, ee::add(rd32(ram, T + 8), rd32(ram, step_at)));
        }
        return s32(rd32(ram, T + 4)) > 0;
    };
    if ((rd32(ram, kFlags) & 0x200) && s32(rd32(ram, T)) < 3) {
        set(T + 0x14);
        wr32(ram, T, 3);
    }
    switch (rd32(ram, T)) {
    case 0:
        wr32(ram, T, 1);
        wr32(ram, T + 0xC, kOne);
        set(T + 0x14);
        set(T + 0x24);
        [[fallthrough]];
    case 1:
        if (s8(ram[P + 0x22]) != 0) {
            set(T + 0x14);
        } else if (rd32(ram, T + 0x18) == pic) {
        } else if (flag || !(s32(rd32(ram, T + 0x10)) < n - 1)) {
            set(T + 0x14);
        } else {
            const u32 old_group = rd32(ram, T + 0x1C);
            set(T + 0x24);
            u32 dir;
            if (group == old_group)
                dir = s32(rd32(ram, T + 0x20)) < var ? 3 : 2;
            else
                dir = s32(old_group) < s32(group) ? 1 : 0;
            wr32(ram, T + 0x34, dir);
            wr32(ram, T + 0x3C, k125 | 0x80000000u);
            wr32(ram, T + 0x38, k125);
            wr32(ram, T + 0x40, rd32(ram, 0x35522C));
            wr32(ram, T + 0x44, rd32(ram, 0x355230));
            wr32(ram, T + 0x50, kHalfF);
            wr32(ram, T + 0x4C, k249);
            wr32(ram, T + 0x54, k143);
            wr32(ram, T + 4, 0xC);
            wr32(ram, T, 2);
            wr32(ram, T + 0x48, kHalfF);
            wr32(ram, T + 8, 0);
        }
        break;
    case 2: {
        const u32 ph = rd32(ram, T + 8);
        switch (rd32(ram, T + 0x34)) {
        case 0:
            wr32(ram, T + 0x48, ease(ee::add(ph, rd32(ram, 0x355234)), k249));
            wr32(ram, T + 0x38, ee::mul(cosf(rd32(ram, T + 8)), k125));
            break;
        case 1:
            wr32(ram, T + 0x4C, ease(ph, k249));
            wr32(ram, T + 0x3C, ee::mul(cosf(ee::add(rd32(ram, T + 8), rd32(ram, 0x355238))), k125));
            break;
        case 2:
            wr32(ram, T + 0x50, ease(ee::add(ph, rd32(ram, 0x35523C)), k143));
            wr32(ram, T + 0x44, ee::mul(cosf(rd32(ram, T + 8)), rd32(ram, 0x355240)));
            break;
        case 3:
            wr32(ram, T + 0x54, ease(ph, k143));
            wr32(ram, T + 0x40, ee::mul(cosf(ee::add(rd32(ram, T + 8), rd32(ram, 0x355244))), rd32(ram, 0x355248)));
            break;
        default:
            break;
        }
        if (!tick(0x35524C)) {
            for (u32 w = 0; w < 4; w++)
                wr32(ram, T + 0x14 + 4 * w, rd32(ram, T + 0x24 + 4 * w));
            wr32(ram, T, 1);
        }
        break;
    }
    case 3:
        wr32(ram, T + 4, 0x1E);
        wr32(ram, T, 4);
        wr32(ram, T + 8, 0);
        [[fallthrough]];
    case 4:
        wr32(ram, T + 0xC, ee::mul(ee::add(cosf(rd32(ram, T + 8)), kOne), kHalfF));
        if (!tick(0x355250)) {
            wr32(ram, T + 0xC, 0);
            wr32(ram, T, 5);
        }
        break;
    default:
        break;
    }
    wr32(ram, T + 0x10, u32(pos));
    // The seven parts.
    const u32 pts = sp + 0x80, out = sp + 0x40;
    auto alpha = [&] { return rd32(ram, T + 0xC); };
    auto pulse_tick = [&](u32 step_at) {
        if (s8(ram[P + 0x20]) == 7 && c(0x1A8F70, {}) == 0)
            wr32(ram, kPulse, ee::add(rd32(ram, kPulse), rd32(ram, step_at)));
    };
    auto variants_shown = [&] { return !flag && s32(c(0x1E9EE8, {rd32(ram, T + 0x14)})) >= 2; };
    for (u32 j = 0; j < 7; j++) {
        const u32 B = 0x399DD0 + 0x190 * j, view = B + 0x40;
        if (j == 2)
            wr32(ram, B + 0x90, rd32(ram, 0x310060 + 0x14 * rd32(ram, T + 0x14)));
        c(0x1D59D8, {sp});
        c(0x1D5A20, {B, sp, B + 0x80});
        c(0x1D5958, {B, B, B + 0x90});
        c(0x1D57C0, {sp, kFrame, B});
        c(0x1D57C0, {view, kViewFrame, sp});
        auto proj = [&](u32 corners) {
            c(0x1D5D90, {out, view, corners, 4, 1});
            for (u32 v = 0; v < 4; v++)
                wr32(ram, out + 8 + 0x10 * v, kZ);
        };
        auto push = [&](u32 tex, u32 flags, u32 u, u32 v, u32 a) { c(0x1F3170, {tex, flags, out}, {u, v, a}); };
        switch (j) {
        case 0: {
            const u32 h = rd32(ram, 0x355254), x0 = side ? 0xC3000000u : 0xC3020000u,
                      x1 = side ? 0x43020000u : 0x43000000u;
            const u32 xy[4][2] = {{x0, h ^ 0x80000000u}, {x1, h ^ 0x80000000u}, {x0, h}, {x1, h}};
            for (u32 k = 0; k < 4; k++) {
                wr32(ram, pts + 0x10 * k, xy[k][0]);
                wr32(ram, pts + 0x10 * k + 4, xy[k][1]);
                wr32(ram, pts + 0x10 * k + 8, kOne);
                wr32(ram, pts + 0x10 * k + 0xC, kOne);
            }
            proj(pts);
            push(0, 0x22, 0x437F0000u, 0x43150000u, alpha());
            proj(B + 0xA0);
            if (rd32(ram, T) != 2) {
                push(rd32(ram, T + 0x18), 0x21, k249, k143, alpha());
                break;
            }
            push(rd32(ram, T + 0x28), 0x21, k249, k143, alpha());
            for (u32 w = 0; w < 16; w++)
                wr32(ram, pts + 4 * w, rd32(ram, B + 0xA0 + 4 * w));
            const u32 xs[4] = {0x3C, 0x38, 0x3C, 0x38}, ys[4] = {0x40, 0x40, 0x44, 0x44};
            for (u32 k = 0; k < 4; k++) {
                wr32(ram, pts + 0x10 * k, rd32(ram, T + xs[k]));
                wr32(ram, pts + 0x10 * k + 4, rd32(ram, T + ys[k]));
            }
            proj(pts);
            c(0x1F3470, {rd32(ram, T + 0x18), 0x21, out},
              {rd32(ram, T + 0x48), rd32(ram, T + 0x4C), rd32(ram, T + 0x50), rd32(ram, T + 0x54), alpha()});
            break;
        }
        case 1:
            proj(B + 0xA0);
            push(rd32(ram, T + 0x1C), 0x21, 0x431C0000u, 0x41A80000u, alpha());
            break;
        case 2:
            if (!variants_shown())
                break;
            proj(B + 0xA0);
            push(rd32(ram, T + 0x20) + 0x23, 0x21, 0x41E00000u, 0x41D80000u, alpha());
            break;
        case 3:
        case 4: {
            proj(B + 0xA0);
            const u32 s = ee::add(c(0x297B30, {}, {rd32(ram, kPulse)}), kOne);
            pulse_tick(0x355258);
            push(0x26, j == 3 ? 0x22 : 0x2A, 0x42240000u, 0x42700000u, ee::mul(alpha(), s));
            break;
        }
        default: // 5 and 6
            if (variants_shown()) {
                proj(B + 0xA0);
                const u32 s = ee::add(c(0x297B30, {}, {ee::add(rd32(ram, kPulse), rd32(ram, 0x35525C))}), kOne);
                if (j == 5) {
                    if (var > 0)
                        push(0x27, 0x32, 0x41F00000u, 0x41880000u, ee::mul(alpha(), s));
                } else if (var < s32(c(0x1E9EE8, {rd32(ram, T + 0x14)})) - 1) {
                    push(0x27, 0x22, 0x41F00000u, 0x41880000u, ee::mul(alpha(), s));
                }
            }
            pulse_tick(0x355260);
            break;
        }
    }
}

void glyph_packet(std::span<u8> ram, u32 x, u32 y, u32 w, u32 h, u32 ch, u32 flags, u32 alpha, u32 s, u32 sp,
                  StepCall call) {
    const Out c{ram, call};
    if (ch - 0x61 <= 0x19)
        ch -= 0x20;
    const s32 x0 = s32(x + 0x6C00), x1 = s32(x + w + 0x6C00);
    wr32(ram, sp + 0, u32(x0));
    wr32(ram, sp + 4, u32(x1));
    const bool flip = flags & 0x10;
    const s32 hs = ee::to_int(ee::mul(ee::from_int(s32(h)), s));
    s32 yt, yb;
    if (!flip) {
        yb = s32(y + h + 0x7200);
        yt = yb - hs;
    } else {
        yt = s32(y + 0x7200);
        yb = yt + hs;
    }
    yb -= 8;
    const s32 g = s32(ch) - 0x20, row = g / 6, col = g % 6;
    const s32 cu = col * 0x3C, rv = row * 0x3D;
    const s32 u0 = cu << 4, u1 = u0 + 0x3C0;
    wr32(ram, sp + 0x10, u32(u0));
    wr32(ram, sp + 0x20, u32(u1));
    s32 vt = rv << 4, vb = vt + ee::to_int(ee::mul(s, 0x44740000u));
    if (flip)
        std::swap(vt, vb);
    const s32 a = ee::to_int(ee::mul(alpha, 0x42800000u));
    auto sx = [](s32 v) { return u64(s64(v)); };
    const u32 q = c(0x251088, {1});
    u32 t = rd32(ram, 0x35688C);
    if (!(t < 0x19)) {
        wr32(ram, 0x35688C, 0);
        t = 0;
    }
    const u32 mode = rd32(ram, 0x356894);
    const u64 alpha_mode = mode == 2 ? 0x48 : mode == 3 ? 0x42 : 0x44;
    u64 rgba;
    if (rd32(ram, 0x35688C) == 0x17) {
        const u32 k = 0x30FCC8 + 3 * rd32(ram, 0x356898);
        rgba = u64(ram[k]) | (sx(a) << 24) | (u64(ram[k + 2]) << 16) | (u64(ram[k + 1]) << 8);
    } else {
        rgba = (sx(a) << 24) | 0x808080;
    }
    const u64 z = u64(rd32(ram, 0x356890)) << 32;
    const u64 words[22] = {0xA1AB400000008001ull, 0xEEEEEEEEEEull, rd64(ram, 0x392600 + 8 * t), 7, 0x61, 0x15,
                           (sx(cu) << 4) | (sx(rv + 0x3D) << 34) | (sx(cu + 0x3C) << 14) | 10 | (sx(rv) << 24), 9,
                           alpha_mode, 0x43, 0x5000D, 0x48, rgba, 1, sx(u0) | (sx(vt) << 16), 3,
                           sx(x0) | (sx(yt) << 16) | z, 5, sx(u1) | (sx(vb) << 16), 3,
                           sx(x1) | (sx(yb) << 16) | z, 5};
    const u32 phys = q & 0x01FFFFFF; // the buffer pointer is an uncached mirror (0x2…)
    for (u32 k = 0; k < 22; k++)
        wr64(ram, phys + 8 * k, words[k]);
    c(0x2510A8, {q + 0xB0, 1});
}

bool endless_select = false;

namespace {
// The port's sign for no limit: a nought cut where its stroke is in the middle, and its mirror image.
void endless_sign(std::span<u8> ram, u32 x, u32 y, u32 s, u32 alpha, StepCall call) {
    const Out c{ram, call};
    constexpr u32 kCut = 50 * 16, kAside = 7 * 16; // of the glyph's 60 pixels; so that it stands where the digits do
    c(0x1EF420, {0x18});
    for (const bool mirrored : {false, true})
        for (const bool below : {false, true}) { // the reflection
            const u32 packet = c(0x251088, {1}) & 0x01FFFFFF;
            if (below)
                c(0x1EF7F0, {x + kAside, y + 0x3C0, 0x3C0, 0x28A, '0', 0x10}, {ee::mul(alpha, rd32(ram, 0x355160)), s});
            else
                c(0x1EF7F0, {x + kAside, y, 0x3C0, 0x3D0, '0', 0}, {alpha, s});
            const auto word = [&](u32 k) { return packet + 8 * k; }; // 14 and 18 the texture's corners, 16 and 20 the places
            const u32 u = rd16(ram, word(14)), at = rd16(ram, word(16));
            wr16(ram, word(14), u16(mirrored ? u + kCut - 16 : u));
            wr16(ram, word(18), u16(mirrored ? u - 16 : u + kCut));
            wr16(ram, word(16), u16(mirrored ? at + kCut : at));
            wr16(ram, word(20), u16(mirrored ? at + 2 * kCut : at + kCut));
        }
}
} // namespace

void select_timer_digits(std::span<u8> ram, u32 x, u32 y, s32 frames, u32 s, u32 alpha, StepCall call) {
    if (endless_select)
        return endless_sign(ram, x, y, s, alpha, call);
    const Out c{ram, call};
    s32 n = (frames / 60) % 100;
    const u32 dim = rd32(ram, 0x355160);
    c(0x1EF420, {0x18});
    s32 d = 10;
    for (int k = 0; k < 2; k++) {
        if (!(0 < d))
            d = 1;
        const u32 ch = u32(n / d + 0x30);
        n %= d;
        c(0x1EF7F0, {x, y, 0x3C0, 0x3D0, ch, 0}, {alpha, s});
        c(0x1EF7F0, {x, y + 0x3C0, 0x3C0, 0x28A, ch, 0x10}, {ee::mul(alpha, dim), s});
        d /= 10;
        x += 0x340;
    }
}

void select_timer(std::span<u8> ram, s32 frames, StepCall call) {
    const Out c{ram, call};
    constexpr u32 kHalfF = 0x3F000000u, kFlags = 0x3578F4, S = 0x397120;
    u32 a = 0, size = 0;
    auto ease = [&] { return ee::mul(ee::add(c(0x297988, {}, {rd32(ram, S + 8)}), kOne), kHalfF); };
    auto tick = [&](u32 step_at) {
        if (c(0x1A8F70, {}) == 0) {
            wr32(ram, S + 4, rd32(ram, S + 4) - 1);
            wr32(ram, S + 8, ee::add(rd32(ram, S + 8), rd32(ram, step_at)));
        }
        return s32(rd32(ram, S + 4)) > 0;
    };
    switch (rd32(ram, S)) {
    case 0:
        if (rd32(ram, kFlags) & 2) {
            wr32(ram, S, 1);
            wr32(ram, S + 8, rd32(ram, 0x355264));
            wr32(ram, S + 4, 0x1E);
        }
        break;
    case 1:
        a = kOne;
        c(0x1EFBB0, {0x10C0, 0x1640, u32(frames)}, {ease(), kOne});
        size = u32(ee::to_int(ee::mul(ease(), 0x43800000u)));
        if (!tick(0x355268)) {
            wr32(ram, kFlags, rd32(ram, kFlags) | 0x20000);
            wr32(ram, S, rd32(ram, S) + 1);
        }
        break;
    case 2:
        a = kOne;
        c(0x1EFBB0, {0x10C0, 0x1640, u32(frames)}, {kOne, kOne});
        size = 0x100;
        if (rd32(ram, kFlags) & 0x200) {
            wr32(ram, S + 4, 0x1E);
            wr32(ram, S + 8, 0);
            wr32(ram, S, rd32(ram, S) + 1);
        }
        break;
    case 3:
        size = 0x100;
        a = ease();
        c(0x1EFBB0, {0x10C0, 0x1640, u32(frames)}, {kOne, a});
        if (!tick(0x35526C))
            wr32(ram, S, rd32(ram, S) + 1);
        break;
    default:
        break;
    }
    c(0x1F2430, {0xD, 1, 0x1400, 0x1A00, 0x0FFFFFF0, size, size}, {a});
}

void select_level_fade(std::span<u8> ram, StepCall call) {
    const Out c{ram, call};
    constexpr u32 S = 0x397158, G = 0x357910, L = 0x357914;
    switch (rd32(ram, S)) {
    case 0:
        wr32(ram, S, 1);
        wr32(ram, G, 0x2AA);
        wr32(ram, S + 8, rd32(ram, 0x355270));
        wr32(ram, S + 4, 0x1E);
        wr32(ram, L, 0);
        break;
    case 1:
        wr32(ram, L, ee::mul(ee::add(c(0x297988, {}, {rd32(ram, S + 8)}), kOne), 0x3F000000u));
        if (c(0x1A8F70, {}) == 0) {
            wr32(ram, S + 4, rd32(ram, S + 4) - 1);
            wr32(ram, S + 8, ee::add(rd32(ram, S + 8), rd32(ram, 0x355274)));
        }
        if (!(s32(rd32(ram, S + 4)) > 0)) {
            wr32(ram, L, kOne);
            wr32(ram, S, rd32(ram, S) + 1);
        }
        break;
    case 2:
        if (rd32(ram, 0x3578F4) & 0x400)
            wr32(ram, S, 3);
        break;
    case 3:
        if (c(0x1A8F70, {}) == 0)
            wr32(ram, G, rd32(ram, G) + 0x20);
        break;
    default:
        break;
    }
    c(0x1FEA00, {rd32(ram, G)});
    c(0x1FEA10, {rd32(ram, G)});
    c(0x1FEA20, {}, {rd32(ram, L)});
}

void select_bar(std::span<u8> ram, StepCall call) {
    const Out c{ram, call};
    constexpr u32 S = 0x3970C0;
    switch (rd32(ram, S + 0x28)) {
    case 0:
        wr32(ram, S + 0xC, 0x1730);
        wr32(ram, S + 0x1C, kOne);
        wr32(ram, S + 0x28, 1);
        break;
    case 1:
        if (rd32(ram, 0x3578F4) & 0x400) {
            wr32(ram, S + 0x2C, 0x1E);
            wr32(ram, S + 0x30, rd32(ram, 0x35517C));
            wr32(ram, S + 0x28, 2);
        }
        break;
    case 2: {
        auto slide = [&] {
            const u32 e = ee::mul(ee::mul(ee::add(c(0x297988, {}, {rd32(ram, S + 0x30)}), kOne), 0x3F000000u),
                                  0x43200000u);
            return c(0x29F110, {}, {ee::mul(e, 0x41800000u)});
        };
        wr32(ram, S + 0xC, slide() + 0x1730);
        wr32(ram, 0x3568D8, slide() + 0x1270);
        if (c(0x1A8F70, {}) == 0) {
            wr32(ram, S + 0x2C, rd32(ram, S + 0x2C) - 1);
            wr32(ram, S + 0x30, ee::add(rd32(ram, S + 0x30), rd32(ram, 0x355180)));
        }
        if (!(s32(rd32(ram, S + 0x2C)) > 0))
            wr32(ram, S + 0x28, 6);
        break;
    }
    default:
        break;
    }
    c(0x1F2360, {5, 0, 0x1400, rd32(ram, S + 0xC), 0x200, 0x100, 0x100}, {rd32(ram, S + 0x1C)});
}

void select_draw(std::span<u8> ram, u32 p0, u32 p1, u32 frames, StepCall call) {
    const Out c{ram, call};
    constexpr u32 kFlags = 0x3578F4, kT = 0x3578F8;
    if (c(0x197A28, {}) == 3 && !(rd32(ram, kFlags) & 0x100)) {
        wr32(ram, kT, 0);
        wr32(ram, kFlags, rd32(ram, kFlags) | 0x100);
    }
    const u32 F = rd32(ram, kFlags);
    if (F & 0x100) {
        if (rd32(ram, kT) == 0) {
            c(0x250C78, {0x2F, 0, 0, 0});
            wr32(ram, kFlags, rd32(ram, kFlags) | 0x600);
        }
    } else {
        switch (rd32(ram, kT)) {
        case 0: wr32(ram, kFlags, F | 6); break;
        case 0xE: wr32(ram, kFlags, F | 1); break;
        case 0x14: wr32(ram, kFlags, F | 8); break;
        case 0x18: wr32(ram, kFlags, F | 0x10); break;
        default: break;
        }
    }
    if (c(0x1A8F70, {}) == 0)
        wr32(ram, kT, rd32(ram, kT) + 1);
    c(0x1D5DF0, {0x396FB0, 0x396FF0, 0x397000, 0x397010});
    c(0x1F3970, {});
    c(0x1F3C28, {p0, p1});
    c(0x1F21B8, {});
    c(0x1F42C8, {p0, p1});
    c(0x1F4888, {p0, p1});
    c(0x1F5228, {p0, p1});
    c(0x1F57C8, {});
    c(0x1F5B30, {p0, p1});
    c(0x1F6800, {frames});
    c(0x1F6A40, {});
    c(0x1F22A8, {});
}

u32 unlock_bit(std::span<u8> ram, u32 base, u32 id, u32 mask) { return (ram[base + id + 0x60] & mask) != 0; }

u32 select_entry_unlocked(std::span<u8> ram, u32 k, StepCall call) {
    const Out c{ram, call};
    const u32 base = c(0x1E2050, {}), id = c(0x1E2FA0, {k});
    return c(0x1EC0A0, {base, id, 1u << (c(0x1E2F80, {k}) & 31)});
}

void mat_rot_zyx_to(std::span<u8> ram, u32 dst, u32 src, u32 angles) {
    Row m[4];
    for (u32 r = 0; r < 4; r++)
        for (u32 l = 0; l < 4; l++)
            m[r][l] = rd32(ram, ((src + 0x10 * r) & ~15u) + 4 * l);
    // About z (the 0x1D5CD0 lanes): (x, y) <- (c·x − s·y, s·x + c·y).
    {
        const auto [s, c] = sdk::vu0_sincos(rd32(ram, angles + 8));
        const u32 cy = ee::add(kZero, c), sx = ee::add(kZero, s), ns = ee::sub(kZero, s);
        for (auto& v : m) {
            const u32 x = v[0], y = v[1];
            v[0] = ee::madd(ee::mul(c, x), ns, y);
            v[1] = ee::madd(ee::mul(sx, x), cy, y);
        }
    }
    // About y (the 0x1D5C60 lanes): (x, z) <- (c·x + s·z, c·z − s·x).
    {
        const auto [s, c] = sdk::vu0_sincos(rd32(ram, angles + 4));
        const u32 cz = ee::add(kZero, c), ns = ee::sub(kZero, s);
        for (auto& v : m) {
            const u32 x = v[0], z = v[2];
            v[0] = ee::madd(ee::mul(s, z), c, x);
            v[2] = ee::madd(ee::mul(cz, z), ns, x);
        }
    }
    // About x (the 0x1D5BF0 lanes): (y, z) <- (c·y − s·z, s·y + c·z).
    {
        const auto [s, c] = sdk::vu0_sincos(rd32(ram, angles));
        const u32 sz = ee::add(kZero, s), ns = ee::sub(kZero, s), cz = ee::add(kZero, c);
        for (auto& v : m) {
            const u32 y = v[1], z = v[2];
            v[1] = ee::madd(ee::mul(c, y), ns, z);
            v[2] = ee::madd(ee::mul(sz, y), cz, z);
        }
    }
    for (u32 r = 0; r < 4; r++)
        for (u32 l = 0; l < 4; l++)
            wr32(ram, ((dst + 0x10 * r) & ~15u) + 4 * l, m[r][l]);
}

void mat_project_to(std::span<u8> ram, u32 dst, u32 m, u32 v, s32 n, bool int_zw) {
    Row a[4];
    for (u32 r = 0; r < 4; r++)
        for (u32 l = 0; l < 4; l++)
            a[r][l] = rd32(ram, ((m + 0x10 * r) & ~15u) + 4 * l);
    for (; 0 < n; n--, dst += 0x10, v += 0x10) {
        const u32 p = v & ~15u;
        const u32 x = rd32(ram, p), y = rd32(ram, p + 4), z = rd32(ram, p + 8), w = rd32(ram, p + 12);
        u32 r[4];
        for (u32 l = 0; l < 4; l++)
            r[l] = ee::madd(ee::madd(ee::madd(ee::mul(a[0][l], x), a[1][l], y), a[2][l], z), a[3][l], w);
        const u32 q = ee::div(kOne, r[3]);
        for (u32 l = 0; l < 3; l++)
            r[l] = ee::mul(r[l], q);
        u32 o[4];
        for (u32 l = 0; l < 4; l++)
            o[l] = u32(ee::to_fixed(r[l], 4));
        if (int_zw)
            o[2] = u32(ee::to_fixed(r[2], 0)), o[3] = u32(ee::to_fixed(r[3], 0));
        for (u32 l = 0; l < 4; l++)
            wr32(ram, (dst & ~15u) + 4 * l, o[l]);
    }
}

} // namespace t4r::fight
