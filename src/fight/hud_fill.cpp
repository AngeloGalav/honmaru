// The fight HUD's per-frame fill, ported from docs/specs/hud.md §3 (0x1F1628 and its children).

#include "fight/hud_fill.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

constexpr u32 kOne = 0x3F800000u, kTwo = 0x40000000u, kZero = 0;
constexpr u32 kZ = 0x0FFFFFF0u; // the HUD's depth
constexpr u32 kGame = 0x2A8BF8; // u32 game kind
constexpr u32 kFighters = 0x2A9420;
constexpr u32 kSpriteCount = 0x3568A4, kPlateCount = 0x3568A8, kQuadCount = 0x3568AC,
              kFillGuard = 0x3568B0;
constexpr u32 kTimer = 0x356064, kTimerHold = 0x356080, kPracticeTime = 0x35601C;
constexpr u32 kTrail = 0x392EB0, kPips = 0x392E70, kPrevPct = 0x3578E8;
constexpr u32 kBarQuad = 0x396EB0, kBarUv = 0x396F30;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

u32 table(const Out& c, u32 i) { return c(0x205CE8, {i}); }

// Records of lists 0x49 / 0x4A: {pic, flags, x, y, z, sx, sy, f32 alpha, cell, cell size}.
void push28(std::span<u8> ram, u32 list, u32 count_at, u32 max, u32 pics, u32 pic, u32 flags, u32 x,
            u32 y, u32 z, u32 sx, u32 sy, u32 alpha, StepCall call) {
    const Out c{ram, call};
    if (s32(rd32(ram, count_at)) >= s32(max) || pic >= pics)
        return;
    const u32 n = rd32(ram, count_at);
    const u32 r = table(c, list) + n * 0x28;
    wr32(ram, r + 0x1C, alpha);
    wr32(ram, r + 0x00, pic), wr32(ram, r + 0x04, flags), wr32(ram, r + 0x08, x);
    wr32(ram, r + 0x0C, y), wr32(ram, r + 0x10, z), wr32(ram, r + 0x14, sx), wr32(ram, r + 0x18, sy);
    wr32(ram, count_at, n + 1);
}

// 4 corners (4 words each, stride 0x10) and 4 (u, v) pairs into a 0xA0 quad / 0x80 trail record.
void copy_quad(std::span<u8> ram, u32 dst, u32 corners, u32 uvs) {
    for (u32 k = 0; k < 4; k++)
        for (u32 w = 0; w < 4; w++)
            wr32(ram, dst + 0x10 + 0x10 * k + 4 * w, rd32(ram, corners + 0x10 * k + 4 * w));
    for (u32 w = 0; w < 8; w++)
        wr32(ram, dst + 0x50 + 4 * w, rd32(ram, uvs + 4 * w));
}

bool lt(u32 a, u32 b) { return ee::compare(a, b) < 0; }
bool le(u32 a, u32 b) { return ee::compare(a, b) <= 0; }

} // namespace

void hud_sprite_push(std::span<u8> ram, u32 pic, u32 flags, u32 x, u32 y, u32 z, u32 sx, u32 sy,
                     u32 alpha, StepCall call) {
    push28(ram, 0x49, kSpriteCount, 0x30, 0x13, pic, flags, x, y, z, sx, sy, alpha, call);
}

void hud_plate_push(std::span<u8> ram, u32 pic, u32 flags, u32 x, u32 y, u32 z, u32 sx, u32 sy,
                    u32 alpha, StepCall call) {
    push28(ram, 0x4A, kPlateCount, 0x8, 0x18, pic, flags, x, y, z, sx, sy, alpha, call);
}

void hud_quad_push(std::span<u8> ram, u32 pic, u32 flags, u32 corners, u32 uvs, u32 alpha,
                   StepCall call) {
    const Out c{ram, call};
    if (s32(rd32(ram, kQuadCount)) >= 0x84)
        return;
    const u32 n = rd32(ram, kQuadCount);
    const u32 r = table(c, 0x4B) + n * 0xA0;
    wr32(ram, r, pic), wr32(ram, r + 4, flags);
    copy_quad(ram, r, corners, uvs);
    ram[r + 0x92] = ram[r + 0x90] = ram[r + 0x91] = 0x80;
    wr32(ram, r + 0x94, alpha);
    wr32(ram, kQuadCount, rd32(ram, kQuadCount) + 1);
}

