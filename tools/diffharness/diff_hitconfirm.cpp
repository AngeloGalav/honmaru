// Differential test: the hit consumer (core/fight/hitconfirm.cpp + demo.cpp) against the
// original at 0x1A5A48 and its callees 0x1A4C48/0x1A4C90/0x1B4040/0x215E60/0x25C028/0x25CAA0/
// 0x263D20 — docs/specs/frame_data.md "Hit and hurt boxes". Synthetic fighters, move records,
// demo globals and recorder buffer in emulated RAM. Facts only.

#include "harness.h"

#include <cstdio>
#include <utility>
#include <vector>

#include "fight/demo.h"
#include "fight/hitconfirm.h"

namespace t4r::diff {

namespace {
constexpr u32 kAtt = 0x11000, kDef = 0x12000, kAtt2 = 0x13000;
constexpr u32 kRecA = 0x14000, kRecD = 0x14100, kDemo = 0x15000;
constexpr u32 kSmall = 0x16E00; // covers the recorder buffer (kDemo + 0x1DE6)
constexpr u32 kBig = 0x1CE7F00; // span reaching the authored box table
} // namespace

DIFF_TEST(hit_confirm, "fn_001A5A48 vs t4r::fight::hit_confirm") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        // Demo globals: playback active ~30 %, enable mask random (so the stale-$a1 bit path
        // differs from the slot-0 bit half the time), recorder on, counters small.
        ee.w32(0x2a8bf8, ctx.rng.chance(0.5) ? 9 : u32(ctx.rng.range(0, 3)));
        ee.w32(0x357d38, ctx.rng.chance(0.5) ? 4 : u32(ctx.rng.range(0, 3)));
        ee.w32(0x3579e0, u32(ctx.rng.range(0, 0xffffffff)));
        ee.w32(0x2ddf20, ctx.rng.chance(0.7) ? 0 : u32(ctx.rng.range(1, 5)));
        ee.w32(0x357468, kDemo);
        ee.w32(0x357804, u32(ctx.rng.range(0, 20)));
        ee.w32(0x35780c, u32(ctx.rng.range(0, 60)));
        ee.w32(0x35601c, u32(ctx.rng.range(0, 0xffffffff)));
        ee.w16(kDemo + 0x1de2, u16(ctx.rng.range(0, 25)));
        ee.w32(kDemo + 0x1780, u32(ctx.rng.range(0, 0xffffffff)));
        ee.w16(kDemo + 0x1de0, u16(ctx.rng.range(0, 0xffff)));

        // Attacker: state 0 half the time (the demo-bit path), grab id sometimes.
        const u32 st = u32(ctx.rng.range(0, 3)); // attacker state: 0, 6 (grab) or other
        ee.w32(kAtt + 0x4c, st == 0 ? 0u : st == 1 ? 6u : u32(ctx.rng.range(0, 1)) * 6 + 1);
        ee.w16(kAtt + 0x3c, u16(ctx.rng.range(0, 3)));
        ee.w16(kAtt + 0x154, u16(ctx.rng.chance(0.2) ? 0x10f : ctx.rng.range(0, 0x30)));
        ee.w16(kAtt + 0x152, u16(ctx.rng.range(0, 2)));
        ee.w8(kAtt + 0x170, u8(ctx.rng.chance(0.4) ? 10 : ctx.rng.range(0, 9)));
        ee.w8(kAtt + 0x195, u8(ctx.rng.range(0, 255)));
        ee.w16(kAtt + 0x2e6, u16(ctx.rng.range(0, 0xffff)));
        ee.w8(kAtt + 0x174, u8(ctx.rng.range(0, 1)));
        ee.w8(kAtt + 0x258, u8(ctx.rng.range(0, 1)));
        ee.w8(kAtt + 0x259, u8(ctx.rng.range(0, 1)));
        ee.w16(kAtt + 0x94, u16(ctx.rng.range(0, 300)));
        ee.w32(kAtt + 0xc0, kRecA);
        ee.w8(kRecA + 0x2c, u8(ctx.rng.chance(0.2) ? 0x73 : ctx.rng.range(0, 0x6e)));
        ee.w8(kRecA + 0x31, u8(ctx.rng.chance(0.3) ? s32(ee.r32(kAtt + 0x94)) : ctx.rng.range(0, 255)));
        for (u32 i = 0; i < 3; i++) // the attacker's already-hit list
            ee.w32(kAtt + 0x104 + i * 4, u32(ctx.rng.chance(0.2) ? kDef : 0));

