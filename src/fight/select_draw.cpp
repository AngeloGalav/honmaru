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
