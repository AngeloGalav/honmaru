#include "fight/main_menu.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

constexpr u32 kSub = 0x357D44;             // the current sub-state (0x197A28)
constexpr u32 kCursor = 0x36C288, kSeenOnce = 0x36C28C, kConfirmPads = 0x36C290;
constexpr u32 kTimer = 0x356008;           // gp - 0x6B68
constexpr u32 kCount = 0x357894;           // gp - 0x52DC: the entry count n
constexpr u32 kEdge = 0x356028, kPulse = 0x356030; // two ports each (input.md)
constexpr u32 kEntries = 0x36C150;         // 0x1C bytes each: +4 kind (s8), +5 needs two pads

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

s32 wrap(s32 lo, s32 v, s32 hi) { return v < lo ? hi : (v > hi ? lo : v); } // 0x22B4A8

s32 bit(u32 w, int b) { return s32((w >> b) & 1); }

void sfx(const Out& out, u32 k) { out(0x2248A0, {k, 0, 0x100}); }

// 7.5's launch (and state 8's): leave the menu and start game kind k for the given pads.
void launch(const Out& out, u32 kind, u32 pads) {
    out(0x201D48);
    out(0x22A980, {0});
    out(0x1DE768);
    out(0x1DD7F8, {kind, pads});
    out(0x1F0340);
    out(0x213C78);
    out(0x1FE5B8);
    out(0x2024A0, {0});
    out(0x2024A0, {1});
    out(0x2028B8);
}

} // namespace

void main_menu_frame(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    auto next = [&](u32 k) { out(0x197A18, {k}); };
    auto timer = [&]() { return s32(rd32(ram, kTimer)); };
    auto set_timer = [&](s32 v) { wr32(ram, kTimer, u32(v)); };
    auto kind = [&](s32 i) { return s32(s8(ram[kEntries + 4 + 0x1C * u32(i)])); };

    switch (out(0x197A28)) {
    case 0:
        out(0x250C38);
        out(0x22A030, {0});
        out(0x22A980, {0});
        out(0x224C60, {1});
        out(0x224B78);
        out(0x1AAA40);
        out(0x1AC580);
        out(0x1BE528);
        out(0x231B00);
        out(0x1E0688, {0x30D600});
        next(1);
        wr32(ram, kCount, out(0x1E0968, {kEntries}));
        out(0x27D7B0);
        out(0x27D800);
        out(0x27CF70);
        out(0x2702A0, {0});
        out(0x1AAED0, {1});
        break;
    case 1:
        if (out(0x231730) == 0)
            next(2);
        break;
    case 2:
        if (out(0x27D7E0) == 0)
            break;
        out(0x27CD50);
        if (rd32(ram, kSeenOnce) == 0 && out(0x1E21A0) != 0) {
            wr32(ram, kCursor, 1);
            wr32(ram, kSeenOnce, 1);
            out(0x27CE88);
            next(3);
            break;
        }
        next(4);
        break;
    case 3: {
        out(0x1E0690);
        const u32 d_bits = rd32(ram, kPulse) | rd32(ram, kPulse + 4);
        const s32 d = bit(d_bits, 14) - bit(d_bits, 12);
        wr32(ram, kCursor, u32(wrap(0, s32(rd32(ram, kCursor)) + d, 4)));
        if (d != 0)
            sfx(out, 0xB);
        if (((rd32(ram, kEdge) | rd32(ram, kEdge + 4)) & 0x8F0) == 0)
            break;
        sfx(out, 8);
        out(0x1E2138, {rd32(ram, kCursor) & 0xFF});
        wr32(ram, kCursor, 0);
        next(4);
        break;
    }
    case 4:
        out(0x1E0690);
        if (out(0x1E2228) != 0) {
            out(0x27CF38);
            out(0x27CF78);
            next(5);
            break;
        }
        wr32(ram, kConfirmPads, 0); // the end of state 6
        set_timer(0);
        out(0x27CEC8);
        next(7);
        break;
    case 5:
        out(0x1E0690);
        if (out(0x27CFD0) != 0 && ((rd32(ram, kEdge) | rd32(ram, kEdge + 4)) & 0x800) != 0) {
            sfx(out, 8);
            out(0x1E2238);
            out(0x231AE8);
            out(0x27CFE0);
            set_timer(0);
            next(6);
        }
        break;
    case 6:
        out(0x1E0690);
        if (timer() < 0x10) {
            set_timer(timer() + 1);
            return;
        }
        wr32(ram, kConfirmPads, 0);
        set_timer(0);
        out(0x27CEC8);
        next(7);
        break;
    case 7: {
        out(0x1E0690);
        const s32 pads = s32(out(0x1E05E0));
        const u32 d_bits = rd32(ram, kPulse) | rd32(ram, kPulse + 4);
        s32 d = bit(d_bits, 14) - bit(d_bits, 12);
        const s32 h = bit(d_bits, 13) - bit(d_bits, 15);
        if (d != 0 || h != 0)
            set_timer(0);
        const s32 n = s32(rd32(ram, kCount));
        s32 c = s32(rd32(ram, kCursor));
        if (d != 0 || (h > 0 && c == 1) || (h < 0 && c == n - 1))
            sfx(out, 0xB);
        // ARCADE <-> TIME ATTACK sideways.
        if (kind(c) == 0) {
            if (h > 0)
                c = n - 1;
        } else if (kind(c) == 5 && (h < 0 || d != 0)) {
            c = 1;
        }
        wr32(ram, kCursor, u32(c));
        for (;;) { // past the rows that need two pads when fewer are present
            if (d != 0) {
                c = wrap(0, c + d, n - 2);
                wr32(ram, kCursor, u32(c));
            }
            if (pads > 1 || ram[kEntries + 5 + 0x1C * u32(c)] == 0)
                break;
            if (d == 0)
                d = 1;
        }
        u32 confirm = 0;
        if (rd32(ram, kEdge) & 0x8F0)
            confirm = 1;
        else if (rd32(ram, kEdge + 4) & 0x8F0)
            confirm = 2;
        const s32 k = kind(c);
        if (confirm != 0) {
            out(0x27D888);
            out(0x27CF70);
            if (k == 9 && out(0x1E2208) == 0) {
                sfx(out, 0xA);
                wr32(ram, kConfirmPads, confirm);
                out(0x270088, {1});
                out(0x272990, {1});
                out(0x27DC28);
                next(8);
            } else if (k == 11 || k == 12) {
                sfx(out, 8);
                out(0x197888, {k == 11 ? 3u : 0xDu, 0});
            } else {
                sfx(out, 0xA);
                launch(out, u32(k), confirm);
            }
            set_timer(0);
        }
        if (timer() < 0x1E1) {
            set_timer(timer() + 1);
            return;
        }
        out(0x250C78, {0x3C, 0, 0, 0});
        set_timer(0);
        next(9);
        break;
    }
    case 8: {
        if (out(0x27DC68) == 0)
            break;
        out(0x2702A0, {1});
        if (out(0x2729B0) == 0)
            out(0x2735F0);
        const u32 mask = rd32(ram, kConfirmPads);
        u32 edges = 0;
        for (u32 p = 0; p < 2; p++)
            if ((s32(mask) >> p) & 1)
                edges |= rd32(ram, kEdge + 4 * p);
        if ((edges & 0x800) == 0)
            break;
        sfx(out, 0xA);
        out(0x1E2218);
        out(0x231AE8);
        launch(out, 9, mask);
        out(0x27D888);
        break;
    }
    case 9:
        out(0x1E0690);
        if (timer() < 0x3C) {
            set_timer(timer() + 1);
            return;
        }
        out(0x27D888);
        out(0x27CF70);
        out(0x196F60, {1});
        return;
    default:
        break;
    }
    set_timer(timer() + 1);
}