        // Defender: hit slots free ~60 % each, random flags and states.
        ee.w32(kDef + 0x4c, u32(ctx.rng.range(0, 3)) == 0 ? 0 : u32(ctx.rng.range(0, 1)) * 6 + 1);
        ee.w16(kDef + 0x14c, u16(ctx.rng.range(0, 2)));
        ee.w8(kDef + 0x170, u8(ctx.rng.chance(0.4) ? 10 : ctx.rng.range(0, 9)));
        ee.w8(kDef + 0x171, u8(ctx.rng.chance(0.2) ? 0x13 : ctx.rng.range(0, 0x20)));
        ee.w16(kDef + 0x94, u16(ctx.rng.range(-10, 40)));
        ee.w8(kDef + 0x261, u8(ctx.rng.range(0, 2)));
        ee.w8(kDef + 0x17f, u8(ctx.rng.chance(0.3) ? 2 : ctx.rng.range(0, 5)));
        ee.w16(kDef + 0xc8, u16(ctx.rng.range(0, 7)));
        ee.w8(kDef + 0x254, u8(ctx.rng.range(0, 1)));
        ee.w8(kDef + 0x255, u8(ctx.rng.range(0, 1)));
        ee.w8(kDef + 0x173, u8(ctx.rng.range(0, 1)));
        ee.w8(kDef + 0x25d, u8(ctx.rng.range(0, 1)));
        ee.w32(kDef + 0x250, ctx.rng.chance(0.5) ? kAtt : kAtt2);
        ee.w32(kDef + 0xc0, kRecD);
        ee.w8(kRecD + 0x1d, u8(ctx.rng.range(0, 40)));
        ee.w8(kRecD + 0x1e, u8(ctx.rng.range(0, 40)));
        for (u32 o = 0; o < 0x60; o += 4) ee.w32(kDef + 0x544 + o, 0);
        ee.w8(kDef + 0x56c, u8(ctx.rng.chance(0.6) ? 0 : ctx.rng.range(1, 3)));
        ee.w8(kDef + 0x59c, u8(ctx.rng.chance(0.6) ? 0 : ctx.rng.range(1, 3)));
        for (u32 i = 0; i < 3; i++) // the second attacker's list
            ee.w32(kAtt2 + 0x104 + i * 4, u32(ctx.rng.chance(0.2) ? kDef : 0));

        // Boxes and spheres so the hit test sometimes accepts.
        auto coord = [&] { return u32(s32(ctx.rng.range(-3000, 3000))); };
        ee.w8(kAtt + 0x26b, u8(ctx.rng.range(0, 6)));
        for (u32 i = 0; i < 4 * 0x18; i += 4)
            ee.w32(kAtt + 0x33c + i, coord());
        for (u32 j = 0; j < 14; j++) {
            for (u32 k = 0; k < 3; k++)
                ee.w32(kDef + 0x39c + j * 0x14 + 4 * k, coord());
            const s32 r = s32(ctx.rng.range(0, 600));
            ee.w32(kDef + 0x39c + j * 0x14 + 0x0C, u32(r * r));
            ee.w32(kDef + 0x39c + j * 0x14 + 0x10, u32(r));
        }

        std::vector<u8> base(kBig);
        ee.read_bytes(0, base.data(), kBig);
        ctx.ee.call(0x001A5A48, {Arg::integer(kAtt), Arg::integer(kDef)});
        std::vector<u8> orig(kBig);
        ee.read_bytes(0, orig.data(), kBig);
        std::vector<u8> port = base;
        ctx.sample();
        fight::hit_confirm(std::span<u8>(port), kAtt, kDef);

