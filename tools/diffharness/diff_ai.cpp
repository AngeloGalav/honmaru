// Differential tests for the CPU AI leaves (src/fight/ai.cpp) against the originals -
// synthetic fighters, AI blocks and queues in emulated RAM, no game data.

#include "harness.h"

#include <vector>

#include "fight/ai.h"

namespace t4r::diff {

namespace {

// Covers the AI globals (0x356000s) and the state block / queue area (0x361000s).
constexpr u32 kRam = 0x367000;
constexpr u32 kSelf = 0x2000;
constexpr u32 kAi = fight::kAiBlockBase; // port 0

void compare_all(DiffContext& ctx, const std::vector<u8>& orig, const std::vector<u8>& port) {
    for (u32 i = 0; i < kRam; i++)
        if (orig[i] != port[i]) {
            ctx.expect_eq(u64(orig[i]), u64(port[i]), [&] { return "ram @" + std::to_string(i); });
            return;
        }
}

} // namespace

DIFF_TEST(fight_ai_round_gate, "fn_001C3E28 vs t4r::fight::ai_round_gate") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x35617C, kSelf);
        ee.w32(kSelf + 0x6D0, ctx.rng.chance(0.5) ? 1 : u32(ctx.rng.range(0, 4) + 2));
        u32 frame = u32(ctx.rng.range(0, 200));
        if (ctx.rng.chance(0.3))
            frame |= 0x80000000; // exercise the unsigned remainder
        ee.w32(0x35601C, frame);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001C3E28, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(u32(fight::ai_round_gate(ByteSpan(port), kSelf))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_self_334_nonzero, "fn_001C46C0 vs t4r::fight::ai_self_334_nonzero") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x35617C, kSelf);
        u32 v = ctx.rng.chance(0.3) ? 0 : u32(ctx.rng.range(0, 0x7FFFFFFF));
        if (v && ctx.rng.chance(0.3))
            v |= 0x80000000; // the sltu gate is unsigned
        ee.w32(kSelf + 0x334, v);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001C46C0, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(fight::ai_self_334_nonzero(ByteSpan(port), kSelf)),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_update_buttons, "fn_001D0C38 vs t4r::fight::ai_update_buttons") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(kAi + 0x64, ctx.rng.chance(0.5) ? u32(ctx.rng.range(0, 3))
                                                : u32(s32(ctx.rng.range(-3, -1))));
        ee.w32(kAi + 0x68, ctx.rng.chance(0.5) ? u32(ctx.rng.range(0, 3))
                                               : u32(s32(ctx.rng.range(-3, -1))));
        ee.w16(kAi + 0x8, u16(ctx.rng.range(0, 0xFFFF)));
        ee.w16(kAi + 0x6, u16(ctx.rng.range(0, 0xFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001D0C38, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(u32(fight::ai_update_buttons(std::span<u8>(port), kAi))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_queue_scan, "fn_001CA168 vs t4r::fight::ai_queue_scan") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        // The callback is the original's 0x1C46C0: fires when self+0x334 is above zero.
        const bool cb_fires = ctx.rng.chance(0.5);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356178, kAi);
        ee.w32(kSelf + 0x334, cb_fires ? u32(ctx.rng.range(1, 0x7FFFFFFF)) : 0);
        const u32 n = u32(ctx.rng.range(0, 6));
        ee.w32(kAi + 0xA4, n);
        ee.w32(kAi + 0xA8, u32(ctx.rng.range(0, 0x1000)));
        for (u32 i = 0; i < 8; i++) {
            ee.w16(fight::kAiQueue + 12 * i, ctx.rng.chance(0.5) ? 0 : u16(ctx.rng.range(1, 2)));
            ee.w32(fight::kAiQueue + 12 * i + 4, u32(ctx.rng.range(0, 0xFFFF)));
            ee.w32(fight::kAiQueue + 12 * i + 8, u32(ctx.rng.range(0, 0xFFFF)));
        }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001CA168, {Arg::ptr(0x001C46C0)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        const s32 got = fight::ai_queue_scan(std::span<u8>(port), kAi,
                                            [&](u32, u32) { return cb_fires ? 1 : 0; });
        ctx.expect_eq(u64(r.v0.lo), u64(u32(s32(got))), [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_queue_nth_fired, "fn_001CB650 vs t4r::fight::ai_queue_nth_fired") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(kAi + 0x0, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x4, u32(ctx.rng.range(0, 0xFFFF)));
        ee.w32(kAi + 0xA4, u32(ctx.rng.range(0, 8)));
        for (u32 i = 0; i < 8; i++) {
            const u32 f = ctx.rng.range(0, 3) == 0
                              ? 0xFFFF // negative as a signed halfword: must not count
                              : u32(ctx.rng.range(0, 2));
            ee.w16(fight::kAiQueue + 12 * i, u16(f));
        }
        const s32 p = s32(ctx.rng.range(0, 7));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001CB650, {Arg::integer(p)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(u32(r.v0.lo)), u64(u32(fight::ai_queue_nth_fired(ByteSpan(port), kAi, p))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_step_direction, "fn_001C46D0 vs t4r::fight::ai_step_direction") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        const bool have_seq = ctx.rng.chance(0.8);
        const u32 seq = 0x4000, entries = 0x4100;
        const u32 limit = u32(ctx.rng.range(0, 6));
        ee.w32(kAi + 0xC, have_seq ? seq : 0);
        if (have_seq) {
            ee.w16(seq + 2, u16(limit));
            ee.w32(seq + 4, entries);
            for (u32 i = 0; i < 8; i++) {
                ee.w16(entries + 4 * i, u16(ctx.rng.range(0, 0x3FF)));
                ee.w16(entries + 4 * i + 2, u16(ctx.rng.range(0, 0xF)));
            }
        }
        ee.w16(kAi + 0x10, u16(ctx.rng.range(0, 8)));
        ee.w16(kAi + 0x6, u16(ctx.rng.range(0, 0xFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001C46D0, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(u32(fight::ai_step_direction(std::span<u8>(port), kAi))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

} // namespace t4r::diff