namespace {

// The menu's file is there and nothing else is on its way.
bool menu_ready(std::span<u8> ram, const Out& out, u32 menu) {
    return out(0x201A88, {99}) != 0 && out(0x2154F0, {99}) == 0 && rd32(ram, menu + 0xC) == 0;
}

} // namespace

void flat_box(std::span<u8> ram, StepCall call, u32 test, u32 blend, u32 from, u32 to, u32 colour) {
    const Out out{ram, call};
    out(0x2320E0, {2, 0});
    out(0x1D6F80, {rd32(ram, 0x30CE10 + 8 * (test > 1 ? 0 : test))});
    out(0x1D6F10, {rd32(ram, 0x30CE20 + 8 * (blend > 8 ? 0 : blend))});
    out(0x1D9568, {from, to, colour});
    out(0x1D6DF8);
}

void menu_modes_draw(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kLit = 0x357720, kPage = 0x357724, kTimers = 0x1E37470, kOne = 0x3F800000;
    const u32 menu = out(0x27FBB0), lit = sp, plain = sp + 0x10, m = sp + 0x20, text = sp + 0x60;
    for (u32 k = 0; k < 0x20; k += 4)
        wr32(ram, sp + k, rd32(ram, 0x32D8F0 + k));
    if (rd32(ram, kPage) != 1 || !menu_ready(ram, out, menu))
        return;
    const auto find = [&](u32 id) { return out(0x27FBC0, {rd32(ram, menu + 0x14), id}); };
    const auto draw = [&](u32 id) { out(0x27FC10, {rd32(ram, menu + 0x14), id}); };
    const u32 row = out(0x1E0A90);
    if (row != rd32(ram, kLit)) {
        out(0x248750, {row + 11, 0});
        out(0x2481F8, {1});
    }
    out(0x24CC60, {}, {kOne});
    const u32 top = find(5);
    out(0x24CDE8, {top, find(7)}, {kOne});
    out(0x1D5990, {m, out(0x248160)});
    wr32(ram, m + 0x34, ee::sub(rd32(ram, m + 0x34), 0x43E00000));
    out(0x235610, {m, out(0x248170)});
    const u32 light = find(0x3F7);
    wr32(ram, light + 0x44, ee::add(ee::neg(ee::mul(ee::from_int(s32(row)), 0x41C00000)), 0xC3C60000));
    wr32(ram, light + 0x5C, out(0x2481F8, {0}));
    out(0x236EB8, {light});
    draw(1000);
    for (u32 i = 0; i < 5; i++) {
        const u32 ids = 0x32D910 + 20 * i;
        const bool waits = s32(rd32(ram, kTimers + 4 * i)) > 0;
        if (s32(rd32(ram, kTimers + 4 * (4 - i))) <= 0)
            draw(rd32(ram, ids));
        if (s32(rd32(ram, kTimers + 16)) <= 0)
            for (u32 k = 1; k < 4; k++) {
                const u32 node = find(rd32(ram, ids + 4 * k));
                wr32(ram, node + 0x5C, i == row ? kOne : rd32(ram, 0x355F7C));
                out(0x236EB8, {node});
            }
        if (!waits) {
            const u32 node = find(rd32(ram, ids + 16));
            out(0x2368E8, {node, i == row ? lit : plain});
            out(0x236EB8, {node});
        }
    }
    for (u32 i = 0; i < 11; i++)
        if (const s32 t = s32(rd32(ram, kTimers + 4 * i)); t > 0)
            wr32(ram, kTimers + 4 * i, u32(t - 1));
    draw(7);
    if (out(0x27CE50) != 0) {
        out(0x2346E8, {m, 0x24, 0x152, 0x238, 0x58, 0, 1, 0});
        out(0x248758, {row + 11, text});
        out(0x234710, {m, text, 6, 7});
    }
    wr32(ram, kLit, row);
}

