// The sparks a hit throws out (J8.5), ported from docs/specs/hit_sparks.md.

#include "fight/hit_sparks.h"

#include <initializer_list>

#include "base/ee_float.h"
#include "sdk/atan2.h"
#include "sdk/trig.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kFilm = 0x2DFBB8, kOne = 0x3F800000;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

s32 half(ByteSpan ram, u32 a) { return s16(rd16(ram, a)); }
s32 word(ByteSpan ram, u32 a) { return s32(rd32(ram, a)); }
F real(ByteSpan ram, u32 a) { return F::raw(rd32(ram, a)); }
F num(s32 v) { return ee::int_to_f(v); }
void put(std::span<u8> ram, u32 a, F v) { wr32(ram, a, v.bits); }
void copy(std::span<u8> ram, u32 to, u32 from, u32 n) {
    for (u32 k = 0; k < n; k += 4)
        wr32(ram, to + k, rd32(ram, from + k));
}

} // namespace

void spark_nodes(std::span<u8> ram, StepCall call, u32 rec, u32 place, u32 turn, s32 side, u32 sp) {
    const Out out{ram, call};
    const s32 sheet = half(ram, rec + 8);
    const u32 bank = 0x1CDAFA0 + u32(sheet) * 0x10; // {frames, _, motion, loaded}
    if (rd32(ram, bank + 0xC) != 1)
        return;
    const u32 how = ram[rec + 0xB];
    const auto on = [&](u32 bit) { return (how & bit) != 0; };
    u32 flags = side < 0 ? 1 : side == 0 ? 2 : 0x22;
    u32 motion = on(1) ? rd32(ram, bank + 8) : 0, frames;
    s32 count;
    if (motion != 0) {
        count = rd16(ram, motion + 6);
        if (count > 10)
            flags |= 0x4000000;
        frames = out(0x185650, {motion, 0});
        if (on(0x80))
            flags |= 0x1000000;
    } else {
        frames = rd16(ram, rec + 0x1E);
        count = half(ram, rec + 0x1C);
    }
    flags |= (on(8) ? 0x40000000 : 0) | (on(0x40) ? 0x2000000 : 0) | (on(0x20) ? 0x4000000 : 0);
    if (sheet == 0 || sheet == 2 || sheet == 4) { // turned away from the camera
        const F yaw = real(ram, turn + 4);
        const u32 view = out(0x216640, {0});
        const F c = F::raw(out(0x1D44E8, {}, {yaw.bits}));
        F s = ee::sqrt(F::raw(kOne) - c * c);
        if (yaw < F())
            s = -s;
        if (F() < ee::madd(s * real(ram, view), c, real(ram, view + 0x20)))
            flags |= 0x8000000;
    }
    if (sheet == 14 || sheet == 15 || sheet == 0x14 || sheet == 0x1C)
        flags |= F() < real(ram, turn + 4) ? 0x30000000 : 0x10000000;
    const F scale = real(ram, 0x3558A4);
    const u32 size = sp;
    put(ram, size, num(half(ram, rec + 0xC)) * scale);
    put(ram, size + 4, num(half(ram, rec + 0xE)) * scale);
    put(ram, size + 8, num(half(ram, rec + 0x10)) * scale);
    wr32(ram, size + 0xC, kOne);
    const s32 last = s16(rd32(ram, bank) - 1);
    F speed = num(half(ram, rec + 0x14));
    if (on(0x10) && last == 0)
        speed = speed + speed;
    const u32 extra = sp + 0x20; // 0x30 bytes, for the sparks that move
    if (on(2)) {
        if (on(4))
            flags |= 0x80000000;
        const F byte = real(ram, 0x3558AC), pull = real(ram, 0x3558A8), unit = real(ram, 0x3558B4);
        const F fast = num(half(ram, rec + 0x28)) * real(ram, 0x3558B0);
        for (u32 k = 0; k < 3; k++)
            put(ram, extra + 4 * k, num(ram[rec + 0x20 + k]));
        wr32(ram, extra + 0xC, 0);
        put(ram, extra + 0x10, fast);
        put(ram, extra + 0x14, num(ram[rec + 0x2A]) * byte * fast);
        put(ram, extra + 0x18, num(s8(ram[rec + 0x2B])) * pull * unit);
        put(ram, extra + 0x1C, num(s8(ram[rec + 0x2C])) * pull * unit);
        put(ram, extra + 0x20, num(ram[rec + 0x2D]) * byte * unit);
        wr16(ram, extra + 0x24, rd16(ram, rec + 0x26));
        wr16(ram, extra + 0x26, rd16(ram, rec + 0x24));
        wr16(ram, extra + 0x28, ram[rec + 0x2E]);
        ram[extra + 0x2A] = ram[rec + 0x32];
        ram[extra + 0x2B] = 0; // the original leaves the stack's byte
        put(ram, extra + 0x2C, num(s8(ram[rec + 0x23])) * byte);
    }
    const u32 list = out(0x239508, {rd32(ram, rec)});
    for (s32 i = 0; i < count; i++) {
        const u32 n = out(0x233620, {list});
        if (n == 0)
            return;
        wr32(ram, n + 0x18, flags);
        copy(ram, n + 0x20, place, 0x10);
        copy(ram, n + 0x30, turn, 0x10);
        copy(ram, n + 0x40, size, 0x10);
        wr32(ram, n + 0x68, u32(sheet));
        wr16(ram, n + 0x6C, u16(i));
        wr16(ram, n + 0x6E, rd16(ram, rec + 0x16));
        put(ram, n + 0x70, num(half(ram, rec + 0x12)));
        put(ram, n + 0x74, speed);
        wr16(ram, n + 0x78, ram[rec + 0xA]);
        wr16(ram, n + 0x7A, rd16(ram, rec + 0x18));
        wr32(ram, n + 0x7C, rd32(ram, rec + 4));
        wr32(ram, n + 0x80, motion);
        wr16(ram, n + 0x84, 0);
        wr16(ram, n + 0x86, u16(frames));
        wr16(ram, n + 0x88, 0);
        wr16(ram, n + 0x8A, u16(last));
        wr16(ram, n + 0x8C, 0);
        wr16(ram, n + 0x8E, rd16(ram, rec + 0x1A));
        if (!on(2))
            continue;
        copy(ram, n + 0x90, extra, 0x30);
        for (u32 at : {0x6Eu, 0xB4u}) { // each lives a little more or less
            const F r = F::raw(out(0x1D4520));
            const F by = (r - F::raw(0x3F000000)) * num(ram[rec + 0x30]) * real(ram, 0x3558B8) + F::raw(kOne);
            wr16(ram, n + at, u16(ee::to_int(num(half(ram, n + at)) * by)));
        }
    }
}

