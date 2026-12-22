// The stage's moving objects (J8.5), ported from docs/specs/stage_scene.md.

#include "fight/stage_scene.h"

#include <initializer_list>

#include "base/ee_float.h"
#include "sdk/vu0.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kOne = 0x3F800000;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0);
    }
};

s32 half(ByteSpan ram, u32 a) { return s16(rd16(ram, a)); }
s32 byte(ByteSpan ram, u32 a) { return s8(ram[a]); }
F real(ByteSpan ram, u32 a) { return F::raw(rd32(ram, a)); }
void put(std::span<u8> ram, u32 a, F v) { wr32(ram, a, v.bits); }

// The place `from` through the object's matrix; the fourth lane stays the place's own.
void through(std::span<u8> ram, u32 to, u32 m, u32 from) {
    const F x = real(ram, from), y = real(ram, from + 4), z = real(ram, from + 8);
    const u32 w = rd32(ram, from + 12);
    F r[3];
    for (u32 c = 0; c < 3; c++)
        r[c] = ee::madd(ee::madd(ee::madd(real(ram, m + 4 * c) * x, real(ram, m + 0x10 + 4 * c), y), real(ram, m + 0x20 + 4 * c), z),
                        real(ram, m + 0x30 + 4 * c), F::raw(kOne));
    for (u32 c = 0; c < 3; c++)
        put(ram, to + 4 * c, r[c]);
    wr32(ram, to + 12, w);
}

} // namespace

void turn_matrix_zyx(std::span<u8> ram, u32 to, u32 angles) {
    const F zero = F::raw(0), one = F::raw(kOne);
    const auto sincos = [&](u32 k) {
        const auto [s, c] = sdk::vu0_sincos(rd32(ram, angles + 4 * k));
        return std::pair{F::raw(s), F::raw(c)};
    };
    const auto [sz, cz] = sincos(2);
    const auto [sy, cy] = sincos(1);
    const auto [sx, cx] = sincos(0);
    F m[3][3] = {{zero + cz, zero + sz, zero}, {zero - sz, zero + cz, zero}, {zero, zero, zero + one}};
    for (auto& r : m) {
        const F x = r[0], z = r[2];
        r[0] = ee::madd(sy * z, zero + cy, x);
        r[2] = ee::madd((zero + cy) * z, zero - sy, x);
        const F y = r[1], z2 = r[2];
        r[1] = ee::madd(cx * y, zero - sx, z2);
        r[2] = ee::madd((zero + sx) * y, zero + cx, z2);
    }
    for (u32 r = 0; r < 4; r++)
        for (u32 c = 0; c < 4; c++)
            wr32(ram, to + 0x10 * r + 4 * c, r < 3 && c < 3 ? m[r][c].bits : r == 3 && c == 3 ? kOne : 0);
}

u32 scene_motion_allowed(std::span<u8> ram, u32 motion) {
    if (ram[0x2C1020 + u32(byte(ram, motion + 0x2A) + 4 * byte(ram, motion + 0x2B))] != 0)
        return 1;
    ram[motion + 0x2A] = ram[motion + 0x2B];
    return 0;
}

void scene_motion_next(std::span<u8> ram, StepCall call, u32 motion) {
    const bool allowed = Out{ram, call}(0x2012F8, {motion}) != 0;
    const u32 state = u32(byte(ram, motion + 0x2A));
    ram[motion + 0x2B] = u8(state);
    const s32 kind = byte(ram, rd32(ram, motion + 0x24) + 4 * state + 0x14);
    ram[motion + 0x2C] = u8(kind);
    if (!allowed)
        return;
    wr16(ram, motion + 0x28, 0);
    if (kind != 0 && kind != 0x13)
        wr32(ram, motion + 0x20, 0x310B30 + 0x20 * u32(kind));
    const u32 step = rd32(ram, motion + 0x20);
    if (step == 0)
        return;
    wr16(ram, motion + 0x28, rd16(ram, step + 0x1C));
    const F n = ee::int_to_f(half(ram, step + 0x1C)); // how many frames: the way and the turn of one
    for (u32 k = 0; k < 3; k++)
        put(ram, motion + 4 * k, real(ram, step + 4 * k) / n);
    wr32(ram, motion + 0xC, kOne);
    for (u32 k = 0; k < 3; k++)
        put(ram, motion + 0x10 + 4 * k, real(ram, step + 0xC + 4 * k) / n);
    wr32(ram, motion + 0x1C, 0);
}

