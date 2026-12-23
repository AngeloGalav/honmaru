// Differential tests for the reaction-application leaves: the fighter roster accessors
// (core/fight/fighters.cpp), the alt record lookup (moveset_record_alt), the 0x8019 queue
// (reaction_whiff) and the demo throw link (demo_throw_link) against the originals at
// 0x1B9DF8/0x1B9E08, 0x1A0308, 0x1A18C8 and 0x1B2B40/0x25C0F0. Facts only.

#include "harness.h"

#include <vector>

#include "fight/demo.h"
#include "fight/fighters.h"
#include "fight/moveset.h"
#include "fight/reaction.h"

namespace t4r::diff {

namespace {
constexpr u32 kMid = 0x357810; // reaches the demo globals
} // namespace

DIFF_TEST(fighter_list, "fn_001B9DF8/fn_001B9E08 vs t4r::fight::fighter_count/fighter_at") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x3560e0, u32(ctx.rng.range(0, 4)));
        for (u32 i = 0; i < 8; i++)
            ee.w32(0x2a9420 + i * 4, u32(ctx.rng.range(0, 0x100000)) & ~3u);
        const u32 i = u32(ctx.rng.range(0, 5));
        std::vector<u8> ram(kMid);
        ee.read_bytes(0, ram.data(), kMid);
        const u64 count = ee.call(0x001B9DF8, {}).v0.lo;
        const u64 ptr = ee.call(0x001B9E08, {Arg::integer(i)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(count, fight::fighter_count(ByteSpan(ram)), [&] { return "count"; });
        ctx.expect_eq(ptr, fight::fighter_at(ByteSpan(ram), i), [&] { return "at"; });
    }
}

DIFF_TEST(fighter_count_refresh,
          "fn_001BA050 vs t4r::fight::fighter_count_refresh") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 r = ctx.rng.range(0, 3) == 0 ? 0u : 0x340000u;  // outside .text
        ee.w32(0x1B33B10, r);
        ee.w32(0x340048, u32(ctx.rng.range(0, 4)));
        ee.w32(0x3560E0, u32(ctx.rng.range(0, 4)));
        std::vector<u8> ram(0x1B40000);  // the window reaches the roster pointer
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = u32(ee.call(0x001BA050, {}).v0.lo);
        const u32 ours = fight::fighter_count_refresh(ram);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "return"; });
        ctx.expect_eq(ee.r32(0x3560E0), rd32(ByteSpan(ram), 0x3560E0), [&] { return "count"; });
    }
}

DIFF_TEST(moveset_record_alt, "fn_001A0308 vs t4r::fight::moveset_record_alt") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x11000, hdr = 0x14000, arr = 0x18000;
        ee.w32(f + 0x54, hdr);
        ee.w32(hdr + 0x11c, arr);
        for (u32 i = 0; i < 8; i++)
            ee.w32(hdr + 0x14 + 4 * i, u32(ctx.rng.range(0, 0x7f)));
        const u32 id =
            ctx.rng.chance(0.5) ? u32(ctx.rng.range(0, 0x7f)) : u32(ctx.rng.range(0, 7)) | 0x8000u;
        std::vector<u8> ram(kMid);
        ee.read_bytes(0, ram.data(), kMid);
        const u64 orig = ee.call(0x001A0308, {Arg::integer(f), Arg::integer(id)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, fight::moveset_record_alt(ByteSpan(ram), f, id),
                      [&] { return "id=" + std::to_string(id); });
    }
}

DIFF_TEST(reaction_whiff, "fn_001A18C8 vs t4r::fight::reaction_whiff") {
    ctx.iterations = std::min(ctx.iterations, 1000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x11000, hdr = 0x14000, arr = 0x18000;
        // A valid own-character header so the 0x8019 indirection lands inside the record array,
        // and random fighter state for the class call.
        ee.w32(f + 0x54, hdr);
        ee.w32(hdr + 0x11c, arr);
        for (u32 i = 0; i < 8; i++)
            ee.w32(hdr + 0x14 + 4 * i, u32(ctx.rng.range(0, 7)));
        for (u32 o = 0; o < 0x34 * 8; o += 4)
            ee.w32(arr + o, u32(ctx.rng.range(0, 0xffffffff)));
        for (u32 o = 0; o < 0x400; o += 4)
            if (o != 0x54) ee.w32(f + o, u32(ctx.rng.range(0, 0xffffffff)));
        std::vector<u8> base(kMid);
        ee.read_bytes(0, base.data(), kMid);
        ee.call(0x001A18C8, {Arg::integer(f)});
        std::vector<u8> orig(kMid);
        ee.read_bytes(0, orig.data(), kMid);
        std::vector<u8> port = base;
        ctx.sample();
        fight::reaction_whiff(std::span<u8>(port), f);
        for (u32 i = 0; i < kMid; i++)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
    }
}