void big_spark(std::span<u8> ram, StepCall call, u32 kind, u32 at, u32 sp) {
    const Out out{ram, call};
    const u32 place = sp + 0x40, turn = sp + 0x50;
    wr32(ram, sp + 0x60, rd32(ram, 0x3572F8));
    if (kind >= 2)
        return;
    out(0x269180, {kind, at, 1});
    for (u32 k = 0; k < 3; k++)
        put(ram, place + 4 * k, num(word(ram, at + 4 * k)));
    wr32(ram, place + 0xC, kOne);
    wr32(ram, turn, 0);
    wr32(ram, turn + 8, 0);
    wr32(ram, turn + 0xC, 0);
    wr32(ram, turn + 4, sdk::atan2f(num(half(ram, at + 0x10)).bits, num(half(ram, at + 0x14)).bits));
    const u32 rec = out(0x23F530, {kind});
    if (rec == 0)
        return;
    copy(ram, sp, rec, 0x40);
    wr16(ram, sp + 8, u16(kind * 3 + 0x21));
    out(0x207550, {place, sp + 4});
    wr32(ram, sp + 4, rd32(ram, sp + 0x60));
    for (u32 k = 0; k < 3; k++) {
        out(0x23BA70, {sp, place, turn, kind});
        wr16(ram, sp + 8, u16(rd16(ram, sp + 8) + 1));
    }
}

