#include "fight/conditions.h"

#include "base/ee_float.h"
#include "fight/demo.h"
#include "fight/facing.h"
#include "fight/fighters.h"
#include "fight/stage.h"
#include "sdk/rand.h"

namespace t4r::fight {

namespace {

constexpr u32 kFighters = 0x2A9420;   // P0, P1, then the roster
constexpr u32 kFrameCount = 0x35601C;
constexpr u32 kRecorder = 0x357468;   // pointer to the demo recorder struct
constexpr u32 kGameMode = 0x2A8BF8;
constexpr u32 kSix = 0x40C00000, kHundred = 0x42C80000, k800 = 0x44480000, k1792 = 0x44E00000;
constexpr u32 kHeightScale = 0x354ED0; // the ROM float of the height correction

s16 h16(ByteSpan ram, u32 a) { return s16(rd16(ram, a)); }
bool le(u32 x, u32 y) { return ee::compare(x, y) <= 0; }
bool lt(u32 x, u32 y) { return ee::compare(x, y) < 0; }

// The hit-direction class of §3.1, computed and cached in a+0x1A2 + 2·(u16)b+0x3E.
s32 hit_class(std::span<u8> ram, u32 a, u32 b, const ConditionHooks& hooks) {
    const u32 slot = a + 0x1A2 + 2 * rd16(ram, b + 0x3E);
    if (h16(ram, slot) != 0)
        return h16(ram, slot);
    s32 c = -1;
    const s16 d_saved = h16(ram, b + 0x88);
    const u32 o_saved = rd32(ram, b + 0x68);
    bool swapped = false;
    if (demo_active(ram) && rd32(ram, a + 0x4C) == 0 && rd8(ram, a + 0x19D) == 1 &&
        rd32(ram, b + 0x4C) == 0 && rd8(ram, b + 0x19D) == 0) {
        wr32(ram, b + 0x68, a);
        hooks.facing(ram, b, a);
        swapped = true;
    }
    if (rd8(ram, a + 0x258) != 0 && rd8(ram, b + 0x261) == 0 && rd8(ram, b + 0x267) == 0) {
        const s16 ang = h16(ram, a + 0x82);
        const u32 c8 = rd32(ram, b + 0xC8);
        const s16 d = h16(ram, b + 0x88);
        auto pick = [&](s32 v0, s32 v1, s32 v2, s32 v3) {
            return d == 0 ? v0 : d == 1 ? v1 : d == 2 ? v2 : d == 3 ? v3 : -1;
        };
        if (ang < 0x2AAA) {
            if (c8 & 0x80)
                c = (c8 & 0x200) ? pick(0x0E, 0x10, 0x0F, 0x11) : pick(0x0A, 0x0C, 0x0B, 0x0D);
            else if (c8 & 0x40)
                c = pick(2, 4, 3, 5);
            else if (c8 & 0x20)
                c = pick(6, 8, 7, 9);
        } else if (ang >= 0x5556) {
            if (c8 & 2)
                c = d == 0 ? 0x12 : d == 2 ? 0x13 : -1;
        }
    }
    wr16(ram, slot, u16(c));
    if (swapped) {
        wr32(ram, b + 0x68, o_saved);
        wr16(ram, b + 0x88, u16(d_saved));
    }
    return c;
}

// The point and height of bone k for the bone-height ids (§3.6). mode: 0 = the skeleton node,
// 1 = the demo node, 2 = the fighter position; -1 = mode >= 8 (the id fails).
struct BonePoint {
    int kind;
    u32 point;
};

BonePoint bone_point(ByteSpan ram, u32 a, u32 k) {
    const u32 mode = rd32(ram, a + 0x4C);
    if (mode == 0)
        return {0, rd32(ram, rd32(ram, a + 0xF08) + 0x18C) + k * 0x90 + 0x70};
    if (mode >= 8)
        return {-1, 0};
    if (demo_active(ram)) {
        const u32 base = rd32(ram, rd32(ram, a + 0xF0C) + 0x24);
        const u32 kk = (k & 0xFFFF) < 0x6F ? rd16(ram, 0x2B0AC8 + 2 * (k & 0xFFFF)) : 0xD;
        return {1, base + kk * 0x40 + 0x30};
    }
    return {2, a + 0xE00};
}

bool face_to_face(ByteSpan ram, u32 a, u32 b) {
    return h16(ram, a + 0x82) < 0x2AAA && h16(ram, b + 0x82) < 0x2AAA;
}
bool faces_back(ByteSpan ram, u32 a, u32 b) {
    return h16(ram, a + 0x82) < 0x2AAA && h16(ram, b + 0x82) >= 0x5556;
}

// The move-group list of §3.3 (the original's 0x1B4EC0(a, id, p)).
bool move_group_has(ByteSpan ram, u32 a, u16 id, u16 p) {
    const u32 list = rd32(ram, rd32(ram, a + 0xB8) + 0x13C);
    for (u32 i = p;; i = (i + 1) & 0xFFFF) {
        const u16 v = rd16(ram, list + 2 * i);
        if (v == 0)
            return false;
        if (v == id)
            return true;
    }
}

bool flags_match(u16 flags, int which) {
    switch (which) {
    case 0: return flags == 0x412;
    case 1: return flags == 0x217;
    case 2: return flags == 0x10F;
    default: return flags == 0x412 || flags == 0x217;
    }
}

u32 brec(ByteSpan ram, u32 b) { return rd32(ram, b + 0xC0); }

} // namespace

u32 height_correction(ByteSpan ram, u32 f) {
    const u32 y = rd32(ram, f + 0x04);
    if (rd8(ram, f + 0x270) != 0) {
        // The crouch-style path: (+0x304 + (+0x2F0 − 6)·0.1) + (+0x308 − (−+0x300 + +0x2FC)) − y.
        const u32 a = ee::add(ee::neg(rd32(ram, f + 0x300)), rd32(ram, f + 0x2FC));
        const u32 m = ee::mul(ee::sub(rd32(ram, f + 0x2F0), kSix), rd32(ram, kHeightScale));
        const u32 v = ee::add(ee::add(rd32(ram, f + 0x304), m), ee::sub(rd32(ram, f + 0x308), a));
        return ee::sub(v, y);
    }
    const u32 v = ee::add(ee::neg(rd32(ram, f + 0x2F0)), ee::add(rd32(ram, f + 0x2EC), kSix));
    return ee::sub(ee::sub(y, v), y);
}

u32 bone_group_match(ByteSpan ram, u32 bytes, u16 p) {
    if (p == 0)
        return 1;
    auto in = [&](u8 x) -> bool {
        switch (p) {
        case 1: return x == 1 || x == 2 || (x >= 0x1B && x <= 0x22);
        case 3: return x == 3 || x == 4 || x == 0x16 || (x >= 0x55 && x <= 0x59) || (x >= 0x5C && x <= 0x6E);
        case 7: return x == 7 || x == 0x28;
        case 8: return x == 8 || (x >= 0x37 && x <= 0x45);
        case 0xB: return x == 0xB || x == 0x2E || x == 7 || x == 0x28;
        case 0xC: return x == 0xC || (x >= 0x46 && x <= 0x54);
        case 0xE: return x == 0xE || x == 0x31;
        case 0xF: return x == 0xF || x == 0x32;
        case 0x12: return x == 0x12 || x == 0x35;
        case 0x13: return x == 0x13 || x == 0x36;
        case 0x10: return x == 0x10 || x == 0x11 || x == 0x17 || x == 0x18;
        case 0x14: return x == 0x14 || x == 0x15 || x == 0x19 || x == 0x1A;
        default: return x == p;
        }
    };
    for (u32 i = 0; i < 4; i++)
        if (in(rd8(ram, bytes + i)))
            return 1;
    return 0;
}

u32 req_condition(std::span<u8> ram, u32 req, u32 a, u32 b, const ConditionHooks& hooks) {
    const u16 id = rd16(ram, req);
    if (id & 0x8000)
        return 1;
    if (id >= 0x107)
        return 0;
    const u16 p = rd16(ram, req + 2);
    const s16 sp = s16(p);
    const u32 fp = ee::from_int(s32(p));
    const u32 T = rd32(ram, kFrameCount);
    auto A8 = [&](u32 o) { return rd8(ram, a + o); };
    auto B8 = [&](u32 o) { return rd8(ram, b + o); };
    auto A16 = [&](u32 o) { return h16(ram, a + o); };
    auto B16 = [&](u32 o) { return h16(ram, b + o); };
    const s16 bf = B16(0x94);

    // The hit-direction classes.
    if (id >= 0x02 && id <= 0x17) {
        const u32 dist = rd32(ram, a + 0x1C4 + 4 * rd16(ram, b + 0x3E));
        const s32 c = hit_class(ram, a, b, hooks);
        bool in;
        switch (id) {
        case 0x14: in = c == 2 || c == 6; break;
        case 0x15: in = c == 3 || c == 7; break;
        case 0x16: in = c == 4 || c == 8; break;
        case 0x17: in = c == 5 || c == 9; break;
        default: in = c == id; break;
        }
        return in && le(dist, fp);
    }
    // The seven counters of 0x8A..0xB0.
    static constexpr u32 kCounters[7] = {0x2D6, 0x2D8, 0x2DA, 0x2DC, 0x2DE, 0x16A, 0x2E0};
    if (id >= 0x8A && id <= 0x9E) {
        const u16 v = rd16(ram, a + kCounters[(id - 0x8A) % 7]);
        const u32 op = (id - 0x8A) / 7;
        return op == 0 ? v >= p : op == 1 ? v <= p : v == p;
    }
    if (id >= 0x9F && id <= 0xB0) {
        const u16 v = rd16(ram, b + kCounters[(id - 0x9F) % 6]);
        const u32 op = (id - 0x9F) / 6;
        return op == 0 ? v >= p : op == 1 ? v <= p : v == p;
    }
    // The bone heights.
    if (id >= 0xD7 && id <= 0xDE) {
        static constexpr u32 kBone[6] = {0, 0xC, 8, 0x14, 0x10, 3};
        const u32 k = (id >= 0xD8 && id <= 0xDD) ? kBone[id - 0xD8] : p;
        const BonePoint bp = bone_point(ram, a, k);
        if (bp.kind < 0)
            return 0;
        const u32 y = rd32(ram, bp.point + 4);
        if (id == 0xDE)
            return le(ee::sub(hooks.stage_query(ram, bp.point, 5), kHundred), y);
        if (id == 0xD7 && bp.kind == 2) {
            const u32 fl = stage_floor_height(ram, bp.point);
            const u32 top = ee::add(ee::sub(ee::sub(y, rd32(ram, a + 0x2EC)), kSix), rd32(ram, a + 0x2F0));
            return le(top, ee::add(fl, k800));
        }
        const u32 g = height_correction(ram, a);
        u32 fl = stage_floor_height(ram, bp.point);
        const u32 top = ee::add(y, g);
        if (id == 0xD7)
            return le(top, fl);
        if (bp.kind == 2)
            fl = ee::add(fl, k800);
        return le(ee::sub(top, fl), fp) && lt(rd32(ram, a + 0x644), 0);
    }

    switch (id) {
    case 0x00: case 0x5D: case 0x76: case 0xD2: return 1;
    case 0x01: return A8(0x258) != 0;
    case 0x18: case 0x1A: return le(rd32(ram, a + 0x20C), fp);
    case 0x19: case 0x1C: return le(fp, rd32(ram, a + 0x20C));
    case 0x1B: return le(rd32(ram, a + 0x210), fp);
    case 0x1D: return le(fp, rd32(ram, a + 0x210));
    case 0x1E: return A8(0x258) != 0 && (rd16(ram, a + 0x154) & rd16(ram, b + 0x156)) == 0;
    case 0x1F: return B8(0x256);
    case 0x20: return A8(0x259);
    case 0x21: return (rd16(ram, b + 0x324) & 0x3C00) != 0x1800;
    case 0x22: return B16(0x152) != 0;
    case 0x25: return B16(0x152) == 0;
    case 0x23: return B16(0x152) != 0 && (rd32(ram, b + 0xC8) & 7) == 2;
    case 0x24: return B16(0x152) != 0 && (rd32(ram, b + 0xC8) & 7) == 1;
    case 0x26: return (rd32(ram, b + 0xC8) & 0x407) == 2;
    case 0x27: return (rd32(ram, b + 0xC8) & 0x407) == 1;
    case 0x28: return rd16(ram, b + 0x154) == 0x412;
    case 0x29: return rd16(ram, b + 0x154) == 0x217;
    case 0x2A: return rd16(ram, b + 0x154) == 0x10F;
    case 0x2B: return flags_match(rd16(ram, b + 0x154), 3);
    case 0x2C: return bone_group_match(ram, brec(ram, b) + 0x2C, p);
    case 0x2D: return A16(0x82) >= 0x4001;
    case 0x2E: return A16(0x82) < 0x4001;
    case 0x2F: return A16(0x80) < 0;
    case 0x30: return A16(0x80) >= 0;
    case 0x31: return A16(0x82) >= s32(p); // against the zero-extended param
    case 0x32: return A16(0x82) < s32(p);
    case 0x33: return A16(0x80) >= 0x3FFF;
    case 0x34: return A16(0x80) < 0 && rd16(ram, a + 0x80) <= 0xBFFF;
    case 0x35: return A16(0x80) >= 0x4E38;
    case 0x36: return A16(0x80) < 0 && rd16(ram, a + 0x80) <= 0xB1C6;
    case 0x37: return A16(0x88) == 0;
    case 0x38: return A16(0x88) == 1;
    case 0x39: return A16(0x88) == 3;
    case 0x3A: return A16(0x88) == 2;
    case 0x3B: return B16(0x88) == 0;
    case 0x3C: return B16(0x88) == 1;
    case 0x3D: return B16(0x88) == 3;
    case 0x3E: return B16(0x88) == 2;
    case 0x40:
        return rd16(ram, b + 0x154) == 0x412 && bf <= s32(rd8(ram, brec(ram, b) + 0x31)) &&
               lt(rd32(ram, a + 0x20C), k1792);
    case 0x41: return s16(rd8(ram, brec(ram, b) + 0x30) - bf) < sp;
    case 0x42: return s16(rd8(ram, brec(ram, b) + 0x30) - bf) >= sp;
    case 0x43: return s16(rd8(ram, brec(ram, b) + 0x30) - bf) == sp;
    case 0x44: return s16(rd8(ram, brec(ram, b) + 0x31) - bf) < sp;
    case 0x45: return s16(rd8(ram, brec(ram, b) + 0x31) - bf) >= sp;
    case 0x46: return s16(rd8(ram, brec(ram, b) + 0x31) - bf) == sp;
    case 0x47:
        return bf <= s32(rd8(ram, brec(ram, b) + 0x31)) + sp || rd8(ram, brec(ram, b) + 0x30) == 0;
    case 0x48: return bf >= sp;
    case 0x49: return bf < sp;
    case 0x4A: return bf == sp;
    case 0x4B: return A16(0x9C) >= sp;
    case 0x4C: return A16(0x9C) < sp;
    case 0x4D: return A16(0x9C) == sp;
    case 0x4E: return A16(0xA2) >= sp;
    case 0x4F: return A16(0xA2) < sp;
    case 0x50: return A16(0xA2) == sp;
    case 0x51: return rd32(ram, a + 0x2C2) == 0 ? 1 : 0;
    case 0x52: return rd32(ram, a + 0x2C2) != 0;
    case 0x53:
    case 0x54: {
        const bool moving = ee::compare(rd32(ram, a + 0x6B0), 0) != 0 ||
                            ee::compare(rd32(ram, a + 0x6B4), 0) != 0 ||
                            ee::compare(rd32(ram, a + 0x6B8), 0) != 0;
        if (id == 0x53)
            return moving;
        return moving && B8(0x261) == 0 && (rd32(ram, b + 0xC8) & 4) == 0;
    }
    case 0x55: return rd32(ram, b + 0xC8) & 4;
    case 0x56: return (rd32(ram, b + 0xC8) & 4) == 0;
    case 0x57:
        return (rd32(ram, b + 0xC8) & 4) != 0 && rd8(ram, brec(ram, b) + 0x1D) == 0 &&
               le(rd32(ram, a + 0x20C), fp);
    case 0x58: return (rd32(ram, b + 0xC8) & 4) != 0 && A16(0x82) >= 0x4000;
    case 0x59: return B8(0x25A) != 0 && B8(0x261) == 0;
    case 0x5A: case 0x5B: case 0x5C: {
        const u32 v = A8(0x268 + (id - 0x5A));
        wr8(ram, a + 0x179, 1);
        return v;
    }
    case 0x5E: return rd32(ram, a + 0x6BC) == 0;
    case 0x5F: return s32(rd32(ram, b + 0x6BC)) < s32(rd32(ram, b + 0x6C0)) / 2;
    case 0x60: return A8(0x19E) == 0;
    case 0x61: return A8(0x19E) != 0;
    case 0x62: return A8(0x19E) == 0 && A16(0x82) >= 0x4001;
    case 0x63: return A8(0x19E) != 0 && A16(0x82) >= 0x4001;
    case 0x64: return A8(0x19E) == 0 && A16(0x82) < 0x4001;
    case 0x65: return A8(0x19E) != 0 && A16(0x82) < 0x4001;
    case 0x66: return A16(0x2C8) != 0;
    case 0x67: return A16(0x2C8) == 0;
    case 0x68: {
        u32 f;
        if (p < 2) {
            f = rd32(ram, kFighters + 4 * p);
        } else {
            const u32 n = fighter_count(ram);
            const u32 first = fighter_at(ram, 0);
            if (p >= n + 2)
                return 0;
            f = first + n * 0xF20 - 0x1E40;
        }
        return (rd32(ram, rd32(ram, f + 0xC0) + 0x28) & 0x20) != 0 && h16(ram, f + 0x9C) == 1;
    }
    case 0x69: return rd16(ram, brec(ram, b) + 0x14) == p;
    case 0x6A: return move_group_has(ram, a, rd16(ram, brec(ram, b) + 0x14), p);
    case 0x6B: return rd32(ram, 0x3560CC) == 1;
    case 0x6C: return rd32(ram, 0x3560CC) != 1;
    case 0x6D: {
        if (rd32(ram, 0x3560CC) == 0)
            return 1;
        const u32 e = rd32(ram, 0x3560D0);
        if (e == 0)
            return 0;
        const s32 f = A16(0x94);
        return f >= s32(rd8(ram, e + 0x10)) - s32(p) && f <= s32(rd8(ram, e + 0x11)) &&
               A16(0x14A) > 0;
    }
    case 0x6F: {
        u32 r = 0;
        for (u32 i = 0; i < 6; i++) {
            const s32 v = s8(rd8(ram, a + 0x280 + i));
            if (p == 0x10 ? v != 0 : (u32(v) & p) != 0)
                r = 1;
        }
        return r;
    }
    case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: {
        const s32 v = s8(rd8(ram, a + 0x280 + (id - 0x70)));
        return p == 0x10 ? v != 0 : (u32(v) & p) != 0;
    }
    case 0x77: {
        const s32 c = A16(0x40);
        if (p == 7)
            return c == 7 || c == 0x12;
        if (p == 0x13)
            return c == 8 || c == 0x13;
        return c == s32(p);
    }
    case 0x78: return A16(0x40) != s32(p);
    case 0x79: return B16(0x40) == s32(p);
    case 0x7A: return B16(0x40) != s32(p);
    case 0x7B: return A16(0x42) == s32(p);
    case 0x7C: return A16(0x42) != s32(p);
    case 0x7D: return B16(0x42) == s32(p);
    case 0x7E: return B16(0x42) != s32(p);
    case 0x7F:
        if (p != 0)
            return A8(0x19D) == p;
        if (A8(0x19D) == 0)
            return 1;
        if (rd32(ram, kGameMode) != 7)
            return 0;
        if (rd32(ram, 0x2AF1F8) == 2)
            return 1;
        return rd32(ram, 0x2AF1F8) == 0 && rd32(ram, 0x2AF248) == 10;
    case 0x80: return B8(0x19D) == p;
    case 0x81: return s32(h16(ram, 0x30E100 + u32(s32(A16(0x48)) * 0x1C) + 2)) == s32(p);
    case 0x82: return rd32(ram, a + 0x50) == p;
    case 0x83: return rd32(ram, 0x1CC9CB8);
    case 0x84: {
        u32 v = 0xFFFFFFFF;
        for (u32 n = rd32(ram, rd32(ram, kRecorder) + 0x1B0); n != 0; n = rd32(ram, n + 0xC))
            if (rd32(ram, n + 4) == a) {
                v = rd16(ram, rd32(ram, n) + 0x12);
                break;
            }
        return v == p;
    }
    case 0x85: return rd16(ram, 0x2AE60E) == p;
    case 0x86: {
        const u32 q = rd32(ram, 0x2AF5B0);
        return q != 0 && rd16(ram, q + 0x32) == 9;
    }
    case 0x87: return s32(T) >= s32(p + rd16(ram, a + 0x2E2) % 90);
    case 0x88: return demo_active(ram) ? rd32(ram, rd32(ram, kRecorder) + 0x1DB4) : 0;
    case 0x89: return demo_active(ram) ? rd32(ram, rd32(ram, kRecorder) + 0x1DB0) : 0;
    case 0xB1: return s32(rd32(ram, a + 0xCC)) >= sp;
    case 0xB2: return s32(rd32(ram, a + 0xCC)) <= sp;
    case 0xB3: return s32(rd32(ram, a + 0xCC)) == sp;
    case 0xB4: return B8(0x261) == 0 && face_to_face(ram, a, b);
    case 0xEB: case 0xF9: return A8(0x254) != 0 && face_to_face(ram, a, b);
    case 0xF2: case 0x100: return A8(0x254) != 0 && faces_back(ram, a, b);
    case 0xF0: case 0xFE: return rd16(ram, brec(ram, b) + 0x14) == p && face_to_face(ram, a, b);
    case 0xF7: case 0x105: return rd16(ram, brec(ram, b) + 0x14) == p && faces_back(ram, a, b);
    case 0xB9: return B8(0x261) == 0 && face_to_face(ram, a, b) && rd16(ram, brec(ram, b) + 0x14) == p;
    case 0xB5: case 0xB6: case 0xB7: case 0xB8:
        return B8(0x261) == 0 && face_to_face(ram, a, b) &&
               flags_match(rd16(ram, b + 0x154), id - 0xB5) &&
               bone_group_match(ram, brec(ram, b) + 0x2C, p);
    case 0xEC: case 0xED: case 0xEE: case 0xEF:
    case 0xFA: case 0xFB: case 0xFC: case 0xFD:
        return B8(0x189) == 0 && face_to_face(ram, a, b) &&
               flags_match(rd16(ram, b + 0x154), (id - 0xEC) % 0xE) &&
               bone_group_match(ram, brec(ram, b) + 0x2C, p);
    case 0xF3: case 0xF4: case 0xF5: case 0xF6:
    case 0x101: case 0x102: case 0x103: case 0x104:
        return B8(0x189) == 0 && faces_back(ram, a, b) &&
               flags_match(rd16(ram, b + 0x154), (id - 0xF3) % 0xE) &&
               bone_group_match(ram, brec(ram, b) + 0x2C, p);
    case 0xBA:
        return B8(0x261) == 0 && face_to_face(ram, a, b) &&
               move_group_has(ram, a, rd16(ram, brec(ram, b) + 0x14), p);
    case 0xF1: case 0xFF:
        return face_to_face(ram, a, b) && move_group_has(ram, a, rd16(ram, brec(ram, b) + 0x14), p);
    case 0xF8: case 0x106:
        return faces_back(ram, a, b) && move_group_has(ram, a, rd16(ram, brec(ram, b) + 0x14), p);
    case 0xBB: {
        const s32 r = s32(sdk::rand_lcg(ram));
        return p == 0 ? r == 0 : r % s32(p) == 0;
    }
    case 0xBC: return ((T + rd16(ram, a + 0x2E2)) & 1) == (p & 1u);
    case 0xBE: return (((T + rd16(ram, a + 0x2E2)) ^ p) & 3) == 0;
    case 0xC2: return (((T + rd16(ram, a + 0x2E2)) ^ p) & 7) == 0;
    case 0xBD: case 0xBF: case 0xC0: case 0xC1: {
        const u32 n = id == 0xBD ? 3 : id == 0xBF ? 5 : id == 0xC0 ? 6 : 7;
        return (T + rd16(ram, a + 0x2E2)) % n == u32(p) % n;
    }
    case 0xC3: return rd32(ram, 0x357830) == 10;
    case 0xC5: return rd32(ram, 0x357830) == p;
    case 0xC4: return rd32(ram, 0x357D38) == p;
    case 0xC6: {
        const s16 x = A16(0x8E), y = B16(0x8E);
        const u32 v = y < x ? 0 : x < y ? 1 : 2;
        return v == p;
    }
    case 0xC7: {
        const u32 v = (A16(0x90) == -1 && B16(0x90) == -1) ? 2 : A16(0x90) > 0 ? 0 : 1;
        return v == p;
    }
    case 0xC8: {
        static constexpr u32 kBits[6] = {1, 2, 0x20, 4, 8, 0x10};
        return p < 6 ? rd32(ram, 0x357838) & kBits[p] : 0;
    }
    case 0xC9: return rd32(ram, 0x356078) == p;
    case 0xCA: {
        if (rd32(ram, 0x357D78) <= rd32(ram, 0x356078))
            return 1;
        const u32 lim = rd32(ram, 0x357D74);
        return rd16(ram, rd32(ram, kFighters) + 0x8E) >= lim ||
               rd16(ram, rd32(ram, kFighters + 4) + 0x8E) >= lim;
    }
    case 0xCB: return rd32(ram, 0x357D44) == p;
    case 0xCC: return rd32(ram, kGameMode) == 2;
    case 0xCD: return rd32(ram, 0x2A8C28) == p;
    case 0xCE: return rd32(ram, 0x357D5C) == p;
    case 0xCF: return rd32(ram, 0x357D5C) != p;
    case 0xD0: return rd32(ram, 0x3577E0) == p;
    case 0xD1: return rd32(ram, 0x3577E0) != p;
    case 0xD3: return p == 1 || p == 2;
    case 0xD4: return rd8(ram, 0x2A8C15);
    case 0xD5: return rd8(ram, 0x2A8C16) == p;
    case 0xD6: return A8(0x19B) == p;
    case 0xE5: {
        const u32 fl = stage_floor_height(ram, a + 0xE00);
        return lt(ee::sub(rd32(ram, a + 0xE04), fl), fp);
    }
    case 0xE6: {
        const u32 fl = stage_floor_height(ram, a + 0xE00);
        return le(fp, ee::sub(rd32(ram, a + 0xE04), fl));
    }
    case 0xE7: return le(rd32(ram, a + 0xE04), fp);
    case 0xE8: case 0xE9: return B8(0x261) != 0 || (rd32(ram, b + 0xC8) & 0x400) != 0;
    case 0xEA: return rd32(ram, a + 0x6D0) == p;
    default: return 0; // 0x3F, 0x6E, 0xDF..0xE4
    }
}

namespace {
const ConditionHooks kDefault{facing_update, stage_layer_min_height};
} // namespace

const ConditionHooks& condition_default_hooks() { return kDefault; }

bool req_condition_pass(std::span<u8> ram, u32 req, u32 a, u32 b) {
    return req_condition(ram, req, a, b) != 0;
}

} // namespace t4r::fight
