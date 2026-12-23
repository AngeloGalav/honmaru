// Differential tests for the move-setup step (core/fight/move_setup.cpp) against the original at
// 0x1A25A8. Synthetic fighters, records and reaction blocks — no game data. Facts only
// (docs/specs/move_setup_step.md).
//
// fight_move_setup: the ten callees with their own worlds (camera, opponents, facing, poses,
// keyframes, launch arc, speed, stage) are replaced on both sides by identical stand-ins that log
// their arguments and return values derived from RAM, so every path of the dispatcher is reached.
// The small leaves (clock, exit test, clears, reaction block, frame count, attribute entry,
// position copy, clock blend) run for real on both sides.
//
// fight_move_setup_e2e: every callee runs for real. The worlds are kept cheap: the view probe is
// switched off by its global, collision is off, the modes avoid the keyframe paths of the yaw and
// follow routines (each has its own test), and facing and pose get the worlds of their own tests.

#include "harness.h"

#include <vector>

#include "base/ee_float.h"
#include "fight/move_setup.h"

namespace t4r::diff {

namespace {

constexpr u32 kFull = 0x358000, kLog = 0x10000, kFrame = 0x30000;
constexpr u32 kF = 0x11000, kO = 0x13000;
constexpr u32 kRecs = 0x14000;  // 8 records, 0x40 apart
constexpr u32 kAttr = 0x15000;  // attribute tables and their requirement lists
constexpr u32 kBlk = 0x16000, kSubs = 0x16100, kAnim = 0x17000;
constexpr u32 kFloorVal = 0x10F00, kYawBias = 0x10F04;

// ---- the stand-ins (the same effect on both sides) ----

void log4(std::span<u8> ram, u32 id, u32 a, u32 b, u32 c) {
    const u32 n = rd32(ram, kLog);
    if (n < 64) {
        const u32 e = kLog + 4 + 16 * n;
        wr32(ram, e, id);
        wr32(ram, e + 4, a);
        wr32(ram, e + 8, b);
        wr32(ram, e + 12, c);
    }
    wr32(ram, kLog, n + 1);
}

u32 s_view(std::span<u8> ram, u32 f, u32) {
    log4(ram, 1, f, 0, 0);
    return rd8(ram, f + 0x6F0) & 1;
}
void s_swap(std::span<u8> ram, u32 f) { log4(ram, 2, f, 0, 0); }
void s_facing(std::span<u8> ram, u32 f, u32 o) {
    log4(ram, 3, f, o, 0);
    wr16(ram, f + 0x7C, u16(rd16(ram, f + 0x7C) + 0x111)); // a visible effect, read later
}
void s_pose(std::span<u8> ram, u32 f, u32 r) { log4(ram, 4, f, r, 0); }
u32 s_yaw(std::span<u8> ram, u32 f, u32 src, u32 t, u32) {
    log4(ram, 5, f, src, t);
    return ee::add(ee::mul(t, rd32(ram, kYawBias)), ee::from_int(s32(src & 7)));
}
void s_follow(std::span<u8> ram, u32 f, u32 src, u32 flag, u32 t, u32) {
    log4(ram, 6, f, src ^ (flag << 24), t);
}
void s_snap(std::span<u8> ram, u32 f, u32 o, u32 flag, u32) { log4(ram, 7, f, o, flag); }
void s_launch(std::span<u8> ram, u32 f) {
    log4(ram, 8, f, 0, 0);
    wr16(ram, f + 0x148, 0xFF);
}
void s_speed(std::span<u8> ram, u32 f) {
    log4(ram, 9, f, 0, 0);
    wr16(ram, f + 0x14A, u16(rd16(ram, f + 0x14A) ^ rd8(ram, f + 0x6F1)));
}
u32 s_floor(ByteSpan ram, u32 p) {
    // ByteSpan is read-only: the stand-in cannot log, so the original side does not either.
    return ee::add(rd32(ram, kFloorVal), ee::from_int(s32(p & 0xF)));
}

const fight::MoveSetupHooks kStubs{s_view, s_swap,   s_facing, s_pose,  s_yaw,
                                   s_follow, s_snap, s_launch, s_speed, s_floor};

std::span<u8> span_of(Ee& e) { return std::span<u8>(e.host_ptr(0, kFull), kFull); }

void install_stubs(Ee& ee) {
    ee.hle(0x001B9E50, [](Ee& e) { e.set_v0(s_view(span_of(e), e.g32(4), 0)); }, "view");
    ee.hle(0x001B3D18, [](Ee& e) { s_swap(span_of(e), e.g32(4)); }, "swap");
    ee.hle(0x001A54A0, [](Ee& e) { s_facing(span_of(e), e.g32(4), e.g32(5)); }, "facing");
    ee.hle(0x001B2438, [](Ee& e) { s_pose(span_of(e), e.g32(4), e.g32(5)); }, "pose");
    ee.hle(0x001A0D40,
           [](Ee& e) { e.fpr[0] = s_yaw(span_of(e), e.g32(4), e.g32(5), e.fpr[12], 0); }, "yaw");
    ee.hle(0x001A0DE0,
           [](Ee& e) { s_follow(span_of(e), e.g32(4), e.g32(5), e.g32(6), e.fpr[12], 0); },
           "follow");
    ee.hle(0x001A1188, [](Ee& e) { s_snap(span_of(e), e.g32(4), e.g32(5), e.g32(6), 0); }, "snap");
    ee.hle(0x001B1550, [](Ee& e) { s_launch(span_of(e), e.g32(4)); }, "launch");
    ee.hle(0x001B1048, [](Ee& e) { s_speed(span_of(e), e.g32(4)); }, "speed");
    ee.hle(0x00189D18, [](Ee& e) { e.fpr[0] = s_floor(span_of(e), e.g32(4)); }, "floor");
}

constexpr u32 kStubbed[] = {0x001B9E50, 0x001B3D18, 0x001A54A0, 0x001B2438, 0x001A0D40,
                            0x001A0DE0, 0x001A1188, 0x001B1550, 0x001B1048, 0x00189D18};

// ---- the world ----

u32 rnd(Rng& r) { return u32(r.range(0, 0xFFFFFFFF)); }

void gen_record(Ee& ee, Rng& r, u32 rec, u32 i) {
    for (u32 b = 0; b < 0x40; b += 4)
        ee.w32(rec + b, rnd(r));
    ee.w32(rec + 0x00, r.chance(0.5) ? 0x1234u : rnd(r)); // equal source words now and then
    ee.w8(rec + 0x1C, u8(r.chance(0.05) ? 0 : r.range(1, 40)));
    ee.w8(rec + 0x1F, u8(r.range(0, 40)));
    ee.w8(rec + 0x30, u8(r.chance(0.4) ? 0 : r.range(1, 40)));
    ee.w32(rec + 0x18, r.chance(0.2) ? 0u : kAttr + 0x40 * i);
    ee.w16(rec + 0x12, u16(r.chance(0.5) ? r.range(-0x3000, 0x3000) : r.range(0, 0xFFFF)));
    // The attribute table: up to three entries, the last one unconditional (0x107) or the end.
    const u32 t = kAttr + 0x40 * i, lists = kAttr + 0x800 + 0x20 * i;
    for (u32 k = 0; k < 3; k++) {
        ee.w32(t + 12 * k, lists + 4 * k);
        ee.w16(lists + 4 * k, u16(k == 2 ? (r.chance(0.5) ? 0x107 : 0) : r.range(1, 0x200)));
        ee.w16(t + 12 * k + 4, u16(rnd(r)));
    }
}

// mode: the fighter mode to use (or ~0u for a random one).
void gen_world(Ee& ee, Rng& r, u32 mode) {
    for (u32 who : {kF, kO}) {
        for (u32 b = 0; b < 0x700; b += 4)
            ee.w32(who + b, rnd(r));
        for (u32 b = 0xE00; b < 0xE90; b += 4)
            ee.w32(who + b, ee::from_host(float(r.uniform(-2000, 2000))));
    }
    for (u32 i = 0; i < 8; i++)
        gen_record(ee, r, kRecs + 0x40 * i, i);
    auto rec = [&] { return kRecs + 0x40 * u32(r.range(0, 7)); };
    // The reaction block: sub-record pointers in its first slots, turns elsewhere.
    for (u32 b = 0; b < 0x40; b += 2)
        ee.w16(kBlk + b, u16(rnd(r)));
    for (u32 s = 0; s < 7; s++)
        ee.w32(kBlk + 4 * s, kSubs + 0x10 * s);
    for (u32 b = 0; b < 0x70; b += 4)
        ee.w32(kSubs + b, rnd(r));

    const u32 m = mode != ~0u ? mode : r.chance(0.5) ? (r.chance(0.5) ? 0u : 6u) : u32(r.range(1, 9));
    ee.w32(kF + 0x4C, m);
    ee.w32(kF + 0xC0, rec());
    ee.w32(kF + 0x334, r.chance(0.1) ? 0u : rec());
    ee.w32(kF + 0x338, kBlk);
    ee.w32(kF + 0x54, kAnim);
    ee.w32(kO + 0x334, rec());
    ee.w32(kO + 0xC0, rec());
    ee.w32(kO + 0x338, kBlk);
    auto s16r = [&](s32 lo, s32 hi) { return u16(r.range(lo, hi)); };
    ee.w16(kF + 0x14A, s16r(-1, 1));
    ee.w16(kF + 0x14C, r.chance(0.4) ? 0 : s16r(-3, 3));
    ee.w16(kO + 0x14C, r.chance(0.4) ? 0 : s16r(-3, 3));
    ee.w16(kF + 0x94, s16r(-2, 45));
    ee.w16(kF + 0x322, s16r(-2, 45));
    ee.w16(kF + 0x148, r.chance(0.5) ? 0xFFFF : s16r(0, 3));
    ee.w32(kF + 0xCC, r.chance(0.3) ? 0u : u32(r.range(-0x3000, 0x3000)));
    ee.w32(kF + 0xAC, u32(r.range(-0x8000, 0x30000)));
    ee.w32(kF + 0xB0, u32(r.range(-0x8000, 0x30000)));
    ee.w32(kF + 0xB4, u32(r.range(-0x8000, 0x30000)));
    // The class type, the facing rule and the reaction kind.
    const u16 cls = u16(r.range(0, 15) << 10), fr = u16(r.range(0, 15) << 6),
              kind = u16(r.range(0, 63));
    ee.w16(kF + 0x324, u16(cls | fr | kind));
    ee.w16(kF + 0x326, u16(rnd(r)));
    ee.w16(kF + 0x288, r.chance(0.5) ? 0 : u16(rnd(r)));
    ee.w8(kF + 0x178, u8(r.chance(0.6) ? (r.chance(0.5) ? 1 : 3) : r.range(0, 5)));
    for (u32 b : {0x331u, 0x332u, 0x199u, 0x257u, 0x254u, 0x256u, 0x258u, 0x27Au, 0x176u, 0x1A1u,
                  0x19Du, 0x6F0u})
        ee.w8(kF + b, r.chance(0.6) ? 0 : u8(r.range(1, 3)));
    ee.w8(kF + 0x6F1, u8(r.range(0, 3)));
    for (u32 b : {0x82u, 0x86u})
        ee.w16(kF + b, u16(r.chance(0.5) ? r.range(0x4FA0, 0x4FA8) : r.range(0, 0xFFFF)));
    ee.w16(kO + 0x88, s16r(-1, 4));
    ee.w16(kO + 0x2C8, r.chance(0.5) ? 0 : u16(rnd(r)));
    for (u32 who : {kF, kO})
        for (u32 b : {0x20u, 0x78u})
            ee.wf(who + b, r.uniform(-7, 7));
    // Globals.
    ee.w32(0x35609C, u32(r.range(-3, 0x1800)));
    ee.w32(0x35778C, r.chance(0.5) ? 1u : 0u);
    ee.w32(0x357830, u32(r.range(0, 12)));
    ee.w32(0x2A8BF8, r.chance(0.3) ? 9u : u32(r.range(0, 12)));
    ee.w32(0x357D38, r.chance(0.5) ? 4u : u32(r.range(0, 8)));
    ee.w32(kFloorVal, ee::from_host(float(r.uniform(-300, 300))));
    ee.w32(kYawBias, ee::from_host(float(r.uniform(-1, 1))));
    ee.w32(kLog, 0);
}

bool compare_ram(DiffContext& ctx, const std::vector<u8>& orig, const std::vector<u8>& port) {
    for (u32 b = 0; b < kFull; b++) {
        if (b >= kFrame && b < kFrame + 0x100)
            continue; // the port's scratch frame (the original's is on its own stack)
        if (orig[b] != port[b]) {
            ctx.expect_eq(u64(orig[b]), u64(port[b]), [&] { return "ram byte @" + std::to_string(b); });
            return false;
        }
    }
    return true;
}

} // namespace

DIFF_TEST(fight_move_setup, "fn_001A25A8 vs t4r::fight::move_setup (heavy callees stubbed)") {
    ctx.iterations = std::max(ctx.iterations, 6000);
    install_stubs(ctx.ee);
    std::vector<u8> base(kFull), orig(kFull);
    std::vector<u8> port(0x2000000);
    int picked = 0, kinds[64] = {}, classes[16] = {};
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        gen_world(ee, ctx.rng, ~0u);
        const u16 t324 = ee.r16(kF + 0x324);
        ee.read_bytes(0, base.data(), kFull);
        ee.call(0x001A25A8, {Arg::integer(kF), Arg::integer(kO)});
        ee.read_bytes(0, orig.data(), kFull);
        std::copy(base.begin(), base.end(), port.begin());
        fight::move_setup(port, kF, kO, kFrame, kStubs);
        ctx.sample();
        const bool took = rd32(std::span<const u8>(base), kF + 0x334) != 0 &&
                          rd32(std::span<const u8>(orig), kF + 0x334) == 0;
        if (took) {
            picked++;
            kinds[t324 & 0x3F]++;
            classes[(t324 >> 10) & 15]++;
        }
        if (!compare_ram(ctx, orig, std::vector<u8>(port.begin(), port.begin() + kFull)))
            break;
    }
    for (u32 a : kStubbed)
        ctx.ee.unhle(a);
    int kmin = 1 << 30, cmin = 1 << 30;
    for (int k = 0; k < 64; k++)
        kmin = std::min(kmin, kinds[k]);
    for (int c = 0; c < 16; c++)
        cmin = std::min(cmin, classes[c]);
    ctx.note("pickups " + std::to_string(picked) + ", fewest per kind " + std::to_string(kmin) +
             ", fewest per class " + std::to_string(cmin));
}

