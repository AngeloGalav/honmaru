// Differential test: the hit-detection pair (core/fight/hittest.cpp) against the originals at
// 0x1C0C38 (box segment vs hurtbox sphere) and 0x1C0FB0 (the hit loop) — docs/specs/frame_data.md
// "Hit and hurt boxes". Synthetic boxes, spheres and slots in emulated RAM; the loop test also
// exercises the authored 's' box table (real .data, read by both sides). Facts only.

#include "harness.h"

#include <vector>

#include "fight/hittest.h"

namespace t4r::diff {

namespace {
constexpr u32 kSeg = 0x11000; // segment (6 ints) and sphere (5 ints) for the leaf test
constexpr u32 kAtt = 0x11000, kDef = 0x12000, kSlot = 0x13000, kList = 0x14000;
constexpr u32 kSmall = 0x15000;
constexpr u32 kTab = 0x1CDF600; // authored box table (0x1CDF6B8)
constexpr u32 kBig = 0x1CE7F00; // span reaching the table
} // namespace

DIFF_TEST(seg_sphere, "fn_001C0C38 vs t4r::fight::seg_sphere") {
    ctx.iterations = std::min(ctx.iterations, 3000);
    auto si = [&] { return u32(ctx.rng.range(0, 0xffffffff)); };
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (int i = 0; i < 3; i++)
            ee.w32(kSeg + 4 * u32(i), si()); // segment A (full-range ints, wrap paths fire)
        for (int i = 0; i < 3; i++)
            ee.w32(kSeg + 0x0C + 4 * u32(i), si()); // segment B
        // Sphere: centre anywhere, radius moderate so the slab and distance paths both fire.
        for (int i = 0; i < 3; i++)
            ee.w32(kSeg + 0x18 + 4 * u32(i), u32(ctx.rng.range(-4000, 4000)));
        const s32 r = s32(ctx.rng.range(0, 600));
        ee.w32(kSeg + 0x24, u32(r * r));
        ee.w32(kSeg + 0x28, u32(r));
        ctx.sample();
        const u32 got = u32(ctx.ee.call(0x001C0C38, {Arg::integer(kSeg), Arg::integer(kSeg + 0x18)})
                                .v0.lo);
        std::vector<u8> ram(kSeg + 0x2C);
        ee.read_bytes(0, ram.data(), u32(ram.size()));
        const bool ours = fight::seg_sphere(std::span<const u8>(ram), kSeg, kSeg + 0x18);
        ctx.expect_eq(got, u64(ours ? 1 : 0), [&] {
            return "seg " + std::to_string(ee.r32(kSeg)) + "," + std::to_string(ee.r32(kSeg + 4)) +
                   "," + std::to_string(ee.r32(kSeg + 8)) + " -> " + std::to_string(ee.r32(kSeg + 0xc)) +
                   "," + std::to_string(ee.r32(kSeg + 0x10)) + "," + std::to_string(ee.r32(kSeg + 0x14)) +
                   " sph " + std::to_string(ee.r32(kSeg + 0x18)) + "," + std::to_string(ee.r32(kSeg + 0x1c)) +
                   "," + std::to_string(ee.r32(kSeg + 0x20)) + " r=" + std::to_string(ee.r32(kSeg + 0x28));
        });
    }
}

DIFF_TEST(hit_test, "fn_001C0FB0 vs t4r::fight::hit_test") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const bool authored = ctx.rng.chance(0.2);
        ee.w32(kAtt + 0xc0, kList);
        ee.w8(kList + 0x2c, u8(authored ? 0x73 : ctx.rng.range(0, 0x6e)));
        ee.w16(kAtt + 0x3c, u16(ctx.rng.range(0, 3))); // table row, kept in range
        ee.w8(kAtt + 0x26b, u8(ctx.rng.range(0, 6)));
        ee.w16(kDef + 0x2ac, u16(ctx.rng.chance(0.1) ? 1 : 0));
        auto coord = [&] { return u32(s32(ctx.rng.range(-3000, 3000))); };
        for (u32 i = 0; i < 4 * 0x18; i += 4) // the attacker's box entries
            ee.w32(kAtt + 0x33c + i, coord());
        for (u32 j = 0; j < 14; j++) { // the defender's spheres
            for (u32 k = 0; k < 3; k++)
                ee.w32(kDef + 0x39c + j * 0x14 + 4 * k, coord());
            const s32 r = s32(ctx.rng.range(0, 600));
            ee.w32(kDef + 0x39c + j * 0x14 + 0x0C, u32(r * r));
            ee.w32(kDef + 0x39c + j * 0x14 + 0x10, u32(r));
        }
        for (u32 o = 0; o < 0x20; o += 4) ee.w32(kSlot + o, 0);

        std::vector<u8> base(kBig);
        ee.read_bytes(0, base.data(), kBig);
        const u32 got =
            u32(ctx.ee.call(0x001C0FB0, {Arg::integer(kAtt), Arg::integer(kDef), Arg::integer(kSlot)})
                    .v0.lo);
        std::vector<u8> orig(kBig);
        ee.read_bytes(0, orig.data(), kBig);
        std::vector<u8> port = base;
        ctx.sample();
        const u32 ours = fight::hit_test(std::span<u8>(port), kAtt, kDef, kSlot);
        ctx.expect_eq(got, u64(ours), [&] { return "return"; });
        for (u32 i = 0; i < kSmall; i++)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
    }
}

DIFF_TEST(hit_test_s16, "fn_001C1128 vs t4r::fight::hit_test_s16") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const bool authored = ctx.rng.chance(0.2);
        ee.w32(kAtt + 0xc0, kList);
        ee.w8(kList + 0x2c, u8(authored ? 0x73 : ctx.rng.range(0, 0x6e)));
        ee.w16(kAtt + 0x3c, u16(ctx.rng.range(0, 3))); // table row, kept in range
        ee.w8(kAtt + 0x26b, u8(ctx.rng.range(0, 6)));
        ee.w16(kDef + 0x2ac, u16(ctx.rng.chance(0.1) ? 1 : 0));
        auto coord = [&] { return u32(s32(ctx.rng.range(-3000, 3000))); };
        for (u32 i = 0; i < 4 * 0x18; i += 4) // the attacker's box entries
            ee.w32(kAtt + 0x33c + i, coord());
        for (u32 j = 0; j < 14; j++) { // the defender's spheres
            for (u32 k = 0; k < 3; k++)
                ee.w32(kDef + 0x39c + j * 0x14 + 4 * k, coord());
            const s32 r = s32(ctx.rng.range(0, 600));
            ee.w32(kDef + 0x39c + j * 0x14 + 0x0C, u32(r * r));
            ee.w32(kDef + 0x39c + j * 0x14 + 0x10, u32(r));
        }
        for (u32 o = 0; o < 0x20; o += 4) ee.w32(kSlot + o, 0);

        std::vector<u8> base(kBig);
        ee.read_bytes(0, base.data(), kBig);
        const u32 got =
            u32(ctx.ee.call(0x001C1128, {Arg::integer(kAtt), Arg::integer(kDef), Arg::integer(kSlot)})
                    .v0.lo);
        std::vector<u8> orig(kBig);
        ee.read_bytes(0, orig.data(), kBig);
        std::vector<u8> port = base;
        ctx.sample();
        const u32 ours = fight::hit_test_s16(std::span<u8>(port), kAtt, kDef, kSlot);
        ctx.expect_eq(got, u64(ours), [&] { return "return"; });
        for (u32 i = 0; i < kSmall; i++)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
    }
}

} // namespace t4r::diff