void hud_timer_digits(std::span<u8> ram, u32 x, u32 y, u32 z, s32 t, StepCall call) {
    const Out c{ram, call};
    s32 v = t < 100 ? t : 99;
    if (!(-1 < v))
        v = 0;
    const u32 kind = rd32(ram, kGame);
    bool digits;
    if (rd32(ram, kTimerHold) != 0 && kind != 7)
        digits = false; // straight to the TEKKEN FORCE / 0x19AAA8 checks
    else if (kind != 7)
        digits = true;
    else
        digits = c(0x1AD4B0, {}) != 0;
    if (!digits)
        digits = c(0x25C028, {}) != 0 || c(0x19AAA8, {}) != 0;
    if (!digits) { // the infinity sign: cells 10 and 11, 28 px apart
        u32 px = x + 0x10;
        for (u32 i = 0; i < 2; i++, px += 0x1C0) {
            if (s32(rd32(ram, kSpriteCount)) >= 0x30)
                return;
            const u32 n = rd32(ram, kSpriteCount);
            const u32 r = table(c, 0x49) + n * 0x28;
            wr32(ram, r + 8, px), wr32(ram, r + 0x20, i + 10), wr32(ram, r + 0x24, 0x0020001E);
            wr32(ram, r, 0), wr32(ram, r + 4, 1), wr32(ram, r + 0xC, y), wr32(ram, r + 0x10, z);
            wr32(ram, r + 0x14, 0x100), wr32(ram, r + 0x18, 0x100), wr32(ram, r + 0x1C, kOne);
            wr32(ram, kSpriteCount, n + 1);
        }
        return;
    }
    if (c(0x1AD4B0, {}) != 0)
        v = 30 - s32(rd32(ram, kPracticeTime) / 60);
    s32 div = 10;
    u32 px = x;
    do {
        if (s32(rd32(ram, kSpriteCount)) >= 0x30)
            return;
        const s32 d = v / div;
        v = v % div;
        div = div / 10;
        const u32 n = rd32(ram, kSpriteCount);
        const u32 r = table(c, 0x49) + n * 0x28;
        wr32(ram, r + 8, px), wr32(ram, r + 0x20, u32(d)), wr32(ram, r + 0x24, 0x0020001E);
        px += 0x1D0;
        wr32(ram, r, 0), wr32(ram, r + 4, 1), wr32(ram, r + 0xC, y), wr32(ram, r + 0x10, z);
        wr32(ram, r + 0x14, 0x100), wr32(ram, r + 0x18, 0x100), wr32(ram, r + 0x1C, kOne);
        wr32(ram, kSpriteCount, n + 1);
    } while (div > 0);
}

void hud_trail_start(std::span<u8> ram, u32 side, u32 quad, u32 uvs) {
    for (u32 i = 0; i < 0x80; i++) {
        const u32 s = kTrail + 0x80 * i;
        if (rd32(ram, s + 4) != 0)
            continue;
        wr32(ram, s + 4, 1), wr32(ram, s, side), wr32(ram, s + 8, 15), wr32(ram, s + 0x70, kOne);
        copy_quad(ram, s, quad, uvs);
        return;
    }
}

void hud_trail_draw(std::span<u8> ram, StepCall call) {
    const Out c{ram, call};
    const u32 step = rd32(ram, 0x355174);
    for (u32 i = 0; i < 0x80; i++) {
        const u32 s = kTrail + 0x80 * i;
        const s32 st = s32(rd32(ram, s + 4));
        if (st == 1) {
            c(0x1F0538, {3, 1, s + 0x10, s + 0x50}, {rd32(ram, s + 0x70)});
            if (c(0x1A8F70, {}) == 0)
                wr32(ram, s + 8, rd32(ram, s + 8) - 1);
            if (s32(rd32(ram, s + 8)) > 0)
                continue;
            wr32(ram, s + 4, 2), wr32(ram, s + 8, 0x1E);
        } else if (st == 2) {
            c(0x1F0538, {3, 1, s + 0x10, s + 0x50}, {rd32(ram, s + 0x70)});
            if (c(0x1A8F70, {}) == 0) {
                const u32 a = rd32(ram, s + 0x70);
                if (le(kZero, a))
                    wr32(ram, s + 0x70, ee::sub(a, step));
                wr32(ram, s + 8, rd32(ram, s + 8) - 1);
            }
            if (s32(rd32(ram, s + 8)) <= 0)
                wr32(ram, s + 4, 0);
        }
    }
}

