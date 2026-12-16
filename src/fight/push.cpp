#include "fight/push.h"

#include <initializer_list>

#include "base/ee_float.h"
#include "sdk/atan2.h"
#include "sdk/trig.h"

namespace t4r::fight {

namespace {

struct Out {
    std::span<u8> ram;
    PushCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

constexpr u32 kP0 = 0x2A9420, kP1 = 0x2A9424;
constexpr u32 kCounter = 0x35784C;
constexpr u32 kF200 = 0x43480000, kF300 = 0x43960000, kF400 = 0x43C80000, kF500 = 0x43FA0000,
              kOne = 0x3F800000, kHalf = 0x3F000000, kTwoM12 = 0x39800000;

// h / 16, truncated toward zero.
s32 q16(s32 h) { return (h < 0 ? h + 15 : h) >> 4; }

bool lt(u32 a, u32 b) { return ee::compare(a, b) < 0; }
bool zero(u32 a) { return ee::compare(a, 0) == 0; }

u32 dist3(u32 dx, u32 dy, u32 dz) {
    return ee::sqrt(ee::add(ee::add(ee::mul(dx, dx), ee::mul(dy, dy)), ee::mul(dz, dz)));
}

// Folded difference of two 4096-per-turn angles: true when it is above a quarter turn.
bool beyond_quarter(s32 a, s32 b) {
    s32 e = (a - b) & 0xFFF;
    if (e >= 0x800)
        e = 0x1000 - e;
    return e >= 0x401;
}

} // namespace

void body_push(std::span<u8> ram, u32 sp, PushCall call) {
    const Out c{ram, call};
    const u32 p0 = rd32(ram, kP0), p1 = rd32(ram, kP1);
    wr32(ram, sp + 0x10, p0);
    wr32(ram, sp + 0x14, p1);
    wr32(ram, sp + 0, p0);
    wr32(ram, sp + 4, p1);
    if (c(0x25C028, {}) != 0) {
        c(0x1C0870, {});
        return;
    }
    if (lt(rd32(ram, 0x354D30), rd32(ram, 0x356060)))
        return;
    if (rd8(ram, p0 + 0x25E) != 0 && rd8(ram, p1 + 0x25E) != 0)
        return;
    if (c(0x215E60, {0x40, 0}) == 0 || c(0x215E60, {0x40, 1}) == 0)
        return;
    c(0x1BF318, {p0, p1});
    for (u32 f : {p0, p1}) {
        const u32 px = rd32(ram, f + 0x6B0), py = rd32(ram, f + 0x6B4), pz = rd32(ram, f + 0x6B8);
        if (zero(px) && zero(py) && zero(pz))
            continue;
        wr8(ram, f + 0x25C, 1);
        wr32(ram, f + 0, ee::add(rd32(ram, f + 0), px));
        wr32(ram, f + 4, ee::add(rd32(ram, f + 4), py));
        wr32(ram, f + 8, ee::add(rd32(ram, f + 8), pz));
        wr32(ram, f + 0xE00, ee::add(rd32(ram, f + 0xE00), px));
        wr32(ram, f + 0xE04, ee::add(rd32(ram, f + 0xE04), py));
        wr32(ram, f + 0xE08, ee::add(rd32(ram, f + 0xE08), pz));
    }
}

void body_push_solve(std::span<u8> ram, u32 a, u32 b, u32 sp) {
    const u32 A6 = a + 0xE00, B6 = b + 0xE00;
    wr32(ram, sp + 0x84, a + 0x534);
    wr32(ram, sp + 0x98, a + 0x534);
    for (u32 i = 0; i < 3; i++)
        wr32(ram, a + 0x6B0 + 4 * i, 0);
    wr32(ram, sp + 0x88, b + 0x534);
    wr32(ram, sp + 0x80, 0);
    for (u32 i = 0; i < 3; i++)
        wr32(ram, b + 0x6B0 + 4 * i, 0);
    for (u32 i = 0; i < 0x80; i += 4)
        wr32(ram, sp + i, rd32(ram, b + 0x4B4 + i));

    // 2. Sphere overlap.
    u32 pen = 0;
    for (u32 A = a + 0x4B4; A < a + 0x534; A += 0x10) {
        const u32 ar = rd32(ram, A + 0xC);
        if (zero(ar))
            continue;
        for (u32 B = sp; B < sp + 0x80; B += 0x10) {
            const u32 br = rd32(ram, B + 0xC);
            if (zero(br))
                continue;
            const u32 dx = ee::sub(rd32(ram, B + 0), rd32(ram, A + 0));
            const u32 s = ee::add(ar, br);
            const u32 dy = ee::sub(rd32(ram, B + 4), rd32(ram, A + 4));
            const u32 dz = ee::sub(rd32(ram, B + 8), rd32(ram, A + 8));
            if (!lt(ee::abs(dx), s) || !lt(ee::abs(dy), s) || !lt(ee::abs(dz), s))
                continue;
            const u32 p = ee::sub(s, dist3(dx, dy, dz));
            if (lt(pen, p))
                pen = p;
        }
    }

    // 3. Facing guard.
    bool flag = false;
    const u32 ra = rd32(ram, a + 0xC0), rb = rd32(ram, b + 0xC0);
    if (rd8(ram, ra + 0x30) != 0 && rd8(ram, rb + 0x30) != 0 &&
        (lt(0, pen) || lt(ee::abs(ee::sub(rd32(ram, A6 + 4), rd32(ram, B6 + 4))), kF300))) {
        const u32 k1 = rd32(ram, 0x355078);
        auto facing = [&](u32 f) {
            return ee::mul(ee::mul(ee::from_int(0x400 - q16(s16(rd16(ram, f + 0xE)))), k1), kTwoM12);
        };
        const u32 fx = ee::sub(rd32(ram, b + 0), rd32(ram, a + 0));
        const u32 fz = ee::sub(rd32(ram, b + 8), rd32(ram, a + 8));
        const u32 fa = facing(a);
        const u32 xa = ee::add(rd32(ram, A6 + 0), ee::mul(sdk::cosf(fa), kF200));
        const u32 za = ee::add(rd32(ram, A6 + 8), ee::mul(sdk::sinf(fa), kF200));
        const u32 fb = facing(b);
        const u32 xb = ee::add(rd32(ram, B6 + 0), ee::mul(sdk::cosf(fb), kF200));
        const u32 zb = ee::add(rd32(ram, B6 + 8), ee::mul(sdk::sinf(fb), kF200));
        const u32 ex = ee::sub(xb, xa), ez = ee::sub(zb, za);
        if (lt(ee::abs(ex), kF500) && lt(ee::abs(ez), kF500) &&
            lt(ee::add(ee::mul(fx, ex), ee::mul(fz, ez)), 0)) {
            flag = true;
            wr32(ram, sp + 0x80, 1);
            if (lt(pen, kF400))
                pen = kF400;
        }
    }
    if (!lt(0, pen))
        return;

    // 5. Directions.
    const u32 ax = rd32(ram, A6 + 0), ay = rd32(ram, A6 + 4), az = rd32(ram, A6 + 8);
    wr32(ram, sp + 0x8C, ay);
    const u32 da = dist3(ee::sub(ax, rd32(ram, a + 0x538)), ee::sub(ay, rd32(ram, a + 0x53C)),
                         ee::sub(az, rd32(ram, a + 0x540)));
    const u32 bx = rd32(ram, B6 + 0), by = rd32(ram, B6 + 4), bz = rd32(ram, B6 + 8);
    wr32(ram, sp + 0x90, by);
    const u32 db = dist3(ee::sub(bx, rd32(ram, b + 0x538)), ee::sub(by, rd32(ram, b + 0x53C)),
                         ee::sub(bz, rd32(ram, b + 0x540)));
    s32 sa = 0x400 - q16(s16(rd16(ram, a + 0xE)));
    const s32 t = ee::to_int(ee::mul(sdk::atan2f(ee::sub(bx, ax), ee::sub(bz, az)), rd32(ram, 0x35507C))) & 0xFFFF;
    const s32 u = 0x400 - (t >> 4);
    s32 sb = 0x400 - q16(s16(rd16(ram, b + 0xE)));
    if (beyond_quarter(sa, u))
        sa += 0x800;
    if (beyond_quarter(sb, u + 0x800))
        sb += 0x800;
    const u32 k3 = rd32(ram, 0x355080);
    const u32 ga = ee::mul(ee::from_int(sa), k3);
    const u32 sin_a = sdk::sinf(ga), cos_a = sdk::cosf(ga);
    wr32(ram, sp + 0x94, sin_a);
    const u32 gb = ee::mul(ee::from_int(sb), k3);
    const u32 sin_b = sdk::sinf(gb), cos_b = sdk::cosf(gb);

    // 6. Targets.
    u32 Xa = ee::add(ax, ee::mul(cos_b, db));
    u32 Za = ee::add(az, ee::mul(sin_b, db));
    u32 Xb = ee::add(bx, ee::mul(cos_a, da));
    u32 Zb = ee::add(bz, ee::mul(sin_a, da));

    // 7. Weights.
    u32 wa = da, wb = db;
    if (zero(da) && zero(db))
        wa = wb = kOne;
    u32 w = ee::add(wa, wb);
    if (zero(w))
        w = kOne;
    const u32 pb = ee::div(ee::mul(pen, wb), w);
    const u32 pa = ee::div(ee::mul(pen, wa), w);
    Za = ee::sub(Za, ee::mul(sin_a, pa));
    Xa = ee::sub(Xa, ee::mul(cos_a, pa));
    Xb = ee::sub(Xb, ee::mul(cos_b, pb));
    Zb = ee::sub(Zb, ee::mul(sin_b, pb));

    // 8. Output.
    if (flag) {
        wr32(ram, a + 0x6B0, ee::sub(Xa, rd32(ram, A6 + 0)));
        wr32(ram, a + 0x6B4, ee::sub(ay, rd32(ram, A6 + 4)));
        wr32(ram, a + 0x6B8, ee::sub(Za, rd32(ram, A6 + 8)));
        wr32(ram, b + 0x6B0, ee::sub(Xb, rd32(ram, B6 + 0)));
        wr32(ram, b + 0x6B4, ee::sub(by, rd32(ram, B6 + 4)));
        wr32(ram, b + 0x6B8, ee::sub(Zb, rd32(ram, B6 + 8)));
        return;
    }
    if (rd16(ram, a + 0x14C) != 0 || rd16(ram, b + 0x14C) != 0)
        wr32(ram, kCounter, 0x10);
    const s32 n = s32(rd32(ram, kCounter));
    u32 ma = kHalf, mb = kHalf;
    if (n != 0) {
        const u32 k = ee::mul(w, rd32(ram, 0x355084));
        mb = ee::div(ee::add(wb, k), w);
        ma = ee::div(ee::add(wa, k), w);
    }
    wr32(ram, a + 0x6B0, ee::mul(ee::sub(Xa, rd32(ram, A6 + 0)), ma));
    wr32(ram, a + 0x6B4, ee::mul(ee::sub(ay, rd32(ram, A6 + 4)), ma));
    wr32(ram, a + 0x6B8, ee::mul(ee::sub(Za, rd32(ram, A6 + 8)), ma));
    wr32(ram, b + 0x6B0, ee::mul(ee::sub(Xb, rd32(ram, B6 + 0)), mb));
    wr32(ram, b + 0x6B4, ee::mul(ee::sub(by, rd32(ram, B6 + 4)), mb));
    wr32(ram, b + 0x6B8, ee::mul(ee::sub(Zb, rd32(ram, B6 + 8)), mb));
    if (n > 0)
        wr32(ram, kCounter, u32(n - 1));
}

} // namespace t4r::fight
