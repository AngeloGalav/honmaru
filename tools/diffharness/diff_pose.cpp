// Differential tests for the pose evaluator (core/fight/pose.cpp): the per-frame blend-pose walk
// (fn_001B2438) and the pose slot registration (fn_001AAA60) with their gates fn_001B7308 /
// fn_001B7390 / fn_001B23B0 / fn_0019BE58 / fn_001AC2D8 / fn_001AC448 / fn_001E2F80.
// Synthetic animation records, pose lists and globals in emulated RAM. Facts only.

#include "harness.h"

#include <vector>

#include "fight/pose.h"

namespace t4r::diff {

namespace {
constexpr u32 kSpan = 0x358000; // reaches the mode globals and the character table
} // namespace

DIFF_TEST(blend_check, "fn_001B23B0 vs t4r::fight::blend_check") {
    ctx.iterations = std::min(ctx.iterations, 4000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 rec = 0x20000, t13c = 0x22000, t15c = 0x23000;
        ee.w32(rec + 0x13c, t13c);
        ee.w32(rec + 0x15c, t15c);
        // tbl13c: a u16 list of ids with a terminator; the id often appears.
        const u32 id = u32(ctx.rng.range(1, 8));
        for (u32 o = 0; o < 0x100; o += 2) {
            u32 v = ctx.rng.chance(0.6) ? u32(ctx.rng.range(1, 8)) : 0u;
            if (ctx.rng.chance(0.25))
                v = id;  // ensure the found case fires, also behind the start index
            ee.w16(t13c + o, u16(v));
        }
        const u32 delta = u32(ctx.rng.range(0, 8));
        ee.w16(t15c + 4 * delta, u16(ctx.rng.range(0, 20)));  // start index
        ee.w16(t15c + 4 * delta + 2, u16(ctx.rng.range(0, 1)));  // the flag
        std::vector<u8> ram(kSpan);
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = u32(ee.call(0x001B23B0,
                                     {Arg::integer(id), Arg::integer(rec), Arg::integer(delta)})
                                 .v0.lo);
        ctx.sample();
        const u32 ours = fight::blend_check(ByteSpan(ram), id, rec, s32(delta));
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "result"; });
    }
}

DIFF_TEST(pose_slot_apply, "fn_001AAA60 vs t4r::fight::pose_slot_apply") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x11000, pose = 0x12000;
        ee.w32(0x2a8bf8, ctx.rng.chance(0.4) ? 7 : u32(ctx.rng.range(0, 9)));
        ee.w32(0x2af20c, u32(ctx.rng.range(0, 2)));
        ee.w32(0x2ae63c, ctx.rng.chance(0.7) ? 1 : 0);
        for (u32 o = 0; o < 0x100; o += 4)
            ee.w32(0x2ae944 + o,
                    ctx.rng.chance(0.5) ? u32(ctx.rng.range(0, 0x120)) : 0u);
        ee.w16(f + 0x3e, u16(ctx.rng.range(0, 3)));
        const u32 a1 = ctx.rng.chance(0.9) ? pose : 0x12345;
        std::vector<u8> base(kSpan);
        ee.read_bytes(0, base.data(), kSpan);
        ee.call(0x001AAA60, {Arg::integer(f), Arg::integer(a1)});
        std::vector<u8> orig(kSpan);
        ee.read_bytes(0, orig.data(), kSpan);
        std::vector<u8> port = base;
        ctx.sample();
        fight::pose_slot_apply(std::span<u8>(port), f, a1);
        for (u32 i = 0; i < kSpan; i++)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
    }
}