void hud_pips_rest(std::span<u8> ram, u32 side, u32 rec, StepCall call) {
    const Out c{ram, call};
    const bool team = rd32(ram, kGame) == 4;
    s32 n, x, y;
    if (!team) {
        n = s32(c(0x197B78, {}));
        x = side ? 0x17E : 0xFF;
        y = 0x3B;
    } else {
        n = ram[kGame + 13 * ((side + 1) & 1) + 0x75];
        x = side ? 0x176 : 0x107;
        y = 0x3E;
    }
    const u32 lit = side ? 1 : 9, glow = side ? 2 : 0xA;
    for (s32 i = 0; i < n; i++) {
        const bool on = i < s32(rd32(ram, rec + 8));
        const bool t = rd32(ram, kGame) == 4;
        const u32 X = u32(x) << 4, Y = u32(y) << 4;
        if (on) {
            c(0x1F0468, {t ? 0x10u : 7u, lit, X, Y, kZ, 0x100, 0x100}, {t ? kTwo : kOne});
            c(0x1F0468, {t ? 0x12u : 9u, glow, X, Y, kZ, 0x100, 0x100}, {t ? kTwo : kOne});
        } else {
            c(0x1F0468, {t ? 0xFu : 6u, glow, X, Y, kZ, 0x100, 0x100}, {t ? kTwo : kOne});
        }
        if (rd32(ram, kGame) != 4) {
            x += side ? 0x17 : -0x17;
            y -= 1;
        } else {
            x += side ? 0x10 : -0x10;
        }
    }
}

void hud_pips(std::span<u8> ram, StepCall call) {
    const Out c{ram, call};
    for (u32 side = 0; side < 2; side++) {
        const u32 P = kPips + 0x1C * side;
        const s32 st = s32(rd32(ram, P));
        if (st == 0) {
            c(0x1F0B50, {side, P});
            if (rd32(ram, P + 0xC) == 0)
                continue;
            wr32(ram, P, 1), wr32(ram, P + 4, 0x1E);
        } else if (st == 1) {
            c(0x1F0B50, {side, P});
            const u32 t = rd32(ram, P + 4) - 1;
            wr32(ram, P + 4, t);
            if (s32(t) > 0)
                continue;
            wr32(ram, P + 4, 0x1E);
            wr32(ram, P + 0x18, rd32(ram, 0x355164));
            if (rd32(ram, kGame) != 4) {
                const u32 f = rd32(ram, kFighters + 4 * side);
                const s32 w = s16(rd16(ram, f + 0x8E));
                s32 x = side ? 0x17E : 0xFF;
                const s32 d = (w - 1) * 0x17;
                x = side ? x + d : x - d;
                wr32(ram, P + 0x10, u32(side ? x - 3 : x + 3));
                wr32(ram, P + 0x14, u32(0x3C - s16(rd16(ram, f + 0x8E))));
                wr32(ram, P + 8, u32(s32(s16(rd16(ram, f + 0x8E)))));
            } else {
                const s32 n = s32(rd32(ram, P + 8));
                s32 x = side ? 0x176 : 0x107;
                x = side ? x + (n << 4) : x - (n << 4);
                wr32(ram, P + 0x10, u32(side ? x + 3 : x - 3));
                wr32(ram, P + 0x14, 0x3E);
                wr32(ram, P + 8, u32(n + 1));
            }
            wr32(ram, P, 2);
        } else if (st == 2) {
            c(0x1F0B50, {side, P});
            const u32 s = c(0x297B30, {}, {rd32(ram, P + 0x18)});
            const u32 X = rd32(ram, P + 0x10) << 4, Y = rd32(ram, P + 0x14) << 4;
            if (rd32(ram, kGame) != 4)
                c(0x1F0468, {8, 6, X, Y, kZ, 0x100, 0x100}, {s});
            else
                c(0x1F0468, {0x11, 6, X, Y, kZ, 0x100, 0x100}, {ee::mul(s, rd32(ram, 0x355168))});
            if (c(0x1A8F70, {}) == 0) {
                wr32(ram, P + 0x18, ee::add(rd32(ram, P + 0x18), rd32(ram, 0x35516C)));
                wr32(ram, P + 4, rd32(ram, P + 4) - 1);
            }
            if (le(rd32(ram, 0x355170), rd32(ram, P + 0x18))) {
                wr32(ram, P, 0);
                wr32(ram, P + 0xC, 0);
            }
        }
    }
}