void spark(std::span<u8> ram, StepCall call, u32 kind, u32 at, u32 sp) {
    const Out out{ram, call};
    if (kind >= 0x43)
        return;
    out(0x269180, {kind, at, 0});
    for (u32 k = 0; k < 3; k++)
        put(ram, sp + 4 * k, num(word(ram, at + 4 * k)));
    wr32(ram, sp + 0xC, kOne);
    const u32 rec = out(0x23F580, {kind}), turn = sp + 0x10;
    const F x = num(half(ram, at + 0x10)), z = num(half(ram, at + 0x14));
    wr32(ram, turn + 8, 0);
    wr32(ram, turn + 0xC, 0);
    if ((ram[rec + 0xB] & 0x40) != 0) {
        wr32(ram, turn, 0);
        wr32(ram, turn + 4, rd32(ram, at + 0x18));
    } else {
        const bool back = kind == 5 || kind == 6;
        const s32 y = half(ram, at + 0x12);
        wr32(ram, turn, sdk::atan2f(num(back ? -y : y).bits, ee::sqrt(ee::madd(x * x, z, z)).bits));
        wr32(ram, turn + 4, sdk::atan2f((back ? -x : x).bits, (back ? -z : z).bits));
    }
    if (rec == 0)
        return;
    if (const u32 film = rd32(ram, kFilm + 4); film != kFilm + 0x8C && film != kFilm + 0xCC)
        out(0x226D98, {ram[rec + 0x31]});
    out(0x23BA70, {rec, sp, turn, 0xFFFFFFFF});
}

void spark_sound(std::span<u8> ram, StepCall call, u32 k) {
    if (k < 0x17)
        if (const s32 sound = half(ram, 0x31CB4C + 8 * k); sound != 0)
            Out{ram, call}(0x2248A0, {u32(sound), 0, 0x10F});
}

void spark_remember(std::span<u8> ram, StepCall call, u32 kind, u32 at, u32 how, u32 sp) {
    const Out out{ram, call};
    if (rd32(ram, kFilm + 4) != kFilm + 0x60 || out(0x269AC8, {0x2DFD78, kind, at, how}) != 0)
        return;
    const u32 film = out(0x2677B8, {rd32(ram, kFilm)});
    for (u32 i = 0; i < 0xFC; i += 4) // the five places left unused hold what the stack did
        wr32(ram, sp + i, 0);
    out(0x267498, {sp, 6, 0xFC, 4});
    out(0x267608, {film, sp});
    out(0x269AC8, {sp, kind, at, how});
    out(0x267548, {film, sp});
}

u32 spark_list_put(std::span<u8> ram, StepCall call, u32 list, u32 kind, u32 at, s32 how) {
    const Out out{ram, call};
    const auto store = [&](u32 e) { // {how, kind, the 32 bytes of the place}
        wr32(ram, e + 4, kind);
        copy(ram, e + 8, at, 0x20);
        wr32(ram, e, u32(how));
    };
    if (const u32 n = rd32(ram, list + 8); n < 6) {
        store(list + 0xC + 0x28 * n);
        wr32(ram, list + 8, n + 1);
        return 1;
    }
    for (u32 i = 0; i < 6; i++) { // full: over a lesser one
        const u32 e = list + 0xC + 0x28 * i;
        const s32 was = word(ram, e);
        if (how == 0 ? was == 0 && (ram[out(0x23F580, {kind}) + 0xB] & 0x20) != 0 : how > 0 && how < 3 && was < how) {
            store(e);
            return 1;
        }
    }
    return 0;
}

void floor_splashes(std::span<u8> ram, StepCall call, u32 place, u32 sp) {
    const Out out{ram, call};
    const u32 floor = out(0x186C68);
    if ((rd32(ram, floor + 0x48) & 0x400) != 0)
        return;
    for (u32 i = 0; i < 0x20; i += 4) // the rest of the record holds what the stack did
        wr32(ram, sp + i, 0);
    wr32(ram, sp, u32(ee::to_int(real(ram, place))));
    wr32(ram, sp + 4, u32(ee::to_int(real(ram, floor + 0x4C))));
    wr32(ram, sp + 8, u32(ee::to_int(real(ram, place + 8))));
    for (s32 i = 0; i < 6; i++) {
        const s32 turn = s16(i * 0x2AAA + s32(out(0x2A2538)) % 0x2AAA - 0x8000);
        const u32 a = (num(turn) * real(ram, 0x355990)).bits;
        const F x = F::raw(sdk::cosf(a)) * real(ram, 0x355994), z = F::raw(sdk::sinf(a)) * real(ram, 0x355994);
        wr16(ram, sp + 0x10, u16(ee::to_int(x)));
        wr16(ram, sp + 0x12, 0);
        wr16(ram, sp + 0x14, u16(ee::to_int(z)));
        const u32 stage = out(0x197A98);
        const F px = real(ram, place), pz = real(ram, place + 8);
        const bool inside = stage == 6 && ee::madd(px * px, pz, pz) < real(ram, 0x355998);
        out(0x23C178, {inside ? 0x28u : stage == 6 || stage == 9 ? 0x29u : 0x27u, sp});
    }
}

