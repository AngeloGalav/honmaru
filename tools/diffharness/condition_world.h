#pragma once

// The synthetic world of the requirement-condition tests (diff_conditions.cpp), shared with the
// transition end-to-end test: two fighters A and B with records, a moveset header, bone nodes, the
// demo object, the replay recorder and the globals the condition ids read. Collision is off. No game
// data.

#include "harness.h"

#include "base/ee_float.h"
#include "fight/conditions.h"

namespace t4r::diff::cond {

inline constexpr u32 kFull = 0x358000, kImage = 0x2000000;
inline constexpr u32 kA = 0x20000, kB = 0x22000;
inline constexpr u32 kReq = 0x10000, kFacingLog = 0x10100;
inline constexpr u32 kRecA = 0x24000, kRecB = 0x24100, kHdr = 0x24200, kGroups = 0x24400;
inline constexpr u32 kSkel = 0x25000, kNodes = 0x25200;        // A+0xF08 -> +0x18C -> nodes (0x90 apart)
inline constexpr u32 kDemoObj = 0x28000, kDemoNodes = 0x28100; // A+0xF0C -> +0x24 -> nodes (0x40 apart)
inline constexpr u32 kEntry = 0x29000, kRecorder = 0x29100, kRecNodes = 0x2B000, kQ = 0x2B100;
inline constexpr u32 kRandBlock = 0x2B200, kFighter2 = 0x2C000;

inline void s_facing(std::span<u8> ram, u32 f, u32 o) {
    const u32 n = rd32(ram, kFacingLog);
    if (n < 8) {
        wr32(ram, kFacingLog + 4 + 8 * n, f);
        wr32(ram, kFacingLog + 8 + 8 * n, o);
    }
    wr32(ram, kFacingLog, n + 1);
    wr16(ram, f + 0x88, u16(rd16(ram, f + 0x88) + 1)); // restored by the caller
    wr16(ram, f + 0x8A, u16(rd16(ram, f + 0x8A) + 1)); // kept
}
inline u32 s_query(ByteSpan ram, u32 point, u32 arg) {
    return ee::add(rd32(ram, point), ee::from_int(s32(arg) + s32(point & 0xF0)));
}
inline const fight::ConditionHooks kCondStubs{s_facing, s_query};

inline std::span<u8> span_of(Ee& e) { return std::span<u8>(e.host_ptr(0, kFull), kFull); }

inline u32 rnd(Rng& r) { return u32(r.range(0, 0xFFFFFFFF)); }
inline u32 fl(Rng& r, float lo, float hi) { return ee::from_host(float(r.uniform(lo, hi))); }
inline u8 b8(Rng& r, double zero = 0.5) { return u8(r.chance(zero) ? 0 : r.range(1, 0xFF)); }

// Angles near the thresholds of §3.
inline u16 angle(Rng& r) {
    static constexpr s32 kEdges[] = {0, 0x2AAA, 0x4000, 0x4001, 0x5556, 0x3FFF, 0x4E38, -0x4001,
                                     -0x4E38, -0x31C6 /* 0xB1C6 */, -0x3FFF};
    if (r.chance(0.6))
        return u16(kEdges[r.range(0, 10)] + s32(r.range(-2, 2)));
    return u16(rnd(r));
}

inline void gen_record(Ee& ee, Rng& r, u32 rec) {
    for (u32 o = 0; o < 0x40; o += 4)
        ee.w32(rec + o, rnd(r));
    ee.w16(rec + 0x14, u16(r.range(0, 7)));
    ee.w8(rec + 0x1D, b8(r));
    ee.w32(rec + 0x28, rnd(r));
    for (u32 i = 0; i < 4; i++)
        ee.w8(rec + 0x2C + i, u8(r.chance(0.7) ? r.range(0, 0x6F) : r.range(0, 0xFF)));
    ee.w8(rec + 0x30, u8(r.chance(0.3) ? 0 : r.range(1, 40)));
    ee.w8(rec + 0x31, u8(r.range(0, 40)));
}

inline void gen_fighter(Ee& ee, Rng& r, u32 f, u32 rec) {
    for (u32 o = 0; o < 0xF10; o += 4)
        ee.w32(f + o, rnd(r));
    ee.w32(f + 0x04, fl(r, -500, 500));
    ee.w16(f + 0x3E, u16(r.range(0, 3)));
    for (u32 i = 0; i < 4; i++) {
        ee.w16(f + 0x1A2 + 2 * i, u16(r.chance(0.6) ? 0 : r.range(-1, 0x14)));
        ee.w32(f + 0x1C4 + 4 * i, fl(r, 0, 3000));
    }
    ee.w32(f + 0x4C, u32(r.chance(0.8) ? r.range(0, 9) : rnd(r)));
    ee.w8(f + 0x19D, u8(r.range(0, 2)));
    ee.w8(f + 0x19E, b8(r));
    ee.w8(f + 0x19B, u8(r.range(0, 3)));
    for (u32 o : {0x254u, 0x256u, 0x258u, 0x259u, 0x25Au, 0x261u, 0x267u, 0x189u, 0x270u})
        ee.w8(f + o, b8(r, 0.6));
    for (u32 o : {0x268u, 0x269u, 0x26Au})
        ee.w8(f + o, b8(r));
    ee.w16(f + 0x80, angle(r));
    ee.w16(f + 0x82, angle(r));
    ee.w16(f + 0x88, u16(r.range(-1, 4)));
    ee.w32(f + 0xC8, rnd(r) & (r.chance(0.5) ? 0x7FF : 0xFFFFFFFF));
    ee.w32(f + 0xC0, rec);
    ee.w16(f + 0x94, u16(r.range(-3, 45)));
    ee.w16(f + 0x9C, u16(r.range(-3, 45)));
    ee.w16(f + 0xA2, u16(r.range(-3, 45)));
    ee.w16(f + 0x152, r.chance(0.4) ? 0 : u16(rnd(r)));
    static constexpr u16 kFlags[] = {0x412, 0x217, 0x10F, 0};
    ee.w16(f + 0x154, r.chance(0.7) ? kFlags[r.range(0, 3)] : u16(rnd(r)));
    ee.w16(f + 0x156, r.chance(0.5) ? 0 : u16(rnd(r)));
    ee.w32(f + 0x20C, fl(r, 0, 3000));
    ee.w32(f + 0x210, fl(r, 0, 3000));
    for (u32 i = 0; i < 4; i++)
        ee.w8(f + 0x2C2 + i, b8(r, 0.8));
    for (u32 i = 0; i < 3; i++)
        ee.w32(f + 0x6B0 + 4 * i, r.chance(0.7) ? (r.chance(0.2) ? 0x80000000u : 0u) : fl(r, -5, 5));
    ee.w32(f + 0x6BC, r.chance(0.2) ? 0u : u32(r.range(-0x100000, 0xA50000)));
    ee.w32(f + 0x6C0, u32(r.range(-0x100000, 0xA50000)));
    ee.w16(f + 0x2C8, r.chance(0.5) ? 0 : u16(rnd(r)));
    for (u32 i = 0; i < 6; i++)
        ee.w8(f + 0x280 + i, b8(r, 0.6));
    static constexpr u16 kIds[] = {0, 1, 3, 7, 8, 0x12, 0x13};
    ee.w16(f + 0x40, kIds[r.range(0, 6)]);
    ee.w16(f + 0x42, u16(r.range(0, 4)));
    ee.w16(f + 0x48, u16(r.range(0, 20)));
    ee.w32(f + 0x50, u32(r.range(0, 4)));
    ee.w32(f + 0x6D0, u32(r.range(0, 4)));
    ee.w32(f + 0xCC, u32(r.range(-0x2000, 0x2000)));
    ee.w16(f + 0x2E2, u16(rnd(r)));
    ee.w16(f + 0x8E, u16(r.range(0, 3)));
    ee.w16(f + 0x90, u16(r.range(-1, 2)));
    ee.w16(f + 0x14A, u16(r.range(-1, 1)));
    for (u32 o : {0x2D6u, 0x2D8u, 0x2DAu, 0x2DCu, 0x2DEu, 0x16Au, 0x2E0u})
        ee.w16(f + o, u16(r.range(0, 6)));
    ee.w32(f + 0xB8, kHdr);
    ee.w32(f + 0xE00, fl(r, -500, 500));
    ee.w32(f + 0xE04, fl(r, -500, 1500));
    ee.w32(f + 0xE08, fl(r, -500, 500));
    ee.w32(f + 0x644, fl(r, -5, 5));
    for (u32 o : {0x2ECu, 0x2F0u, 0x2FCu, 0x300u, 0x304u, 0x308u})
        ee.w32(f + o, fl(r, -50, 50));
    ee.w32(f + 0xF08, kSkel);
    ee.w32(f + 0xF0C, kDemoObj);
}

inline void gen_world(Ee& ee, Rng& r) {
    gen_record(ee, r, kRecA);
    gen_record(ee, r, kRecB);
    gen_fighter(ee, r, kA, kRecA);
    gen_fighter(ee, r, kB, kRecB);
    gen_fighter(ee, r, kFighter2, kRecA);
    // The move-group list: a few small ids, 0-terminated.
    ee.w32(kHdr + 0x13C, kGroups);
    const u32 n = u32(r.range(0, 6));
    for (u32 i = 0; i < n; i++)
        ee.w16(kGroups + 2 * i, u16(r.range(1, 7)));
    ee.w16(kGroups + 2 * n, 0);
    // Bone nodes.
    ee.w32(kSkel + 0x18C, kNodes);
    for (u32 o = 0; o < 0x22 * 0x90; o += 4)
        ee.w32(kNodes + o, fl(r, -400, 400));
    ee.w32(kDemoObj + 0x24, kDemoNodes);
    for (u32 o = 0; o < 0x14 * 0x40; o += 4)
        ee.w32(kDemoNodes + o, fl(r, -400, 400));
    // Globals.
    const bool demo = r.chance(0.4);
    ee.w32(0x2A8BF8, demo ? 9u : r.chance(0.3) ? 7u : u32(r.range(0, 10)));
    ee.w32(0x357D38, demo ? 4u : u32(r.range(0, 8)));
    ee.w32(0x35601C, rnd(r) & (r.chance(0.5) ? 0xFFF : 0xFFFFFFFF));
    ee.w32(0x3560CC, r.chance(0.6) ? 1u : u32(r.range(0, 3)));
    ee.w32(0x3560D0, r.chance(0.2) ? 0u : kEntry);
    ee.w8(kEntry + 0x10, u8(r.range(0, 40)));
    ee.w8(kEntry + 0x11, u8(r.range(0, 40)));
    ee.w32(0x1CC9CB8, r.chance(0.5) ? 0u : rnd(r));
    ee.w32(0x357468, kRecorder);
    ee.w32(kRecorder + 0x1B0, r.chance(0.2) ? 0u : kRecNodes);
    for (u32 i = 0; i < 3; i++) {
        const u32 nd = kRecNodes + 0x10 * i;
        ee.w32(nd, kQ + 0x20 * i);
        ee.w32(nd + 4, r.chance(0.4) ? kA : kB);
        ee.w32(nd + 0xC, i == 2 ? 0u : nd + 0x10);
        ee.w16(kQ + 0x20 * i + 0x12, u16(r.range(0, 4)));
    }
    ee.w32(kRecorder + 0x1DB0, r.chance(0.5) ? 0u : rnd(r));
    ee.w32(kRecorder + 0x1DB4, r.chance(0.5) ? 0u : rnd(r));
    ee.w16(0x2AE60E, u16(r.range(0, 4)));
    ee.w32(0x2AF5B0, r.chance(0.3) ? 0u : kQ);
    ee.w16(kQ + 0x32, u16(r.chance(0.5) ? 9 : r.range(0, 12)));
    ee.w32(0x357830, u32(r.chance(0.3) ? 10 : r.range(0, 12)));
    ee.w32(0x357838, rnd(r) & 0x3F);
    ee.w32(0x356078, u32(r.range(0, 5)));
    ee.w32(0x357D78, u32(r.range(0, 5)));
    ee.w32(0x357D74, u32(r.range(0, 4)));
    ee.w32(0x357D44, u32(r.range(0, 4)));
    ee.w32(0x2A8C28, u32(r.range(0, 4)));
    ee.w32(0x357D5C, u32(r.range(0, 4)));
    ee.w32(0x3577E0, u32(r.range(0, 4)));
    ee.w8(0x2A8C15, b8(r));
    ee.w8(0x2A8C16, u8(r.range(0, 4)));
    ee.w32(0x2AF1F8, u32(r.range(0, 3)));
    ee.w32(0x2AF248, u32(r.chance(0.5) ? 10 : r.range(0, 12)));
    ee.w32(0x3560E0, u32(r.range(2, 3)));
    ee.w32(0x2A9420, kA);
    ee.w32(0x2A9424, kB);
    for (u32 i = 2; i < 6; i++)
        ee.w32(0x2A9420 + 4 * i, kFighter2 - 0xF20 * 2 + 0xF20 * i); // the roster stride
    // Id 0x68 with p >= 2 reads the fighter at roster index count - 2 (count is 2 or 3).
    ee.w32(kFighter2 + 0xF20 + 0xC0, kRecB);
    ee.w16(kFighter2 + 0xF20 + 0x9C, u16(r.range(0, 2)));
    ee.w32(0x304B94, kRandBlock);
    ee.w32(kRandBlock + 0x58, rnd(r));
    ee.w32(0x356C08, 1); // collision off
    ee.w32(kFacingLog, 0);
}

inline u16 gen_param(Rng& r, u16 id) {
    if (id == 0xD7 || id == 0xDE)
        return u16(r.range(0, r.chance(0.9) ? 0x21 : 0x70));
    if (id == 0x68)
        return u16(r.range(0, 6));
    if (id == 0x2C || (id >= 0xB5 && id <= 0xB8) || (id >= 0xEC && id <= 0x104))
        return u16(r.range(0, 0x16));
    if (id >= 0x02 && id <= 0x17)
        return u16(r.chance(0.6) ? r.range(2000, 0xFFFF) : r.range(0, 3000)); // the distance bound
    if (id == 0x6A || id == 0xBA || id == 0xF1 || id == 0xFF || id == 0xF8 || id == 0x106)
        return u16(r.range(0, 3)); // the move-group start index
    if (r.chance(0.5))
        return u16(r.range(0, 6));
    switch (r.range(0, 3)) {
    case 0: return u16(r.range(0, 0x14));
    case 1: return u16(r.range(0, 0x1000));
    case 2: return u16(r.range(-0x20, 0x20));
    default: return u16(rnd(r));
    }
}


} // namespace t4r::diff::cond