DIFF_TEST(demo_throw_link, "fn_001B2B40 vs t4r::fight::demo_throw_link") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x11000, other = 0x12000;
        const u32 rec = 0x15000; // recorder struct
        ee.w32(0x357468, rec);
        ee.w32(0x3577fc, u32(ctx.rng.range(0, 0xffffffff)));
        ee.w32(0x357800, u32(ctx.rng.range(0, 0xffffffff)));
        ee.w32(f + 0x4c, u32(ctx.rng.range(0, 2)) * 3);
        ee.w8(f + 0x19d, u8(ctx.rng.range(0, 1)));
        ee.w32(f + 0x68, ctx.rng.chance(0.5) ? rec + 0x7e0 : u32(ctx.rng.range(0, 0x100000)));
        std::vector<u8> base(kMid);
        ee.read_bytes(0, base.data(), kMid);
        ee.call(0x001B2B40, {Arg::integer(f), Arg::integer(other)});
        std::vector<u8> orig(kMid);
        ee.read_bytes(0, orig.data(), kMid);
        std::vector<u8> port = base;
        ctx.sample();
        fight::demo_throw_link(std::span<u8>(port), f, other);
        for (u32 i = 0; i < kMid; i++)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
    }
}

DIFF_TEST(fighter_extra_pos_copy, "fn_001BAE60 vs t4r::fight::fighter_extra_pos_copy") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 base = 0x341000;  // outside .text; 3 slots of 0xF20 fit in the window
        ee.w32(0x2A9420 + 2 * 4, base);
        const u32 n = u32(ctx.rng.range(0, 4));
        ee.w32(0x3560E0, n);
        for (u32 k = 0; k < 3; k++)
            for (const u32 off : {0x0u, 0x4u, 0x8u, 0x14u, 0xE00u, 0xE04u, 0xE08u})
                ee.w32(base + k * 0xF20u + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001BAE60, {});
        fight::fighter_extra_pos_copy(ram);
        ctx.sample();
        for (u32 k = 0; k < 3; k++)
            for (const u32 off : {0x0u, 0x4u, 0x8u, 0x10u, 0x14u, 0x18u, 0xE00u, 0xE04u, 0xE08u, 0xE0Cu})
                ctx.expect_eq(ee.r32(base + k * 0xF20u + off),
                              rd32(ByteSpan(ram), base + k * 0xF20u + off), [&] { return "word"; });
    }
}

DIFF_TEST(fighter_clear_edc_ee0_ee2,
          "fn_001B1188 vs t4r::fight::fighter_clear_edc_ee0_ee2") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000;  // outside .text, 4-aligned
        ee.w16(f + 0x42, u16(ctx.rng.chance(0.4) ? 9 : ctx.rng.range(0, 12)));
        ee.w16(f + 0xEE0, u16(ctx.rng.range(0, 3)));
        ee.w16(f + 0xEE2, u16(ctx.rng.range(0, 0xFFFF)));
        ee.w32(f + 0xEDC, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 a1 = u32(ctx.rng.range(0, 2));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = ee.call(0x001B1188, {Arg::ptr(f), Arg::integer(s64(s32(a1)))}).v0.lo;
        const u32 ours = fight::fighter_clear_edc_ee0_ee2(ram, f, a1);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(u32(orig)))), u64(s64(s32(ours))), [&] { return "v0"; });
        ctx.expect_eq(u64(ee.r32(f + 0xEDC)), u64(rd32(ByteSpan(ram), f + 0xEDC)),
                      [&] { return "edc"; });
        for (const u32 a : {f + 0xEE0u, f + 0xEE2u})
            ctx.expect_eq(u64(ee.r16(a)), u64(rd16(ByteSpan(ram), a)), [&] { return "half"; });
    }
}

DIFF_TEST(fighter_set_670_act, "fn_001B2208 vs t4r::fight::fighter_set_670_act") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000;  // outside .text, 4-aligned
        static constexpr u16 kIds[] = {0x41, 0x3C, 0x3E, 0x20, 0x21};
        ee.w16(f + 0x48, ctx.rng.chance(0.5) ? kIds[u32(ctx.rng.range(0, 4))]
                                             : u16(ctx.rng.range(-32768, 32767)));
        ee.w32(f + 0x670, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 act =
            ctx.rng.chance(0.8) ? u32(ctx.rng.range(0, 0x17)) : u32(ctx.rng.range(0, 0x100));
        std::vector<u8> ram(0x359000);  // covers the jump table at 0x30A6C0 and the fighter
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig =
            ee.call(0x001B2208, {Arg::ptr(f), Arg::integer(s64(s32(act)))}).v0.lo;
        const u32 ours = fight::fighter_set_670_act(ram, f, act);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(u32(orig)))), u64(s64(s32(ours))), [&] { return "v0"; });
        ctx.expect_eq(ee.r32(f + 0x670), rd32(ByteSpan(ram), f + 0x670),
                      [&] { return "word @f+0x670"; });
    }
}

} // namespace t4r::diff