namespace {

// The unit vector of the three floats at v (w = 0), written back.
void unit(std::span<u8> ram, u32 v, F n2) {
    const F k = ee::rsqrt(F::raw(kOne), n2);
    for (u32 i = 0; i < 3; i++)
        put(ram, v + 4 * i, real(ram, v + 4 * i) * k);
    wr32(ram, v + 12, 0);
}
void minus(std::span<u8> ram, u32 to, u32 a, u32 b) {
    for (u32 i = 0; i < 4; i++)
        put(ram, to + 4 * i, real(ram, a + 4 * i) - real(ram, b + 4 * i));
}
F square2(ByteSpan ram, u32 v) { return ee::madd(real(ram, v) * real(ram, v), real(ram, v + 8), real(ram, v + 8)); }
F square3(ByteSpan ram, u32 v) {
    return ee::madd(ee::madd(real(ram, v) * real(ram, v), real(ram, v + 4), real(ram, v + 4)), real(ram, v + 8), real(ram, v + 8));
}
void place_of(std::span<u8> ram, u32 rec, u32 from) {
    for (u32 i = 0; i < 3; i++)
        wr32(ram, rec + 4 * i, u32(ee::to_int(real(ram, from + 4 * i))));
}
void clear(std::span<u8> ram, u32 at, u32 n) { // bytes of a record the original leaves as the stack holds them
    for (u32 i = 0; i < n; i += 4)
        wr32(ram, at + i, 0);
}
u32 fighter_of(ByteSpan ram, u32 o) { return rd32(ram, 0x2A9420 + 4 * u32(half(ram, o + 0x22))); }

} // namespace

void effect_trail(std::span<u8> ram, StepCall call, u32 o, u32 sp) {
    const Out out{ram, call};
    if (word(ram, o + 0x24) == 1)
        wr32(ram, o + 0x28, 0);
    clear(ram, sp, 0x80);
    const u32 who = u32(half(ram, o + 0x22)), limb = u32(half(ram, o + 0x2C));
    const u32 ground = out(0x186C68, {who}) + 12 * limb;
    const u32 touching = out(0x186BE8, {who}), bit = rd32(ram, 0x2D3590 + 4 * limb);
    if ((out(0x186C28, {who}) & bit) != 0) {
        wr16(ram, o + 0x20, 0);
        return;
    }
    const u32 at = sp + 0x20, way = sp + 0x40, rec = sp + 0x50, dir = sp + 0x70;
    copy(ram, at, out(0x186C88, {who, limb}), 16);
    minus(ram, sp + 0x30, rd32(ram, o + 0x34), out(0x186C88, {who, limb}));
    const F moved = square2(ram, sp + 0x30);
    if (out(0x197A98) == 5 && word(ram, o + 0x64) > 0 &&
        F::raw(out(0x1D4520)) * F::raw(0x42480000) < moved + F::raw(kOne)) {
        out(0x1B2118, {way}, {rd32(ram, at), rd32(ram, at + 4), rd32(ram, at + 8)});
        const F flat = square2(ram, way), n2 = square3(ram, way);
        copy(ram, dir, way, 16);
        unit(ram, dir, n2);
        const u32 x = u32(ee::to_int(real(ram, at))) + (out(0x2A2538) & 0xFF) - 0x80;
        wr32(ram, rec, x);
        wr32(ram, rec + 4, u32(ee::to_int(real(ram, ground + 4))) + 0x28);
        const u32 r = out(0x2A2538) & 0xFF;
        wr32(ram, rec + 8, u32(ee::to_int(real(ram, at + 8))) + r - 0x80);
        const F speed = real(ram, 0x35597C);
        wr16(ram, rec + 0x10, u16(ee::to_int(real(ram, dir) * speed)));
        wr16(ram, rec + 0x12, 0);
        wr16(ram, rec + 0x14, u16(ee::to_int(real(ram, dir + 8) * speed)));
        out(0x23C178, {0x2F, rec});
        put(ram, o + 0x38, flat);
    }
    minus(ram, way, o + 0x40, at);
    if (word(ram, o + 0x24) != 1 && !((touching & bit) != 0 && real(ram, 0x355980) < square2(ram, way)))
        return;
    copy(ram, o + 0x40, at, 16);
    wr32(ram, sp, u32(ee::to_int(real(ram, at))));
    wr32(ram, sp + 4, u32(ee::to_int(real(ram, ground + 4) + F::raw(0x41F00000))));
    wr32(ram, sp + 8, u32(ee::to_int(real(ram, at + 8))));
    put(ram, sp + 0x18, F::raw(out(0x1D4520)) * real(ram, 0x355984));
    out(0x23C178, {0x2E, sp});
}