void scene_object(std::span<u8> ram, StepCall call, u32 object, u32 motion, u32 sp) {
    const Out out{ram, call};
    if (ram[motion + 0x2A] != ram[motion + 0x2B]) {
        out(0x2013E0, {motion});
        if (byte(ram, motion + 0x2A) == 1)
            ram[object + 0x5C] |= 1;
    }
    if (ram[motion + 0x2C] == 0 || half(ram, motion + 0x28) <= 0)
        return;
    out(0x1D6740, {sp, motion + 0x10});
    for (u32 k = 0; k < 16; k += 4)
        wr32(ram, sp + 0x30 + k, rd32(ram, motion + k));
    const auto turn = [&](u32 m) {
        const s32 kind = byte(ram, motion + 0x2C);
        if (kind < 0xD || kind >= 0x11) {
            out(0x1D57C0, {m, m, sp});
            return;
        }
        // About its own hinge.
        for (u32 k = 0, hinge = rd32(ram, motion + 0x24); k < 12; k += 4)
            put(ram, m + 0x30 + k, real(ram, m + 0x30 + k) - real(ram, hinge + k));
        out(0x1D57C0, {m, sp, m});
        for (u32 k = 0, hinge = rd32(ram, motion + 0x24); k < 12; k += 4)
            put(ram, m + 0x30 + k, real(ram, m + 0x30 + k) + real(ram, hinge + k));
    };
    turn(object);
    const u32 model = rd32(ram, object + 0x70), shape = rd32(ram, object + 0x40);
    through(ram, object + 0x60, object, model + 0x50);
    // Its walls (0x201660, shape 3) or its floors (0x201708, shape 9) for the collisions: five vectors each.
    if (shape < 0x10)
        if (const u32 how = rd32(ram, 0x310AF0 + 4 * shape); how == 0x201660 || how == 0x201708) {
            const u32 from = model + (how == 0x201660 ? 0xB0 : 0xA0), to = rd32(ram, object + 0x44) + (how == 0x201660 ? 0x10 : 0);
            for (u32 k = 0; s32(k) < s32(rd32(ram, from)); k++)
                for (u32 v = 0; v < 5; v++)
                    out(0x1D5750, {to + 0x50 * k + 0x10 + 0x10 * v, object, from + 0x50 * k + 0x10 + 0x10 * v});
        }
    if (rd32(ram, object + 0x58) != 0) { // what hangs on it
        const u32 list = model + 0x40;
        for (u32 k = 0, n = rd32(ram, model + 0x4C); k < n; k++) {
            const u32 part = rd32(ram, list + 4 * k);
            turn(part);
            through(ram, part + 0x50, part, rd32(ram, part + 0x84));
            wr32(ram, part + 0x5C, kOne);
        }
    }
    wr16(ram, motion + 0x28, u16(rd16(ram, motion + 0x28) - 1));
    if (rd16(ram, motion + 0x28) != 0)
        return;
    if (const s32 state = byte(ram, motion + 0x2A); state == 0) {
        ram[motion + 0x2A] = 2;
        ram[object + 0x5C] &= 0xFE;
    } else if (state == 1) {
        ram[motion + 0x2A] = 3;
    }
    out(0x2012F8, {motion});
}

void stage_scene(std::span<u8> ram, StepCall call, u32 which) {
    const Out out{ram, call};
    const u32 scene = out(0x209E58, {which}), first = rd32(ram, scene + 0x40), end = first + 0x80 * rd32(ram, scene + 0x3C);
    for (u32 o = first; o != end; o += 0x80) {
        if (half(ram, o + 0x48) < 0)
            continue;
        const u32 motion = rd32(ram, o + 0x70);
        if (ram[o + 0x5D] != ram[o + 0x5E]) // asked for
            ram[motion + 0x2A] = ram[o + 0x5D];
        else
            ram[o + 0x5D] = ram[motion + 0x2A];
        ram[o + 0x5E] = ram[o + 0x5D];
        out(0x201500, {o, motion});
    }
}

} // namespace t4r::fight