        for (u32 i = 0; i < kSmall; i++)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]), [&] {
                    return "ram @" + std::to_string(i);
                });
                break;
            }
        static const std::pair<u32, u32> kGlobals[] = {
            {0x2a8bf8, 4}, {0x2ddf20, 4}, {0x35601c, 4}, {0x357468, 4}, {0x357804, 12},
            {0x3579e0, 4}, {0x357d38, 4}};
        for (auto [g, len] : kGlobals)
            for (u32 o = 0; o < len; o++)
                if (orig[g + o] != port[g + o]) {
                    ctx.expect_eq(u64(orig[g + o]), u64(port[g + o]), [&] {
                        return "global @" + std::to_string(g + o);
                    });
                    break;
                }
    }
}

DIFF_TEST(demo_recorder, "fn_0025CAA0/fn_001B4040 vs t4r::fight::demo_record/demo_hit_event") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2ddf20, ctx.rng.chance(0.7) ? 0 : u32(ctx.rng.range(1, 5)));
        ee.w32(0x357468, kDemo);
        ee.w32(0x357804, u32(ctx.rng.range(0, 0x30)));
        ee.w32(0x357808, u32(ctx.rng.range(0, 0x30)));
        ee.w32(0x35780c, u32(ctx.rng.range(0, 60)));
        ee.w16(kDemo + 0x1de2, u16(ctx.rng.range(0, 30)));
        ee.w32(kDemo + 0x1780, u32(ctx.rng.range(0, 0xffffffff)));
        ee.w16(kDemo + 0x1de0, u16(ctx.rng.range(0, 0xffff)));
        ee.w16(kDemo + 0x1de6, u16(ctx.rng.range(0, 0xffff)));
        const bool event = ctx.rng.chance(0.5);
        const s32 count = s32(ctx.rng.range(-2, 25));
        const u32 value = u32(ctx.rng.range(0, 0xffff));

        const u32 kMid = 0x357810; // reaches the recorder globals
        std::vector<u8> base(kMid);
        ee.read_bytes(0, base.data(), kMid);
        if (event)
            ctx.ee.call(0x001B4040, {});
        else
            ctx.ee.call(0x0025CAA0, {Arg::integer(count), Arg::integer(value)});
        std::vector<u8> orig(kMid);
        ee.read_bytes(0, orig.data(), kMid);
        std::vector<u8> port = base;
        ctx.sample();
        if (event)
            fight::demo_hit_event(std::span<u8>(port));
        else
            fight::demo_record(std::span<u8>(port), count, u16(value));
        for (u32 i = 0; i < kSmall; i++)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        for (u32 g : {0x2ddf20u, 0x357468u, 0x357804u, 0x357808u, 0x35780cu})
            for (u32 o = 0; o < 4; o++)
                if (orig[g + o] != port[g + o]) {
                    ctx.expect_eq(u64(orig[g + o]), u64(port[g + o]),
                                  [&] { return "global @" + std::to_string(g + o); });
                    break;
                }
    }
}