// Map 8's: the trail's second half alone, with its own limbs, distance and spark.
void effect_skid(std::span<u8> ram, StepCall call, u32 o, u32 sp) {
    const Out out{ram, call};
    if (word(ram, o + 0x24) == 1)
        wr32(ram, o + 0x28, 0);
    const u32 who = u32(half(ram, o + 0x22)), limb = u32(half(ram, o + 0x2C));
    const u32 ground = out(0x186C68, {who}) + 12 * limb;
    const u32 touching = out(0x186BE8, {who}), bit = rd32(ram, 0x2D35A0 + 4 * limb);
    if ((out(0x186C28, {who}) & bit) != 0) {
        wr16(ram, o + 0x20, 0);
        return;
    }
    const u32 at = sp + 0x20, way = sp + 0x40;
    copy(ram, at, out(0x186C88, {who, limb}), 16);
    minus(ram, sp + 0x30, rd32(ram, o + 0x34), out(0x186C88, {who, limb}));
    minus(ram, way, o + 0x40, at);
    if (word(ram, o + 0x24) != 1 && !((touching & bit) != 0 && real(ram, 0x355988) < square2(ram, way)))
        return;
    copy(ram, o + 0x40, at, 16);
    wr32(ram, sp, u32(ee::to_int(real(ram, at))));
    wr32(ram, sp + 4, u32(ee::to_int(real(ram, ground + 4) + F::raw(0x41F00000))));
    wr32(ram, sp + 8, u32(ee::to_int(real(ram, at + 8))));
    for (u32 k = 0; k < 3; k++)
        wr16(ram, sp + 0x10 + 2 * k, 0);
    put(ram, sp + 0x18, F::raw(out(0x1D4520)) * real(ram, 0x35598C));
    out(0x23C178, {0x30, sp});
}

void effect_scrape(std::span<u8> ram, StepCall call, u32 o, u32 sp) {
    const Out out{ram, call};
    const u32 who = u32(half(ram, fighter_of(ram, o) + 0x3C)), limb = u32(half(ram, o + 0x2C)), v = sp + 0x20;
    clear(ram, sp, 0x20);
    const u32 at = out(0x186C88, {who, limb});
    minus(ram, v, rd32(ram, o + 0x34), at);
    copy(ram, sp + 0x30, at, 16);
    wr32(ram, v + 4, 0);
    place_of(ram, sp, sp + 0x30);
    unit(ram, v, square3(ram, v));
    const bool both = half(ram, rd32(ram, 0x2A9420) + 0x14C) != 0 || half(ram, rd32(ram, 0x2A9424) + 0x14C) != 0;
    const F speed = real(ram, (rd32(ram, o + 0x24) & 1) != 0 ? 0x355974 : 0x355978);
    wr16(ram, sp + 0x10, u16(ee::to_int(real(ram, v + 8) * speed)));
    wr16(ram, sp + 0x12, 10000);
    wr16(ram, sp + 0x14, u16(ee::to_int(real(ram, v) * speed)));
    if (both)
        out(0x23C178, {0x1B, sp});
    out(0x23C178, {0x1D, sp});
    if (word(ram, o + 0x24) < 4 && word(ram, o + 0x64) <= 0)
        return;
    wr16(ram, o + 0x20, 0);
    if (word(ram, 0x35734C) >= 0x15) {
        wr32(ram, 0x35734C, 0);
        out(0x226D98, {0xD});
    }
}

