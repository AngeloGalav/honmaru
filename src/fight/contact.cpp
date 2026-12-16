#include "fight/contact.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

struct Out {
    std::span<u8> ram;
    ContactCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

constexpr u32 kP0 = 0x2A9420, kP1 = 0x2A9424;
constexpr u32 kStride = 0xF20;
constexpr u32 kHitConfirm = 0x1A5A48, kDemoActive = 0x25C028, kFighterAt = 0x1B9E08,
              kFighterCount = 0x1B9DF8, kEffect = 0x23C178, kMoveRequest = 0x1AC100;

} // namespace

void contact_hit_tests(std::span<u8> ram, ContactCall call) {
    const Out c{ram, call};
    const u32 p0 = rd32(ram, kP0), p1 = rd32(ram, kP1);
    const u32 r0 = c(kFighterAt, {0});
    const s32 n = s32(c(kFighterCount, {}));
    if (c(kDemoActive, {}) == 0) {
        c(kHitConfirm, {p0, p1});
        c(kHitConfirm, {p1, p0});
    } else {
        if (rd8(ram, p0 + 0x170) != 10)
            c(kHitConfirm, {p0, p1});
        if (rd8(ram, p1 + 0x170) != 10)
            c(kHitConfirm, {p1, p0});
    }
    for (s32 i = 0; i < n; i++) {
        const u32 r = r0 + kStride * u32(i);
        if (c(kDemoActive, {}) == 0) {
            c(kHitConfirm, {p0, r});
            c(kHitConfirm, {p1, r});
        } else {
            if (rd8(ram, r + 0x19B) == 0)
                continue;
            for (u32 s : {p0, p1}) {
                const bool tag = rd8(ram, s + 0x170) == 10;
                const u8 src = rd8(ram, s + 0x19D);
                if ((!tag && src == 0) || (tag && src == 1 && rd16(ram, s + 0x2E6) != rd16(ram, r + 0x2E6)))
                    c(kHitConfirm, {s, r});
            }
        }
        if (rd32(ram, r + 0x4C) != 6)
            continue;
        c(kHitConfirm, {r, rd8(ram, p0 + 0x19D) == 0 ? p0 : p1});
        if (rd8(ram, r + 0x170) != 10)
            continue;
        const u32 q0 = c(kFighterAt, {0});
        for (s32 j = 0; j < n; j++) {
            const u32 q = q0 + kStride * u32(j);
            if (j == i || rd8(ram, q + 0x170) == 10)
                continue;
            if (rd8(ram, q + 0x19B) == 0 || s32(rd32(ram, q + 0x6BC)) < 1)
                continue;
            if (rd32(ram, rd32(ram, q + 0xC0) + 0x28) & 0x40000)
                continue;
            if (rd16(ram, r + 0x2E6) != rd16(ram, q + 0x2E6))
                c(kHitConfirm, {r, q});
        }
    }
}

void contact_damage(std::span<u8> ram, ContactCall call) {
    const Out c{ram, call};
    const s32 n = s32(c(kFighterCount, {}));
    wr8(ram, rd32(ram, kP0) + 0x265, 0);
    wr8(ram, rd32(ram, kP1) + 0x265, 0);
    u32 r = c(kFighterAt, {0});
    for (s32 i = 0; i < n; i++, r += kStride)
        wr8(ram, r + 0x265, 0);
    for (u32 slot : {kP0, kP1}) {
        wr16(ram, rd32(ram, slot) + 0x29A, 0);
        wr16(ram, rd32(ram, slot) + 0x298, 0);
    }
    r = c(kFighterAt, {0});
    for (s32 i = 0; i < n; i++, r += kStride) {
        wr16(ram, r + 0x298, 0);
        wr16(ram, r + 0x29A, 0);
    }
    c(0x1A5DA8, {rd32(ram, kP0)});
    c(0x1A5DA8, {rd32(ram, kP1)});
    r = c(kFighterAt, {0});
    for (s32 i = 0; i < n; i++, r += kStride)
        c(0x1A5DA8, {r});
}