DIFF_TEST(hit_confirm_demo, "fn_001A5A48 forced hit with the demo playing (recorder call site)") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        // Everything the gates need: playback on, all enable bits set, slot 0 free, a sphere at
        // the origin around the zeroed box segment, so the hit and the recorder branch always run.
        ee.w32(0x2a8bf8, 9);
        ee.w32(0x357d38, 4);
        ee.w32(0x3579e0, 0xffffffff);
        ee.w32(0x2ddf20, ctx.rng.chance(0.7) ? 0 : u32(ctx.rng.range(1, 5)));
        ee.w32(0x357468, kDemo);
        ee.w32(0x357804, u32(ctx.rng.range(0, 20)));
        ee.w32(0x35780c, u32(ctx.rng.range(0, 60)));
        ee.w16(kDemo + 0x1de2, u16(ctx.rng.range(0, 25)));
        ee.w32(kDemo + 0x1780, u32(ctx.rng.range(0, 0xffffffff)));
        ee.w32(kAtt + 0x4c, 0);
        ee.w16(kAtt + 0x3c, u16(ctx.rng.range(0, 3)));
        ee.w16(kAtt + 0x154, u16(ctx.rng.range(0, 0x30)));
        ee.w16(kAtt + 0x152, u16(ctx.rng.range(0, 2)));
        ee.w8(kAtt + 0x170, 10);
        ee.w8(kAtt + 0x195, u8(ctx.rng.range(0, 255)));
        ee.w16(kAtt + 0x2e6, u16(ctx.rng.range(0, 0xffff)));
        ee.w32(kAtt + 0xc0, kRecA);
        ee.w8(kRecA + 0x2c, u8(ctx.rng.range(0, 0x6e))); // never 's'
        for (u32 i = 0; i < 3; i++)
            ee.w32(kAtt + 0x104 + i * 4, u32(ctx.rng.chance(0.2) ? kDef : 0));
        ee.w32(kDef + 0x4c, 1);
        ee.w16(kDef + 0x14c, 0);
        ee.w8(kDef + 0x170, u8(ctx.rng.range(0, 12)));
        ee.w16(kDef + 0xc8, 7);
        ee.w8(kDef + 0x25d, u8(ctx.rng.range(0, 1)));
        ee.w32(kDef + 0x250, ctx.rng.chance(0.5) ? kAtt : kAtt2);
        ee.w32(kDef + 0xc0, kRecD);
        for (u32 o = 0; o < 0x60; o += 4) ee.w32(kDef + 0x544 + o, 0);
        ee.w8(kDef + 0x56c, 0);
        ee.w8(kDef + 0x59c, u8(ctx.rng.range(0, 1)));
        for (u32 i = 0; i < 3; i++)
            ee.w32(kAtt2 + 0x104 + i * 4, u32(ctx.rng.chance(0.2) ? kDef : 0));
        ee.w8(kAtt + 0x26b, u8(ctx.rng.range(1, 4)));
        for (u32 i = 0; i < 4 * 0x18; i += 4) ee.w32(kAtt + 0x33c + i, 0); // zeroed boxes
        for (u32 j = 0; j < 14; j++) {
            for (u32 k = 0; k < 3; k++) ee.w32(kDef + 0x39c + j * 0x14 + 4 * k, 0);
            ee.w32(kDef + 0x39c + j * 0x14 + 0x0C, 250000); // r = 500
            ee.w32(kDef + 0x39c + j * 0x14 + 0x10, 500);
        }

        std::vector<u8> base(kBig);
        ee.read_bytes(0, base.data(), kBig);
        ctx.ee.call(0x001A5A48, {Arg::integer(kAtt), Arg::integer(kDef)});
        std::vector<u8> orig(kBig);
        ee.read_bytes(0, orig.data(), kBig);
        std::vector<u8> port = base;
        ctx.sample();
        fight::hit_confirm(std::span<u8>(port), kAtt, kDef);
        for (u32 i = 0; i < kSmall; i++)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        for (u32 g : {0x2ddf20u, 0x357468u, 0x357804u, 0x357808u, 0x35780cu})
            for (u32 o = 0; o < 4; o++)
                if (orig[g + o] != port[g + o]) {
                    ctx.expect_eq(u64(orig[g + o]), u64(port[g + o]),
                                  [&] { return "global @" + std::to_string(g + o); });
                    break;
                }
    }
}

DIFF_TEST(fighter_reset_hit_slots, "fn_001A59E0 vs t4r::fight::fighter_reset_hit_slots") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x330000;  // outside .text
        for (const u32 off : {0x254u, 0x255u, 0x258u, 0x259u})
            ee.w8(f + off, u8(ctx.rng.range(0, 255)));
        for (u32 i = 0; i < 2; i++)
            for (u32 k = 0; k < 0x30; k++)
                ee.w8(f + 0x544 + 0x30 * i + k, u8(ctx.rng.range(0, 255)));
        std::vector<u8> ram(0x359000);  // snapshot before: the original writes the slots
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001A59E0, {Arg::ptr(f)});
        fight::fighter_reset_hit_slots(ram, f);
        ctx.sample();
        for (const u32 off : {0x254u, 0x255u, 0x258u, 0x259u})
            ctx.expect_eq(ee.r8(f + off), ram[f + off], [&] { return "flag"; });
        for (u32 i = 0; i < 2; i++) {
            const u32 e = f + 0x544 + 0x30 * i;
            ctx.expect_eq(ee.r32(e), rd32(ByteSpan(ram), e), [&] { return "owner"; });
            for (u32 k = 0x24; k < 0x30; k++)
                ctx.expect_eq(ee.r8(e + k), ram[e + k], [&] { return "byte"; });
        }
    }
}

} // namespace t4r::diff
