#include "fight/effects.h"

#include "base/ee_float.h"
#include "fight/conditions.h"
#include "fight/moveset.h"
#include "fight/pose.h"
#include "fight/stage.h"
#include "sdk/rand.h"
#include "sdk/vu0.h"

namespace t4r::fight {

namespace {

constexpr u32 kStaging = 0x361040;   // the effect point (3 ints) and direction words (3 s16 at +0x10)
constexpr u32 kPad = 0x1CE6D80;      // the pad words, 16 bytes per port (the original's 0x186C28)
constexpr u32 kGameMode = 0x2A8BF8;
constexpr u32 kPi = 0x40490FDB, kTwoPi = 0x40C90FDB, kMinusPi = 0xC0490FDB, k65535 = 0x477FFF00;
constexpr u32 kOne = 0x3F800000, kTwo = 0x40000000, kInv4096 = 0x39800000;
constexpr u32 kDirVector = 0x30B9E0; // {0, 0, 1000, 1}, the vector of phase-1 id 0x21

u32 node_base(ByteSpan ram, u32 f) {
    return phys(rd32(ram, phys(rd32(ram, f + 0xF08)) + 0x18C));
}

// The point of a bone index b of fighter f into the staging ints: 0x70 / 0x71 = the vectors at
// f+0x610 / f+0x620, below 0x70 the skeleton node b (+0x70), anything else leaves them alone.
void stage_point(std::span<u8> ram, u32 f, u32 base, u32 b) {
    u32 src;
    if (b == 0x70)
        src = f + 0x610;
    else if (b == 0x71)
        src = f + 0x620;
    else if (b < 0x70)
        src = base + b * 0x90 + 0x70;
    else
        return;
    for (u32 i = 0; i < 3; i++)
        wr32(ram, kStaging + 4 * i, u32(ee::to_int(rd32(ram, src + 4 * i))));
}

void clear_dirs(std::span<u8> ram) {
    wr16(ram, kStaging + 0x14, 0);
    wr16(ram, kStaging + 0x12, 0);
    wr16(ram, kStaging + 0x10, 0);
}

// The angle of a 16-bit turn: x = float((s16)(v % 0xFFFF)) * 2 * pi / 65535, wrapped once into
// [-pi, pi] (above pi: - 2pi; below -pi: + 2pi).
u32 turn_angle(s32 v) {
    const s32 r = s16(v % 0xFFFF);
    const u32 x = ee::from_int(r);
    u32 a = ee::div(ee::mul(ee::add(x, x), kPi), k65535);
    if (ee::compare(kPi, a) < 0)
        a = ee::sub(a, kTwoPi);
    else if (ee::compare(a, kMinusPi) < 0)
        a = ee::add(a, kTwoPi);
    return a;
}

// Phase 1: presentation only (the staging block and the spawners).
void phase1(std::span<u8> ram, u32 e, u16 p, u32 f, u32 o, const EffectHooks& h) {
    const u32 mode = rd32(ram, f + 0x4C);
    if (mode != 0 && mode < 8)
        return;
    if (u16(e - 0xC) >= 0x16)
        return;
    const u32 base = node_base(ram, f);
    if (e != 0x1A && e != 0x1B)
        stage_point(ram, f, base, p);
    switch (e) {
    case 0x0C:
        h.rumble(ram, s16(rd16(ram, f + 0x3C)), 1);
        clear_dirs(ram);
        h.spawn_b(ram, rd16(ram, f + 0x3E), kStaging);
        break;
    case 0x0D:
        clear_dirs(ram);
        h.spawn_b(ram, rd16(ram, o + 0x3E), kStaging);
        break;
    case 0x0E:
        clear_dirs(ram);
        h.spawn(ram, 0, kStaging);
        h.spawn(ram, 1, kStaging);
        break;
    case 0x0F:
        clear_dirs(ram);
        h.spawn(ram, 7, kStaging);
        h.spawn(ram, 8, kStaging);
        break;
    case 0x10: {
        clear_dirs(ram);
        if (mode == 0 && (p == 0x10 || p == 0x14)) {
            const u32 pad = rd32(ram, kPad + 16 * (u32(s16(rd16(ram, f + 0x3C))) & 1));
            if (pad & (p == 0x10 ? 1 : 2))
                break;
        }
        h.spawn(ram, 9, kStaging);
        break;
    }
    case 0x11:
        clear_dirs(ram);
        h.spawn(ram, 5, kStaging);
        break;
    case 0x1A: {
        u32 v[4];
        h.scene_point(ram, p >> 8, v);
        for (u32 i = 0; i < 3; i++)
            wr32(ram, kStaging + 4 * i, u32(ee::to_int(v[i])));
        h.spawn(ram, p & 0xFF, kStaging);
        break;
    }
    case 0x1B:
        stage_point(ram, f, base, p >> 8);
        h.spawn(ram, p & 0xFF, kStaging);
        break;
    case 0x1C: {
        const u32 om = rd32(ram, o + 0x4C);
        if (om != 0 && om < 8)
            break;
        stage_point(ram, o, node_base(ram, o), p >> 8);
        h.spawn(ram, p & 0xFF, kStaging);
        break;
    }
    case 0x1D: {
        // The direction from bone p >> 8 to bone p & 0xFF; the x word is then overwritten with p
        // (the branch lands in the next handler's delay slot).
        const u32 a = base + (p >> 8) * 0x90 + 0x70, b = base + (p & 0xFF) * 0x90 + 0x70;
        for (u32 i = 0; i < 3; i++)
            wr16(ram, kStaging + 0x10 + 2 * i,
                 u16(ee::to_int(ee::sub(rd32(ram, (b & ~15u) + 4 * i), rd32(ram, (a & ~15u) + 4 * i)))));
        wr16(ram, kStaging + 0x10, p);
        break;
    }
    case 0x1E: wr16(ram, kStaging + 0x10, p); break;
    case 0x1F: wr16(ram, kStaging + 0x12, p); break;
    case 0x20: wr16(ram, kStaging + 0x14, p); break;
    case 0x21: {
        // The vector {0, 0, 1000, 1} turned about y by the angle of p.
        const auto [s, c] = sdk::vu0_sincos(turn_angle(s16(p)));
        const u32 zero = 0;
        const u32 rows[4][4] = {{ee::add(zero, c), zero, ee::sub(zero, s), zero},
                                {zero, ee::add(zero, kOne), zero, zero},
                                {ee::add(zero, s), zero, ee::add(zero, c), zero},
                                {zero, zero, zero, kOne}};
        u32 v[4];
        for (u32 i = 0; i < 4; i++)
            v[i] = rd32(ram, kDirVector + 4 * i);
        u32 out[4];
        for (u32 k = 0; k < 4; k++) {
            u32 acc = ee::mul(rows[0][k], v[0]);
            acc = ee::madd(acc, rows[1][k], v[1]);
            acc = ee::madd(acc, rows[2][k], v[2]);
            out[k] = ee::madd(acc, rows[3][k], v[3]);
        }
        wr16(ram, kStaging + 0x10, u16(ee::to_int(out[0])));
        wr16(ram, kStaging + 0x14, u16(ee::to_int(out[2])));
        break;
    }
    default: break; // 0x12..0x19
    }
}

// The turn of ids 0x85 / 0x86: the u16 angles at +0x7E / +0x0E and the float yaw at +0x20.
void turn(std::span<u8> ram, u32 f, s32 a3) {
    wr16(ram, f + 0x7E, u16(a3 + rd16(ram, f + 0x7E)));
    wr16(ram, f + 0x0E, u16(a3 + rd16(ram, f + 0x0E)));
    u32 y = ee::add(rd32(ram, f + 0x20), turn_angle(a3));
    if (ee::compare(kPi, y) < 0)
        y = ee::sub(y, kTwoPi);
    else if (ee::compare(y, kMinusPi) < 0)
        y = ee::add(y, kTwoPi);
    wr32(ram, f + 0x20, y);
}

// The table entry of ids 0x73 / 0x77 / 0x7A into fighter dst.
void hit_entry(std::span<u8> ram, u32 dst, u32 t) {
    wr32(ram, dst + 0x314, t);
    wr32(ram, dst + 0x2B8, rd32(ram, t + 8));
    wr16(ram, dst + 0x2AE, rd16(ram, t + 0));
    wr32(ram, dst + 0x2E8, ee::from_int(s16(rd16(ram, t + 2))));
    wr16(ram, dst + 0x2B0, rd16(ram, t + 4));
}

void set16(std::span<u8> ram, u32 a, int op, u16 p) {
    const u16 v = rd16(ram, a);
    switch (op) {
    case 0: wr16(ram, a, p); break;
    case 1: wr16(ram, a, u16(v + p)); break;
    case 2: wr16(ram, a, u16(v - p)); break;
    case 3: wr16(ram, a, u16(v | p)); break;
    default: wr16(ram, a, u16(v & p)); break;
    }
}

s32 rand_mod(std::span<u8> ram, u16 p) {
    const s32 r = s32(sdk::rand_lcg(ram));
    return p == 0 ? r : r % s32(p); // the divider leaves the dividend in hi on a zero divisor
}

} // namespace

u32 effect_once(std::span<u8> ram, u32 f, s16 id) {
    if (rd32(ram, f + 0x4C) != 0)
        return 1;
    for (u32 i = 0; i < 8; i++)
        if (s16(rd16(ram, f + 0x29C + 2 * i)) == id)
            return 0;
    for (u32 i = 0; i < 8; i++)
        if (s16(rd16(ram, f + 0x29C + 2 * i)) == -1) {
            wr16(ram, f + 0x29C + 2 * i, u16(id));
            break;
        }
    return 1;
}

void req_effect(std::span<u8> ram, u32 req, u32 f, u32 phase, const EffectHooks& h) {
    const u16 id = rd16(ram, req);
    const u32 e = id & 0x7FFF;
    if ((id & 0x8000) == 0)
        return;
    const u32 o = rd32(ram, f + 0x68);
    const u16 p = rd16(ram, req + 2);
    const s32 a3 = s16(p);
    const u32 pf = ee::from_int(s32(p));
    if (phase != 0) {
        phase1(ram, e, p, f, o, h);
        return;
    }
    if (e >= 0xAC && e <= 0xB8) {
        if (e < 0xB6)
            wr8(ram, f + 0x185, 1);
        const u16 lo = p & 0xFF;
        const u32 hi = ee::from_int(s32(p >> 8));
        switch (e) {
        case 0xAD:
            wr16(ram, f + 0xED0, lo); wr16(ram, f + 0xECE, 0); wr16(ram, f + 0xED2, lo);
            wr32(ram, f + 0xEC4, hi); wr32(ram, f + 0xEC8, hi); wr16(ram, f + 0xECC, 0);
            break;
        case 0xAE: wr16(ram, f + 0xED2, lo); wr16(ram, f + 0xECE, 0); wr32(ram, f + 0xEC8, hi); break;
        case 0xAF: wr16(ram, f + 0xED0, lo); wr16(ram, f + 0xECC, 0); wr32(ram, f + 0xEC4, hi); break;
        case 0xB0:
            wr16(ram, f + 0xED0, lo); wr32(ram, f + 0xEC8, kOne); wr32(ram, f + 0xEC4, kTwo);
            wr16(ram, f + 0xECE, 0); wr16(ram, f + 0xED2, lo); wr16(ram, f + 0xECC, 0);
            break;
        case 0xB1:
            wr16(ram, f + 0xECE, p); wr16(ram, f + 0xED2, 2); wr16(ram, f + 0xECC, p);
            wr32(ram, f + 0xEC4, 0); wr32(ram, f + 0xEC8, 0); wr16(ram, f + 0xED0, 2);
            break;
        case 0xB2: wr16(ram, f + 0xEE0, p); wr16(ram, f + 0xEE2, 2); wr32(ram, f + 0xEDC, 0); break;
        case 0xB3: case 0xB4: case 0xB5:
            wr16(ram, f + 0xEF0, p);
            wr32(ram, f + 0xEEC, 0);
            h.task(ram, 0x2CA540, 8, f, f, p, e == 0xB5 ? 0 : s16(rd16(ram, f + 0x3C)) + 1);
            break;
        case 0xB7: wr16(ram, f + 0xEBA, lo); wr16(ram, f + 0xEB8, 0); wr32(ram, f + 0xEB4, hi); break;
        case 0xB8: wr16(ram, f + 0xEB8, p); wr16(ram, f + 0xEBA, 2); wr32(ram, f + 0xEB4, 0); break;
        default: break; // 0xAC, 0xB6
        }
        return;
    }
    switch (e) {
    case 0x01: case 0x02: case 0x03: h.sound_a(ram, e - 1); break;
    case 0x04: h.sound_a(ram, p); break;
    case 0x05: case 0x06: case 0x07: h.sound_b(ram, e - 5); break;
    case 0x08: h.sound_b(ram, p); break;
    case 0x09:
        h.hit_spark(ram, s16(rd16(ram, (rd32(ram, f + 0x4C) == 6 ? o : f) + 0x3C)), f + 0xE00);
        h.rumble(ram, s16(rd16(ram, f + 0x3C)), 2);
        break;
    case 0x0A: h.hit_spark_b(ram, s16(rd16(ram, f + 0x3C)), f + 0xE00, s16(rd16(ram, f + 0x290))); break;
    case 0x22: case 0x23: case 0x24:
        wr16(ram, f + 0x28A, p);
        wr8(ram, f + 0x26C, u8(e - 0x21));
        break;
    case 0x26: wr16(ram, f + 0x2D6, p); break;
    case 0x27: wr16(ram, f + 0x2D8, p); break;
    case 0x28: wr16(ram, f + 0x2DA, p); break;
    case 0x29: wr16(ram, o + 0x2D6, p); break;
    case 0x2A: wr16(ram, o + 0x2D8, p); break;
    case 0x2B: wr16(ram, o + 0x2DA, p); break;
    case 0x2C: case 0x2D: case 0x2E: set16(ram, f + 0x2DC, int(e - 0x2C), p); break;
    case 0x3E: case 0x3F: case 0x40: set16(ram, o + 0x2DC, int(e - 0x3E), p); break;
    case 0x2F: case 0x30: case 0x31: set16(ram, f + 0x16A, int(e - 0x2F), p); break;
    case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: set16(ram, f + 0x2DE, int(e - 0x32), p); break;
    case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: set16(ram, o + 0x2DE, int(e - 0x41), p); break;
    case 0x37: case 0x38: case 0x39: set16(ram, f + 0x2E0, int(e - 0x37), p); break;
    case 0x3A: wr16(ram, f + 0x2E0, u16(p + rd16(ram, f + 0x9C))); break;
    case 0x3B: wr16(ram, f + 0x2E0, u16(p - rd16(ram, f + 0x9C))); break;
    case 0x3C: wr16(ram, f + 0x2E0, u16(p + rd16(ram, f + 0x94))); break;
    case 0x3D: wr16(ram, f + 0x2E0, u16(p - rd16(ram, f + 0x94))); break;
    case 0x47: wr8(ram, f + 0x17F, u8(p)); break;
    case 0x48: wr8(ram, f + 0x187, u8(p)); break;
    case 0x4D: wr8(ram, f + 0x188, u8(p)); break;
    case 0x4E: wr8(ram, f + 0x193, u8(p)); break;
    case 0x4F: wr8(ram, f + 0x189, u8(p)); break;
    case 0x50: wr8(ram, f + 0x18A, u8(p)); break;
    case 0x51: wr8(ram, f + 0x182, u8(p)); break;
    case 0x52: wr8(ram, o + 0x182, u8(p)); break;
    case 0x58: wr8(ram, f + 0x18E, u8(p)); break;
    case 0x59: wr8(ram, f + 0x18F, u8(p)); break;
    case 0x5A: wr8(ram, f + 0x190, u8(p)); break;
    case 0x5C: wr8(ram, f + 0x192, u8(p)); break;
    case 0x6F: wr8(ram, f + 0x17A, u8(p)); break;
    case 0x71: wr8(ram, f + 0x17B, u8(p)); break;
    case 0x8E: wr8(ram, f + 0x191, u8(p)); break;
    case 0x8F: wr8(ram, f + 0x19B, u8(p)); break;
    case 0x90: wr8(ram, o + 0x19B, u8(p)); break;
    case 0x92: wr8(ram, f + 0x18C, u8(p)); break;
    case 0x93: wr8(ram, f + 0x271, u8(p)); break;
    case 0x94: wr8(ram, f + 0x272, u8(p)); break;
    case 0xAA: wr8(ram, f + 0x197, u8(p)); break;
    case 0x49: wr16(ram, f + 0x2C8, p); break;
    case 0x4A: wr16(ram, f + 0x2C6, p); break;
    case 0x4B: wr16(ram, f + 0x148, p); break;
    case 0x55: wr16(ram, f + 0x160, p); break;
    case 0x53: wr32(ram, f + 0xC8, p); break;
    case 0x54: wr16(ram, f + 0x154, p); break;
    case 0x56: {
        const u8 v = p == 0;
        wr8(ram, o + 0x25E, v);
        wr8(ram, f + 0x25E, v);
        break;
    }
    case 0x57: wr8(ram, f + 0x18B, p ? 2 : 0); break;
    case 0x5B: {
        // The facing float wrapped into [0, 2pi), then scaled to 16-bit turns.
        const u32 y = rd32(ram, f + 0x20);
        u32 w = y;
        if (ee::compare(kPi, y) < 0)
            w = ee::sub(y, kTwoPi);
        else if (ee::compare(y, kMinusPi) < 0)
            w = ee::add(y, kTwoPi);
        if (ee::compare(w, 0) < 0)
            w = ee::add(w, kTwoPi);
        const s32 t = ee::to_int(ee::div(ee::mul(w, k65535), kTwoPi));
        wr16(ram, f + 0x2B4, u16(a3 + t));
        break;
    }
    case 0x5D: wr16(ram, f + 0x326, p); break;
    case 0x5E: wr16(ram, f + 0x326, u16(p + rd16(ram, f + 0x94))); break;
    case 0x5F: wr16(ram, f + 0x326, u16(rd16(ram, f + 0x94) - p)); break;
    case 0x60: wr16(ram, f + 0x326, u16(p + 0x1000)); break;
    case 0x61: wr16(ram, f + 0x326, u16(p + 0x2000)); break;
    case 0x62: wr16(ram, f + 0x326, u16(p + rd16(ram, f + 0x9C))); break;
    case 0x63: wr16(ram, f + 0x326, u16(rd16(ram, f + 0x9C) - p)); break;
    case 0x64: wr16(ram, f + 0x326, u16(p + 0x4000)); break;
    case 0x65: wr16(ram, f + 0x326, u16(p - 0x8000)); break;
    case 0x66: {
        const s32 r = rand_mod(ram, p);
        wr16(ram, f + 0x326, u16(r));
        if (u16(r) == 0)
            wr16(ram, f + 0x326, 1);
        break;
    }
    case 0x67: { const s32 r = rand_mod(ram, p); wr16(ram, f + 0x326, u16(rd16(ram, f + 0x94) + r)); break; }
    case 0x68: { const s32 r = rand_mod(ram, p); wr16(ram, f + 0x326, u16(rd16(ram, f + 0x9C) + r)); break; }
    case 0x69:
        // The original's 0x1A1B90(f, o, p): queue move p on the other fighter through f's header.
        wr16(ram, o + 0x328, p);
        wr32(ram, o + 0xB8, rd32(ram, f + 0xB8));
        wr32(ram, o + 0x334, moveset_record(ram, f, p)); // looked up on f, after o took f's header
        wr16(ram, o + 0x324, 0x40);
        wr16(ram, o + 0x322, 1);
        wr8(ram, o + 0x178, 2);
        wr16(ram, o + 0x32A, 0);
        wr8(ram, o + 0x331, 0);
        wr8(ram, o + 0x330, 0);
        wr8(ram, o + 0x332, 0);
        wr8(ram, o + 0x333, 0);
        wr16(ram, o + 0x94, 1);
        break;
    case 0x6A: wr32(ram, f + 0xCC, u32(a3)); break;
    case 0x6B: wr32(ram, f + 0xCC, rd32(ram, f + 0xCC) + u32(a3)); break;
    case 0x6C: wr32(ram, o + 0xCC, u32(a3)); break;
    case 0x6D: wr32(ram, o + 0xCC, rd32(ram, o + 0xCC) + u32(a3)); break;
    case 0x6E: {
        // Copy the current record over record p, keeping p's motion pointer.
        const u32 dst = moveset_record(ram, f, p), src = rd32(ram, f + 0xC0);
        const u32 motion = rd32(ram, dst);
        for (u32 b = 0; b < 0x34; b++)
            wr8(ram, dst + b, rd8(ram, src + b));
        wr32(ram, dst, motion);
        wr32(ram, f + 0xBC, dst);
        wr32(ram, f + 0xC0, dst);
        break;
    }
    case 0x70:
        wr32(ram, f + 0xC4, moveset_record(ram, f, p));
        wr8(ram, f + 0x17C, rd8(ram, f + 0x94));
        break;
    case 0x72: wr32(ram, f + 0x100, ee::mul(ee::from_int(a3), kInv4096)); break;
    case 0x8D: wr32(ram, f + 0x670, ee::mul(pf, kInv4096)); break;
    case 0x73: hit_entry(ram, f, rd32(ram, rd32(ram, f + 0xB8) + 0xF4) + 12 * p); break;
    case 0x77: hit_entry(ram, o, rd32(ram, rd32(ram, f + 0xB8) + 0xF4) + 12 * p); break;
    case 0x7A:
        if (rd32(ram, f + 0x314) != 0)
            hit_entry(ram, o, rd32(ram, f + 0x314));
        break;
    case 0x7B:
        wr32(ram, o + 0x2B8, rd32(ram, f + 0x2B8));
        wr16(ram, o + 0x2AE, rd16(ram, f + 0x2AE));
        wr32(ram, o + 0x2E8, rd32(ram, f + 0x2E8));
        wr16(ram, o + 0x2B0, rd16(ram, f + 0x2B0));
        break;
    case 0x74: wr16(ram, f + 0x2B2, u16(p + rd16(ram, f + 0x290))); break;
    case 0x75: wr16(ram, f + 0x2B2, u16(rd16(ram, f + 0x7C) + a3 - 0x8000)); break;
    case 0x78: wr16(ram, o + 0x2B2, u16(p + rd16(ram, f + 0x290))); break;
    case 0x79: wr16(ram, o + 0x2B2, u16(rd16(ram, f + 0x7C) + a3 - 0x8000)); break;
    case 0x76:
        wr8(ram, f + 0x26F, u8(p));
        wr32(ram, f + 0x300, 0);
        wr8(ram, f + 0x270, 0);
        wr32(ram, f + 0x2EC, 0);
        wr32(ram, f + 0x2F0, 0);
        wr32(ram, f + 0x2FC, 0);
        break;
    case 0x7E: {
        const u32 v = ee::from_int(a3);
        wr32(ram, f + 0x300, v);
        wr32(ram, f + 0x2F0, v);
        break;
    }
    case 0x80: {
        const u32 v = ee::add(rd32(ram, f + 0x2F4), ee::from_int(a3));
        wr32(ram, f + 0x300, v);
        wr32(ram, f + 0x2F0, v);
        break;
    }
    case 0x81:
        wr16(ram, f + 0x2AE, 0xFF);
        wr32(ram, f + 0x2E8, ee::add(rd32(ram, f + 0x2F8), ee::from_int(a3)));
        break;
    case 0x82: wr32(ram, f + 0xFC, ee::from_int(a3)); break;
    case 0x83: wr16(ram, f + 0x162, p); wr8(ram, f + 0x18D, 0); break;
    case 0x84: wr16(ram, f + 0x162, p); wr8(ram, f + 0x18D, 1); break;
    case 0x85: turn(ram, f, a3); break;
    case 0x86: turn(ram, o, a3); break;
    case 0x87: wr16(ram, f + 0x16C, p); break;
    case 0x88: wr16(ram, f + 0x16E, p); break;
    case 0x89: wr32(ram, f + 0x04, pf); break;
    case 0x8A: {
        const u32 old = rd32(ram, f + 0x04);
        const u32 y = ee::add(stage_floor_height(ram, f + 0xE00), pf);
        const u32 d = ee::sub(y, old);
        wr32(ram, f + 0x04, y);
        wr32(ram, f + 0xE04, ee::add(rd32(ram, f + 0xE04), d));
        break;
    }
    case 0x8B: {
        // The original's 0x18DE48(port, 0): two per-port words cleared.
        const u32 port = u32(s32(s16(rd16(ram, f + 0x3C)))) * 4;
        wr32(ram, 0x357AC8 + port, 0);
        wr32(ram, 0x357AD0 + port, 0);
        break;
    }
    case 0x8C: h.model_reset(ram, rd32(ram, f + 0xF08), 0); break;
    case 0x91: {
        if (rd32(ram, f + 0x4C) != 0)
            break;
        const u32 m = phys(rd32(ram, f + 0xF08)); // the original dereferences this through the interpreter's alias
        if (s32(p) < s32(rd32(ram, m + 0x1E8))) {
            wr32(ram, m + 0x1F0, p);
            wr16(ram, f + 0x320, p);
        }
        break;
    }
    case 0x96: case 0x97: case 0x98: case 0x99: h.limb_effect(ram, f, p, e - 0x96); break;
    case 0x9A: case 0x9B: case 0x9C: case 0x9D: h.limb_effect(ram, o, p, e - 0x9A); break;
    case 0x9E: wr32(ram, 0x357850, p); break;
    case 0x9F: wr32(ram, 0x357854, p); break;
    case 0xA0: h.text(ram, 7, 7, rd32(ram, 0x357854)); break;
    case 0xA1: case 0xA2: case 0xA3: h.text_b(ram, 7, 7, rd32(ram, 0x357854), 0xE6 + (e - 0xA1)); break;
    case 0xA4: h.pose(ram, f, moveset_record(ram, f, p)); break;
    case 0xA5: wr32(ram, 0x2AF254, rd32(ram, 0x2AF254) + u32(a3)); break;
    case 0xA6:
        if ((rd32(ram, o + 0xC8) & 0x402) != 2)
            break;
        [[fallthrough]];
    case 0xA7:
        wr32(ram, 0x2AF258, 0);
        wr32(ram, 0x2AF254, 0);
        break;
    case 0xA8: wr32(ram, 0x2AF5A8, 0x78); break;
    case 0xA9:
        if (rd32(ram, kGameMode) == 7)
            wr8(ram, f + 0x196, u8(p));
        break;
    case 0xAB: {
        if (rd32(ram, kGameMode) != 7 || rd32(ram, f + 0x4C) != 0)
            break;
        const u32 pt = node_base(ram, f) + 0x70;
        const u32 g = height_correction(ram, f);
        const u32 fl = stage_floor_height(ram, pt);
        const u32 v = ee::sub(ee::add(rd32(ram, pt + 4), g), fl);
        if (ee::compare(pf, v) < 0 || ee::compare(0, rd32(ram, f + 0x644)) <= 0)
            wr8(ram, f + 0x27B, 1);
        break;
    }
    case 0xB9: if (effect_once(ram, f, s16(p))) h.camera(ram, 0, 0, p); break;
    case 0xBA: if (effect_once(ram, f, s16(p))) h.camera(ram, f, 1, p); break;
    case 0xBB: if (effect_once(ram, f, s16(p))) h.camera(ram, o, 2, p); break;
    case 0xBC:
        if (s16(rd16(ram, f + 0x42)) != 0x12)
            h.hit_effect(ram, f, p, 2, 0x10F);
        break;
    case 0xBD:
        if (s16(rd16(ram, f + 0x14C)) == 0 || rd16(ram, f + 0x168) != 1)
            wr16(ram, f + 0x168, p);
        break;
    case 0xBE: {
        const u16 a = rd16(ram, rd32(ram, f + 0xF10) + 0x1120);
        wr16(ram, f + 0x0E, a);
        wr16(ram, f + 0x7E, a);
        break;
    }
    case 0xBF: {
        u32 v[4] = {rd32(ram, f + 0), rd32(ram, f + 4), rd32(ram, f + 8), kOne};
        h.transform(ram, rd32(ram, f + 0xF10) + 0x1010, v);
        wr32(ram, f + 0x0, v[0]);
        wr32(ram, f + 0x8, v[2]);
        wr32(ram, f + 0xE00, v[0]);
        wr32(ram, f + 0xE08, v[2]);
        break;
    }
    default: break;
    }
}

namespace {
void no1(std::span<u8>, u32) {}
void no_spark(std::span<u8>, s32, u32) {}
void no_spark_b(std::span<u8>, s32, u32, s32) {}
void no_rumble(std::span<u8>, s32, u32) {}
void no_spawn(std::span<u8>, u32, u32) {}
void no_point(std::span<u8>, u32, u32 out[4]) {
    for (u32 i = 0; i < 4; i++)
        out[i] = 0;
}
void no3(std::span<u8>, u32, u32, u32) {}
void no4(std::span<u8>, u32, u32, u32, u32) {}
void no_task(std::span<u8>, u32, u32, u32, u32, u32, s32) {}
void no_transform(std::span<u8>, u32, u32[4]) {}
const EffectHooks kDefault{no1,     no1,       no_spark, no_spark_b, no_rumble, no_spawn,
                           no_spawn, no_point, no3,      no3,        no4,       no_task,
                           no3,     no4,       no_spawn, no_transform, pose_eval};
} // namespace

const EffectHooks& effect_default_hooks() { return kDefault; }

void req_effect_default(std::span<u8> ram, u32 req, u32 f, u32 phase) { req_effect(ram, req, f, phase); }

} // namespace t4r::fight