void menu_notice_draw(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kSmall = 0x1E374A0, kLarge = 0x1E374C0, kState = 0x1E374E0, kPart = 0x1E374E4, kTime = 0x1E374E8;
    const u32 menu = out(0x27FBB0), box = sp, corner = sp + 0x20, colour = sp + 0x40, text = sp + 0x50;
    if (rd32(ram, 0x357724) != 3 || !menu_ready(ram, out, menu))
        return;
    const u32 camera = out(0x248160);
    out(0x235610, {camera, out(0x248170)});
    out(0x24CC60, {}, {0x3F800000});
    out(0x24CDE8, {out(0x27FBC0, {rd32(ram, menu + 0x14), 5}), 0}, {0x3F800000});
    out(0x2346E8, {box, 0x2C, 0x70, 0x228, 0x140, 3, 1, 3});
    for (u32 k = 0; k < 16; k += 4)
        wr32(ram, colour + k, rd32(ram, 0x32D8E0 + k));
    const u32 state = rd32(ram, kState);
    if (state == 0 || state == 2) { // on its way between the two sizes
        const u32 from = state == 0 ? kSmall : kLarge, to = state == 0 ? kLarge : kSmall;
        const s32 part = s32(rd32(ram, kPart));
        for (u32 c : {0u, 0x10u})
            for (u32 k : {0u, 4u}) {
                const s32 a = s32(rd32(ram, from + c + k)), b = s32(rd32(ram, to + c + k));
                wr32(ram, corner + c + k, u32(a + (s32(u32(b - a) * u32(part)) >> 8)));
            }
        const s32 left = s32(rd32(ram, kTime)) - 1;
        wr32(ram, kPart, u32(part + 16));
        wr32(ram, kTime, u32(left));
        if (left <= 0) {
            wr32(ram, kState, state + 1);
            wr32(ram, kPart, 0x100);
        }
    } else if (state == 1) {
        out(0x1D5018, {corner, kLarge});
        out(0x1D5018, {corner + 0x10, kLarge + 0x10});
    }
    for (u32 k : {8u, 12u, 0x18u, 0x1Cu})
        wr32(ram, corner + k, 0);
    out(0x1DBAC0, {0, 0, corner, corner + 0x10, colour});
    if (state == 1) {
        wr32(ram, 0x1E374EC, out(0x248758, {0x10, text}));
        out(0x234710, {box, text, 6, 7});
    }
}

} // namespace t4r::fight