void fighter_damage(std::span<u8> ram, u32 f, u32 sp, ContactCall call) {
    const Out c{ram, call};
    u32 a = rd32(ram, f + 0x60);
    s32 sum = 0;
    u32 hp0 = 0;
    wr32(ram, sp + 0x20, 0);
    const u32 base = c(0x1A46C0, {f});
    wr8(ram, f + 0x27A, 0);
    for (u32 i = 0; i < 2; i++) {
        const u32 s = f + 0x544 + 0x30 * i;
        if (rd8(ram, s + 0x28) == 0)
            continue;
        a = rd32(ram, s);
        c(0x1A4738, {f, a, s});
        c(0x1A4BD0, {f, s});
    }
    if (rd8(ram, f + 0x254) != 0) {
        wr32(ram, f + 0x5A4, c(0x1A4AA8, {f}));
        c(0x1B0D48, {f, a});
        wr16(ram, f + 0x27E, 0);
        if (rd8(ram, f + 0x255) != 0) {
            const u32 p0 = rd32(ram, kP0);
            const u32 h = rd8(ram, p0 + 0x19D) == 0 ? p0 : rd32(ram, kP1);
            const u32 rec = c(0x1A0308, {h, 0x8020});
            wr32(ram, f + 0x338, rd32(ram, rd32(ram, rec + 0x18) + 8));
        } else {
            const u32 cond = c(0x1A4298, {a, f, rd32(ram, a + 0xC0)});
            wr32(ram, f + 0x338, rd32(ram, cond + 8));
        }
    }
    for (u32 i = 0; i < 2; i++) {
        const u32 s = f + 0x544 + 0x30 * i;
        if (rd8(ram, s + 0x28) == 0)
            continue;
        a = rd32(ram, s);
        c(0x1A4858, {f, a, s});
        c(0x1A4BD0, {f, s});
        wr16(ram, f + 0x298, u16(rd16(ram, f + 0x298) + rd16(ram, s + 0x24)));
        sum += s16(rd16(ram, s + 0x26));
        if (sum == 0 && rd8(ram, a + 0x197) != 0)
            wr8(ram, f + 0x27A, 1);
        if (c(kDemoActive, {}) != 0) {
            c(0x1B2B40, {f, a});
            if (rd8(ram, f + 0x255) != 0)
                sum = 1;
        }
    }
    const u32 kind = rd32(ram, f + 0x4C);
    const bool normal = kind == 0 || kind == 6;
    s32 hp;
    if (normal) {
        hp0 = rd32(ram, f + 0x6BC);
        wr32(ram, sp + 0x20, hp0);
        const u32 total = base + u32(sum);
        if (rd32(ram, 0x356074) == 0 && rd32(ram, 0x356084) == 0 && c(0x1BB590, {}) != 0x15) {
            if (c(kDemoActive, {}) == 0) {
                wr32(ram, f + 0x6BC, rd32(ram, f + 0x6BC) - (total << 16));
            } else if (s32(rd32(ram, f + 0x6BC)) > 0) {
                wr32(ram, f + 0x6BC, rd32(ram, f + 0x6BC) - (total << 16));
            }
        }
        wr16(ram, f + 0x29A, u16(total));
        wr16(ram, f + 0x298, u16(rd16(ram, f + 0x298) + base));
        if (base != 0 || sum != 0)
            c(0x1B3DE0, {f, a});
        if (rd8(ram, f + 0x254) != 0)
            wr16(ram, f + 0x166, u16(sum));
        wr16(ram, f + 0x164, u16(rd16(ram, f + 0x164) + base));
    }
    hp = s32(rd32(ram, f + 0x6BC));
    if (hp < 0) {
        wr32(ram, f + 0x6BC, 0);
        hp = 0;
    }
    const s32 max = s32(rd32(ram, f + 0x6C0));
    if (max < hp) {
        wr32(ram, f + 0x6BC, u32(max));
        hp = max;
    }
    if (hp == 0 && hp0 != 0) {
        wr8(ram, f + 0x264, 1);
        wr8(ram, a + 0x265, 1);
    }
    if (s32(rd32(ram, f + 0x6BC)) <= 0) {
        const u16 t = rd16(ram, f + 0x27E);
        if (t != 0xFFFF) {
            wr16(ram, f + 0x27E, u16(t + 1));
            if (u16(t + 1) >= 0x3C)
                wr8(ram, f + 0x27C, 1);
        }
        const u8 k = rd8(ram, f + 0x27D);
        if (k < 0x7F && s16(rd16(ram, f + 0x29A)) != 0)
            wr8(ram, f + 0x27D, u8(k + 1));
    }
    if (rd8(ram, f + 0x264) != 0 && rd8(ram, rd32(ram, f + 0x5A4) + 0x2A) != 0) {
        wr8(ram, f + 0x256, 0);
        wr8(ram, f + 0x257, 1);
    }
    if (rd8(ram, f + 0x254) == 0)
        return;
    if (normal) {
        if (c(kDemoActive, {}) != 0 && rd8(ram, f + 0x255) != 0) {
            for (u32 k = 0; k < 0x20; k += 4) // contact.md §3 step 10: bytes +0xC..+0x1F are zero in T4R
                wr32(ram, sp + k, 0);
            wr32(ram, sp + 0, u32(ee::to_int(rd32(ram, f + 0xE00))));
            wr32(ram, sp + 4, u32(ee::to_int(rd32(ram, f + 0xE04))));
            wr32(ram, sp + 8, u32(ee::to_int(rd32(ram, f + 0xE08))));
            c(kEffect, {2, sp});
        } else {
            c(0x1A4510, {f, rd32(ram, f + 0x5A4), u32(s32(s16(u16(sum))))});
        }
        return;
    }
    if (kind >= 3 && kind < 7)
        c(0x220EB0, {a});
}

