// Differential tests for the reaction-application leaves: the fighter roster accessors
// (src/fight/fighters.cpp), the alt record lookup (moveset_record_alt), the 0x8019 queue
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
        const u64 count = ee.call(0x001B9DF8, {}).v0.lo;
        const u64 ptr = ee.call(0x001B9E08, {Arg::integer(i)}).v0.lo;
        std::vector<u8> ram(kMid);
        ee.read_bytes(0, ram.data(), kMid);
        ctx.sample();
        ctx.expect_eq(count, fight::fighter_count(ByteSpan(ram)), [&] { return "count"; });
        ctx.expect_eq(ptr, fight::fighter_at(ByteSpan(ram), i), [&] { return "at"; });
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
        const u64 orig = ee.call(0x001A0308, {Arg::integer(f), Arg::integer(id)}).v0.lo;
        std::vector<u8> ram(kMid);
        ee.read_bytes(0, ram.data(), kMid);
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

} // namespace t4r::diff