DIFF_TEST(fight_move_setup_e2e, "fn_001A25A8 vs t4r::fight::move_setup (all callees real)") {
    ctx.iterations = std::max(ctx.iterations, 3000);
    for (u32 a : kStubbed)
        ctx.ee.unhle(a);
    constexpr u32 kMatrix = 0x1CC9800, kView = 0x2C66A0, kState = 0x1E000, kHeader = 0x18000;
    std::vector<u8> base(kFull), orig(kFull);
    std::vector<u8> port(0x2000000);
    int picked = 0, probed_out = 0, launched = 0;
    const u32 modes[] = {1, 2, 3, 4, 5, 7, 8, 9};
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        gen_world(ee, r, modes[r.range(0, 7)]);
        // View probe: on half the time, with a random view.
        ee.w32(0x3560F0, r.chance(0.5) ? 1u : 0u);
        ee.w32(0x357784, r.chance(0.9) ? 0u : 1u);
        ee.w32(kF + 0xF0C, kState);
        ee.w32(kState, u32(r.range(0, 3)));
        ee.w16(kState + 0x14, u16(r.range(0, 2)));
        ee.wf(kView + 0x1D0, r.uniform(-500, 500));
        for (u32 pl : {0x150u, 0x180u})
            for (u32 k = 0; k < 3; k++)
                ee.wf(kView + pl + 4 * k, r.uniform(-1, 1));
        for (u32 i = 0; i < 16; i++)
            ee.wf(kMatrix + 4 * i, i % 5 == 0 ? r.uniform(0.5f, 1.5f) : r.uniform(-0.5f, 0.5f));
        for (u32 i = 0; i < 3; i++)
            ee.wf(kMatrix + 0x30 + 4 * i, r.uniform(-3000, 3000));
        // Facing: its header, opponent and zone byte (as in its own test); no demo.
        ee.w32(kF + 0xB8, kHeader);
        for (u32 o = 0; o < 0x98 + 8 * 32; o += 2)
            ee.w16(kHeader + o, u16(rnd(r)));
        ee.w8(kF + 0x18C, u8(r.range(0, 31)));
        ee.w32(kF + 0x68, kO);
        ee.w32(0x2A8BF8, u32(r.range(0, 8)));
        // Launch arc and floor: collision off, a valid class index.
        ee.w32(0x356C08, 1);
        ee.w16(kF + 0x158, u16(r.range(0, 5)));
        ee.read_bytes(0, base.data(), kFull);
        ee.call(0x001A25A8, {Arg::integer(kF), Arg::integer(kO)});
        ee.read_bytes(0, orig.data(), kFull);
        std::fill(port.begin(), port.end(), u8(0));
        std::copy(base.begin(), base.end(), port.begin());
        ee.read_bytes(kMatrix, port.data() + kMatrix, 0x40);
        fight::move_setup(port, kF, kO, kFrame);
        ctx.sample();
        const std::span<const u8> b(base), o(orig);
        if (rd32(b, kF + 0x334) != 0 && rd32(o, kF + 0x334) == 0)
            picked++;
        if (rd32(o, kState) & 1)
            probed_out++;
        if (rd16(o, kF + 0x148) == 0xFF && rd16(b, kF + 0x148) != 0xFF)
            launched++;
        if (!compare_ram(ctx, orig, std::vector<u8>(port.begin(), port.begin() + kFull)))
            break;
    }
    ctx.note("pickups " + std::to_string(picked) + ", out of view " + std::to_string(probed_out) +
             ", launches " + std::to_string(launched));
}