void effect_flick(std::span<u8> ram, StepCall call, u32 o, u32 sp) {
    const Out out{ram, call};
    if (word(ram, o + 0x24) < 2)
        wr32(ram, o + 0x38, 0);
    const u32 who = u32(half(ram, fighter_of(ram, o) + 0x3C)), limb = u32(half(ram, o + 0x2C)), v = sp + 0x20;
    clear(ram, sp, 0x20);
    minus(ram, v, rd32(ram, o + 0x34), out(0x186C88, {who, limb}));
    const F n2 = square3(ram, v);
    const s32 age = word(ram, o + 0x24);
    if (age >= 5 && n2 < real(ram, o + 0x38)) {
        wr16(ram, o + 0x20, 0);
        return;
    }
    if ((age & 1) != 0) {
        copy(ram, sp + 0x30, out(0x186C88, {who, limb}), 16);
        place_of(ram, sp, sp + 0x30);
        unit(ram, v, n2);
        const F speed = real(ram, 0x355970);
        wr16(ram, sp + 0x10, u16(ee::to_int(real(ram, v) * speed)));
        wr16(ram, sp + 0x12, u16(ee::to_int(real(ram, v + 4) * speed) + 1000));
        wr16(ram, sp + 0x14, u16(ee::to_int(real(ram, v + 8) * speed)));
        out(0x23C178, {0x1D, sp});
        if (speed < n2)
            out(0x23C178, {0x1B, sp});
    }
    if (word(ram, o + 0x24) >= 10)
        wr16(ram, o + 0x20, 0);
    put(ram, o + 0x38, n2);
}

void effect_ring(std::span<u8> ram, StepCall call, u32 o, u32 sp) {
    const Out out{ram, call};
    const u32 f = fighter_of(ram, o), bones = rd32(ram, rd32(ram, f + 0xF08) + 0x18C), v = sp + 0x20;
    clear(ram, sp, 0x20);
    minus(ram, v, bones + 0x7C0, bones + 0x220);
    wr32(ram, v + 4, 0);
    unit(ram, v, square3(ram, v));
    s32 n = 3;
    if (out(0x197A98) != 2) {
        n = s16(s32(out(0x233510)) / 10);
        if (word(ram, o + 0x24) < 4)
            n >>= 1;
        n = n < 3 ? 3 : n > 11 ? 11 : n;
    }
    const F size = (real(ram, 0x355960) - num(6 - word(ram, o + 0x24)) * real(ram, 0x35595C)) * real(ram, 0x355964) * real(ram, f + 0xDB0);
    const s32 step = half(ram, 0x357AB0); // read before the loop: the first ring ever is a point
    const F to_angle = real(ram, 0x355968);
    for (s32 i = 0; i < n; i++) {
        if (rd32(ram, 0x357358) == 0) {
            wr32(ram, 0x357358, 1);
            wr16(ram, 0x357AB0, u16(0x7FFF / n << 1));
        }
        const s32 r = s32(out(0x2A2538)), over = step == 0 ? r : r % step; // the EE's remainder by zero
        const s32 turn = s16(i * s32(u16(step)) + over - 0x8000);
        const u32 a = (num(turn) * to_angle).bits;
        const F c = size * real(ram, 0x35596C) * F::raw(sdk::cosf(a)), s = size * F::raw(sdk::sinf(a));
        const F vx = real(ram, v), vz = real(ram, v + 8);
        const F x = vz * c + vx * s, z = vx * c - vz * s;
        const u32 at = rd32(ram, o + 0x34);
        wr32(ram, sp + 4, rd32(ram, o + 4));
        wr32(ram, sp, u32(ee::to_int(x + real(ram, at))));
        wr16(ram, sp + 0x10, u16(ee::to_int(x)));
        wr32(ram, sp + 8, u32(ee::to_int(z + real(ram, at + 8))));
        const F up = size * F::raw(out(0x1D4520));
        wr16(ram, sp + 0x14, u16(ee::to_int(z)));
        wr16(ram, sp + 0x12, u16(ee::to_int(num(word(ram, o + 0x24)) * size + up)));
        out(0x23C178, {0x1B, sp});
        if (out(0x197A98) != 2 && word(ram, o + 0x24) < 4) {
            wr16(ram, sp + 0x12, u16(rd16(ram, sp + 0x12) << 1));
            out(0x23C178, {0x1B, sp});
        }
    }
    if (word(ram, o + 0x24) >= 6)
        wr16(ram, o + 0x20, 0);
}

} // namespace t4r::fight