void hit_effects(std::span<u8> ram, u32 f, u32 slot, u32 d, u32 sp, ContactCall call) {
    const Out c{ram, call};
    const s32 dd = s16(u16(d));
    const u32 rec = slot + 4;
    if (rd8(ram, slot + 0x2B) != 0 || rd8(ram, f + 0x264) != 0) {
        s32 m = s16(rd16(ram, slot + 0x24));
        if (!(dd < m))
            m = dd;
        c(kEffect, {0, rec});
        c(kEffect, {1, rec});
        if (m >= 0x15) {
            c(0x23BFF8, {u32(s32(s16(rd16(ram, rd32(ram, f + 0x60) + 0x3C)))), rec});
            c(kEffect, {2, rec});
        }
        c(kMoveRequest, {slot});
        return;
    }
    if (rd8(ram, slot + 0x29) != 0) {
        c(kEffect, {5, rec});
        c(kEffect, {6, rec});
        c(kMoveRequest, {slot});
        return;
    }
    if (rd8(ram, slot + 0x2F) == 0)
        return;
    for (u32 k = 0; k < 0x10; k += 4)
        wr32(ram, sp + k, rd32(ram, 0x30A1B0 + k));
    c(0x1D6918, {sp + 0x10}, {rd32(ram, f + 0x20)});
    c(0x1D5750, {sp, sp + 0x10, sp});
    for (u32 k = 0; k < 0x20; k++)
        wr8(ram, sp + 0x50 + k, rd8(ram, rec + k));
    wr16(ram, sp + 0x60, u16(ee::to_int(rd32(ram, sp + 0))));
    wr16(ram, sp + 0x62, u16(ee::to_int(rd32(ram, sp + 4))));
    wr16(ram, sp + 0x64, u16(ee::to_int(rd32(ram, sp + 8))));
    c(kEffect, {7, sp + 0x50});
    c(kEffect, {8, sp + 0x50});
    c(kMoveRequest, {slot});
}

void fighter_step(std::span<u8> ram, ContactCall call) {
    const Out c{ram, call};
    const s32 n = s32(c(kFighterCount, {}));
    u32 r = c(kFighterAt, {0});
    c(0x1B20B0, {});
    c(0x1B94E8, {});
    c(0x1AF168, {rd32(ram, kP0)});
    c(0x1AF168, {rd32(ram, kP1)});
    for (s32 i = 0; i < n; i++, r += kStride)
        c(0x1AF168, {r});
}

void attachment_triggers(std::span<u8> ram, u32 sp, ContactCall call) {
    const Out c{ram, call};
    const u32 two_pi = rd32(ram, 0x355030), pi = rd32(ram, 0x355034), neg_pi = rd32(ram, 0x355038),
              scale = rd32(ram, 0x35503C);
    wr32(ram, sp + 0x10, rd32(ram, kP0));
    wr32(ram, sp + 0x14, rd32(ram, kP1));
    wr32(ram, 0x3560D4, 1);
    wr32(ram, sp + 0, rd32(ram, kP0));
    wr32(ram, sp + 4, rd32(ram, kP1));
    for (u32 side = 0; side < 2; side++) {
        const u32 f = rd32(ram, sp + 4 * side);
        for (u32 k = 0; k < 4; k++) {
            const u32 e = f + 0x110 + 0xC * k;
            const u32 armed = rd32(ram, e + 8);
            if (armed == 0)
                continue;
            const u32 rec = rd32(ram, f + 0xC0);
            const u8 trig = rd8(ram, rec + 0x30);
            if (trig == 0 || s32(s16(rd16(ram, f + 0x94))) != s32(trig) || rec != armed)
                continue;
            const u32 y = rd32(ram, f + 0x20);
            u32 w = y;
            if (ee::compare(pi, y) < 0)
                w = ee::sub(y, two_pi);
            else if (ee::compare(y, neg_pi) < 0)
                w = ee::add(y, two_pi);
            if (ee::compare(w, 0) < 0)
                w = ee::add(w, two_pi);
            const s32 a = ee::to_int(ee::div(ee::mul(w, scale), two_pi));
            s32 delta = s16(u16(u32(a) - 0x8000 - rd16(ram, e + 0)));
            if (delta < 0)
                delta = ~delta;
            if ((u32(delta) & 0xFFFF) < 0x2390) {
                wr32(ram, sp + 0x30, 0);
                wr32(ram, sp + 0x34, y);
                wr32(ram, sp + 0x38, 0);
                wr32(ram, sp + 0x3C, 0x3F800000u);
                for (u32 q = 0; q < 0x10; q += 4)
                    wr32(ram, sp + 0x20 + q, rd32(ram, sp + 0x30 + q));
                const u32 obj = rd32(ram, e + 4);
                const u32 v = u32(s32(s16(rd16(ram, e + 2))));
                wr32(ram, rd32(ram, obj + 0x6C) + 0x10, v);
                const u32 t = rd32(ram, obj + 0x6C);
                for (u32 q = 0; q < 0x10; q += 4)
                    wr32(ram, t + q, rd32(ram, sp + 0x20 + q));
                if (rd32(ram, 0x3560D4) != 0) {
                    c(0x226BE8, {f, 1, 0x700D});
                    wr32(ram, 0x3560D4, 0);
                }
                c(0x19AFA8, {obj, v});
            }
            wr32(ram, e + 8, 0);
        }
    }
}

} // namespace t4r::fight
