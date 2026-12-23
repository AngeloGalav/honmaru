#include "fight/hittest.h"

#include <utility>

namespace t4r::fight {

namespace {

// Wrapping int32 helpers: the original is plain 32-bit MIPS integer arithmetic, so every add,
// sub and mul below wraps; C++ signed overflow would be undefined, hence the u32 round-trips.
// Divisions truncate toward zero (MIPS div and the original's sign-fix + sra sequences agree).
inline s32 wadd(s32 a, s32 b) { return s32(u32(a) + u32(b)); }
inline s32 wsub(s32 a, s32 b) { return s32(u32(a) - u32(b)); }
inline s32 wmul(s32 a, s32 b) { return s32(u32(a) * u32(b)); }
inline s32 wabs(s32 v) { return v < 0 ? s32(0u - u32(v)) : v; } // |INT_MIN| = INT_MIN, as there

s32 rd_si(ByteSpan ram, u32 a) { return s32(rd32(ram, a)); }

} // namespace

bool seg_sphere(ByteSpan ram, u32 seg, u32 sph) {
    const s32 ax = rd_si(ram, seg + 0x00), ay = rd_si(ram, seg + 0x04), az = rd_si(ram, seg + 0x08);
    const s32 bx = rd_si(ram, seg + 0x0C), by = rd_si(ram, seg + 0x10), bz = rd_si(ram, seg + 0x14);
    const s32 cx = rd_si(ram, sph + 0x00), cy = rd_si(ram, sph + 0x04), cz = rd_si(ram, sph + 0x08);
    const s32 r2 = rd_si(ram, sph + 0x0C), r = rd_si(ram, sph + 0x10);

    // Reject on each axis (x, then z, then y) when |extent| / 2 + r < |centre - midpoint|.
    const s32 dx = wsub(bx, ax), dy = wsub(by, ay), dz = wsub(bz, az);
    const s32 a3[3] = {ax, az, ay}, b3[3] = {bx, bz, by}, c3[3] = {cx, cz, cy};
    const s32 d3[3] = {dx, dz, dy};
    for (int k = 0; k < 3; k++)
        if (wadd(wabs(d3[k]) / 2, r) < wabs(wsub(c3[k], wadd(a3[k], b3[k]) / 2)))
            return false;

    // Clip the segment's endpoints to the sphere's y slab [cy - r, cy + r] (12-bit fixed point,
    // parameter measured from A); skipped when the segment is flat in y.
    s32 p0x = ax, p0z = az, p1x = bx, p1z = bz;
    if (ay != by) {
        const s32 hi = wadd(cy, r), lo = wsub(cy, r);
        const auto clip = [&](s32 y) {
            s32 num = s32(u32(wsub(y, ay)) << 12);
            // INT_MIN / -1 is undefined in C++ but INT_MIN on the EE (and in the harness).
            s32 t = (num == INT32_MIN && dy == -1) ? INT32_MIN : num / dy; // dy != 0 here
            return std::pair{s32(wadd(az, wmul(t, dz) / 4096)), s32(wadd(ax, wmul(t, dx) / 4096))};
        };
        if (by < ay) { // descending: A is the high end
            if (hi < ay)
                std::tie(p0z, p0x) = clip(hi);
            if (by < lo)
                std::tie(p1z, p1x) = clip(lo);
        } else { // ascending: A is the low end
            if (hi < by)
                std::tie(p1z, p1x) = clip(hi);
            if (ay < lo)
                std::tie(p0z, p0x) = clip(lo);
        }
    }

    // Distance from the sphere centre (x-z only) to the clipped segment, against r².
    const s32 q0x = wsub(p0x, cx), q0z = wsub(p0z, cz);
    const s32 sx = wsub(p1x, p0x), sz = wsub(p1z, p0z);
    const s32 len2 = wadd(wmul(sx, sx), wmul(sz, sz));
    const s32 tnum = s32(0u - (u32(wmul(sx, q0x)) + u32(wmul(sz, q0z)))); // dot(s, c - p0)
    s32 dist2;
    if (len2 == 0 || tnum < 0) {
        dist2 = wadd(wmul(q0x, q0x), wmul(q0z, q0z)); // closest is p0
    } else if (tnum > len2) {
        const s32 q1x = wsub(p1x, cx), q1z = wsub(p1z, cz);
        dist2 = wadd(wmul(q1x, q1x), wmul(q1z, q1z)); // closest is p1
    } else {
        const s32 qx = wadd(q0x, wmul(sx, tnum) / len2); // closest is the projection
        const s32 qz = wadd(q0z, wmul(sz, tnum) / len2);
        dist2 = wadd(wmul(qx, qx), wmul(qz, qz));
    }
    return !(r2 < dist2);
}

u32 hit_test(std::span<u8> ram, u32 attacker, u32 defender, u32 slot) {
    u32 boxes;
    u32 ptr;
    if (rd8(ram, rd32(ram, attacker + 0xC0) + 0x2C) == 0x73) { // 's': authored box table
        u32 idx = rd16(ram, attacker + 0x3C);
        boxes = rd32(ram, 0x1CDF6B8 + idx * 0x188);
        ptr = 0x1CDF6C0 + idx * 0x188;
    } else {
        boxes = rd8(ram, attacker + 0x26B);
        if (boxes > 4)
            boxes = 4;
        ptr = attacker + 0x33C;
    }
    if (s32(boxes) <= 0 || rd16(ram, defender + 0x2AC) != 0)
        return 0;
    for (s32 i = 0; i < s32(boxes); i++) {
        u32 seg = ptr + u32(i) * 0x18;
        for (u32 j = 0; j < 14; j++) {
            u32 sph = defender + 0x39C + j * 0x14;
            if (seg_sphere(ram, seg, sph)) {
                wr32(ram, slot + 0x00, rd32(ram, seg + 0x0C)); // contact point B
                wr32(ram, slot + 0x04, rd32(ram, seg + 0x10));
                wr32(ram, slot + 0x08, rd32(ram, seg + 0x14));
                wr16(ram, slot + 0x10, u16(rd32(ram, seg + 0x0C) - rd32(ram, seg + 0x00)));
                wr16(ram, slot + 0x12, u16(rd32(ram, seg + 0x10) - rd32(ram, seg + 0x04)));
                wr16(ram, slot + 0x14, u16(rd32(ram, seg + 0x14) - rd32(ram, seg + 0x08)));
                wr16(ram, slot + 0x1C, u16(j)); // sphere index
                return 1;
            }
        }
    }
    return 0;
}

u32 hit_test_s16(std::span<u8> ram, u32 attacker, u32 defender, u32 slot) {
    return u32(s16(hit_test(ram, attacker, defender, slot)));
}

} // namespace t4r::fight