void hud_pip_flag(std::span<u8> ram, u32 side) { wr32(ram, kPips + 0x1C * (side & 1) + 0xC, 1); }

u32 file_entry_word4(std::span<u8> ram, u32 file) { return rd32(ram, 0x30E100 + 0x1C * (file < 0x70 ? file : 0) + 4); }

u32 plate_index(std::span<u8> ram, u32 ch) { return rd32(ram, 0x329F30 + (ch << 4)); }

void hud_fill(std::span<u8> ram, u32 sp, StepCall call) {
    const Out c{ram, call};
    if (c(0x197A78, {}) == 0 || c(0x197A48, {}) == 0)
        return;
    if (const u32 g = rd32(ram, kFillGuard); g != 0) {
        wr32(ram, kFillGuard, g + 1);
        return;
    }
    wr32(ram, kFillGuard, 1);
    if (c(0x25C028, {}) != 0) { // TEKKEN FORCE: the timer only
        if (c(0x1A8F70, {}) != 0)
            return;
        c(0x1F0700, {0x1300, 0x1980, kZ, u32(s32(rd32(ram, kTimer)) / 60)});
        return;
    }
    c(0x1F0468, {5, 1, 0x1420, 0x220, kZ, 0x100, 0x100}, {kOne});
    c(0x1F0468, {1, 2, 0xAB0, 0x230, kZ, 0x100, 0x100}, {kOne});
    c(0x1F0468, {1, 0xA, 0x1D20, 0x230, kZ, 0x100, 0x100}, {kOne});
    c(0x1F0700, {0x1300, 0x220, kZ, u32(s32(rd32(ram, kTimer)) / 60)});
    c(0x1F0468, {2, 1, 0x9B0, 0x240, kZ, 0x100, 0x100}, {kOne});
    c(0x1F0468, {2, 9, 0x1E20, 0x240, kZ, 0x100, 0x100}, {kOne});
    const u32 bar = rd32(ram, table(c, 0x47) + 0x98); // picture 4's header
    const u32 H = rd16(ram, bar + 0x16);
    wr32(ram, sp + 0x60, H);
    const u32 W = rd16(ram, bar + 0x14);
    c(0x1F13E8, {});
    const u32 Wf = W << 4, Hf = H << 4;
    wr32(ram, sp + 0x6C, Wf);
    wr32(ram, sp + 0x74, sp + 0x44);
    wr32(ram, sp + 0x70, sp + 0x40);
    wr32(ram, sp + 0x64, (W >> 1) + 0x9B);
    wr32(ram, sp + 0x68, (0x1E2 - (W >> 1)) << 4);
    const u32 y0 = (0x24 - (H >> 1)) << 4;
    const u32 y1 = y0 + Hf - 8;
    for (u32 side = 0; side < 2; side++) {
        const u32 f = rd32(ram, kFighters + 4 * side);
        const s32 m = s32(rd32(ram, f + 0x6C0)), h = s32(rd32(ram, f + 0x6BC));
        s32 L = s32(Wf);
        if (h < m) {
            L = 0;
            if (h > 0) {
                const u32 q = ee::div(ee::mul(ee::from_int(h), 0x456E0000u), ee::from_int(m));
                L = ee::to_int(q) - 0xEE0 + s32(Wf);
            }
        }
        if (s32(Wf) < L)
            L = s32(Wf);
        for (u32 k = 0; k < 4; k++)
            wr32(ram, sp + 0x10 * k + 8, kZ), wr32(ram, sp + 0x10 * k + 0xC, 0); // w: never written there
        if (side == 0) {
            const s32 R = s32(((W >> 1) + 0x9B) << 4);
            const s32 x0 = R - L;
            s32 x2 = x0 + 0xE0;
            if (R < x2)
                x2 = R;
            wr32(ram, sp + 0x00, u32(x0)), wr32(ram, sp + 0x04, y0);
            wr32(ram, sp + 0x10, u32(R)), wr32(ram, sp + 0x14, y0);
            wr32(ram, sp + 0x20, u32(x2)), wr32(ram, sp + 0x24, y1);
            wr32(ram, sp + 0x30, u32(R)), wr32(ram, sp + 0x34, y1);
            const u32 u0 = Wf - u32(L);
            u32 u2 = u0 + 0xE0;
            if (Wf < u2)
                u2 = Wf;
            wr32(ram, sp + 0x40, u0), wr32(ram, sp + 0x44, 0);
            wr32(ram, sp + 0x48, Wf), wr32(ram, sp + 0x4C, 0);
            wr32(ram, sp + 0x50, u2), wr32(ram, sp + 0x54, Hf);
            wr32(ram, sp + 0x58, Wf), wr32(ram, sp + 0x5C, Hf);
        } else {
            const s32 X = s32((0x1E2 - (W >> 1)) << 4) - 8;
            const s32 x1 = X + L;
            s32 x3 = x1 - 0xE0;
            if (x3 < X)
                x3 = X;
            wr32(ram, sp + 0x00, u32(X)), wr32(ram, sp + 0x04, y0);
            wr32(ram, sp + 0x10, u32(x1)), wr32(ram, sp + 0x14, y0);
            wr32(ram, sp + 0x20, u32(X)), wr32(ram, sp + 0x24, y1);
            wr32(ram, sp + 0x30, u32(x3)), wr32(ram, sp + 0x34, y1);
            const u32 u1 = Wf - u32(L);
            u32 u3 = u1 + 0xE0;
            if (Wf < u3)
                u3 = Wf;
            wr32(ram, sp + 0x40, Wf), wr32(ram, sp + 0x44, 0);
            wr32(ram, sp + 0x48, u1), wr32(ram, sp + 0x4C, 0);
            wr32(ram, sp + 0x50, Wf), wr32(ram, sp + 0x54, Hf);
            wr32(ram, sp + 0x58, u3), wr32(ram, sp + 0x5C, Hf);
        }
        c(0x1F0538, {4, 1, sp, sp + 0x40}, {kOne});
        const u32 prev_at = kPrevPct + 4 * side;
        if (s32(rd32(ram, prev_at) - rd16(ram, f + 0x6C8)) > 0)
            c(0x1F1260, {side, kBarQuad + 0x40 * side, kBarUv + 0x20 * side});
        wr32(ram, prev_at, rd16(ram, f + 0x6C8));
        for (u32 k = 0; k < 4; k++) {
            wr32(ram, kBarUv + 0x20 * side + 8 * k, rd32(ram, sp + 0x40 + 8 * k));
            wr32(ram, kBarUv + 0x20 * side + 8 * k + 4, rd32(ram, sp + 0x44 + 8 * k));
            const u32 q = kBarQuad + 0x40 * side + 0x10 * k;
            wr32(ram, q + 8, rd32(ram, sp + 0x10 * k + 8));
            wr32(ram, q + 0, rd32(ram, sp + 0x10 * k));
            wr32(ram, q + 4, rd32(ram, sp + 0x10 * k + 4));
        }
    }
    const u32 kind = rd32(ram, kGame);
    if (kind != 1 && kind != 10 && kind != 7 && kind != 8)
        c(0x1F0F78, {});
    for (u32 side = 0; side < 2; side++) {
        const u32 f = rd32(ram, kFighters + 4 * side);
        const u32 plate = c(0x24F0C0, {c(0x1E2FF8, {u32(s32(s16(rd16(ram, f + 0x48))))})});
        if (s32(plate) >= 0)
            c(0x1F0A80, {plate, 1, side ? 0x22D0u : 0x560u, 0x390, kZ, 0x100, 0x100}, {kOne});
    }
}

} // namespace t4r::fight