DIFF_TEST(move_speed_scale_reset, "fn_001A1530 vs t4r::fight::move_speed_scale_reset") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x35609C, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x001A1530, {});
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::move_speed_scale_reset(ram);
        ctx.sample();
        ctx.expect_eq(ee.r32(0x35609C), rd32(ByteSpan(ram), 0x35609C), [&] { return "word"; });
    }
}

DIFF_TEST(move_speed_scale_set, "fn_001A14F8 vs t4r::fight::move_speed_scale_set") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x35609C, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001A14F8, {Arg::integer(v)});
        const u64 orig_word = ee.r32(0x35609C);  // the original leaves v0 undefined; no caller reads
                                                 // it, so only the stored word is compared
        fight::move_speed_scale_set(ram, v);
        ctx.sample();
        ctx.expect_eq(orig_word, rd32(ByteSpan(ram), 0x35609C), [&] { return "word"; });
    }
}

DIFF_TEST(move_speed_scale_f, "fn_001A1558 vs t4r::fight::move_speed_scale_f") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        // Small magnitudes: cvt.s.w is exact there, and the game only ever stores small values.
        const u32 v = u32(s32(ctx.rng.range(-0x10000, 0x10000))) & 0xFFFFFFFFu;
        ee.w32(0x35609C, v);
        const u64 orig = ee.call(0x001A1558, {}).f0;
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::move_speed_scale_f(ByteSpan(ram)), [&] { return "bits"; });
    }
}

} // namespace t4r::diff