DIFF_TEST(pose_eval, "fn_001B2438 vs t4r::fight::pose_eval") {
    ctx.iterations = std::min(ctx.iterations, 1000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x11000, rec = 0x20000, poses = 0x21000, t13c = 0x22000, t15c = 0x23000,
               t164 = 0x24000, counters = 0x25000, src = 0x26000;
        // Globals: mode 7 some of the time so both fn_1AC448 paths run; the apply-block gates
        // (0x3577C8 == 2, 0x2AF1F8 == 2) and the slot-table gate vary.
        ee.w32(0x2a8bf8, ctx.rng.chance(0.3) ? 7 : u32(ctx.rng.range(0, 9)));
        ee.w32(0x2af1f8, u32(ctx.rng.range(0, 3)));
        ee.w32(0x3577c8, u32(ctx.rng.range(0, 3)));
        ee.w32(0x2af20c, u32(ctx.rng.range(0, 2)));
        ee.w32(0x2ae63c, ctx.rng.chance(0.7) ? 1 : 0);
        for (u32 o = 0; o < 0x100; o += 4)
            ee.w32(0x2ae944 + o, ctx.rng.chance(0.5) ? u32(ctx.rng.range(0, 0x120)) : 0u);
        for (u32 o = 0; o < 0x1C * 0x40; o += 4)
            ee.w32(0x30e100 + o, u32(ctx.rng.range(0, 5)));
        // Fighter: the +0x4c gate is open 90 % of the time.
        ee.w32(f + 0x4c, ctx.rng.chance(0.9) ? 0 : u32(ctx.rng.range(1, 8)));
        ee.w32(f + 0x54, rec);
        ee.w8(f + 0x19d, u8(ctx.rng.range(0, 2)));
        ee.w16(f + 0x3e, u16(ctx.rng.range(0, 3)));
        ee.w16(f + 0x42, ctx.rng.chance(0.6) ? 0xF : u16(ctx.rng.range(0, 0x12)));
        ee.w16(f + 0x48, u16(ctx.rng.range(0, 0x3F)));
        ee.w32(f + 0xd84, u32(ctx.rng.range(0, 16)));
        for (u32 o = 0; o < 32; o += 2)
            ee.w16(f + 0xd88 + o,
                    u16(ctx.rng.chance(0.7) ? ctx.rng.range(1, 60) : 0));
        // Animation record.
        ee.w32(rec + 0x168, ctx.rng.chance(0.9) ? 1 : 0);
        ee.w32(rec + 0x154, poses);
        ee.w32(rec + 0x158, u32(ctx.rng.range(0, 4)));
        ee.w16(rec + 0xda, u16(ctx.rng.range(0, 40)));
        ee.w32(rec + 0x13c, t13c);
        ee.w32(rec + 0x15c, t15c);
        ee.w32(rec + 0x164, t164);
        ee.w32(rec + 0x19c, counters);
        // tbl13c: u16 blend list with holes and terminators; values around u19 and the id,
        // plus 0xFFFF blend markers.
        for (u32 o = 0; o < 0x200; o += 2) {
            u32 v = ctx.rng.chance(0.7) ? u32(ctx.rng.range(1, 60)) : 0u;
            if (ctx.rng.chance(0.08))
                v = 0xFFFF;
            ee.w16(t13c + o, u16(v));
        }
        for (u32 o = 0; o < 0x100; o += 4) {
            ee.w16(t15c + o, u16(ctx.rng.range(0, 40)));
            ee.w16(t15c + o + 2, u16(ctx.rng.range(0, 2)));
        }
        for (u32 o = 0; o < 0x100; o += 4) {
            ee.w16(t164 + o, u16(ctx.rng.range(0, 4)));
            ee.w16(t164 + o + 2, u16(ctx.rng.range(0, 30)));
        }
        for (u32 o = 0; o < 0x40; o += 4)
            ee.w32(counters + o,
                    ctx.rng.chance(0.1) ? 0xFFFFFFFF : u32(ctx.rng.range(0, 10)));
        for (u32 p = 0; p < 4; p++) {
            const u32 e = poses + p * 0x38;
            ee.w16(e + 0x2e, u16(s16(ctx.rng.chance(0.1) ? -1 : ctx.rng.range(0, 20))));
            ee.w16(e + 0x30, u16(s16(ctx.rng.range(0, 4))));
            static const u32 kTypes[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
            ee.w16(e + 0x32, u16(kTypes[ctx.rng.range(0, 10)]));
            ee.w16(e + 0x36, u16(ctx.rng.range(0, 15)));
        }
        const u32 a1 = ctx.rng.chance(0.8) ? src : 0u;
        ee.w16(src + 0x14, u16(ctx.rng.range(0, 60)));

        std::vector<u8> base(kSpan);
        ee.read_bytes(0, base.data(), kSpan);
        ee.call(0x001B2438, {Arg::integer(f), Arg::integer(a1)});
        std::vector<u8> orig(kSpan);
        ee.read_bytes(0, orig.data(), kSpan);
        std::vector<u8> port = base;
        ctx.sample();
        fight::pose_eval(std::span<u8>(port), f, a1);
        for (u32 i = 0; i < kSpan; i++)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
    }
}

DIFF_TEST(pose_slot_timers_clear, "fn_001AA9F0 vs t4r::fight::pose_slot_timers_clear") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 k = 0; k < 0x90; k += 4)
            ee.w32(0x2AE944u + k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x2AF000);
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001AA9F0, {});
        fight::pose_slot_timers_clear(ram);
        ctx.sample();
        for (u32 k = 0; k < 0x90; k += 4)  // +0x80.. catches writes past the table
            ctx.expect_eq(ee.r32(0x2AE944u + k), rd32(ByteSpan(ram), 0x2AE944u + k),
                          [&] { return "word"; });
    }
}

} // namespace t4r::diff
