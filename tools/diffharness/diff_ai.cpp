// Differential tests for the CPU AI leaves (core/fight/ai.cpp) against the originals -
// synthetic fighters, AI blocks and queues in emulated RAM, no game data.

#include "harness.h"

#include <cmath>
#include <vector>

#include "base/ee_float.h"
#include "fight/ai.h"
#include "fight/dispatch.h"
#include "fight/moveset.h"
#include "sdk/atan2.h"

namespace t4r::diff {

namespace {

// Covers the AI globals (0x356000s) and the state block / queue area (0x361000s).
constexpr u32 kRam = 0x367000;
constexpr u32 kSelf = 0x2000;
constexpr u32 kAi = fight::kAiBlockBase; // port 0
constexpr u32 kAiQueue = fight::kAiQueue;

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

namespace {

// Seeds everything the direction installs (through 0x1C4458) can read: the sequence headers
// living in the globals 0x356190 / 0x356198, the self+0x58 -> +0x12C table for id > 0x8004
// (its entries land at base + 8*id - 0x40028, so the base is chosen to keep them in range) and
// the halfword-pair entry arrays.
void seed_direction_globals(Ee& ee, Rng& rng) {
    ee.w16(0x356192, u16(rng.range(0, 4)));
    ee.w32(0x356194, 0x4100);
    ee.w16(0x35619A, u16(rng.range(0, 4)));
    ee.w32(0x35619C, 0x4200);
    ee.w32(kSelf + 0x58, 0x4400);
    ee.w32(0x4400 + 0x12C, 0x40000); // + 8*id - 0x40028 -> 0x40000 + 8*(id - 0x8005)
    for (u32 k = 0; k < 8; k++) {
        ee.w16(0x40000 + 8 * k + 2, u16(rng.range(0, 4)));
        ee.w32(0x40000 + 8 * k + 4, 0x4300);
    }
    for (const u32 arr : {0x4100u, 0x4200u, 0x4300u})
        for (u32 i = 0; i < 8; i++) {
            ee.w16(arr + 4 * i, u16(rng.range(0, 0x3FF)));
            ee.w16(arr + 4 * i + 2, u16(rng.range(0, 0xF)));
        }
}

} // namespace

DIFF_TEST(fight_ai_install_direction, "fn_001C4458 vs t4r::fight::ai_install_direction") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        const u32 seq = 0x4000;
        ee.w16(seq + 2, u16(ctx.rng.range(0, 4)));
        ee.w32(seq + 4, 0x4100);
        for (u32 i = 0; i < 8; i++) {
            ee.w16(0x4100 + 4 * i, u16(ctx.rng.range(0, 0x3FF)));
            ee.w16(0x4100 + 4 * i + 2, u16(ctx.rng.range(0, 0xF)));
        }
        ee.w16(kAi + 0x10, u16(ctx.rng.range(0, 8)));
        ee.w16(kAi + 6, u16(ctx.rng.range(0, 0xFFFF)));
        ee.w32(kAi + 0xC, ctx.rng.chance(0.5) ? 0 : 0x4100);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001C4458, {Arg::ptr(seq)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(s64(fight::ai_install_direction(std::span<u8>(port), kAi, seq))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_set_timer_44, "fn_001C3458 vs t4r::fight::ai_set_timer_44") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        for (const u32 off : {0x44u, 0x48u, 0x54u})
            ee.w32(kAi + off, u32(ctx.rng.range(-100, 100)));
        const s32 v = s32(ctx.rng.range(-1000, 1000));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001C3458, {Arg::integer(v)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(fight::ai_set_timer_44(std::span<u8>(port), kAi, v)),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_fire_action, "fn_001C4548 vs t4r::fight::ai_fire_action") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        seed_direction_globals(ee, ctx.rng);
        for (u32 i = 0; i < 4; i++)
            ee.w16(0x356188 + 2 * i, u16(ctx.rng.range(0, 0xFFFF)));
        u32 id;
        switch (ctx.rng.range(0, 4)) {
            case 0: id = u32(ctx.rng.range(0x8000, 0x8002)); break; // the global installs
            case 1: id = u32(ctx.rng.range(0x8005, 0x800A)); break; // the self+0x58 table
            case 2: id = 0x200; break;                              // the peeled bit 9
            case 3: id = u32(ctx.rng.range(0, 0x3FF)); break;       // the scan range
            default: id = u32(ctx.rng.range(0, 0x8004)); break;
        }
        const u32 flags = u32(ctx.rng.range(0, 0xFFFF));
        const u32 payload = u32(ctx.rng.range(0, 0xFFFF));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r =
            ee.call(0x001C4548, {Arg::integer(id), Arg::integer(flags), Arg::integer(payload)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(r.v0.lo),
            u64(s64(fight::ai_fire_action(std::span<u8>(port), kAi, kSelf, id, flags, payload))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_action_notify, "fn_001CB5B0 vs t4r::fight::ai_action_notify") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x304B94, 0x4800);
        ee.w32(0x4858, u32(ctx.rng.range(0, 0x7FFFFFFF))); // the LCG state
        const u32 payload = 0x4900;
        ee.w32(payload + 8,
               ctx.rng.chance(0.5) ? u32(0x00400000 | ctx.rng.range(0, 0xFFFF))
                                   : u32(ctx.rng.range(0, 0xFFFF)));
        ee.w32(payload + 0x30, ctx.rng.chance(0.7) ? u32(ctx.rng.range(1, 0xFF)) : 0);
        for (u32 i = 0; i < 4; i++)
            ee.w16(kAi + 0x33C + 2 * i, u16(ctx.rng.range(-500, 500)));
        for (const u32 off : {0x5Cu, 0x60u, 0x64u, 0x54u, 0x48u, 0x44u, 0x8Cu, 0xF4u})
            ee.w32(kAi + off, u32(ctx.rng.range(-1000, 1000)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001CB5B0, {Arg::ptr(payload)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(s64(fight::ai_action_notify(std::span<u8>(port), kAi, payload))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_queue_pick, "fn_001CB720 vs t4r::fight::ai_queue_pick") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        seed_direction_globals(ee, ctx.rng);
        ee.w32(0x304B94, 0x4800);
        ee.w32(0x4858, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        ee.w32(0x3569D8, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        ee.w32(kAi + 0x00, u32(ctx.rng.range(0, 1)));
        ee.w32(kAi + 0x04, u32(ctx.rng.range(0, 0xFFFF)));
        const u32 n = u32(ctx.rng.range(0, 8));
        ee.w32(kAi + 0xA4, n);
        ee.w32(kAi + 0xA8, u32(ctx.rng.range(0, s32(n)))); // fired count, 0 included
        for (u32 i = 0; i < 8; i++) {
            const u16 fired = ctx.rng.chance(0.6) ? u16(ctx.rng.range(1, 2))
                                                  : u16(ctx.rng.chance(0.3) ? 0xFFFF : 0);
            ee.w16(fight::kAiQueue + 12 * i, fired);
            ee.w32(fight::kAiQueue + 12 * i + 4, 0x4900 + 0x40 * i); // payload
            ee.w32(fight::kAiQueue + 12 * i + 8, 0x4D00 + 0x10 * i); // action descriptor
            ee.w32(0x4900 + 0x40 * i + 8,
                   ctx.rng.chance(0.5) ? u32(0x00400000 | ctx.rng.range(0, 0xFFFF))
                                       : u32(ctx.rng.range(0, 0xFFFF)));
            ee.w32(0x4900 + 0x40 * i + 0x30, ctx.rng.chance(0.7) ? u32(ctx.rng.range(1, 0xFF)) : 0);
            const u32 id = ctx.rng.chance(0.3)
                               ? u32(ctx.rng.chance(0.5) ? ctx.rng.range(0x8001, 0x8002)
                                                         : ctx.rng.range(0x8005, 0x800A))
                               : u32(ctx.rng.range(0, 0x3FF));
            ee.w16(0x4D00 + 0x10 * i, u16(id));
            ee.w16(0x4D00 + 0x10 * i + 2, u16(ctx.rng.range(0, 0xFFFF)));
        }
        for (u32 i = 0; i < 4; i++)
            ee.w16(kAi + 0x33C + 2 * i, u16(ctx.rng.range(-500, 500)));
        for (const u32 off : {0x5Cu, 0x60u, 0x64u, 0x54u, 0x48u, 0x44u, 0x8Cu, 0xF4u})
            ee.w32(kAi + off, u32(ctx.rng.range(-1000, 1000)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001CB720, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(s64(fight::ai_queue_pick(std::span<u8>(port), kAi, kSelf))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_prob_callback, "fn_001D2860/0x1D2958 vs t4r::fight::ai_prob_callback") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        seed_direction_globals(ee, ctx.rng);
        ee.w32(0x304B94, 0x4800);
        ee.w32(0x4858, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        ee.w32(0x3569D8, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        // A queue, so the -3 path has entries to pick.
        const u32 n = u32(ctx.rng.range(0, 8));
        ee.w32(kAi + 0xA4, n);
        ee.w32(kAi + 0xA8, u32(ctx.rng.range(0, s32(n))));
        for (u32 i = 0; i < 8; i++) {
            const u16 fired = ctx.rng.chance(0.6) ? u16(ctx.rng.range(1, 2))
                                                  : u16(ctx.rng.chance(0.3) ? 0xFFFF : 0);
            ee.w16(fight::kAiQueue + 12 * i, fired);
            ee.w32(fight::kAiQueue + 12 * i + 4, 0x4900 + 0x40 * i);
            ee.w32(fight::kAiQueue + 12 * i + 8, 0x4D00 + 0x10 * i);
            ee.w32(0x4900 + 0x40 * i + 8,
                   ctx.rng.chance(0.5) ? u32(0x00400000 | ctx.rng.range(0, 0xFFFF))
                                       : u32(ctx.rng.range(0, 0xFFFF)));
            ee.w32(0x4900 + 0x40 * i + 0x30, ctx.rng.chance(0.7) ? u32(ctx.rng.range(1, 0xFF)) : 0);
            const u32 id = ctx.rng.chance(0.3)
                               ? u32(ctx.rng.chance(0.5) ? ctx.rng.range(0x8001, 0x8002)
                                                         : ctx.rng.range(0x8005, 0x800A))
                               : u32(ctx.rng.range(0, 0x3FF));
            ee.w16(0x4D00 + 0x10 * i, u16(id));
            ee.w16(0x4D00 + 0x10 * i + 2, u16(ctx.rng.range(0, 0xFFFF)));
        }
        for (u32 i = 0; i < 4; i++)
            ee.w16(kAi + 0x33C + 2 * i, u16(ctx.rng.range(-500, 500)));
        for (const u32 off : {0x5Cu, 0x60u, 0x64u, 0x54u, 0x48u, 0x44u, 0x8Cu, 0xF4u})
            ee.w32(kAi + off, u32(ctx.rng.range(-1000, 1000)));
        // The twin's gates; the callback is the ROM getter fn_00257D70 (jr ra; lw v0, 0(a0)),
        // so its return value is AI+0 - which also serves as the queue scan selector, harmlessly.
        ee.w32(kAi + 0xC4, u32(ctx.rng.range(-4, 2)));
        const u32 slot = ctx.rng.chance(0.5) ? 0xACu : 0xB0u;
        const u32 fn = slot == 0xAC ? 0x001D2860u : 0x001D2958u;
        ee.w32(kAi + slot, ctx.rng.chance(0.15) ? 0u : 0x00257D70u);
        ee.w32(kAi + (slot == 0xACu ? 0xB0u : 0xACu), u32(ctx.rng.range(0, 2)));
        const u32 cbret = [&] {
            switch (ctx.rng.range(0, 7)) {
                case 0: return 0xFFFFFFFDu; // -3: the queue pick
                case 1: return 0xFFFFFFFEu; // -2
                case 2: return 0xFFFFFFFFu; // -1
                case 3: return 0x2000u;     // the timer word
                case 4: return 0x8000u;     // the other timer word
                default: return u32(ctx.rng.range(-1000, 1000));
            }
        }();
        ee.w32(kAi + 0x00, cbret);
        ee.w16(kAi + 0x374, u16(ctx.rng.range(-1, 5000)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(fn, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(r.v0.lo),
            u64(s64(fight::ai_prob_callback(std::span<u8>(port), kAi, kSelf, slot,
                                            [&](u32 a, u32) { return s32(rd32(port, a)); }))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
        // The table entry (0x1D2860 / 0x1D2958): the same routine with the pointer call through
        // dispatch(). The outside is the getter the seed names, run on the port's own copy.
        {
            std::vector<u8> entry = base;
            fight::dispatch_set_outside(
                [](std::span<u8> ram, u32, const u32* a, u32, const u32*, u32, u32) {
                    return fight::Ret{u64(s64(s32(rd32(ram, a[0])))), 0, false};  // fn 0x257D70
                });
            const fight::Ret got = fight::dispatch(std::span<u8>(entry), fn, nullptr, 0);
            ctx.expect_eq(u64(r.v0.lo), u64(s64(s32(u32(got.v0)))), [&] { return "entry return"; });
            compare_all(ctx, orig, entry);
        }
    }
}

DIFF_TEST(fight_ai_frame_tick, "fn_001C3A28 vs t4r::fight::ai_frame_tick") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        constexpr u32 kContext = 0x2100;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kContext);
        ee.w32(0x304B94, 0x4800);
        ee.w32(0x4858, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        // The payload: either none or a block with a random rearm byte at +0x1D.
        ee.w32(kAi + 0x84, ctx.rng.chance(0.3) ? 0u : 0x4900u);
        ee.w8(0x4900 + 0x1D, u8(ctx.rng.chance(0.2) ? 0 : ctx.rng.range(1, 255)));
        // The words the tick reads, with values that hit the special cases often.
        static const u32 kSpecial[] = {0x1052u, 0x3029u, 1u, 0u, 0x205u};
        ee.w32(kAi + 0x320, ctx.rng.chance(0.3)
                                ? u32(ctx.rng.range(0, 3) * 0x10000 +
                                      kSpecial[u32(ctx.rng.range(0, 4))])
                                : u32(ctx.rng.range(-100000, 100000)));
        for (const u32 off : {0x64u, 0x44u, 0x54u, 0x7Cu, 0x60u, 0x5Cu, 0x58u, 0xC4u, 0xC8u,
                              0x310u, 0x29Cu, 0x9Cu, 0xA0u, 0x50u, 0xECu, 0xF8u, 0x218u, 0x124u,
                              0x144u, 0x1Cu, 0x18u, 0x8Cu, 0x38u, 0x27Cu, 0x280u, 0x284u, 0x288u,
                              0x2B0u})
            ee.w32(kAi + off, u32(ctx.rng.range(-60, 60)));
        for (const u32 off : {0x356u, 0x358u, 0x35Au, 0x35Cu, 0x360u, 0x362u, 0x364u, 0x366u,
                              0x380u})
            ee.w16(kAi + off, u16(ctx.rng.range(-300, 300)));
        ee.w32(kSelf + 0xC0, u32(ctx.rng.range(0, 3)));
        // Bytes the AI+0x50-clear probe reads through a1 (lbu(a1 + 0x254)): make the small
        // special codes a1 = 0/1 match so that branch runs too.
        ee.w8(0x255, 1);
        ee.w32(kSelf + 0x6BC, u32(ctx.rng.range(-50, 50)));
        ee.w8(kSelf + 0x254, u8(ctx.rng.range(0, 2)));
        ee.w8(kSelf + 0x259, u8(ctx.rng.range(0, 2)));
        ee.w8(kContext + 0x259, u8(ctx.rng.range(0, 2)));
        ee.w32(kContext + 0xC0, u32(ctx.rng.range(0, 3)));
        static const u32 kMode[] = {0u, 1u, 0xAu, 5u};
        ee.w32(0x2A8BF8, kMode[u32(ctx.rng.range(0, 3))]);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        ee.call(0x001C3A28, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        fight::ai_frame_tick(std::span<u8>(port), kAi, kSelf, kContext);
        compare_all(ctx, orig, port);
    }
}

// Queue + RNG + notify seeding shared by the scan/pick leaves (mirrors fight_ai_queue_pick).
static void seed_queue(Ee& ee, Rng& rng) {
    seed_direction_globals(ee, rng);
    ee.w32(0x304B94, 0x4800);
    ee.w32(0x4858, u32(rng.range(0, 0x7FFFFFFF)));
    ee.w32(0x3569D8, u32(rng.range(0, 0x7FFFFFFF)));
    const u32 n = u32(rng.range(0, 8));
    ee.w32(kAi + 0xA4, n);
    ee.w32(kAi + 0xA8, u32(rng.range(0, s32(n))));
    for (u32 i = 0; i < 8; i++) {
        const u16 fired = rng.chance(0.6) ? u16(rng.range(1, 2))
                                          : u16(rng.chance(0.3) ? 0xFFFF : 0);
        ee.w16(fight::kAiQueue + 12 * i, fired);
        ee.w32(fight::kAiQueue + 12 * i + 4, 0x4900 + 0x40 * i);
        ee.w32(fight::kAiQueue + 12 * i + 8, 0x4D00 + 0x10 * i);
        ee.w32(0x4900 + 0x40 * i + 8, rng.chance(0.5) ? u32(0x00400000 | rng.range(0, 0xFFFF))
                                                      : u32(rng.range(0, 0xFFFF)));
        ee.w32(0x4900 + 0x40 * i + 0x30, rng.chance(0.7) ? u32(rng.range(1, 0xFF)) : 0);
        const u32 id = rng.chance(0.3)
                           ? u32(rng.chance(0.5) ? rng.range(0x8001, 0x8002)
                                                 : rng.range(0x8005, 0x800A))
                           : u32(rng.range(0, 0x3FF));
        ee.w16(0x4D00 + 0x10 * i, u16(id));
        ee.w16(0x4D00 + 0x10 * i + 2, u16(rng.range(0, 0xFFFF)));
        ee.w32(0x4D00 + 0x10 * i + 0xC,
               rng.chance(0.5) ? u32(rng.range(0x1400, 0x2FFF)) : u32(rng.range(0, 0x13FF)));
    }
    for (u32 i = 0; i < 4; i++)
        ee.w16(kAi + 0x33C + 2 * i, u16(rng.range(-500, 500)));
    for (const u32 off : {0x5Cu, 0x60u, 0x64u, 0x54u, 0x48u, 0x44u, 0x8Cu, 0xF4u})
        ee.w32(kAi + off, u32(rng.range(-1000, 1000)));
}

DIFF_TEST(fight_ai_self88_arm, "fn_001CD1A8 vs t4r::fight::ai_self88_arm") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w16(kSelf + 0x88, u16(ctx.rng.chance(0.4) ? 0 : ctx.rng.range(-5, 5)));
        ee.w32(kAi + 0x330, ctx.rng.chance(0.3) ? 0x217u : u32(ctx.rng.range(0, 0xFFFF)));
        for (const u32 off : {0x54u, 0x64u, 0x48u, 0x44u})
            ee.w32(kAi + off, u32(ctx.rng.range(-100, 100)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001CD1A8, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(fight::ai_self88_arm(std::span<u8>(port), kAi, kSelf)),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_scan_1400_pick, "fn_001D3468 vs t4r::fight::ai_scan_1400_pick") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        seed_queue(ee, ctx.rng);
        ee.w8(kSelf + 0x176, u8(ctx.rng.range(0, 2)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001D3468, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(r.v0.lo), u64(u32(fight::ai_scan_1400_pick(std::span<u8>(port), kAi, kSelf))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_countdown_268, "fn_001D34C0 vs t4r::fight::ai_countdown_268") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(kAi + 0x268, ctx.rng.chance(0.2) ? 0u : u32(ctx.rng.range(1, 3)));
        ee.w32(kAi + 0x26C, u32(ctx.rng.range(-2, 4)));
        ee.w16(kSelf + 0x88, u16(ctx.rng.chance(0.4) ? 0 : ctx.rng.range(-5, 5)));
        ee.w32(kAi + 0x330, ctx.rng.chance(0.3) ? 0x217u : u32(ctx.rng.range(0, 0xFFFF)));
        for (const u32 off : {0x54u, 0x64u, 0x48u, 0x44u})
            ee.w32(kAi + off, u32(ctx.rng.range(-100, 100)));
        ee.w16(kAi + 0x06u, u16(ctx.rng.range(-100, 100)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001D34C0, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(r.v0.lo), u64(u32(fight::ai_countdown_268(std::span<u8>(port), kAi, kSelf))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_scan_always_pick, "fn_001CD268 vs t4r::fight::ai_scan_always_pick") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        seed_queue(ee, ctx.rng);
        ee.w32(kAi + 0x78, ctx.rng.chance(0.2) ? 0u : u32(ctx.rng.range(1, 3)));
        ee.w32(kAi + 0x298, u32(ctx.rng.range(-40, 40)));
        ee.w32(kAi + 0x18, u32(ctx.rng.range(0, 4)));
        ee.w32(kSelf + 0xC0, 0x4900); // payload 0 doubles as the +0x30 probe block
        ee.w16(kSelf + 0x94, u16(ctx.rng.range(-10, 40)));
        ee.w16(kSelf + 0x88, u16(ctx.rng.chance(0.4) ? 2 : ctx.rng.range(-5, 5)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001CD268, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(r.v0.lo), u64(u32(fight::ai_scan_always_pick(std::span<u8>(port), kAi, kSelf))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

// Move-list seeding shared by the three collectors: fighter header at 0x5000 (record array
// at 0x5800, stride 0x34, 8 records), entry table at 0x5300 (stride 0x14, 0x8000-terminated),
// group sub-array at 0x5500. All move ids stay in range so the moveset fallback is not hit.
void seed_move_list(Ee& ee, Rng& rng) {
    const u32 hdr = 0x5000, block = 0x5200, tbl = 0x5300, subs = 0x5500, recs = 0x5800;
    ee.w32(kSelf + 0xB8, hdr);
    ee.w32(kSelf + 0x54, hdr);
    ee.w32(kSelf + 0x60, kSelf); // never reached: all ids are in range
    ee.w32(kSelf + 0x40, rng.chance(0.5) ? u32(rng.range(1, 5)) : 0u);
    ee.w32(hdr + 0x10C, subs);
    ee.w32(hdr + 0x11C, recs);
    ee.w32(hdr + 0x120, 8);
    ee.w32(kAi + 0x80, block);
    ee.w32(block + 0xC, tbl);
    for (u32 i = 0; i < 8; i++) {
        // Bit 0x00800000 is the queue fills' drop test (the original's lui 0x80 is bit 23,
        // not bit 31 - the mid_fight2 spine regression); seed it so the drop path runs.
        const u32 f4 = u32(rng.range(0, 0xFFFF) | (rng.chance(0.4) ? 0x000A0000 : 0) |
                            (rng.chance(0.3) ? 0x00080000 : 0) | (rng.chance(0.3) ? 0x00020000 : 0) |
                            (rng.chance(0.3) ? 0x00800000 : 0));
        ee.w32(recs + 0x34 * i + 0x04, f4);
        // f8: bits 0x400000/0x200000 plus a difficulty class in the 0x1C0000 zone (or 0).
        const u32 cls = rng.chance(0.7) ? u32(rng.range(1, 7) << 18) : 0u;
        ee.w32(recs + 0x34 * i + 0x08,
               cls | u32(rng.range(0, 0xFFFF) | (rng.chance(0.5) ? 0x00400000 : 0) |
                       (rng.chance(0.4) ? 0x00200000 : 0)));
        ee.w8(recs + 0x34 * i + 0x1D, u8(rng.chance(0.3) ? 0 : rng.range(1, 3)));
        ee.w32(recs + 0x34 * i + 0x28, rng.chance(0.5) ? u32(rng.range(0, 0xFFFF) | 0x100000)
                                                       : u32(rng.range(0, 0xFFFF)));
    }
    // Four entries: plain, group, plain, empty group; then the 0x8000 terminator. Group +8
    // is a sub-entry index (multiplied by 0x14 by the original's mult).
    const u32 ids[4] = {u32(rng.range(1, 0x7FFE)), 0x8003u, u32(rng.range(1, 0x7FFE)), 0x8003u};
    for (u32 e = 0; e < 4; e++) {
        ee.w16(tbl + 0x14 * e, u16(ids[e]));
        ee.w16(tbl + 0x14 * e + 8, u16(e % 2 ? rng.range(0, 2) : rng.range(0, 7)));
        ee.w8(tbl + 0x14 * e + 0x10, u8(rng.chance(0.7) ? 1 : rng.range(0, 3)));
        ee.w8(tbl + 0x14 * e + 0x11, u8(rng.range(0, 0x50)));
        ee.w8(tbl + 0x14 * e + 0x12,
              u8(e % 2 ? rng.range(0, 3) : rng.range(0, 0x50))); // groups: count 0..3
    }
    ee.w16(tbl + 0x14 * 4, 0x8000);
    for (u32 s = 0; s < 6; s++) {
        ee.w16(subs + 0x14 * s + 8, u16(rng.range(0, 7)));
        ee.w8(subs + 0x14 * s + 0x10, u8(rng.chance(0.7) ? 1 : rng.range(0, 3)));
        const u32 b11 = u32(rng.chance(0.5) ? rng.range(0, 0x50) : rng.range(0, 0x3B));
        ee.w8(subs + 0x14 * s + 0x11, u8(b11));
        ee.w8(subs + 0x14 * s + 0x12, u8(rng.chance(0.5) ? b11 : rng.range(0, 0x50)));
    }
    // Collector outputs and gates, with garbage so wrong writes show up.
    ee.w32(kAi + 0x18, u32(rng.range(0, 5)));
    ee.w32(kAi + 0x214, rng.chance(0.2) ? u32(rng.range(1, 3)) : 0u);
    ee.w32(kAi + 0x24C, u32(rng.range(0, 0x60)));
    ee.w32(kAi + 0x294, rng.chance(0.5) ? u32(rng.range(1, 4)) : 0u);
    ee.w16(kAi + 0x34E, u16(rng.range(-1, 0x1000)));
    ee.w16(kAi + 0x380, u16(rng.range(-1, 0x1000)));
    for (const u32 off : {0x128u, 0x148u, 0x21Cu})
        ee.w32(kAi + off, u32(rng.range(0, 0x40)));
    for (u32 i = 0; i < 4; i++)
        ee.w32(kAi + 0x12C + 4 * i, u32(rng.range(0, 0xFFFF)));
    for (u32 i = 0; i < 0x30; i++)
        ee.w32(kAi + 0x14C + 4 * i, u32(rng.range(0, 0xFFFF)));
    for (u32 i = 0; i < 10; i++)
        ee.w32(kAi + 0x220 + 4 * i, u32(rng.range(0, 0xFFFF)));
    ee.w32(0x304B94, 0x4800);
    ee.w32(0x4858, u32(rng.range(0, 0x7FFFFFFF)));
}

DIFF_TEST(fight_ai_self88_arm_2, "fn_001CD1F0 vs t4r::fight::ai_self88_arm_2") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w16(kSelf + 0x88, u16(ctx.rng.chance(0.4) ? 0 : ctx.rng.range(-5, 5)));
        static constexpr u32 kMagic[5] = {0x217u, 0x31Fu, 0x412u, 0x216u, 0x320u};
        ee.w32(kAi + 0x330, ctx.rng.chance(0.45) ? kMagic[u32(ctx.rng.range(0, 4))]
                                                 : u32(ctx.rng.range(0, 0xFFFF)));
        for (const u32 off : {0x54u, 0x64u, 0x48u, 0x44u})
            ee.w32(kAi + off, u32(ctx.rng.range(-100, 100)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001CD1F0, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(fight::ai_self88_arm_2(std::span<u8>(port), kAi, kSelf)),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_move_flag_test, "fn_001C9F58 vs t4r::fight::ai_move_flag_test") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 rec = 0x5100;
        // f8 with a random class zone and random high half.
        const u32 f8 = u32(ctx.rng.range(0, 0xFFFF) | (ctx.rng.chance(0.6) ? u64(ctx.rng.range(0, 7) << 18) : 0) |
                           (ctx.rng.chance(0.5) ? u64(ctx.rng.range(0, 0xFFFF) << 16) : 0));
        ee.w32(rec + 8, f8);
        const u32 idx = u32(ctx.rng.range(0, 6));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001C9F58, {Arg::integer(rec), Arg::integer(idx), Arg::integer(0)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo),
                      u64(fight::ai_move_flag_test(std::span<u8>(port), rec, idx, 0)),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_collect_12c, "fn_001CBA60 vs t4r::fight::ai_collect_12c") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        seed_move_list(ee, ctx.rng);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001CBA60, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(u32(fight::ai_collect_12c(std::span<u8>(port), kAi, kSelf))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_collect_14c, "fn_001CBB98 vs t4r::fight::ai_collect_14c") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        seed_move_list(ee, ctx.rng);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001CBB98, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(u32(fight::ai_collect_14c(std::span<u8>(port), kAi, kSelf))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_collect_220, "fn_001CBD98 vs t4r::fight::ai_collect_220") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        seed_move_list(ee, ctx.rng);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001CBD98, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(u32(fight::ai_collect_220(std::span<u8>(port), kAi, kSelf))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_state_id_in_set, "fn_001C50B8 vs t4r::fight::ai_state_id_in_set") {
    ctx.iterations = 1;
    ctx.ee.reset();
    Ee& ee = ctx.ee;
    ee.w32(0x35617C, kSelf);
    ee.w32(kSelf + 0xC0, 0x4000);
    // Full-domain sweep: the original is a pure predicate on the state id, so every id is run.
    std::vector<u8> port(kRam);
    ee.read_bytes(0, port.data(), kRam);
    for (u32 id = 0; id <= 0xFFFF; id++) {
        ee.w16(0x4014, u16(id));
        port[0x4014] = u8(id);
        port[0x4015] = u8(id >> 8);
        const u64 orig = ee.call(0x001C50B8, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::ai_state_id_in_set(std::span<u8>(port), kSelf)),
                      [&] { return "id=" + std::to_string(id); });
    }
}

DIFF_TEST(fight_ai_speed_state, "fn_00254EB0 vs t4r::fight::ai_speed_state") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a0 = 0x340000, a1 = 0x341000;  // outside .text
        auto f = [&](float v) { return t4r::ee::from_host(v); };
        const float s = ctx.rng.chance(0.3f) ? ctx.rng.uniform(16.1f, 200.f)
                        : ctx.rng.chance(0.5f) ? ctx.rng.uniform(4.1f, 16.f)
                                               : ctx.rng.uniform(-20.f, 4.f);
        ee.w32(a0 + 0x100, ctx.rng.chance(0.1) ? u32(ctx.rng.range(0, 0xFFFFFFFF)) : f(s));
        ee.w32(a0 + 0x50, ctx.rng.chance(0.1) ? u32(ctx.rng.range(0, 0xFFFFFFFF))
                                              : f(ctx.rng.uniform(-50.f, 50.f)));
        ee.w32(a0 + 0x58, ctx.rng.chance(0.1) ? u32(ctx.rng.range(0, 0xFFFFFFFF))
                                              : f(ctx.rng.uniform(-50.f, 50.f)));
        ee.w32(a0 + 0x118, u32(ctx.rng.range(0, 4)));
        ee.w32(a0, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(a1, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);  // snapshot before: the original writes a0 and a1
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = ee.call(0x00254EB0, {Arg::ptr(a0), Arg::ptr(a1)}).v0.lo;
        const u32 ours = fight::ai_speed_state(ram, a0, a1);
        ctx.sample();
        ctx.expect_eq(orig, u64(s64(s32(ours))), [&] { return "ret"; });
        for (const u32 off : {0x0u, 0x118u})
            ctx.expect_eq(ee.r32(a0 + off), rd32(ByteSpan(ram), a0 + off),
                          [&] { return "word @" + hex32(a0 + off); });
        ctx.expect_eq(ee.r32(a1), rd32(ByteSpan(ram), a1), [&] { return "a1"; });
    }
}

DIFF_TEST(fight_ai_state_pair_hit, "fn_001AD8F0 vs t4r::fight::ai_state_pair_hit") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f0 = 0x340000, f1 = 0x340400;  // outside .text
        ee.w32(f0 + 0xC0, 0x330000);
        ee.w32(f1 + 0xC0, 0x330100);
        const u16 ids[8] = {0xCF5F, 0xCF60, 0xCF6A, 0xCF6C, 0xCF95, 0xCF96, 0xCFA0, 0xCFA2};
        const u16 id0 = ctx.rng.chance(0.5) ? ids[u32(ctx.rng.range(0, 7))]
                                            : u16(ctx.rng.range(0, 0xFFFF));
        const u16 id1 = ctx.rng.chance(0.3) ? (ctx.rng.chance(0.5) ? 0x1C34 : 0x1C37)
                                            : u16(ctx.rng.range(0, 0xFFFF));
        ee.w16(0x330000 + 0x14, id0);
        ee.w16(0x330100 + 0x14, id1);
        std::vector<u8> ram(kRam);
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = ee.call(0x001AD8F0, {Arg::ptr(f0), Arg::ptr(f1)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::ai_state_pair_hit(ByteSpan(ram), f0, f1)),
                      [&] { return "flag"; });
    }
}

namespace {

// Stand-in for the requirement evaluator (the original's 0x1B5088), same predicate as the
// requirements tests: the interpreter runs the HLE stub, the port runs the same predicate.
bool queue_req_pred(u16 id, u16 param) {
    if (id & 0x8000)
        return true;
    return (u32(id) * 31u + param) % 5u != 0;
}
bool queue_req_cb(std::span<u8> ram, u32 req, u32, u32) {
    return queue_req_pred(rd16(ram, req), rd16(ram, req + 2));
}
bool queue_req_true(std::span<u8>, u32, u32, u32) { return true; }

// A requirement list of 0..3 random pairs plus the 0x107 terminator.
void queue_stub_reqs(Ee& ee, Rng& rng, u32 at) {
    const int n = int(rng.range(0, 3));
    for (int j = 0; j < n; j++) {
        ee.w16(at + 4 * u32(j), u16(rng.range(0, 0x106)));
        ee.w16(at + 4 * u32(j) + 2, u16(rng.range(0, 0xFFFF)));
    }
    ee.w16(at + 4 * u32(n), 0x107);
}

} // namespace

DIFF_TEST(fight_ai_queue_fill, "fn_001C8FA8 vs t4r::fight::ai_queue_fill") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf);
        seed_move_list(ee, ctx.rng);
        ee.w16(kSelf + 0x94, u16(ctx.rng.range(0, 0x50)));
        ee.w32(kAi + 0x3C4, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 3)));
        // Requirement lists for the four entries and six sub-entries of seed_move_list.
        for (u32 i = 0; i < 10; i++) {
            const u32 req = 0x5C00 + 0x20 * i;
            queue_stub_reqs(ee, ctx.rng, req);
            ee.w32((i < 4 ? 0x5300u + 0x14 * i : 0x5500u + 0x14 * (i - 4)) + 4, req);
        }
        for (u32 i = 0; i < 0x90; i++) // queue garbage so wrong writes show up
            ee.w32(kAiQueue + 4 * i, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001C8FA8, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo),
                      u64(u32(fight::ai_queue_fill(std::span<u8>(port), kAi, kSelf, kSelf,
                                                   queue_req_cb))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_queue_fill_gates, "fn_001C8FA8 gate table, full 65536-value sweep") {
    ctx.iterations = 1;
    ctx.ee.reset();
    Ee& ee = ctx.ee;
    // One plain entry whose move id is the sweep value minus one (self+0x40 = 0), window
    // always open, empty req list; the record table covers every id so a pass writes.
    const u32 hdr = 0x5000, block = 0x5200, tbl = 0x5300, req = 0x5400;
    ee.w32(0x356178, kAi);
    ee.w32(0x35617C, kSelf);
    ee.w32(0x356180, kSelf);
    ee.w32(kSelf + 0xB8, hdr);
    ee.w32(kSelf + 0x54, hdr);
    ee.w32(kSelf + 0x60, kSelf);
    ee.w32(kSelf + 0x40, 0);
    ee.w16(kSelf + 0x94, 0xFF);
    ee.w32(hdr + 0x11C, 0x5800);
    ee.w32(hdr + 0x120, 0x10000);
    ee.w32(kAi + 0x80, block);
    ee.w32(block + 0xC, tbl);
    ee.w16(tbl + 0, 0x1234);
    ee.w32(tbl + 4, req);
    ee.w16(req, 0x107);
    ee.w8(tbl + 0x10, 0);
    ee.w8(tbl + 0x11, 0xFF);
    ee.w16(tbl + 0x14, 0x8000); // end of the move list
    ee.w32(0x304B94, 0x4800);
    // LCG: r = (state*A + B) & 0x7FFFFFFF; solve the state for a wanted first draw.
    const u64 A = 0x41C64E6Dull, B = 0x3039ull;
    u64 inv = 1;
    for (int i = 0; i < 5; i++)
        inv = inv * (2 - A * inv);
    inv &= 0xFFFFFFFFull;
    auto state_for = [&](u32 r) {
        return u32(((r - B) & 0xFFFFFFFFull) * inv & 0xFFFFFFFFull);
    };
    std::vector<u8> img(kRam);
    ee.read_bytes(0, img.data(), kRam);
    auto w16i = [&](u32 a, u16 v) { img[a] = u8(v); img[a + 1] = u8(v >> 8); };
    auto w32i = [&](u32 a, u32 v) {
        for (int b = 0; b < 4; b++)
            img[a + b] = u8(v >> (8 * b));
    };
    // Four probes separate all seven gate classes by pass/fail signature; the RNG state
    // compare pins the draw consumption of each class.
    const u32 draws[4] = {0x000, 0x0D0, 0x0D0, 0x200};
    const u32 modes[4] = {0, 0, 1, 0};
    for (u32 h = 0; h <= 0xFFFF; h++) {
        for (int c = 0; c < 4; c++) {
            const u16 id = u16(h - 1);
            const u32 st = state_for(draws[c]);
            ee.w16(tbl + 8, id);
            ee.w32(kAi + 0x3C4, modes[c]);
            ee.w32(0x4858, st);
            w16i(tbl + 8, id);
            w32i(kAi + 0x3C4, modes[c]);
            w32i(0x4858, st);
            for (u32 i = 0; i < 0x90; i++) {
                ee.w32(kAiQueue + 4 * i, 0xAAAAAAAAu);
                w32i(kAiQueue + 4 * i, 0xAAAAAAAAu);
            }
            const s32 ours =
                fight::ai_queue_fill(std::span<u8>(img), kAi, kSelf, kSelf, queue_req_true);
            const CallResult r = ee.call(0x001C8FA8, {});
            ctx.sample();
            ctx.expect_eq(u64(r.v0.lo), u64(u32(ours)),
                          [&] { return "h=" + std::to_string(h) + " probe " + std::to_string(c); });
            ctx.expect_eq(u64(ee.r32(0x4858)), u64(rd32(std::span<const u8>(img), 0x4858)),
                          [&] { return "rng h=" + std::to_string(h); });
            for (u32 i = 0; i < 0x240 / 4; i++)
                if (ee.r32(kAiQueue + 4 * i) != rd32(std::span<const u8>(img), kAiQueue + 4 * i)) {
                    ctx.expect_eq(u64(ee.r32(kAiQueue + 4 * i)),
                                  u64(rd32(std::span<const u8>(img), kAiQueue + 4 * i)),
                                  [&] { return "queue h=" + std::to_string(h); });
                    break;
                }
        }
    }
}

DIFF_TEST(fight_ai_fill_and_pick, "fn_001D0C70 vs t4r::fight::ai_fill_and_pick") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf);
        seed_move_list(ee, ctx.rng);
        ee.w16(kSelf + 0x94, u16(ctx.rng.range(0, 0x50)));
        ee.w32(kAi + 0x3C4, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 3)));
        for (u32 i = 0; i < 10; i++) {
            const u32 req = 0x5C00 + 0x20 * i;
            queue_stub_reqs(ee, ctx.rng, req);
            ee.w32((i < 4 ? 0x5300u + 0x14 * i : 0x5500u + 0x14 * (i - 4)) + 4, req);
        }
        // The opening gate: state 0x7402 (or not), context byte, state id outside the set.
        ee.w16(kAi + 0x320, ctx.rng.chance(0.7) ? 0x7402 : u16(ctx.rng.range(0, 0xFFFF)));
        ee.w32(kSelf + 0xC0, 0x4000);
        ee.w8(0x4030, u8(ctx.rng.chance(0.7) ? 0 : ctx.rng.range(1, 3)));
        ee.w16(0x4014, u16(ctx.rng.range(0, 0x3F0))); // never in the 0x1C50B8 set
        ee.w16(kAi + 0x39C, u16(ctx.rng.range(-1, 0x1000)));
        ee.w16(kAi + 0x39E, u16(ctx.rng.range(-1, 0x1000)));
        // The leaf sets AI+0x80 = [self+0xC0], so the context carries the entry table.
        ee.w32(0x400C, 0x5300);
        // The 0x1CAE78 scan callback tests lw sub+0xC & 0x400 on the collected subs.
        for (u32 i = 0; i < 6; i++)
            ee.w32(0x5500 + 0x14 * i + 0xC, ctx.rng.chance(0.4) ? 0x400u : 0u);
        // Queue slots: sub pointers stay valid for the scan callback, flags/payload random.
        for (u32 i = 0; i < 0x30; i++) {
            ee.w32(kAiQueue + 12 * i, u32(ctx.rng.range(0, 1)));
            ee.w32(kAiQueue + 12 * i + 4, u32(ctx.rng.range(0, 0xFFFF)));
            ee.w32(kAiQueue + 12 * i + 8, 0x5500u);
        }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001D0C70, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo),
                      u64(u32(fight::ai_fill_and_pick(std::span<u8>(port), kAi, kSelf, kSelf,
                                                      queue_req_cb))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_button_arm, "fn_001CFEE0 vs t4r::fight::ai_button_arm") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 core = 0x2800;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, core);
        ee.w32(kSelf + 0xC0, 0x4000);
        ee.w32(core + 0xC0, 0x4100);
        ee.w8(0x4030, u8(ctx.rng.range(0, 2)));
        ee.w8(0x4130, u8(ctx.rng.chance(0.6) ? 0 : ctx.rng.range(1, 0x40)));
        ee.w16(0x4194, u16(ctx.rng.range(0, 0x60)));
        ee.w16(kSelf + 0x88, u16(ctx.rng.chance(0.6) ? 0 : ctx.rng.range(1, 3)));
        ee.w8(kSelf + 0x17F, u8(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 2)));
        ee.w32(kAi + 0x90, u32(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 3)));
        ee.w32(kAi + 0x94, u32(ctx.rng.chance(0.5) ? ctx.rng.range(-0x40, -1)
                                                   : ctx.rng.range(0, 0x40)));
        ee.w32(kAi + 0x9C, u32(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 3)));
        ee.w32(kAi + 0x320, ctx.rng.chance(0.5) ? 0x01000000u : u32(ctx.rng.range(0, 0xFFFF)));
        ee.w32(kAi + 0x330, ctx.rng.chance(0.4) ? 0x217u
                                                : u32(ctx.rng.range(0, 0x500)));
        ee.w16(kAi + 0x356, u16(ctx.rng.range(-1, 0x1000)));
        ee.w16(kAi + 0x3A4, u16(ctx.rng.range(-1, 0x1000)));
        ee.w16(kAi + 0x8, u16(ctx.rng.range(0, 0xFFFF)));
        ee.w16(kAi + 0x6, u16(ctx.rng.range(0, 0xFFFF)));
        ee.w32(0x304B94, 0x4800);
        ee.w32(0x4858, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001CFEE0, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo),
                      u64(u32(fight::ai_button_arm(std::span<u8>(port), kAi, kSelf, core))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

// Req-list probe 0x1CD0A8 over the seeded move list: plain entries, groups (counts 0..3,
// one may be empty) and the 0x8000 terminator, with req lists hung on both table and subs.
DIFF_TEST(fight_ai_move_list_has_req, "fn_001CD0A8 vs t4r::fight::ai_move_list_has_req") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x35617C, kSelf);
        seed_move_list(ee, ctx.rng);
        ee.w32(kSelf + 0xC0, 0x4000);
        ee.w32(0x400C, 0x5300);
        // Requirement lists: table entries and subs each point at one.
        for (u32 i = 0; i < 10; i++) {
            const u32 req = 0x5C00 + 0x20 * i;
            queue_stub_reqs(ee, ctx.rng, req);
            ee.w32((i < 4 ? 0x5300u + 0x14 * i : 0x5500u + 0x14 * (i - 4)) + 4, req);
        }
        const u32 id = u32(ctx.rng.range(0x40, 0x60));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001CD0A8, {Arg::integer(id)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo),
                      u64(u32(fight::ai_move_list_has_req(std::span<u8>(port), kSelf, id))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_frame_decide, "fn_001D0DD0 vs t4r::fight::ai_frame_decide") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 core = 0x2800;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, core);
        seed_move_list(ee, ctx.rng);
        for (u32 i = 0; i < 10; i++) {
            const u32 req = 0x5C00 + 0x20 * i;
            queue_stub_reqs(ee, ctx.rng, req);
            ee.w32((i < 4 ? 0x5300u + 0x14 * i : 0x5500u + 0x14 * (i - 4)) + 4, req);
        }
        // The leaf sets AI+0x80 = [self+0xC0], so that context carries the entry table.
        ee.w32(kSelf + 0xC0, 0x4000);
        ee.w32(0x400C, 0x5300);
        ee.w16(0x4014, u16(ctx.rng.range(0, 0x3F0))); // never in the 0x1C50B8 set
        // The core's context: state byte, the +0x31/+0x94 pair and the +0x1D gate.
        ee.w32(core + 0xC0, 0x4100);
        ee.w8(0x4130, u8(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 3)));
        ee.w8(0x4131, u8(ctx.rng.range(0, 0x40)));
        ee.w8(0x411D, u8(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 2)));
        ee.w16(core + 0x94, u16(ctx.rng.range(0, 0x40)));
        ee.w8(kSelf + 0x261, u8(ctx.rng.chance(0.8) ? 0 : ctx.rng.range(1, 2)));
        ee.w16(kSelf + 0x82, u16(ctx.rng.range(0, 0x8000)));
        // The opening gates and the counter words.
        ee.w32(kAi + 0x320, ctx.rng.chance(0.8) ? u32(ctx.rng.range(0, 0xFFFF) | 0x404)
                                                : u32(ctx.rng.range(0, 0xFFFF)));
        ee.w32(kAi + 0x310, u32(ctx.rng.chance(0.3) ? ctx.rng.range(-0x10, -1)
                                                    : ctx.rng.range(0, 0x100)));
        ee.w32(kAi + 0x314, u32(ctx.rng.range(0, 0x40)));
        ee.w32(kAi + 0x318,
               u32(ctx.rng.chance(0.85) ? ctx.rng.range(0, 0xB3) : ctx.rng.range(0xB4, 0x200)));
        // The gate-ladder words.
        ee.w32(kAi + 0x328, u32(ctx.rng.range(0, 0xFFFF) | (ctx.rng.chance(0.5) ? 0x10000 : 0)));
        ee.w32(kAi + 0x32C,
               u32(ctx.rng.range(0, 0xFFFF) | (ctx.rng.chance(0.4) ? 0x10000 : 0) |
                   (ctx.rng.chance(0.4) ? 0x200000 : 0) | (ctx.rng.chance(0.3) ? 0x100000 : 0) |
                   u32(ctx.rng.range(0, 1) & 2)));
        ee.w32(kAi + 0x330, ctx.rng.chance(0.25)
                                ? 0x607u
                                : (ctx.rng.chance(0.2) ? 0x10Fu : u32(ctx.rng.range(0, 0x700))));
        for (u32 i = 0; i < 4; i++)
            ee.w16(kAi + 0x334 + 2 * i, u16(ctx.rng.range(-0x8000, 0x7FFF)));
        ee.w32(kAi + 0x18, u32(ctx.rng.range(0, 5)));
        ee.w32(kAi + 0x1C, u32(ctx.rng.range(0, 6)));
        ee.w32(kAi + 0x2C, u32(ctx.rng.range(0, 0x12)));
        ee.w32(kAi + 0x8C,
               u32(ctx.rng.chance(0.5) ? ctx.rng.range(-0x40, -1) : ctx.rng.range(0, 0x40)));
        ee.w32(kAi + 0x98,
               u32(ctx.rng.chance(0.5) ? ctx.rng.range(-5, -1) : ctx.rng.range(0, 5)));
        ee.w32(kAi + 0x298, u32(ctx.rng.range(0, 0x10)));
        // Queue slots: valid sub pointers and payload blocks for the scan callbacks.
        for (u32 i = 0; i < 0x30; i++) {
            ee.w32(kAiQueue + 12 * i, u32(ctx.rng.range(0, 1)));
            ee.w32(kAiQueue + 12 * i + 4, 0x5E00);
            ee.w32(kAiQueue + 12 * i + 8, 0x5500);
        }
        for (u32 s = 0; s < 6; s++)
            ee.w16(0x5500 + 0x14 * s, u16(ctx.rng.chance(0.3) ? 0x8001 : ctx.rng.range(0, 0x40)));
        ee.w8(0x5E1D, u8(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 2)));
        ee.w8(0x5E30, u8(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 2)));
        ee.w32(0x5E04, ctx.rng.u32_());
        ee.w32(0x5E08, ctx.rng.u32_());
        // The tail's direct-write words and the RNG block. AI+0x40 nonzero, so the gate exits'
        // store of 0 there (0x1D0E24) shows.
        ee.w32(kAi + 0x40, ctx.rng.u32_());
        ee.w32(kAi, ctx.rng.u32_());
        ee.w16(kAi + 4, u16(ctx.rng.u32_()));
        ee.w16(kAi + 6, u16(ctx.rng.u32_()));
        ee.w16(kAi + 0x418, u16(ctx.rng.chance(0.4) ? 0 : ctx.rng.range(1, 0x40)));
        ee.w16(kAi + 0x41C, u16(ctx.rng.range(0, 0x40)));
        ee.w16(kAi + 0x41E, u16(ctx.rng.range(0, 0x40)));
        ee.w32(kAi + 0xA4, u32(ctx.rng.range(0, 0x30)));
        ee.w32(kAi + 0xA8, u32(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 4)));
        ee.w32(0x304B94, 0x4800);
        ee.w32(0x4858, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001D0DD0, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        const s32 ours = fight::ai_frame_decide(std::span<u8>(port), kAi, kSelf, core,
                                                queue_req_cb);
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(u32(ours)), [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

namespace {

// The original's constant-1 leaf, used as the code pointer stored at AI+0xB4 (the original
// calls it through jalr); the port gets the matching callback below.
s32 cancel_true(u32, u32) { return 1; }

// The chained-list seeding both 0x1C7130 tests share: every record's +0xC points at the
// second table at 0x5700 (two plain entries with open flags and req lists, one 0x8003 group
// over the sub-entries at 0x5500, then the 0x8000 terminator), so a swap always lands on a
// walkable table that exercises both loop-2 paths.
void seed_chain_table(Ee& ee, Rng& rng) {
    for (u32 j = 0; j < 8; j++)
        ee.w32(0x5800 + 0x34 * j + 0xC, 0x5700);
    for (u32 i = 0; i < 2; i++) {
        ee.w16(0x5700 + 0x14 * i, u16(rng.range(1, 0x7FFE)));
        ee.w8(0x5700 + 0x14 * i + 0x10, u8(rng.chance(0.7) ? 0 : 1));
        ee.w32(0x5700 + 0x14 * i + 4, 0x5E00 + 0x20 * i);
        queue_stub_reqs(ee, rng, 0x5E00 + 0x20 * i);
    }
    ee.w16(0x5700 + 0x14 * 2, 0x8003);
    ee.w16(0x5700 + 0x14 * 2 + 8, u16(rng.range(0, 2)));
    ee.w8(0x5700 + 0x14 * 2 + 0x12, u8(rng.range(0, 3)));
    ee.w16(0x5700 + 0x14 * 3, 0x8000);
}

} // namespace

DIFF_TEST(fight_ai_queue_fill_2, "fn_001C7130 vs t4r::fight::ai_queue_fill_2") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf);
        seed_move_list(ee, ctx.rng);
        ee.w16(kSelf + 0x94, u16(ctx.rng.range(0, 0x50)));
        ee.w32(kAi + 0x3C4, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 3)));
        for (u32 i = 0; i < 10; i++) {
            const u32 req = 0x5C00 + 0x20 * i;
            queue_stub_reqs(ee, ctx.rng, req);
            ee.w32((i < 4 ? 0x5300u + 0x14 * i : 0x5500u + 0x14 * (i - 4)) + 4, req);
        }
        seed_chain_table(ee, ctx.rng);
        // Chained list through the terminator: give it an in-range move id (sometimes via
        // the own-header indirection with bit 0x8000) and an always-open window.
        if (ctx.rng.chance(0.6)) {
            const u32 j = u32(ctx.rng.range(0, 7));
            if (ctx.rng.chance(0.5)) {
                const u32 k = u32(ctx.rng.range(0, 3));
                ee.w16(0x5300 + 0x14 * 4 + 8, u16(0x8000u | k));
                ee.w32(0x5000 + 0x14 + 4 * k, j);
            } else {
                ee.w16(0x5300 + 0x14 * 4 + 8, u16(j));
            }
            ee.w8(0x5300 + 0x14 * 4 + 0x10, 0);
            ee.w8(0x5300 + 0x14 * 4 + 0x11, 0xFF);
        }
        // lw self+0xC0 must differ from the chained record for the swap to fire.
        ee.w32(kSelf + 0xC0, ctx.rng.chance(0.8) ? 0x4100u : 0x5800u);
        // The skip-once rule: AI+0x88 sometimes names one of the records.
        if (ctx.rng.chance(0.6))
            ee.w32(kAi + 0x88, 0x5800u + 0x34u * u32(ctx.rng.range(0, 7)));
        if (ctx.rng.chance(0.5))
            ee.w32(kAi + 0xB4, 0x001CA2D0u); // the original's constant-1 leaf
        for (u32 i = 0; i < 0x90; i++)
            ee.w32(kAiQueue + 4 * i, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001C7130, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo),
                      u64(u32(fight::ai_queue_fill_2(std::span<u8>(port), kAi, kSelf, kSelf,
                                                     queue_req_cb, cancel_true))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_collect_and_fill, "fn_001CBF50 vs t4r::fight::ai_collect_and_fill") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf);
        seed_move_list(ee, ctx.rng);
        ee.w16(kSelf + 0x94, u16(ctx.rng.range(0, 0x50)));
        ee.w32(kAi + 0x3C4, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 3)));
        for (u32 i = 0; i < 10; i++) {
            const u32 req = 0x5C00 + 0x20 * i;
            queue_stub_reqs(ee, ctx.rng, req);
            ee.w32((i < 4 ? 0x5300u + 0x14 * i : 0x5500u + 0x14 * (i - 4)) + 4, req);
        }
        seed_chain_table(ee, ctx.rng);
        // The leaf sets AI+0x80 = lw self+0xC0, so the context carries the entry table.
        ee.w32(kSelf + 0xC0, 0x4000);
        ee.w32(0x400C, 0x5300);
        ee.w8(0x4030, u8(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 3)));
        // Collector gates and timers.
        ee.w32(kAi + 0x14, ctx.rng.chance(0.8) ? u32(ctx.rng.range(1, 9)) : 0u);
        ee.w32(kAi + 0x124, ctx.rng.chance(0.4) ? u32(ctx.rng.range(1, 5)) : 0u);
        ee.w32(kAi + 0x144, ctx.rng.chance(0.4) ? u32(ctx.rng.range(1, 5)) : 0u);
        ee.w32(kAi + 0x78, ctx.rng.chance(0.3) ? u32(ctx.rng.range(1, 5)) : 0u);
        for (const u32 off : {0x128u, 0x148u, 0x218u, 0x258u, 0x26Cu, 0x268u, 0xF8u, 0x70u})
            ee.w32(kAi + off, u32(ctx.rng.range(0, 0xFFFF)));
        ee.w16(kAi + 8, u16(ctx.rng.range(0, 0xFFFF)));
        ee.w32(kAi + 0x34, ctx.rng.chance(0.5) ? u32(ctx.rng.range(0, 0xDD))
                                               : u32(ctx.rng.range(0xDD, 0x200)));
        ee.w32(kAi + 0x430, u32(ctx.rng.range(0, 6)));
        if (ctx.rng.chance(0.6))
            ee.w32(kAi + 0x88, 0x5800u + 0x34u * u32(ctx.rng.range(0, 7)));
        if (ctx.rng.chance(0.5))
            ee.w32(kAi + 0xB4, 0x001CA2D0u); // the original's constant-1 leaf
        // Queue slots: fired flags random, payload pointers valid sub-entries for the
        // scan/pick tail (the fill overwrites the slots it accepts).
        for (u32 i = 0; i < 0x30; i++) {
            ee.w32(kAiQueue + 12 * i, u32(ctx.rng.range(0, 2)));
            ee.w32(kAiQueue + 12 * i + 4, u32(ctx.rng.range(0, 0xFFFF)));
            ee.w32(kAiQueue + 12 * i + 8, 0x5500u);
        }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001CBF50, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo),
                      u64(u32(fight::ai_collect_and_fill(std::span<u8>(port), kAi, kSelf,
                                                         kSelf, queue_req_cb, cancel_true))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_behavior_1d0028, "fn_001D0028 vs t4r::fight::ai_behavior_1d0028") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf); // the core global: core+0x94/0x261 land on the self block
        ee.w32(0x304B94, 0x4800);
        ee.w32(0x4858, u32(ctx.rng.range(0, 0x7FFFFFFF))); // the LCG state
        ee.w32(kSelf + 0xC0, 0x4000); // the context block
        ee.w8(0x401D, u8(ctx.rng.chance(0.7) ? ctx.rng.range(1, 3) : 0));
        ee.w8(0x401E, u8(ctx.rng.range(0, 0xFF)));
        ee.w16(kSelf + 0x94, u16(ctx.rng.range(0, 0x60)));
        ee.w8(kSelf + 0x261, u8(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 2)));
        // Hit the interesting lh(self+0x82) boundaries often.
        static const u16 k82[] = {0x0000, 0x1000, 0x1001, 0x2000, 0x3FFF,
                                  0x4000, 0x4001, 0x6000, 0x6001, 0x7000};
        ee.w16(kSelf + 0x82, ctx.rng.chance(0.7)
                                 ? k82[u32(ctx.rng.range(0, 9))]
                                 : u16(ctx.rng.range(0, 0xFFFF)));
        ee.w16(kSelf + 0x40, u16(ctx.rng.chance(0.5) ? 7 : ctx.rng.range(0, 9)));
        ee.w16(kSelf + 0x88, u16(ctx.rng.chance(0.4) ? 0 : ctx.rng.range(-5, 5)));
        ee.w32(kAi + 0x74, ctx.rng.chance(0.85) ? 0u : u32(ctx.rng.range(0, 3)));
        ee.w32(kAi + 0x1C, u32(ctx.rng.range(0, 4)));
        ee.w32(kAi + 0x2C, u32(ctx.rng.range(-20, 20)));
        ee.w16(kAi + 0x380, u16(ctx.rng.range(0, 0x1000)));
        ee.w16(kAi + 0x382, u16(ctx.rng.range(0, 0x1000)));
        ee.w32(kAi + 0x294, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 3)));
        ee.w32(kAi + 0x29C, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 3)));
        ee.w32(kAi + 0x00, u32(ctx.rng.range(0, 1)));
        ee.w16(kAi + 4, u16(ctx.rng.range(0, 0xFFFF)));
        ee.w32(kAi + 0x8C, u32(ctx.rng.range(-3, 3)));
        ee.w32(kAi + 0x330, ctx.rng.chance(0.3) ? 0x217u : u32(ctx.rng.range(0, 0xFFFF)));
        for (const u32 off : {0x54u, 0x64u, 0x48u, 0x44u})
            ee.w32(kAi + off, u32(ctx.rng.range(-100, 100)));
        // Deterministic probes for the tailC == 7 store: the context byte is 0 (no head
        // rand), the LCG starts at 0 so the first rand is 12345, and AI+0x380 = 0 lets the
        // second gate pass. 0x6001 reaches it through AI+0x1C >= 2, 0x3FFF through the
        // lh < 0x6001 fall-through; both need rand 12345 < lh(self+0x82).
        if (it % 7 == 3) {
            ee.w8(0x401D, 0);
            ee.w32(0x4858, 0);
            ee.w16(kAi + 0x380, 0);
            ee.w16(kSelf + 0x40, 7);
            ee.w16(kSelf + 0x82, (it % 14 == 3) ? 0x6001 : 0x3FFF);
            ee.w32(kAi + 0x1C, (it % 14 == 3) ? 2u : 0u);
            ee.w32(kAi + 0x74, 0);
        }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001D0028, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo),
                      u64(u32(fight::ai_behavior_1d0028(std::span<u8>(port), kAi, kSelf,
                                                        kSelf))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_behavior_1d35c0, "fn_001D35C0 vs t4r::fight::ai_behavior_1d35c0") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x304B94, 0x4800);
        ee.w32(0x4858, u32(ctx.rng.range(0, 0x7FFFFFFF))); // the LCG state
        ee.w32(kAi + 0xC4, ctx.rng.chance(0.5) ? u32(ctx.rng.range(-5, 0))
                                               : u32(ctx.rng.range(0, 5)));
        ee.w32(kAi + 0xAC, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 5)));
        ee.w16(kAi + 0x374, u16(ctx.rng.range(0, 0x1000)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001D35C0, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(u32(fight::ai_behavior_1d35c0(std::span<u8>(port), kAi))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_behavior_1d2cc8, "fn_001D2CC8 vs t4r::fight::ai_behavior_1d2cc8") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    // One representative gate value per class (always, ltCC, ai3C4, lt199, andA0, and70,
    // never) so every leaf of the switch tree is walked deterministically first.
    const u16 gate_vals[] = {0x5000, 0xE8, 0x126, 0x306, 0x310F, 0xFC, 0xCD75};
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 hdr = 0x5000, entry = 0x5300, reqs = 0x5400, payload = 0x5600,
                  recs = 0x5800;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf);
        ee.w32(0x304B94, 0x4800);
        ee.w32(0x4858, u32(ctx.rng.range(0, 0x7FFFFFFF))); // the LCG state
        ee.w32(kAi + 0x258, u32(ctx.rng.range(-1, 5)));
        ee.w32(kAi + 0x25C, entry);
        ee.w16(entry + 0, u16(ctx.rng.range(1, 0x7FFF))); // fire id
        ee.w16(entry + 2, u16(ctx.rng.range(0, 0xF)));    // fire flags
        ee.w32(entry + 4, reqs);
        const bool det = it < 7;
        const u32 mult = (det || it > 8) ? 0u : u32(ctx.rng.range(0, 3));
        const u16 gate = det ? gate_vals[size_t(it)]
                             : (it > 8 ? u16(ctx.rng.range(0, 0x3FF)) : u16(0x5000));
        const u16 entry8 = u16(gate - mult * 0xC00u - 1u);
        ee.w16(kSelf + 0x40, u16(mult));
        ee.w16(entry + 8, entry8); // gate value = entry8 + mult * 0xC00 + 1 = gate
        ee.w8(recs + u32(entry8) * 0x34 + 0x30, u8(ctx.rng.range(0, 3))); // lbu rec+0x30
        ee.w8(entry + 0x10, u8(ctx.rng.chance(0.7) ? 0 : ctx.rng.range(1, 3)));
        ee.w8(entry + 0x11, u8(ctx.rng.range(0, 0x50)));
        queue_stub_reqs(ee, ctx.rng, reqs);
        ee.w32(kSelf + 0xB8, hdr);
        ee.w32(kSelf + 0x54, hdr);
        ee.w32(kSelf + 0x60, kSelf);
        ee.w32(hdr + 0x11C, recs);
        ee.w32(hdr + 0x120, 0x10000); // every id resolves in the own header
        ee.w32(kAi + 0x298, u32(ctx.rng.range(0, 4)));
        ee.w32(kAi + 0x264, u32(ctx.rng.range(0, 0x60)));
        ee.w32(kAi + 0x3C4, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 3)));
        ee.w32(kAi + 0x260, payload);
        ee.w32(payload + 8, ctx.rng.chance(0.5) ? 0x00400000u : u32(ctx.rng.range(0, 0xFFFF)));
        ee.w8(payload + 0x30, u8(ctx.rng.range(0, 2)));
        ee.w16(kAi + 0x33C, u16(ctx.rng.range(0, 0x64)));
        ee.w16(kAi + 0x33E, u16(ctx.rng.range(0, 0x64)));
        ee.w16(kSelf + 0x94, u16(ctx.rng.range(0, 0x50)));
        ee.w16(kSelf + 0x82,
               u16(ctx.rng.chance(0.5) ? ctx.rng.range(0, 0x1FFF) : ctx.rng.range(0x2000, 0x7FFF)));
        if (it == 7 || it == 8) { // force the fire path (7) and the frame-early return 1 (8)
            ee.w32(kAi + 0x258, 1);
            ee.w8(entry + 0x10, 0);
            ee.w8(entry + 0x11, 0xFF);
            ee.w16(reqs, 0x107); // empty requirement list
            ee.w16(kSelf + 0x82, 0);
            ee.w8(recs + u32(entry8) * 0x34 + 0x30, 0);
            ee.w16(kSelf + 0x94, 0x40);
            ee.w32(kAi + 0x264, it == 7 ? 0x10u : 0x50u);
        }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001D2CC8, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo),
                      u64(u32(fight::ai_behavior_1d2cc8(std::span<u8>(port), kAi, kSelf, kSelf,
                                                        queue_req_cb))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_state_set_1c54b8, "fn_001C54B8 vs t4r::fight::ai_state_set_1c54b8") {
    ctx.iterations = std::min(ctx.iterations, 400);
    const u16 edges[] = {0x0000, 0xCF3E, 0xCF3F, 0xCF40, 0xCF41, 0xCF53, 0xCF54,
                         0xCF74, 0xCF75, 0xCF76, 0xCF77, 0xCF89, 0xCF8A, 0xFFFF};
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356180, kSelf);
        ee.w32(kSelf + 0xC0, 0x5000);
        const u16 x = it < 14 ? edges[size_t(it)] : u16(ctx.rng.range(0xCF30, 0xCF90));
        ee.w16(0x5000 + 0x14, x);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001C54B8, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(r.v0.lo & 1, u64(fight::ai_state_set_1c54b8(std::span<u8>(port), kSelf)),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_state_set_1c5538, "fn_001C5538 vs t4r::fight::ai_state_set_1c5538") {
    ctx.iterations = std::min(ctx.iterations, 400);
    const u16 edges[] = {0x0000, 0xCF3E, 0xCF3F, 0xCF45, 0xCF4A, 0xCF4F, 0xCF75,
                         0xCF7B, 0xCF80, 0xCF85, 0xCF86, 0xCF89, 0xFFFF};
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x35617C, kSelf);
        ee.w32(kSelf + 0xC0, 0x5000);
        const u16 x = it < 13 ? edges[size_t(it)] : u16(ctx.rng.range(0xCF30, 0xCF90));
        ee.w16(0x5000 + 0x14, x);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001C5538, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(r.v0.lo & 1, u64(fight::ai_state_set_1c5538(std::span<u8>(port), kSelf)),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_state_window_1c5588, "fn_001C5588 vs t4r::fight::ai_state_window_1c5588") {
    ctx.iterations = std::min(ctx.iterations, 400);
    const u16 edges[] = {0xCF40, 0xCF41, 0xCF44, 0xCF45, 0xCF49, 0xCF4A, 0xCF4E,
                         0xCF4F, 0xCF53, 0xCF54, 0xCF76, 0xCF77, 0xCF7B, 0xCF89,
                         0xCF8A, 0x0000};
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356180, kSelf);
        ee.w32(kSelf + 0xC0, 0x5000);
        const u16 x = it < 16 ? edges[size_t(it)] : u16(ctx.rng.range(0xCF30, 0xCF90));
        ee.w16(0x5000 + 0x14, x);
        ee.w16(kSelf + 0x94,
               it < 16 ? u16(8 + it % 4) : u16(ctx.rng.chance(0.5) ? ctx.rng.range(8, 16)
                                                                   : ctx.rng.range(0, 0x20)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001C5588, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(r.v0.lo & 1, u64(fight::ai_state_window_1c5588(std::span<u8>(port), kSelf)),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_state_pick_1c55f0, "fn_001C55F0 vs t4r::fight::ai_state_pick_1c55f0") {
    ctx.iterations = std::min(ctx.iterations, 400);
    const u16 edges[] = {0xCF40, 0xCF41, 0xCF42, 0xCF46, 0xCF45, 0xCF4F, 0xCF50,
                         0xCF52, 0xCF53, 0xCF54, 0xCF86, 0xCF88, 0x0000};
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x356180, kSelf);
        ee.w32(0x304B94, 0x4800);
        ee.w32(0x4858, u32(ctx.rng.range(0, 0x7FFFFFFF))); // the LCG state
        ee.w32(kSelf + 0xC0, 0x5000);
        const u16 x = it < 13 ? edges[size_t(it)] : u16(ctx.rng.range(0xCF30, 0xCF90));
        ee.w16(0x5000 + 0x14, x);
        ee.w16(kAi + 0x34A,
               it < 13 ? u16(0x2000) : u16(s32(ctx.rng.range(-4, 0x2000)) & 0xFFFF));
        ee.w32(0x35601C, u32(ctx.rng.range(0, 1)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001C55F0, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo),
                      u64(u32(fight::ai_state_pick_1c55f0(std::span<u8>(port), kAi, kSelf))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_move_candidates_1c56e0,
          "fn_001C56E0 vs t4r::fight::ai_move_candidates_1c56e0") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf);
        seed_move_list(ee, ctx.rng);
        ee.w32(kSelf + 0xC0, 0x5200); // block: +0xC is the entry table
        ee.w32(kAi + 0x3C4, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 3)));
        // Requirement lists for the four entries and six sub-entries of seed_move_list.
        for (u32 i = 0; i < 10; i++) {
            const u32 req = 0x5C00 + 0x20 * i;
            queue_stub_reqs(ee, ctx.rng, req);
            ee.w32((i < 4 ? 0x5300u + 0x14 * i : 0x5500u + 0x14 * (i - 4)) + 4, req);
        }
        // Gate values hitting every class of the gate table: self+0x40 = 0 makes the
        // gate value lhu(sub+8) + 1, so write the target minus one. Plain entries only:
        // group +8 stays a sub-record index.
        ee.w32(kSelf + 0x40, 0);
        static constexpr u16 kPool[] = {0xE8,  0xCDC, 0x126, 0xD3A, 0x306, 0xF8F, 0xF7,
                                        0x18A, 0x310F, 0x9D0C, 0x9D1B, 0xFC,
                                        0x3D61, 0x2597, 0x2599, 0x6CEC, 0xCD75,
                                        0x0,   0x1000, 0x7FFF};
        for (u32 i = 0; i < 4; i += 2)
            ee.w16(0x5300 + 0x14 * i + 8, u16(kPool[u32(ctx.rng.range(0, 19))] - 1));
        for (u32 i = 0; i < 6; i++)
            ee.w16(0x5500 + 0x14 * i + 8, u16(kPool[u32(ctx.rng.range(0, 19))] - 1));
        for (u32 i = 0; i < 8; i++) // output garbage so wrong writes show up
            ee.w32(0x6000 + 4 * i, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001C56E0, {Arg::integer(0x6000)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(r.v0.lo),
            u64(u32(fight::ai_move_candidates_1c56e0(std::span<u8>(port), kAi, kSelf, kSelf,
                                                     0x6000, queue_req_cb))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_candidates_1c56e0_gates,
          "fn_001C56E0 gate tree, full 65536-value sweep") {
    ctx.iterations = 1;
    ctx.ee.reset();
    Ee& ee = ctx.ee;
    // One plain entry whose move id is the sweep value minus one (self+0x40 = 0), empty
    // req list; a pass writes the entry pointer to the output buffer at 0x6000.
    const u32 hdr = 0x5000, block = 0x5200, tbl = 0x5300, req = 0x5400;
    ee.w32(0x356178, kAi);
    ee.w32(0x35617C, kSelf);
    ee.w32(0x356180, kSelf);
    ee.w32(kSelf + 0xB8, hdr);
    ee.w32(kSelf + 0x40, 0);
    ee.w32(kSelf + 0xC0, block);
    ee.w32(block + 0xC, tbl);
    ee.w16(tbl + 0, 0x1234);
    ee.w32(tbl + 4, req);
    ee.w16(req, 0x107);
    ee.w16(tbl + 0x14, 0x8000); // end of the move list
    ee.w32(0x304B94, 0x4800);
    // LCG: r = (state*A + B) & 0x7FFFFFFF; solve the state for a wanted first draw.
    const u64 A = 0x41C64E6Dull, B = 0x3039ull;
    u64 inv = 1;
    for (int i = 0; i < 5; i++)
        inv = inv * (2 - A * inv);
    inv &= 0xFFFFFFFFull;
    auto state_for = [&](u32 r) {
        return u32(((r - B) & 0xFFFFFFFFull) * inv & 0xFFFFFFFFull);
    };
    std::vector<u8> img(kRam);
    ee.read_bytes(0, img.data(), kRam);
    auto w16i = [&](u32 a, u16 v) { img[a] = u8(v); img[a + 1] = u8(v >> 8); };
    auto w32i = [&](u32 a, u32 v) {
        for (int b = 0; b < 4; b++)
            img[a + b] = u8(v >> (8 * b));
    };
    // Four probes separate all seven classes by pass/fail signature (same table as the
    // queue fills: default accept, kNever = {0xFC, 0x3D61, 0x9D1B}); the RNG state compare
    // pins the draw consumption (kAlways, kNever and the AI+0x3C4 gate with AI+0x3C4 == 0
    // consume no draw).
    const u32 draws[4] = {0x000, 0x0D0, 0x200, 0x0D0};
    const u32 modes[4] = {0, 0, 0, 1};
    for (u32 h = 0; h <= 0xFFFF; h++) {
        for (int c = 0; c < 4; c++) {
            const u16 id = u16(h - 1);
            const u32 st = state_for(draws[c]);
            ee.w16(tbl + 8, id);
            ee.w32(kAi + 0x3C4, modes[c]);
            ee.w32(0x4858, st);
            w16i(tbl + 8, id);
            w32i(kAi + 0x3C4, modes[c]);
            w32i(0x4858, st);
            for (u32 i = 0; i < 8; i++) {
                ee.w32(0x6000 + 4 * i, 0xAAAAAAAAu);
                w32i(0x6000 + 4 * i, 0xAAAAAAAAu);
            }
            const s32 ours = fight::ai_move_candidates_1c56e0(std::span<u8>(img), kAi, kSelf,
                                                              kSelf, 0x6000, queue_req_true);
            const CallResult r = ee.call(0x001C56E0, {Arg::integer(0x6000)});
            ctx.sample();
            ctx.expect_eq(u64(r.v0.lo), u64(u32(ours)),
                          [&] { return "h=" + std::to_string(h) + " probe " + std::to_string(c); });
            ctx.expect_eq(u64(ee.r32(0x4858)), u64(rd32(std::span<const u8>(img), 0x4858)),
                          [&] { return "rng h=" + std::to_string(h); });
            for (u32 i = 0; i < 8; i++)
                if (ee.r32(0x6000 + 4 * i) != rd32(std::span<const u8>(img), 0x6000 + 4 * i)) {
                    ctx.expect_eq(u64(ee.r32(0x6000 + 4 * i)),
                                  u64(rd32(std::span<const u8>(img), 0x6000 + 4 * i)),
                                  [&] { return "out h=" + std::to_string(h); });
                    break;
                }
        }
    }
}

DIFF_TEST(fight_ai_candidate_pick_1c5e68,
          "fn_001C5E68 vs t4r::fight::ai_candidate_pick_1c5e68") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf);
        seed_move_list(ee, ctx.rng);
        ee.w32(kSelf + 0xC0, 0x5200); // block: +0xC is the entry table
        ee.w32(kAi + 0x3C4, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 3)));
        for (u32 i = 0; i < 10; i++) {
            const u32 req = 0x5C00 + 0x20 * i;
            queue_stub_reqs(ee, ctx.rng, req);
            ee.w32((i < 4 ? 0x5300u + 0x14 * i : 0x5500u + 0x14 * (i - 4)) + 4, req);
        }
        ee.w32(kSelf + 0x40, 0);
        static constexpr u16 kPool[] = {0xE8,  0xCDC, 0x126, 0xD3A, 0x306, 0xF8F, 0xF7,
                                        0x18A, 0x310F, 0x9D0C, 0x9D1B, 0xFC,
                                        0x3D61, 0x2597, 0x2599, 0x6CEC, 0xCD75,
                                        0x0,   0x1000, 0x7FFF};
        for (u32 i = 0; i < 4; i += 2)
            ee.w16(0x5300 + 0x14 * i + 8, u16(kPool[u32(ctx.rng.range(0, 19))] - 1));
        for (u32 i = 0; i < 6; i++)
            ee.w16(0x5500 + 0x14 * i + 8, u16(kPool[u32(ctx.rng.range(0, 19))] - 1));
        // The pick's own gates and the second LCG's global.
        ee.w32(kAi + 0xF4, u32(ctx.rng.chance(0.15) ? -1 : ctx.rng.range(0, 5)));
        ee.w16(kAi + 0x346, u16(ctx.rng.range(0, 8)));
        ee.w16(kAi + 0x34C, u16(ctx.rng.range(-1, 0x1000)));
        ee.w32(0x3569D8, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        for (u32 i = 0; i < 8; i++) // candidate buffer garbage
            ee.w32(0x6000 + 4 * i, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001C5E68, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(r.v0.lo),
            u64(u32(fight::ai_candidate_pick_1c5e68(std::span<u8>(port), kAi, kSelf, kSelf,
                                                    0x6000, queue_req_cb))),
            [&] { return "return"; });
        // The original keeps its candidate buffer on its own stack (above kRam); the port
        // uses 0x6000, which the original never touches. The pick's choice shows up in
        // AI+0x120, so restoring the buffer loses no coverage.
        std::copy(base.begin() + 0x6000, base.begin() + 0x6020, port.begin() + 0x6000);
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_move_select_1c47e0,
          "fn_001C47E0 vs t4r::fight::ai_move_select_1c47e0") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        seed_move_list(ee, ctx.rng);
        ee.w32(kSelf + 0xC0, 0x5200); // block: +0xC is the entry table
        ee.w16(kSelf + 0x94, u16(ctx.rng.range(0, 0x50)));
        ee.w32(kAi + 0x3C4, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 3)));
        // Requirement lists for the four entries and six sub-entries of seed_move_list;
        // queue_stub_reqs draws ids from 0..0x106, so 0x5A..0x5D appear at random.
        for (u32 i = 0; i < 10; i++) {
            const u32 req = 0x5C00 + 0x20 * i;
            queue_stub_reqs(ee, ctx.rng, req);
            ee.w32((i < 4 ? 0x5300u + 0x14 * i : 0x5500u + 0x14 * (i - 4)) + 4, req);
            // Bias some lists to {0x5D} so the 0x5D arm and the install path get hit.
            if (ctx.rng.chance(0.45)) {
                ee.w16(req, 0x5D);
                ee.w16(req + 2, 0);
                ee.w16(req + 4, 0x107);
            }
        }
        ee.w32(kSelf + 0x40, 0);
        static constexpr u16 kPool[] = {0xE8,  0xCDC, 0x126, 0xD3A, 0x306, 0xF8F, 0xF7,
                                        0x18A, 0x310F, 0x9D0C, 0x9D1B, 0xFC,
                                        0x3D61, 0x2597, 0x2599, 0x6CEC, 0xCD75,
                                        0x0,   0x1000, 0x7FFF};
        for (u32 i = 0; i < 4; i += 2) {
            ee.w16(0x5300 + 0x14 * i + 8, u16(kPool[u32(ctx.rng.range(0, 19))] - 1));
            // Some plain heads >= 0x8005 so the install path is exercised; the sequence
            // table base at hdr+0x12C keeps the computed sequence address inside the ram.
            if (ctx.rng.chance(0.3))
                ee.w16(0x5300 + 0x14 * i, u16(ctx.rng.range(0x8005, 0x800F)));
        }
        ee.w32(0x5000 + 0x12C, 0x40128);
        for (u32 i = 0; i < 6; i++)
            ee.w16(0x5500 + 0x14 * i + 8, u16(kPool[u32(ctx.rng.range(0, 19))] - 1));
        for (u32 i = 0; i < 16; i++) // candidate buffer garbage
            ee.w32(0x6000 + 4 * i, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001C47E0, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo),
                      u64(u32(fight::ai_move_select_1c47e0(std::span<u8>(port), kAi, kSelf,
                                                           0x6000))),
                      [&] { return "return"; });
        // The original keeps its buffer on its own stack (above kRam); the choice is pinned
        // by the return value and the install writes.
        std::copy(base.begin() + 0x6000, base.begin() + 0x6040, port.begin() + 0x6000);
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_move_request_1c5f68,
          "fn_001C5F68 vs t4r::fight::ai_move_request_1c5f68") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf); // core
        seed_move_list(ee, ctx.rng);
        ee.w32(kSelf + 0xC0, 0x5200);
        ee.w16(kSelf + 0x94, u16(ctx.rng.range(0, 0x50)));
        // The context state id the predicates read: lhu(block + 0x14).
        ee.w16(0x5200 + 0x14,
               u16(ctx.rng.chance(0.6) ? ctx.rng.range(0xCF3F, 0xCF89) : ctx.rng.range(0, 0xFFFF)));
        // Behaviour mode, queued-move state and gates.
        static constexpr s32 kModes[] = {-2, -1, 0, 0, 1, 1, 2};
        ee.w16(kSelf + 0x14C, u16(kModes[u32(ctx.rng.range(0, 6))] & 0xFFFF));
        ee.w32(kAi + 0xF4, u32(ctx.rng.chance(0.15) ? -1 : ctx.rng.range(0, 5)));
        ee.w32(kAi + 0x100,
               ctx.rng.chance(0.5) ? 0x5200u : u32(ctx.rng.range(0, 0x7FFFFFFF)));
        ee.w32(kAi + 0x11C, ctx.rng.chance(0.4) ? u32(s16(ee.r16(kSelf + 0x94)))
                                                : u32(ctx.rng.range(-1, 0x60)));
        ee.w32(kAi + 0x120, 0x5500u + 0x14u * u32(ctx.rng.range(0, 5)));
        ee.w16(kAi + 0x34A, u16(ctx.rng.range(-4, 0x2000)));
        ee.w16(kAi + 0x346, u16(ctx.rng.range(0, 8)));
        ee.w16(kAi + 0x34C, u16(ctx.rng.range(-1, 0x1000)));
        ee.w32(0x35601C, u32(ctx.rng.range(0, 1)));
        ee.w32(0x3569D8, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        ee.w32(kAi + 0x3C4, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 3)));
        for (u32 i = 0; i < 10; i++) {
            const u32 req = 0x5C00 + 0x20 * i;
            queue_stub_reqs(ee, ctx.rng, req);
            ee.w32((i < 4 ? 0x5300u + 0x14 * i : 0x5500u + 0x14 * (i - 4)) + 4, req);
            if (ctx.rng.chance(0.45)) {
                ee.w16(req, 0x5D);
                ee.w16(req + 2, 0);
                ee.w16(req + 4, 0x107);
            }
        }
        ee.w32(kSelf + 0x40, 0);
        static constexpr u16 kPool[] = {0xE8,  0xCDC, 0x126, 0xD3A, 0x306, 0xF8F, 0xF7,
                                        0x18A, 0x310F, 0x9D0C, 0x9D1B, 0xFC,
                                        0x3D61, 0x2597, 0x2599, 0x6CEC, 0xCD75,
                                        0x0,   0x1000, 0x7FFF};
        for (u32 i = 0; i < 4; i += 2) {
            ee.w16(0x5300 + 0x14 * i + 8, u16(kPool[u32(ctx.rng.range(0, 19))] - 1));
            if (ctx.rng.chance(0.3))
                ee.w16(0x5300 + 0x14 * i, u16(ctx.rng.range(0x8005, 0x800F)));
        }
        ee.w32(0x5000 + 0x12C, 0x40128);
        for (u32 i = 0; i < 6; i++)
            ee.w16(0x5500 + 0x14 * i + 8, u16(kPool[u32(ctx.rng.range(0, 19))] - 1));
        for (u32 i = 0; i < 16; i++) // scratch buffer garbage
            ee.w32(0x6000 + 4 * i, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001C5F68, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(r.v0.lo),
            u64(u32(fight::ai_move_request_1c5f68(std::span<u8>(port), kAi, kSelf, kSelf, 0x6000,
                                                  queue_req_cb))),
            [&] { return "return"; });
        std::copy(base.begin() + 0x6000, base.begin() + 0x6040, port.begin() + 0x6000);
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_state_set_1c53c8, "fn_001C53C8 vs t4r::fight::ai_state_set_1c53c8") {
    ctx.iterations = 1;
    ctx.ee.reset();
    Ee& ee = ctx.ee;
    ee.w32(0x356180, kSelf);
    ee.w32(kSelf + 0xC0, 0x4000);
    std::vector<u8> port(kRam);
    ee.read_bytes(0, port.data(), kRam);
    for (u32 id = 0; id <= 0xFFFF; id++) {
        ee.w16(0x4014, u16(id));
        port[0x4014] = u8(id);
        port[0x4015] = u8(id >> 8);
        const u64 orig = ee.call(0x001C53C8, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(fight::ai_state_set_1c53c8(std::span<u8>(port), kSelf))),
                      [&] { return "id=" + std::to_string(id); });
    }
}

DIFF_TEST(fight_ai_state_set_1c5470, "fn_001C5470 vs t4r::fight::ai_state_set_1c5470") {
    ctx.iterations = 1;
    ctx.ee.reset();
    Ee& ee = ctx.ee;
    ee.w32(0x356180, kSelf);
    ee.w32(kSelf + 0xC0, 0x4000);
    std::vector<u8> port(kRam);
    ee.read_bytes(0, port.data(), kRam);
    for (u32 id = 0; id <= 0xFFFF; id++) {
        ee.w16(0x4014, u16(id));
        port[0x4014] = u8(id);
        port[0x4015] = u8(id >> 8);
        const u64 orig = ee.call(0x001C5470, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(fight::ai_state_set_1c5470(std::span<u8>(port), kSelf))),
                      [&] { return "id=" + std::to_string(id); });
    }
}

DIFF_TEST(fight_ai_mode_gate_1d0da0, "fn_001D0DA0 vs t4r::fight::ai_mode_gate_1d0da0") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        const u32 modes[5] = {0u, 0x607u, 1u, 0x606u, 0xFFFFu};
        ee.w16(kAi + 0x328, u16(modes[u32(ctx.rng.range(0, 4))]));
        ee.w32(kAi + 0x2A0, u32(ctx.rng.range(-2, 3)) == 0 ? u32(ctx.rng.range(-100, 100))
                                                           : u32(ctx.rng.range(0, 0x7FFFFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001D0DA0, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(u32(fight::ai_mode_gate_1d0da0(std::span<u8>(port), kAi))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_context_count_1d3528, "fn_001D3528 vs t4r::fight::ai_context_count_1d3528") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x356180, kSelf); // core
        // Game mode: demo (9 + sub 4), 7, 8, or a normal mode.
        const u32 modes[5] = {9u, 7u, 8u, 0u, 3u};
        const u32 mode = modes[u32(ctx.rng.range(0, 4))];
        ee.w32(0x2A8BF8, mode);
        ee.w32(0x357D38, mode == 9 ? u32(ctx.rng.chance(0.5) ? 4 : 1) : 4u);
        ee.w32(kSelf + 0xC0, 0x4000);
        ee.w8(0x4030, u8(ctx.rng.chance(0.75) ? ctx.rng.range(1, 255) : 0));
        for (u32 i = 0; i < 0x14; i++)
            ee.w32(kAi + 0x2C0 + 4 * i,
                   u32(ctx.rng.chance(0.3) ? 0x4000 : ctx.rng.range(0, 0x7FFFFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001D3528, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo),
                      u64(u32(fight::ai_context_count_1d3528(std::span<u8>(port), kAi, kSelf))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_direction_pick_1d2ae0, "fn_001D2AE0 vs t4r::fight::ai_direction_pick_1d2ae0") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf + 0x800); // core
        const u32 core = kSelf + 0x800;
        // -1 decides the flag; 0/1 install the two sequences at 0x30C520/0x30C528 directly.
        const s32 param = ctx.rng.chance(0.7) ? -1 : s32(ctx.rng.range(0, 1));
        ee.w32(kAi + 0x40C, u32(ctx.rng.range(0, 1)));
        ee.w32(kAi + 0x410, u32(ctx.rng.range(0, 1)));
        ee.w16(kAi + 0x41C, u16(ctx.rng.range(-40, 40)));
        ee.w16(kAi + 0x41E, u16(ctx.rng.range(-40, 40)));
        // Face distance: around the 0x101/0x7EFE boundaries and mid-range.
        const u32 dists[5] = {0x100u, 0x101u, 0x1000u, 0x80FEu, 0x80FFu};
        ee.w16(core + 0x80, u16(dists[u32(ctx.rng.range(0, 4))]));
        ee.w32(kSelf + 0xDA8, u32(ctx.rng.range(-5, 5)));
        ee.w32(core + 0xDA8, u32(ctx.rng.range(-5, 5)));
        ee.w32(0x3569D8, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001D2AE0, {Arg::integer(param)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo),
                      u64(s64(fight::ai_direction_pick_1d2ae0(std::span<u8>(port), kAi, kSelf,
                                                              core, param))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_queue_behaviour_1cafc0, "fn_001CAFC0 vs t4r::fight::ai_queue_behaviour_1cafc0") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 core = kSelf + 0x800;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, core);
        ee.w32(0x304B94, 0x4800);
        // LCG state; sometimes forced so that (r + pick-state) & 0x7FFF == 0 (the 0x31F
        // staging path) or (r & 0xFFF) % 50 == 0 (the 0x412 first path).
        u32 st = u32(ctx.rng.range(0, 0x7FFFFFFF));
        const auto lcg = [](u32 s) { return u32(u64(s) * 0x41C64E6Dull + 0x3039ull); };
        if (ctx.rng.chance(0.2))
            while ((lcg(st) & 0xFFFu) % 50u != 0)
                st = u32(ctx.rng.range(0, 0x7FFFFFFF));
        ee.w32(0x4858, st);
        ee.w32(0x3569D8, ctx.rng.chance(0.25) ? u32((0x8000u - (lcg(st) & 0x7FFFu)) & 0x7FFFu)
                                              : u32(ctx.rng.range(0, 0x7FFFFFFF)));
        // Float gate at 0x357858: below, at, above the 0xB86 limit; negative; +Inf.
        const u32 gates[6] = {0x41B00000u, 0x45930000u, 0x45B86000u, 0x42C80000u, 0xC0000000u,
                              0x7F800000u};
        ee.w32(0x357858, gates[u32(ctx.rng.range(0, 5))]);
        static constexpr u32 kStates[] = {0x31Fu, 0x10Fu, 0x217u, 0x412u, 0x706u, 1u, 0x500u};
        ee.w32(kAi + 0x330, kStates[u32(ctx.rng.range(0, 6))]);
        ee.w32(kAi + 0x29C, u32(ctx.rng.range(0, 1)));
        ee.w32(kAi + 0x2AC, u32(ctx.rng.range(0, 1)));
        ee.w32(kAi + 0x1C, u32(ctx.rng.range(0, 5)));
        ee.w32(kAi + 0x2C, ctx.rng.chance(0.3) ? u32(-71 - ctx.rng.range(0, 4))
                                               : u32(ctx.rng.range(0, 100)));
        ee.w32(kAi + 0x3C4, u32(ctx.rng.range(0, 2)));
        const u16 c8s[3] = {0x2821, 0x3029, 1};
        ee.w16(kSelf + 0xC8, c8s[u32(ctx.rng.range(0, 2))]);
        ee.w32(core + 0xC0, 0x4000);
        ee.w16(core + 0x94, u16(ctx.rng.range(-8, 260)));
        ee.w8(0x4030, u8(ctx.rng.range(0, 255)));
        // Context state id for the 0x1C5470 check on the 0x10F path.
        ee.w16(0x4014, ctx.rng.chance(0.5) ? 0xA95F : u16(ctx.rng.range(0, 0x8000)));
        // Demo mode (0x10F path and the context count gate).
        ee.w32(0x2A8BF8, u32(ctx.rng.chance(0.3) ? 9 : 0));
        ee.w32(0x357D38, u32(ctx.rng.range(0, 1)) == 0 ? 4u : 0u);
        for (u32 i = 0; i < 0x14; i++)
            ee.w32(kAi + 0x2C0 + 4 * i, u32(ctx.rng.chance(0.3) ? 0x4000 : 0x9999));
        // Action queue: entries pointing at sub blocks and action halfwords.
        ee.w32(kAi + 0xA4, u32(ctx.rng.range(0, 6)));
        for (u32 i = 0; i < 8; i++) {
            const u32 sub = 0x5000 + 0x40 * i, act = 0x5800 + 8 * i;
            ee.w16(fight::kAiQueue + 12 * i, 0);
            ee.w32(fight::kAiQueue + 12 * i + 4, sub);
            ee.w32(fight::kAiQueue + 12 * i + 8, act);
            ee.w32(sub + 4, ctx.rng.chance(0.3) ? 0x1052u : u32(ctx.rng.range(0, 0x10000)));
            ee.w8(sub + 0x30, u8(ctx.rng.range(0, 1)));
            ee.w16(act, ctx.rng.chance(0.4) ? 0x8002 : u16(ctx.rng.range(0, 0x100)));
        }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001CAFC0, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(s64(s32(r.v0.lo))),
            u64(s64(fight::ai_queue_behaviour_1cafc0(std::span<u8>(port), kAi, kSelf, core))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_flag_hit_1c9f58, "fn_001C9F58 vs t4r::fight::ai_flag_hit_1c9f58") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 sub = 0x5000;
        ee.w32(sub + 8, (u32(ctx.rng.range(0, 0xFFFF)) << 16) |
                            u32(ctx.rng.chance(0.3) ? 0x400000 : 0));
        const u32 idx = u32(ctx.rng.range(0, 0x2000)), sel = u32(ctx.rng.range(0, 2));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r =
            ee.call(0x001C9F58, {Arg::ptr(sub), Arg::integer(s64(idx)), Arg::integer(s64(sel))});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(u32(fight::ai_flag_hit_1c9f58(std::span<u8>(port), sub, idx, sel))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_req_chain_first_1a43a0, "fn_001A43A0 vs t4r::fight::ai_req_chain_first_1a43a0") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 sub = 0x5000, list = 0x5200;
        ee.w32(sub + 0x18, list);
        const int n = int(ctx.rng.range(1, 4));
        for (int k = 0; k < n; k++) {
            const u32 reqs = 0x5400 + 0x40 * u32(k);
            if (k == n - 1) // the terminator node: empty chain always passes
                ee.w16(reqs, 0x107);
            else
                queue_stub_reqs(ee, ctx.rng, reqs);
            ee.w32(list + 0xC * u32(k), reqs);
            ee.w16(list + 0xC * u32(k) + 4, u16(ctx.rng.range(-3, 3)));
        }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001A43A0, {Arg::ptr(kSelf), Arg::ptr(kSelf), Arg::ptr(sub)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo),
                      u64(fight::ai_req_chain_first_1a43a0(std::span<u8>(port), kSelf, kSelf, sub,
                                                           queue_req_cb)),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

namespace {

// Seed a queue entry at `entry` with a sub block for the 0x1CAAA8 callback tests.
void seed_aaa8_entry(Ee& ee, Rng& rng, u32 entry, u32 sub, u32 list, u32 reqbase) {
    ee.w32(entry + 4, sub);
    ee.w32(sub + 8, (u32(rng.range(0, 0xFFFF)) << 16) | u32(rng.chance(0.2) ? 0x400000 : 0));
    u32 flags = u32(rng.range(0, 0x10000));
    if (rng.chance(0.2))
        flags |= 0x00800000u;
    if (rng.chance(0.2))
        flags |= 0x80000000u; // not checked: must not affect the result
    if (rng.chance(0.2))
        flags |= 0x8000000u;
    if (rng.chance(0.2))
        flags |= 0x20000u;
    ee.w32(sub + 4, flags);
    ee.w8(sub + 0x30, u8(rng.range(0, 5)));
    ee.w8(sub + 0x1D, u8(rng.range(0, 1)));
    ee.w32(sub + 0x18, list);
    const int n = int(rng.range(1, 3));
    for (int k = 0; k < n; k++) {
        const u32 reqs = reqbase + 0x40 * u32(k);
        if (k == n - 1)
            ee.w16(reqs, 0x107);
        else
            queue_stub_reqs(ee, rng, reqs);
        ee.w32(list + 0xC * u32(k), reqs);
        ee.w16(list + 0xC * u32(k) + 4, u16(rng.range(-3, 3)));
    }
}

} // namespace

DIFF_TEST(fight_ai_entry_test_1caaa8, "fn_001CAAA8 vs t4r::fight::ai_entry_test_1caaa8") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf);
        ee.w32(kAi + 0x298, u32(ctx.rng.range(0, 6)));
        ee.w32(kAi + 0x18, u32(ctx.rng.range(0, 0x100)));
        seed_aaa8_entry(ee, ctx.rng, 0x5000, 0x5100, 0x5200, 0x5400);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001CAAA8, {Arg::ptr(0x5000)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(r.v0.lo),
            u64(u32(fight::ai_entry_test_1caaa8(std::span<u8>(port), kAi, kSelf, kSelf, 0x5000,
                                                queue_req_cb))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_queue_scan_1d1ee8, "fn_001D1EE8 vs t4r::fight::ai_queue_scan_1d1ee8") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf);
        ee.w32(kAi + 0x298, u32(ctx.rng.range(0, 6)));
        ee.w32(kAi + 0x18, u32(ctx.rng.range(0, 0x100)));
        ee.w32(kAi + 0xA4, u32(ctx.rng.range(0, 6)));
        ee.w32(kAi + 0xA8, u32(ctx.rng.range(0, 0x1000)));
        for (u32 i = 0; i < 6; i++) {
            ee.w16(fight::kAiQueue + 12 * i,
                   u16(ctx.rng.chance(0.3) ? 1 : (ctx.rng.chance(0.3) ? -1 : 0)));
            ee.w32(fight::kAiQueue + 12 * i + 8, 0x5800 + 8 * i);
            seed_aaa8_entry(ee, ctx.rng, fight::kAiQueue + 12 * i, 0x5100 + 0x40 * i,
                            0x5300 + 0x40 * i, 0x5A00 + 0x200 * i);
        }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001D1EE8, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(s64(s32(r.v0.lo))),
            u64(s64(fight::ai_queue_scan_1d1ee8(std::span<u8>(port), kAi, kSelf, kSelf,
                                                queue_req_cb))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_self_scripted_1b3f80, "fn_001B3F80 vs t4r::fight::ai_self_scripted_1b3f80") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357D44, u32(ctx.rng.chance(0.3) ? 0x13 : ctx.rng.range(0, 0x20)));
        ee.w32(0x357830, u32(ctx.rng.chance(0.3) ? 0x15 : ctx.rng.range(0, 0x20)));
        ee.w32(0x3577F8, ctx.rng.chance(0.3) ? kSelf : u32(ctx.rng.range(0, 0x10000)));
        // The block is lw 0x2A9420 unless lbu(block + 0x19D) is set, then lw 0x2A9424.
        ee.w32(0x2A9420, 0x4A00);
        ee.w8(0x4A00 + 0x19D, u8(ctx.rng.range(0, 1)));
        ee.w32(0x4A68, ctx.rng.chance(0.4) ? kSelf : u32(ctx.rng.range(0, 0x10000)));
        ee.w32(0x2A9424, 0x4900);
        ee.w32(0x4968, ctx.rng.chance(0.4) ? kSelf : u32(ctx.rng.range(0, 0x10000)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001B3F80, {Arg::ptr(kSelf)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(s64(s32(r.v0.lo))), u64(s64(fight::ai_self_scripted_1b3f80(std::span<u8>(port), kSelf))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_context_gate_1c5088, "fn_001C5088 vs t4r::fight::ai_context_gate_1c5088") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        // The original reads self from the global 0x35617C, no argument.
        ee.w32(0x35617C, kSelf);
        ee.w32(kSelf + 0xC0, 0x4100);
        // Hit the boundaries around 0xAA9C and 0xAA9F as well as random values.
        u16 x;
        if (ctx.rng.chance(0.6))
            x = u16(0xAA9C + ctx.rng.range(-2, 3));
        else
            x = u16(ctx.rng.range(0, 0xFFFF));
        ee.w16(0x4114, x);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001C5088, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(s64(s32(r.v0.lo))), u64(s64(fight::ai_context_gate_1c5088(std::span<u8>(port)))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_behavior_1d1f08, "fn_001D1F08 vs t4r::fight::ai_behavior_1d1f08") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 core = kSelf + 0x800;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, core);
        ee.w32(0x304B94, 0x4800);
        ee.w32(0x4858, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        ee.w32(0x3569D8, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        // Demo mode and the entry gate.
        ee.w32(0x2A8BF8, u32(ctx.rng.chance(0.3) ? 9 : 0));
        ee.w32(0x357D38, u32(ctx.rng.range(0, 1)) == 0 ? 4u : 0u);
        ee.w16(kAi + 0x428, u16(ctx.rng.chance(0.5) ? 0x1C71 : 0x1000));
        ee.w32(kAi + 0x42C, u32(ctx.rng.range(0, 2)));
        ee.w16(core + 0x14C, u16(ctx.rng.range(0, 2)));
        // Scripted-self gate (0x1B3F80) inputs.
        ee.w32(0x357D44, u32(ctx.rng.chance(0.3) ? 0x13 : 0));
        ee.w32(0x357830, u32(ctx.rng.chance(0.3) ? 0x15 : 0));
        ee.w32(0x3577F8, ctx.rng.chance(0.3) ? kSelf : 0x9999u);
        ee.w32(0x2A9420, 0x4A00);
        ee.w8(0x4A00 + 0x19D, u8(ctx.rng.range(0, 1)));
        ee.w32(0x4A68, ctx.rng.chance(0.3) ? kSelf : 0x7777u);
        ee.w32(0x2A9424, 0x4900);
        ee.w32(0x4968, ctx.rng.chance(0.3) ? kSelf : 0x8888u);
        ee.w16(kSelf + 0x2E4, u16(ctx.rng.chance(0.5) ? 0x10 : 0x60));
        // AI gates.
        ee.w32(kAi + 0x29C, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x2B0, u32(ctx.rng.chance(0.3) ? -1 : ctx.rng.range(0, 5)));
        ee.w32(kAi + 0x1C, u32(ctx.rng.range(0, 6)));
        ee.w32(kAi + 0xDC, u32(ctx.rng.range(0, 2)));
        ee.w16(kAi + 0x360, u16(ctx.rng.range(-1, 0x1000)));
        ee.w32(kAi + 0x298, u32(ctx.rng.range(0, 0x22)));
        ee.w32(kAi + 0x74, u32(ctx.rng.range(0, 2)));
        ee.w16(kAi + 0x328, u16(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x2A0, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0xE8, u32(ctx.rng.range(0, 2)));
        ee.w16(kAi + 0x364, u16(ctx.rng.range(-1, 0x1000)));
        ee.w16(kAi + 0x35E, u16(ctx.rng.range(-1, 0x1000)));
        ee.w32(kAi + 0x3C4, u32(ctx.rng.range(0, 4)));
        ee.w32(kAi + 0x320,
               u32(ctx.rng.range(0, 0x100)) | u32(ctx.rng.chance(0.3) ? 0x00400000 : 0));
        ee.w32(kAi + 0x8C, u32(ctx.rng.range(0, 100)));
        ee.w32(kAi + 0x40C, 0);
        ee.w32(kAi + 0x410, 0);
        // self / core inputs.
        ee.w16(kSelf + 0x82, u16(ctx.rng.range(-1, 0x6000)));
        ee.w16(kSelf + 0x88, u16(ctx.rng.range(0, 2)));
        ee.w16(kSelf + 0xC8, u16(ctx.rng.range(0, 2)));
        ee.w16(core + 0x82, u16(ctx.rng.range(-1, 0x6000)));
        // Contexts: core+0xC0 (state-set gates, queue behaviour) and self+0xC0 (0x1C5088).
        ee.w32(core + 0xC0, 0x4000);
        ee.w16(0x4014, ctx.rng.chance(0.5) ? 0xA95F : u16(ctx.rng.range(0, 0x8000)));
        ee.w32(kSelf + 0xC0, 0x4100);
        const u16 c5[4] = {0xAA9D, 0xAA9E, 0xAA9F, 1};
        ee.w16(0x4114, c5[u32(ctx.rng.range(0, 3))]);
        ee.w16(core + 0x94, u16(ctx.rng.range(-8, 260)));
        ee.w8(0x4030, u8(ctx.rng.range(0, 255)));
        // Queue behaviour (0x1CAFC0) inputs.
        const u32 gates[6] = {0x41B00000u, 0x45930000u, 0x45B86000u, 0x42C80000u, 0xC0000000u,
                              0x7F800000u};
        ee.w32(0x357858, gates[u32(ctx.rng.range(0, 5))]);
        static constexpr u32 kStates[] = {0x31Fu, 0x10Fu, 0x217u, 0x412u, 0x706u, 1u, 0x500u};
        ee.w32(kAi + 0x330, kStates[u32(ctx.rng.range(0, 6))]);
        ee.w32(kAi + 0x2AC, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x2C, ctx.rng.chance(0.3) ? u32(-71 - ctx.rng.range(0, 4))
                                               : u32(ctx.rng.range(0, 100)));
        for (u32 i = 0; i < 0x14; i++)
            ee.w32(kAi + 0x2C0 + 4 * i, u32(ctx.rng.chance(0.3) ? 0x4000 : 0x9999));
        // Action queue for the scans and the pick.
        ee.w32(kAi + 0xA4, u32(ctx.rng.range(0, 6)));
        ee.w32(kAi + 0xA8, u32(ctx.rng.range(0, 0x1000)));
        for (u32 i = 0; i < 6; i++) {
            ee.w16(fight::kAiQueue + 12 * i, ctx.rng.chance(0.3) ? 1 : 0);
            ee.w32(fight::kAiQueue + 12 * i + 8, 0x5800 + 8 * i);
            seed_aaa8_entry(ee, ctx.rng, fight::kAiQueue + 12 * i, 0x5100 + 0x40 * i,
                            0x5300 + 0x40 * i, 0x5A00 + 0x200 * i);
            ee.w32(0x5100 + 0x40 * i + 4, ctx.rng.chance(0.3) ? 0x1052u
                                                              : u32(ctx.rng.range(0, 0x10000)));
            ee.w8(0x5100 + 0x40 * i + 0x30, u8(ctx.rng.range(0, 1)));
            ee.w16(0x5800 + 8 * i, ctx.rng.chance(0.4) ? 0x8002 : u16(ctx.rng.range(0, 0x100)));
        }
        // Half the samples lean toward the 0x1D20EC rand tail (the 0x1C5088 gate false, the 0x35E
        // draw passing, AI+0x298 in 9..11, self+0x82 < 0x4000, bit 22 clear, AI+0x1C 0..2), which
        // the uniform draws above almost never reach (its AI+0x1C < 2 exit returns 0).
        if (ctx.rng.chance(0.5)) {
            ee.w16(0x4114, ctx.rng.chance(0.7) ? 1 : c5[u32(ctx.rng.range(0, 2))]);
            ee.w16(kAi + 0x35E, 0x1000);
            ee.w32(kAi + 0x298, u32(ctx.rng.range(9, 11)));
            ee.w16(kSelf + 0x82, u16(ctx.rng.range(0, 0x3FFF)));
            ee.w32(kAi + 0x320, ee.r32(kAi + 0x320) & ~0x00400000u);
            ee.w32(kAi + 0x1C, u32(ctx.rng.range(0, 2)));
        }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001D1F08, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(s64(s32(r.v0.lo))),
            u64(s64(fight::ai_behavior_1d1f08(std::span<u8>(port), kAi, kSelf, core,
                                              queue_req_cb))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}


DIFF_TEST(fight_ai_move_select_1ce380, "fn_001CE380 vs t4r::fight::ai_move_select_1ce380") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    // Move ids that hit the special gate classes (the id is entry+8 + lh self+0x40 * 0xC00 + 1).
    static constexpr u16 kClassIds[] = {0xFD, 0x3D62, 0x6352, 0xE9, 0xF8, 0x3110, 0x127, 0x139,
                                        0x18B, 0x307, 0xCDD, 0x2598, 0x259A, 0x30EF, 0x3CE2};
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 core = kSelf + 0x800;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, core);
        ee.w32(0x304B94, 0x4800);
        ee.w32(0x4858, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        ee.w32(0x3569D8, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        // Demo and scripted-self gates (same inputs as 0x1D1F08).
        ee.w32(0x2A8BF8, u32(ctx.rng.chance(0.3) ? 9 : 0));
        ee.w32(0x357D38, ctx.rng.chance(0.5) ? 4u : 0u);
        ee.w16(kAi + 0x428, u16(ctx.rng.chance(0.5) ? 0x1C71 : 0x1000));
        ee.w32(kAi + 0x42C, u32(ctx.rng.range(0, 2)));
        ee.w16(core + 0x14C, u16(ctx.rng.range(0, 2)));
        ee.w32(0x357D44, u32(ctx.rng.chance(0.3) ? 0x13 : 0));
        ee.w32(0x357830, u32(ctx.rng.chance(0.3) ? 0x15 : 0));
        ee.w32(0x3577F8, ctx.rng.chance(0.3) ? kSelf : 0x9999u);
        ee.w32(0x2A9420, 0x4A00);
        ee.w8(0x4A00 + 0x19D, u8(ctx.rng.range(0, 1)));
        ee.w32(0x4A68, ctx.rng.chance(0.3) ? kSelf : 0x7777u);
        ee.w32(0x2A9424, 0x4900);
        ee.w32(0x4968, ctx.rng.chance(0.3) ? kSelf : 0x8888u);
        ee.w16(kSelf + 0x2E4, u16(ctx.rng.chance(0.5) ? 0x10 : 0x60));
        // Entry list and gates.
        ee.w32(kAi + 0x124, u32(ctx.rng.chance(0.15) ? 0 : ctx.rng.range(1, 5)));
        ee.w32(kAi + 0x128, u32(ctx.rng.range(0, 6)));
        ee.w32(kAi + 0x3C4, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 3)));
        ee.w16(kAi + 0x36A, u16(ctx.rng.range(-1, 0x1000)));
        ee.w16(kAi + 0x368, u16(ctx.rng.range(-1, 0x100)));
        ee.w32(kAi + 0x298, u32(ctx.rng.range(0, 0x40)));
        for (u32 i = 0; i < 4; i++)
            ee.w16(kAi + 0x33C + 2 * i, u16(ctx.rng.range(-500, 500)));
        for (const u32 off : {0x5Cu, 0x60u, 0x64u, 0x54u, 0x48u, 0x44u, 0x8Cu, 0xF4u})
            ee.w32(kAi + off, u32(ctx.rng.range(-1000, 1000)));
        ee.w16(kSelf + 0x82, u16(ctx.rng.range(-1, 0x3000)));
        ee.w16(kSelf + 0x94, u16(ctx.rng.range(0, 0x60)));
        ee.w16(kSelf + 0x40, u16(ctx.rng.chance(0.7) ? 0 : ctx.rng.range(1, 3)));
        // Moveset headers for 0x1A0250 (the diff_moveset layout) and the fire-action tables.
        auto hdr = [&](u32 h, u32 arr, u32 count) {
            ee.w32(h + 0x11c, arr);
            ee.w32(h + 0x120, count);
            for (u32 i = 0; i < 8; i++)
                ee.w32(h + 0x14 + 4 * i, u32(ctx.rng.range(0, s64(count) - 1)));
            for (u32 k = 0; k < count && 0x34 * k + 0x34 <= 0x30000; k++) {
                ee.w8(arr + 0x34 * k + 0x30,
                      u8(ctx.rng.chance(0.5) ? ctx.rng.range(1, 0xFF) : 0));
                ee.w32(arr + 0x34 * k + 8,
                       ctx.rng.chance(0.5) ? u32(0x00400000 | ctx.rng.range(0, 0xFFFF))
                                           : u32(ctx.rng.range(0, 0xFFFF)));
            }
        };
        const u32 fa = kSelf, fb = 0x12000;
        const u32 ho = 0x14000, hc = 0x15000, hp = 0x16000;
        const u32 co = u32(ctx.rng.range(1, 0x80)), cc = u32(ctx.rng.range(1, 0x80));
        const u32 cp = u32(ctx.rng.range(1, 0x80));
        hdr(ho, 0x18000, co);
        hdr(hc, 0x1A000, cc);
        hdr(hp, 0x1C000, cp);
        ee.w32(fa + 0x54, ho);
        ee.w32(fa + 0x60, fb);
        ee.w32(fa + 0xb8, ctx.rng.chance(0.5) ? ho : hc);
        ee.w32(fb + 0x54, hp);
        ee.w32(fb + 0x60, fa);
        ee.w32(fb + 0xb8, hp);
        seed_direction_globals(ee, ctx.rng);
        for (u32 i = 0; i < 4; i++)
            ee.w16(0x356188 + 2 * i, u16(ctx.rng.range(0, 0xFFFF)));
        // The six action-list entries.
        for (u32 i = 0; i < 6; i++) {
            const u32 e = 0x6000 + 0x100 * i;
            ee.w32(kAi + 0x12C + 4 * i, e);
            switch (ctx.rng.range(0, 4)) {
            case 0: ee.w16(e + 0, u16(ctx.rng.range(0x8001, 0x8002))); break;
            case 1: ee.w16(e + 0, u16(ctx.rng.range(0x8005, 0x800A))); break;
            default: ee.w16(e + 0, u16(ctx.rng.range(0, 0x3FF))); break;
            }
            ee.w16(e + 2, u16(ctx.rng.range(0, 0xFFFF)));
            const u16 mid = ctx.rng.chance(0.6)
                                ? kClassIds[u32(ctx.rng.range(0, std::size(kClassIds) - 1))]
                                : u16(ctx.rng.range(0, 0x7FFF));
            ee.w16(e + 8, mid);
            ee.w8(e + 0x10, u8(ctx.rng.range(0, 0x60)));
            ee.w8(e + 0x11, u8(ctx.rng.range(0, 0x60)));
            const u32 req = 0x5C00 + 0x20 * i;
            queue_stub_reqs(ee, ctx.rng, req);
            ee.w32(e + 4, req);
        }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CE380, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(s64(s32(r.v0.lo))),
            u64(s64(fight::ai_move_select_1ce380(std::span<u8>(port), kAi, kSelf, core,
                                                 queue_req_cb))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}


// Shared seeding for the 0x1CEC80/0x1CF5C8 sibling selects: moveset headers whose
// records carry the fields the selects read (byte 0x30, halfword 4, words 4 and 8).
void seed_select144_headers(Ee& ee, Rng& rng, u32 ho, u32 hc, u32 hp, u32 co, u32 cc, u32 cp) {
    auto hdr = [&](u32 h, u32 arr, u32 count) {
        ee.w32(h + 0x11c, arr);
        ee.w32(h + 0x120, count);
        for (u32 i = 0; i < 8; i++)
            ee.w32(h + 0x14 + 4 * i, u32(rng.range(0, s64(count) - 1)));
        for (u32 k = 0; k < count && 0x34 * k + 0x34 <= 0x30000; k++) {
            ee.w8(arr + 0x34 * k + 0x30, u8(rng.chance(0.5) ? rng.range(1, 0xFF) : 0));
            const u32 r4 = rng.chance(0.4) ? u32(rng.chance(0.5) ? 0x10F : 0x51F)
                                           : u32(rng.range(0, 0xFFFF));
            ee.w32(arr + 0x34 * k + 4, r4 | (rng.chance(0.3) ? 0x80000u : 0u));
            ee.w32(arr + 0x34 * k + 8, u32(rng.range(0, 0x3FFFFF)));
        }
    };
    hdr(ho, 0x18000, co);
    hdr(hc, 0x1A000, cc);
    hdr(hp, 0x1C000, cp);
}

// Common gates and self fields for the sibling selects (same shape as the 0x1CE380 test).
void seed_select_siblings_common(Ee& ee, Rng& rng, u32 self, u32 core) {
    ee.w32(0x356178, kAi);
    ee.w32(0x35617C, self);
    ee.w32(0x356180, core);
    ee.w32(0x304B94, 0x4800);
    ee.w32(0x4858, u32(rng.range(0, 0x7FFFFFFF)));
    ee.w32(0x3569D8, u32(rng.range(0, 0x7FFFFFFF)));
    ee.w32(0x2A8BF8, u32(rng.chance(0.3) ? 9 : 0));
    ee.w32(0x357D38, rng.chance(0.5) ? 4u : 0u);
    ee.w16(kAi + 0x428, u16(rng.chance(0.5) ? 0x1C71 : 0x1000));
    ee.w32(kAi + 0x42C, u32(rng.range(0, 2)));
    ee.w16(core + 0x14C, u16(rng.range(0, 2)));
    ee.w32(0x357D44, u32(rng.chance(0.3) ? 0x13 : 0));
    ee.w32(0x357830, u32(rng.chance(0.3) ? 0x15 : 0));
    ee.w32(0x3577F8, rng.chance(0.3) ? self : 0x9999u);
    ee.w32(0x2A9420, 0x4A00);
    ee.w8(0x4A00 + 0x19D, u8(rng.range(0, 1)));
    ee.w32(0x4A68, rng.chance(0.3) ? self : 0x7777u);
    ee.w32(0x2A9424, 0x4900);
    ee.w32(0x4968, rng.chance(0.3) ? self : 0x8888u);
    ee.w16(self + 0x2E4, u16(rng.chance(0.5) ? 0x10 : 0x60));
    ee.w32(kAi + 0x3C4, rng.chance(0.5) ? 0u : u32(rng.range(1, 3)));
    ee.w32(kAi + 0x298, u32(rng.range(0, 0x40)));
    ee.w16(self + 0x82, u16(rng.range(-1, 0x4000)));
    ee.w16(self + 0x94, u16(rng.range(0, 0x60)));
    ee.w16(self + 0x40, u16(rng.chance(0.7) ? 0 : rng.range(1, 3)));
    // Inputs of the 0x1CE298 record gate.
    ee.w16(kAi + 0x380, u16(rng.range(-1, 0x1000)));
    ee.w32(kAi + 0x18, u32(rng.range(-2, 6)));
    ee.w32(kAi + 0x7C, u32(rng.range(-5, 5)));
    ee.w32(kAi + 0x32C, u32(rng.range(0, 8)));
    ee.w8(core + 0x261, u8(rng.range(0, 1)));
    ee.w16(kAi + 8, u16(rng.range(0, 0xFFFF))); // the AI+6 button-mask source
}

// The six action-list entries at 0x6000 + 0x100*i, listed at list + 4*i.
void seed_select_siblings_entries(Ee& ee, Rng& rng, u32 list, u32 self) {
    static constexpr u16 kClassIds[] = {0xFD, 0x3D62, 0x6352, 0xE9, 0xF8, 0x3110, 0x127, 0x139,
                                        0x18B, 0x307, 0xCDD, 0x2598, 0x259A, 0x30EF, 0x3CE2};
    for (u32 i = 0; i < 6; i++) {
        const u32 e = 0x6000 + 0x100 * i;
        ee.w32(list + 4 * i, e);
        switch (rng.range(0, 4)) {
        case 0: ee.w16(e + 0, u16(rng.range(0x8001, 0x8002))); break;
        case 1: ee.w16(e + 0, u16(rng.range(0x8005, 0x800A))); break;
        default: ee.w16(e + 0, u16(rng.range(0, 0x3FF))); break;
        }
        ee.w16(e + 2, u16(rng.range(0, 0xFFFF)));
        const u16 mid = rng.chance(0.6) ? kClassIds[u32(rng.range(0, std::size(kClassIds) - 1))]
                                        : u16(rng.range(0, 0x7FFF));
        ee.w16(e + 8, mid);
        ee.w8(e + 0x10, u8(rng.range(0, 0x60)));
        ee.w8(e + 0x11, u8(rng.range(0, 0x60)));
        const u32 req = 0x5C00 + 0x20 * i;
        queue_stub_reqs(ee, rng, req);
        ee.w32(e + 4, req);
    }
}

DIFF_TEST(fight_ai_rec_gate_1ce298, "fn_001CE298 vs t4r::fight::ai_rec_gate_1ce298") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 core = ctx.rng.chance(0.5) ? 0x40000u : kSelf + 0x800;
        seed_select_siblings_common(ee, ctx.rng, kSelf, core);
        const u32 rec = 0x7000;
        ee.w32(rec + 4, ctx.rng.chance(0.5) ? u32(ctx.rng.chance(0.5) ? 0x10F : 0x51F)
                                            : u32(ctx.rng.range(0, 0xFFFF)));
        ee.w32(rec + 8, u32(ctx.rng.range(0, 0x3FFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CE298, {Arg::ptr(rec)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(s32(fight::ai_rec_gate_1ce298(port, kAi, kSelf, core, rec)))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_move_select_1cec80, "fn_001CEC80 vs t4r::fight::ai_move_select_1cec80") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 core = ctx.rng.chance(0.5) ? 0x40000u : kSelf + 0x800;
        seed_select_siblings_common(ee, ctx.rng, kSelf, core);
        ee.w32(kAi + 0x144, u32(ctx.rng.chance(0.15) ? 0 : ctx.rng.range(1, 5)));
        ee.w32(kAi + 0x148, u32(ctx.rng.range(0, 6)));
        ee.w16(kAi + 0x36C, u16(ctx.rng.range(-1, 0x40)));
        ee.w16(kAi + 0x36E, u16(ctx.rng.range(-1, 0x1000)));
        ee.w32(kAi + 0x250, u32(ctx.rng.range(0, 4)));
        ee.w32(kAi + 0x254, u32(ctx.rng.range(0, 4)));
        for (const u32 off : {0x5Cu, 0x60u, 0x64u, 0x54u, 0x48u, 0x44u, 0x8Cu, 0xF4u})
            ee.w32(kAi + off, u32(ctx.rng.range(-1000, 1000)));
        const u32 fb = 0x12000;
        seed_select144_headers(ee, ctx.rng, 0x14000, 0x15000, 0x16000,
                               u32(ctx.rng.range(1, 0x80)), u32(ctx.rng.range(1, 0x80)),
                               u32(ctx.rng.range(1, 0x80)));
        ee.w32(kSelf + 0x54, 0x14000);
        ee.w32(kSelf + 0x60, fb);
        ee.w32(kSelf + 0xb8, ctx.rng.chance(0.5) ? 0x14000u : 0x15000u);
        ee.w32(fb + 0x54, 0x16000);
        ee.w32(fb + 0x60, kSelf);
        ee.w32(fb + 0xb8, 0x16000);
        seed_direction_globals(ee, ctx.rng);
        for (u32 i = 0; i < 4; i++)
            ee.w16(0x356188 + 2 * i, u16(ctx.rng.range(0, 0xFFFF)));
        seed_select_siblings_entries(ee, ctx.rng, kAi + 0x14C, kSelf);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CEC80, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(s64(s32(r.v0.lo))),
            u64(s64(fight::ai_move_select_1cec80(std::span<u8>(port), kAi, kSelf, core,
                                                 queue_req_cb))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_move_select_1cf5c8, "fn_001CF5C8 vs t4r::fight::ai_move_select_1cf5c8") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 core = ctx.rng.chance(0.5) ? 0x40000u : kSelf + 0x800;
        seed_select_siblings_common(ee, ctx.rng, kSelf, core);
        ee.w32(kAi + 0x218, u32(ctx.rng.chance(0.15) ? -1 : ctx.rng.range(0, 5)));
        ee.w32(kAi + 0x21C, u32(ctx.rng.range(0, 6)));
        ee.w16(kAi + 0x370, u16(ctx.rng.range(-1, 0x40)));
        ee.w16(kAi + 0x372, u16(ctx.rng.range(-1, 0x1000)));
        ee.w32(kAi + 0x250, u32(ctx.rng.range(0, 4)));
        ee.w32(kAi + 0x254, u32(ctx.rng.range(0, 4)));
        for (const u32 off : {0x5Cu, 0x60u, 0x64u, 0x54u, 0x48u, 0x44u, 0x8Cu, 0xF4u})
            ee.w32(kAi + off, u32(ctx.rng.range(-1000, 1000)));
        const u32 fb = 0x12000;
        seed_select144_headers(ee, ctx.rng, 0x14000, 0x15000, 0x16000,
                               u32(ctx.rng.range(1, 0x80)), u32(ctx.rng.range(1, 0x80)),
                               u32(ctx.rng.range(1, 0x80)));
        ee.w32(kSelf + 0x54, 0x14000);
        ee.w32(kSelf + 0x60, fb);
        ee.w32(kSelf + 0xb8, ctx.rng.chance(0.5) ? 0x14000u : 0x15000u);
        ee.w32(fb + 0x54, 0x16000);
        ee.w32(fb + 0x60, kSelf);
        ee.w32(fb + 0xb8, 0x16000);
        seed_direction_globals(ee, ctx.rng);
        for (u32 i = 0; i < 4; i++)
            ee.w16(0x356188 + 2 * i, u16(ctx.rng.range(0, 0xFFFF)));
        seed_select_siblings_entries(ee, ctx.rng, kAi + 0x220, kSelf);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CF5C8, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(s64(s32(r.v0.lo))),
            u64(s64(fight::ai_move_select_1cf5c8(std::span<u8>(port), kAi, kSelf, core,
                                                 queue_req_cb))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}



// Moveset + RNG seeding shared by the 0x1CAF08/0x1CAE90/0x1CB7E8 tests: three moveset
// headers with every record's +0x1D randomised, wired into self at +0x54/+0x60/+0xb8.
static void seed_1caf08_moveset(Ee& ee, Rng& rng, u32 self) {
    ee.w32(0x356178, kAi);
    ee.w32(0x35617C, self);
    ee.w32(0x356180, self);
    ee.w32(0x304B94, 0x4800);
    ee.w32(0x4858, u32(rng.range(0, 0x7FFFFFFF)));
    ee.w32(0x3569D8, u32(rng.range(0, 0x7FFFFFFF)));
    const u32 co = u32(rng.range(1, 0x40));
    const u32 cc = u32(rng.range(1, 0x40));
    const u32 cp = u32(rng.range(1, 0x40));
    seed_select144_headers(ee, rng, 0x14000, 0x15000, 0x16000, co, cc, cp);
    const u32 arrs[3][2] = {{0x18000, co}, {0x1A000, cc}, {0x1C000, cp}};
    for (const auto& ac : arrs)
        for (u32 k = 0; k < ac[1]; k++)
            ee.w8(ac[0] + 0x34 * k + 0x1D, u8(rng.range(0, 1)));
    const u32 fb = 0x12000;
    ee.w32(self + 0x54, 0x14000);
    ee.w32(self + 0x60, fb);
    ee.w32(self + 0xb8, rng.chance(0.5) ? 0x14000u : 0x15000u);
    ee.w32(fb + 0x54, 0x16000);
    ee.w32(fb + 0x60, self);
    ee.w32(fb + 0xb8, 0x16000);
    ee.w16(self + 0x40, u16(rng.chance(0.7) ? 0 : rng.range(1, 3)));
    ee.w32(kAi + 0x18, u32(rng.range(0, 0x100)));
}

DIFF_TEST(fight_ai_set_target_1c3440, "fn_001C3440 vs t4r::fight::ai_set_target_1c3440") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        const u32 a0 = u32(ctx.rng.range(0, 0x10000));
        const u32 a1 = u32(ctx.rng.range(-1000, 1000));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x001C3440, {Arg::integer(a0), Arg::integer(a1)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        fight::ai_set_target_1c3440(port, kAi, a0, a1);
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_pair_list_hit_1c2c38, "fn_001C2C38 vs t4r::fight::ai_pair_list_hit_1c2c38") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a0 = 0x5000;
        const u32 list = ctx.rng.chance(0.2) ? 0u : 0x5200u;
        ee.w32(a0 + 0x24, list);
        if (list != 0)
            for (u32 k = 0; k < 5; k++) {
                ee.w16(list + 8 * k, u16(ctx.rng.chance(0.2) ? 0 : ctx.rng.range(1, 0xFFFF)));
                ee.w16(list + 8 * k + 2,
                       u16(ctx.rng.chance(0.3) ? 0x8049 : ctx.rng.range(0, 0xFFFF)));
            }
        const u32 a1 = ctx.rng.chance(0.4) ? 0x8049u : u32(ctx.rng.range(0, 0xFFFF));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001C2C38, {Arg::integer(a0), Arg::integer(a1)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_pair_list_hit_1c2c38(port, a0, a1))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_context_pair_hit_1c2d38,
          "fn_001C2D38 vs t4r::fight::ai_context_pair_hit_1c2d38") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 arg = 0x4F00;
        const u32 a0 = 0x5000;
        ee.w32(arg + 0xC0, a0);
        const u32 list = ctx.rng.chance(0.2) ? 0u : 0x5200u;
        ee.w32(a0 + 0x24, list);
        if (list != 0)
            for (u32 k = 0; k < 5; k++) {
                ee.w16(list + 8 * k, u16(ctx.rng.chance(0.2) ? 0 : ctx.rng.range(1, 0xFFFF)));
                ee.w16(list + 8 * k + 2,
                       u16(ctx.rng.chance(0.3) ? 0x8049 : ctx.rng.range(0, 0xFFFF)));
            }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001C2D38, {Arg::integer(arg)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_context_pair_hit_1c2d38(port, arg))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_queue_hit_8022_1c2c78,
          "fn_001C2C78 vs t4r::fight::ai_queue_hit_8022_1c2c78") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 core = 0x4F00;
        const u32 a0 = 0x5000;
        ee.w32(core + 0xC0, a0);
        const u32 list = ctx.rng.chance(0.2) ? 0u : 0x5200u;
        ee.w32(a0 + 0x24, list);
        if (list != 0)
            for (u32 k = 0; k < 5; k++) {
                // cmds around the 0x8022..0x8025 window; a zero marker halfword terminates.
                ee.w16(list + 8 * k, u16(ctx.rng.chance(0.2) ? 0 : ctx.rng.range(1, 0xFFFF)));
                ee.w16(list + 8 * k + 2,
                       u16(ctx.rng.chance(0.4) ? ctx.rng.range(0x8020, 0x8027)
                                               : ctx.rng.range(0, 0xFFFF)));
            }
        ee.w16(core + 0x14C,
               u16(ctx.rng.chance(0.3) ? ctx.rng.range(0x8020, 0x8027)
                                       : ctx.rng.range(0, 0xFFFF)));
        ee.w16(core + 0x14A, u16(ctx.rng.range(0, 0xFFFF)));
        ee.w16(core + 0x94, u16(ctx.rng.range(0, 0xFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001C2C78, {Arg::integer(core)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_queue_hit_8022_1c2c78(port, core))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_rec_flags_1caf08, "fn_001CAF08 vs t4r::fight::ai_rec_flags_1caf08") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        seed_1caf08_moveset(ee, ctx.rng, kSelf);
        const u32 obj = 0x7000;
        ee.w16(obj + 8, u16(ctx.rng.range(0, 0x7FFF)));
        ee.w8(obj + 0x10, u8(ctx.rng.range(0, 3)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CAF08, {Arg::integer(obj)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(fight::ai_rec_flags_1caf08(port, obj)),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_rec_gate_1cae90, "fn_001CAE90 vs t4r::fight::ai_rec_gate_1cae90") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        seed_1caf08_moveset(ee, ctx.rng, kSelf);
        const u32 obj = 0x7000;
        const u32 ptr = 0x7100;
        ee.w32(ptr + 8, obj);
        ee.w8(obj + 0x10, u8(ctx.rng.chance(0.6) ? 1 : ctx.rng.range(0, 3)));
        ee.w8(obj + 0x11, u8(ctx.rng.chance(0.2) ? 0xFF : ctx.rng.range(0, 0x100)));
        ee.w8(obj + 0x12, u8(ctx.rng.range(0, 0x100)));
        ee.w16(obj + 8, u16(ctx.rng.range(0, 0x7FFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CAE90, {Arg::integer(ptr)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_rec_gate_1cae90(port, ptr))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_entry_test_1cad30, "fn_001CAD30 vs t4r::fight::ai_entry_test_1cad30") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 entry = 0x5000;
        const u32 desc = 0x5100;
        ee.w32(entry + 8, desc);
        ee.w16(desc, u16(ctx.rng.chance(0.3) ? 0x8001 : ctx.rng.range(0, 0xFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CAD30, {Arg::integer(entry)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_entry_test_1cad30(port, entry))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_entry_test_1ca990, "fn_001CA990 vs t4r::fight::ai_entry_test_1ca990") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 entry = 0x5000;
        ee.w32(entry + 4, 0x5100);
        ee.w32(entry + 8, 0x5200);
        ee.w32(0x5100 + 8, ctx.rng.chance(0.5) ? u32(0x400000 | ctx.rng.range(0, 0xFFFF))
                                               : u32(ctx.rng.range(0, 0xFFFF)));
        ee.w32(0x5200, u32(ctx.rng.range(0, 0xFFFF)) |
                          (ctx.rng.chance(0.4) ? 0x8200u : 0u) |
                          (ctx.rng.chance(0.3) ? 0x200u : 0u));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CA990, {Arg::integer(entry)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_entry_test_1ca990(port, entry))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_entry_test_1ca958, "fn_001CA958 vs t4r::fight::ai_entry_test_1ca958") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 entry = 0x5000;
        ee.w32(entry + 4, 0x5100);
        ee.w32(entry + 8, 0x5200);
        ee.w32(0x5100 + 8, ctx.rng.chance(0.5) ? u32(0x400000 | ctx.rng.range(0, 0xFFFF))
                                               : u32(ctx.rng.range(0, 0xFFFF)));
        ee.w32(0x5200, ctx.rng.chance(0.4) ? u32(ctx.rng.range(0, 0x1F))
                                           : u32(ctx.rng.range(0, 0xFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CA958, {Arg::integer(entry)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_entry_test_1ca958(port, entry))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_entry_test_1cab78, "fn_001CAB78 vs t4r::fight::ai_entry_test_1cab78") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf);
        ee.w32(kAi + 0x298, u32(ctx.rng.range(0, 6)));
        ee.w32(kAi + 0x18, u32(ctx.rng.range(0, 0x100)));
        seed_aaa8_entry(ee, ctx.rng, 0x5000, 0x5100, 0x5200, 0x5400);
        if (ctx.rng.chance(0.25))
            ee.w32(0x5100 + 8, 0x412); // the lhu sub+8 == 0x412 reject
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CAB78, {Arg::integer(0x5000)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(s64(s32(r.v0.lo))),
            u64(s64(fight::ai_entry_test_1cab78(std::span<u8>(port), kAi, 0x5000,
                                                queue_req_cb))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

// Queue seeding shared by the 0x1CB4F0/0x1CB440 scan tests: six queue entries with
// 0x1CAAA8-style subs and descriptors exercising the CAD30/CA990/CA958 tests.
static void seed_b4x_queue(Ee& ee, Rng& rng) {
    ee.w32(0x304B94, 0x4800);
    ee.w32(0x4858, u32(rng.range(0, 0x7FFFFFFF)));
    ee.w32(0x3569D8, u32(rng.range(0, 0x7FFFFFFF)));
    ee.w32(kAi + 0xA4, u32(rng.range(0, 6)));
    ee.w32(kAi + 0x298, u32(rng.range(0, 6)));
    for (u32 i = 0; i < 6; i++) {
        ee.w16(fight::kAiQueue + 12 * i,
               u16(rng.chance(0.3) ? 1 : (rng.chance(0.3) ? -1 : 0)));
        ee.w32(fight::kAiQueue + 12 * i + 8, 0x5800 + 0x40 * i);
        const u32 dw = rng.chance(0.3)
                           ? 0x8001u
                           : u32(rng.range(0, 0xFFFF)) | (rng.chance(0.4) ? 0x8200u : 0u) |
                                 (rng.chance(0.3) ? 0x200u : 0u);
        ee.w32(0x5800 + 0x40 * i, dw);
        seed_aaa8_entry(ee, rng, fight::kAiQueue + 12 * i, 0x5100 + 0x40 * i,
                        0x5300 + 0x40 * i, 0x5A00 + 0x200 * i);
        if (rng.chance(0.2))
            ee.w32(0x5100 + 0x40 * i + 8, 0x412);
    }
}

DIFF_TEST(fight_ai_queue_scan_1cb4f0, "fn_001CB4F0 vs t4r::fight::ai_queue_scan_1cb4f0") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf);
        ee.w32(kAi + 0x18, u32(ctx.rng.range(0, 6)));
        ee.w32(kAi + 0x32C, u32(ctx.rng.range(0, 3)));
        seed_b4x_queue(ee, ctx.rng);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CB4F0, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_queue_scan_1cb4f0(std::span<u8>(port), kAi,
                                                          queue_req_cb))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_queue_scan_1cb440, "fn_001CB440 vs t4r::fight::ai_queue_scan_1cb440") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf);
        ee.w32(kAi + 0x18, u32(ctx.rng.range(0, 5)));
        ee.w16(kAi + 0x34E, u16(ctx.rng.range(-1, 0x1000)));
        ee.w32(kAi + 0xF8, u32(ctx.rng.range(0, 3)));
        seed_b4x_queue(ee, ctx.rng);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CB440, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_queue_scan_1cb440(std::span<u8>(port), kAi,
                                                          queue_req_cb))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_queue_pick_1cb7e8, "fn_001CB7E8 vs t4r::fight::ai_queue_pick_1cb7e8") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        seed_queue(ee, ctx.rng);
        seed_1caf08_moveset(ee, ctx.rng, kSelf);
        ee.w32(kAi + 0x00, u32(ctx.rng.range(0, 1)));
        ee.w32(kAi + 0x04, u32(ctx.rng.range(0, 0xFFFF)));
        ee.w16(kSelf + 0x94, u16(ctx.rng.range(-5, 0x60)));
        // Half the time force the no-fire window (rand & 0xFFF < lh AI+0x3A6 always true).
        ee.w16(kAi + 0x3A6,
               u16(ctx.rng.chance(0.5) ? 0x1000 : ctx.rng.range(-1, 0x1000)));
        for (const u32 off : {0x258u, 0x25Cu, 0x260u, 0x264u})
            ee.w32(kAi + off, u32(ctx.rng.range(-100, 100)));
        // Re-lay the action descriptors at a 0x40 stride so the record-gate bytes
        // (+0x10..+0x12) do not collide between entries.
        for (u32 i = 0; i < 8; i++) {
            const u32 obj = 0x4D00 + 0x40 * i;
            ee.w32(fight::kAiQueue + 12 * i + 8, obj);
            const u32 id = ctx.rng.chance(0.3)
                               ? u32(ctx.rng.chance(0.5) ? ctx.rng.range(0x8001, 0x8002)
                                                         : ctx.rng.range(0x8005, 0x800A))
                               : u32(ctx.rng.range(0, 0x3FF));
            ee.w16(obj, u16(id));
            ee.w16(obj + 2, u16(ctx.rng.range(0, 0xFFFF)));
            ee.w16(obj + 8, u16(ctx.rng.range(0, 0x7FFF)));
            // Half the time lay a passing record gate (0x10 == 1, 2 <= b12 < b11 != 0xFF)
            // so the no-fire sum branch (lbu rec+0x12 >= frame) is reached.
            if (ctx.rng.chance(0.5)) {
                const u32 b11 = u32(ctx.rng.range(0x40, 0xFE));
                ee.w8(obj + 0x10, 1);
                ee.w8(obj + 0x11, u8(b11));
                ee.w8(obj + 0x12, u8(ctx.rng.range(2, s64(b11))));
            } else {
                ee.w8(obj + 0x10, u8(ctx.rng.chance(0.6) ? 1 : ctx.rng.range(0, 3)));
                ee.w8(obj + 0x11, u8(ctx.rng.range(0, 0x100)));
                ee.w8(obj + 0x12, u8(ctx.rng.range(0, 0x100)));
            }
        }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CB7E8, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_queue_pick_1cb7e8(std::span<u8>(port), kAi, kSelf))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}


DIFF_TEST(fight_ai_move_check_1cc0e8, "fn_001CC0E8 vs t4r::fight::ai_move_check_1cc0e8") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        seed_1caf08_moveset(ee, ctx.rng, kSelf);
        ee.w32(kAi + 0x3C4, u32(ctx.rng.range(0, 2)));
        ee.w16(kSelf + 0x94, u16(ctx.rng.range(-5, 0x60)));
        // The 0x8003 table base comes from lw(self+0x58 + 0x10C) with self+0x58 = the old
        // self+0xB8 - which is also the moveset header. Point it at the seeded ho header
        // and give that header a +0x10C table pointer.
        const u32 TB = 0x6200;
        ee.w32(kSelf + 0xB8, 0x14000);
        ee.w32(0x14000 + 0x10C, TB);
        const u32 co = ee.r32(0x14000 + 0x120);
        for (u32 i = 0; i < 48; i++) {
            const u32 e = TB + 0x14 * i;
            ee.w16(e + 8, u16(ctx.rng.range(0, 0x7FFF)));
            ee.w8(e + 0x10, u8(ctx.rng.range(0, 3)));
            ee.w8(e + 0x11, u8(ctx.rng.range(0, 0x60)));
            ee.w8(e + 0x12, u8(ctx.rng.range(0, 0x60)));
            if (ctx.rng.chance(0.5))
                queue_stub_reqs(ee, ctx.rng, 0x7000 + 0x40 * i);
            else
                ee.w16(0x7000 + 0x40 * i, 0x107);
            ee.w32(e + 4, 0x7000 + 0x40 * i);
        }
        auto seed_entry = [&](u32 e, u32 reqbase) {
            ee.w16(e + 8, u16(ctx.rng.range(0, 0x7FFF)));
            ee.w8(e + 0x10, u8(ctx.rng.range(0, 3)));
            ee.w8(e + 0x11, u8(ctx.rng.range(0, 0x60)));
            ee.w8(e + 0x12, u8(ctx.rng.range(0, 6)));
            if (ctx.rng.chance(0.5))
                queue_stub_reqs(ee, ctx.rng, reqbase);
            else
                ee.w16(reqbase, 0x107);
            ee.w32(e + 4, reqbase);
        };
        auto seed_term = [&](u32 e, u32 reqbase) {
            ee.w16(e, 0x8000);
            // Keep the terminator's record inside the seeded array: direct ids below the
            // count, or the indirect path (bit 0x8000, index inside the 8-entry table).
            u32 id = u32(ctx.rng.range(0, s64(co)));
            if (ctx.rng.chance(0.3))
                id = 0x8000u | u32(ctx.rng.range(0, 8));
            ee.w16(e + 8, u16(id));
            ee.w8(e + 0x10, u8(ctx.rng.range(0, 3)));
            ee.w8(e + 0x11, u8(ctx.rng.range(0, 0x60)));
            ee.w32(e + 4, reqbase);
            ee.w16(reqbase, 0x107);
        };
        auto seed_list = [&](u32 L, u32 reqbase) -> u32 {
            u32 p = L;
            const u32 n = u32(ctx.rng.range(0, 4));
            for (u32 k = 0; k < n; k++) {
                ee.w16(p, u16(ctx.rng.chance(0.3) ? 0x8003 : ctx.rng.range(0, 0x7FFF)));
                seed_entry(p, reqbase + 0x40 * k);
                p += 0x14;
            }
            seed_term(p, reqbase + 0x100);
            if (ctx.rng.chance(0.7)) {
                seed_term(p + 0x14, reqbase + 0x140);
            } else {
                // A lone 0x8000 continues the scan into the next entry.
                ee.w16(p + 0x14, u16(ctx.rng.range(0, 0x7FFF)));
                seed_entry(p + 0x14, reqbase + 0x180);
                seed_term(p + 0x28, reqbase + 0x1C0);
                seed_term(p + 0x3C, reqbase + 0x200);
            }
            return p;
        };
        const u32 D = 0x6A00, L = 0x6B00;
        ee.w32(kSelf + 0xC0, D);
        ee.w32(D + 0xC, L);
        const u32 term1 = seed_list(L, 0x7800);
        // Second-half list hangs off the first terminator's record.
        std::vector<u8> pre(kRam);
        ee.read_bytes(0, pre.data(), pre.size());
        const auto pre_sp = std::span<u8>(pre);
        const u32 term_rec =
            fight::moveset_record(pre_sp, kSelf, rd16(pre_sp, term1 + 8));
        // The record may land inside the .text range (the seeded moveset arrays overlap
        // it); seeding writes run with protect_text off, and the function only reads it.
        ee.w32(term_rec + 0xC, 0x6C00);
        seed_list(0x6C00, 0x7E00);
        // Move id: sometimes force a record match on a random table entry.
        u32 move_id = u32(ctx.rng.range(0, 0x7FFF));
        if (ctx.rng.chance(0.6)) {
            const u32 e = TB + 0x14 * u32(ctx.rng.range(0, 48));
            move_id = ee.r16(e + 8);
            const u32 rec = fight::moveset_record(std::span<u8>(pre), kSelf, move_id);
            if (rec < 0x180080u) // only write records inside the seeded arrays
                ee.w16(rec + 0x14, u16(move_id));
        }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CC0E8, {Arg::integer(move_id)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        const s32 ours = fight::ai_move_check_1cc0e8(std::span<u8>(port), kAi, kSelf,
                                                     kSelf, queue_req_cb, move_id);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))), u64(s64(ours)), [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}


DIFF_TEST(fight_ai_entry_test_1ca2d8, "fn_001CA2D8 vs t4r::fight::ai_entry_test_1ca2d8") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 entry = 0x5000;
        ee.w32(entry + 4, 0x5100);
        ee.w32(0x5100 + 0x28, u32(ctx.rng.range(0, 0xFFFFFFFF)) |
                                 (ctx.rng.chance(0.4) ? 0x100000u : 0u) |
                                 (ctx.rng.chance(0.3) ? 0x80000000u : 0u));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CA2D8, {Arg::integer(entry)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_entry_test_1ca2d8(port, entry))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_entry_test_1cad60, "fn_001CAD60 vs t4r::fight::ai_entry_test_1cad60") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 entry = 0x5000;
        ee.w32(entry + 4, 0x5100);
        ee.w32(0x5100 + 4, u32(ctx.rng.range(0, 0xFFFFFFFF)) |
                            (ctx.rng.chance(0.4) ? 0x20000u : 0u));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CAD60, {Arg::integer(entry)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_entry_test_1cad60(port, entry))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_entry_test_1ca9c8, "fn_001CA9C8 vs t4r::fight::ai_entry_test_1ca9c8") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 entry = 0x5000;
        ee.w32(entry + 4, 0x5100);
        u32 x = u32(ctx.rng.range(0, 0xFFFFFFFF));
        if (ctx.rng.chance(0.4))
            x = (x & ~0xFFFFu) | u32(ctx.rng.chance(0.5) ? 0x51F : ctx.rng.range(0, 0xFFFF));
        ee.w32(0x5100 + 8, x);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CA9C8, {Arg::integer(entry)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_entry_test_1ca9c8(port, entry))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_entry_test_1caa08, "fn_001CAA08 vs t4r::fight::ai_entry_test_1caa08") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 entry = 0x5000;
        ee.w32(entry + 4, 0x5100);
        u32 x = u32(ctx.rng.range(0, 0xFFFFFFFF));
        if (ctx.rng.chance(0.5)) {
            const u32 lo = ctx.rng.chance(0.3) ? 0x51Fu : (ctx.rng.chance(0.5) ? 0x10Fu
                                                                                : u32(ctx.rng.range(0, 0xFFFF)));
            x = (x & ~0xFFFFu) | lo;
        }
        ee.w32(0x5100 + 8, x);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CAA08, {Arg::integer(entry)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_entry_test_1caa08(port, entry))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_entry_test_1caa50, "fn_001CAA50 vs t4r::fight::ai_entry_test_1caa50") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 entry = 0x5000;
        ee.w32(entry + 4, 0x5100);
        ee.w32(0x5100 + 8, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x5100 + 0xC, 0x5300);
        ee.w32(0x5300 + 4, 0x5400);
        queue_stub_reqs(ee, ctx.rng, 0x5400);
        if (ctx.rng.chance(0.4))
            ee.w16(0x5400, 0x55); // force a hit
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CAA50, {Arg::integer(entry)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_entry_test_1caa50(port, entry))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}


DIFF_TEST(fight_ai_move_state_class_1c9fa8,
          "fn_001C9FA8 vs t4r::fight::ai_move_state_class_1c9fa8") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        u32 st = u32(ctx.rng.range(0, 0xFFFF));
        if (ctx.rng.chance(0.2))
            st |= 0x7402;
        else if (ctx.rng.chance(0.5))
            st = (st & ~0x7u) | u32(ctx.rng.range(0, 7)) | (ctx.rng.chance(0.3) ? 0x400u : 0u);
        ee.w32(kAi + 0x32C, st);
        const u32 sub = 0x5100;
        static const u32 kIds[] = {0x412u, 0x217u, 0x31Fu, 0x10Fu, 0x51Fu};
        u32 id = u32(ctx.rng.range(0, 0x7FF));
        if (ctx.rng.chance(0.5))
            id = kIds[ctx.rng.range(0, 4)];
        ee.w16(sub + 8, u16(id));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        for (u32 sel = 0; sel < 3; sel++) {
            const CallResult r = ee.call(0x001C9FA8, {Arg::integer(sub), Arg::integer(sel)});
            std::vector<u8> orig(kRam);
            ee.read_bytes(0, orig.data(), orig.size());
            std::vector<u8> port = base;
            ctx.sample();
            ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                          u64(s64(fight::ai_move_state_class_1c9fa8(port, kAi, sub, sel))),
                          [&] { return "return"; });
            compare_all(ctx, orig, port);
        }
    }
}

DIFF_TEST(fight_ai_entry_test_1ca2f8, "fn_001CA2F8 vs t4r::fight::ai_entry_test_1ca2f8") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(kAi + 0x18, u32(ctx.rng.range(0, 0x100)));
        seed_aaa8_entry(ee, ctx.rng, 0x5000, 0x5100, 0x5200, 0x5400);
        ee.w32(0x5000 + 8, 0x5600);
        ee.w16(0x5600, u16(ctx.rng.chance(0.3) ? 0x8001 : ctx.rng.range(0, 0xFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CA2F8, {Arg::integer(0x5000)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(s64(s32(r.v0.lo))),
            u64(s64(fight::ai_entry_test_1ca2f8(std::span<u8>(port), kAi, 0x5000))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_entry_test_1ca3b8, "fn_001CA3B8 vs t4r::fight::ai_entry_test_1ca3b8") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(kAi + 0x18, u32(ctx.rng.range(0, 0x100)));
        seed_aaa8_entry(ee, ctx.rng, 0x5000, 0x5100, 0x5200, 0x5400);
        if (ctx.rng.chance(0.3)) {
            static const u32 kLo[] = {0x412u, 0x706u};
            ee.w32(0x5100 + 8, kLo[ctx.rng.range(0, 1)] |
                              (u32(ctx.rng.range(0, 0xFFFF)) << 16));
        }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CA3B8, {Arg::integer(0x5000)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(s64(s32(r.v0.lo))),
            u64(s64(fight::ai_entry_test_1ca3b8(std::span<u8>(port), kAi, 0x5000))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_entry_test_1ca4b0, "fn_001CA4B0 vs t4r::fight::ai_entry_test_1ca4b0") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf);
        ee.w32(kAi + 0x18, u32(ctx.rng.range(0, 0x100)));
        seed_aaa8_entry(ee, ctx.rng, 0x5000, 0x5100, 0x5200, 0x5400);
        if (ctx.rng.chance(0.2))
            ee.w8(0x5100 + 0x30, u8(ctx.rng.range(0xC, 0x20))); // the >= 12 reject
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CA4B0, {Arg::integer(0x5000)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(s64(s32(r.v0.lo))),
            u64(s64(fight::ai_entry_test_1ca4b0(std::span<u8>(port), kAi, 0x5000,
                                                queue_req_cb))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_entry_test_1ca590, "fn_001CA590 vs t4r::fight::ai_entry_test_1ca590") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf);
        ee.w32(kAi + 0x18, u32(ctx.rng.range(0, 0x100)));
        ee.w32(kAi + 0x32C, u32(ctx.rng.range(0, 0xFFFF)));
        seed_aaa8_entry(ee, ctx.rng, 0x5000, 0x5100, 0x5200, 0x5400);
        if (ctx.rng.chance(0.4)) {
            static const u32 kLo[] = {0x412u, 0x10Fu, 0x217u};
            ee.w16(0x5100 + 8, u16(kLo[ctx.rng.range(0, 2)]));
        }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CA590, {Arg::integer(0x5000)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(s64(s32(r.v0.lo))),
            u64(s64(fight::ai_entry_test_1ca590(std::span<u8>(port), kAi, 0x5000,
                                                queue_req_cb))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_entry_test_1ca6b8, "fn_001CA6B8 vs t4r::fight::ai_entry_test_1ca6b8") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x5000 + 4, 0x5100);
        ee.w32(0x5100 + 4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x5100 + 8, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w8(0x5100 + 0x1D, u8(ctx.rng.range(0, 1)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CA6B8, {Arg::integer(0x5000)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_entry_test_1ca6b8(port, 0x5000))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_entry_test_1ca6f0, "fn_001CA6F0 vs t4r::fight::ai_entry_test_1ca6f0") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(kAi + 0x18, u32(ctx.rng.range(0, 0x100)));
        ee.w32(kAi + 0x32C, u32(ctx.rng.range(0, 0xFFFF)));
        seed_aaa8_entry(ee, ctx.rng, 0x5000, 0x5100, 0x5200, 0x5400);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CA6F0, {Arg::integer(0x5000)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(s64(s32(r.v0.lo))),
            u64(s64(fight::ai_entry_test_1ca6f0(std::span<u8>(port), kAi, 0x5000))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_entry_test_1ca788, "fn_001CA788 vs t4r::fight::ai_entry_test_1ca788") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(kAi + 0x18, u32(ctx.rng.range(0, 0x100)));
        ee.w32(kAi + 0x32C, u32(ctx.rng.range(0, 0xFFFF)));
        seed_aaa8_entry(ee, ctx.rng, 0x5000, 0x5100, 0x5200, 0x5400);
        if (ctx.rng.chance(0.3))
            ee.w32(0x5100 + 8, 0x412 | (u32(ctx.rng.range(0, 0xFFFF)) << 16));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CA788, {Arg::integer(0x5000)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(s64(s32(r.v0.lo))),
            u64(s64(fight::ai_entry_test_1ca788(std::span<u8>(port), kAi, 0x5000))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_entry_test_1ca830, "fn_001CA830 vs t4r::fight::ai_entry_test_1ca830") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf);
        ee.w32(kAi + 0x18, u32(ctx.rng.range(0, 0x100)));
        seed_aaa8_entry(ee, ctx.rng, 0x5000, 0x5100, 0x5200, 0x5400);
        ee.w32(0x5000 + 8, 0x5600);
        ee.w16(0x5600, u16(ctx.rng.range(0, 0xFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CA830, {Arg::integer(0x5000)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(s64(s32(r.v0.lo))),
            u64(s64(fight::ai_entry_test_1ca830(std::span<u8>(port), kAi, 0x5000,
                                                queue_req_cb))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_entry_test_1ca8f8, "fn_001CA8F8 vs t4r::fight::ai_entry_test_1ca8f8") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x5000 + 4, 0x5100);
        ee.w32(0x5000 + 8, 0x5600);
        ee.w16(0x5600, u16(ctx.rng.chance(0.3) ? 0x8001 : ctx.rng.range(0, 0xFFFF)));
        ee.w32(0x5100 + 4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x5100 + 8, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CA8F8, {Arg::integer(0x5000)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_entry_test_1ca8f8(port, 0x5000))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_entry_test_1cad88, "fn_001CAD88 vs t4r::fight::ai_entry_test_1cad88") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x5000 + 4, 0x5100);
        ee.w32(0x5100 + 4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w8(0x5100 + 0x1D, u8(ctx.rng.range(0, 1)));
        ee.w8(0x5100 + 0x30, u8(ctx.rng.range(0, 1)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CAD88, {Arg::integer(0x5000)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_entry_test_1cad88(port, 0x5000))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_entry_test_1cade0, "fn_001CADE0 vs t4r::fight::ai_entry_test_1cade0") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x5000 + 4, 0x5100);
        ee.w32(0x5100 + 4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x5100 + 8, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w8(0x5100 + 0x1D, u8(ctx.rng.range(0, 1)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CADE0, {Arg::integer(0x5000)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_entry_test_1cade0(port, 0x5000))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_entry_test_1cae30, "fn_001CAE30 vs t4r::fight::ai_entry_test_1cae30") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x5000 + 4, 0x5100);
        ee.w32(0x5100 + 4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x5100 + 8, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w8(0x5100 + 0x30, u8(ctx.rng.range(0, 2)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CAE30, {Arg::integer(0x5000)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_entry_test_1cae30(port, 0x5000))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_move_request_1cd318, "fn_001CD318 vs t4r::fight::ai_move_request_1cd318") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 250);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, kSelf);
        seed_b4x_queue(ee, ctx.rng);
        seed_direction_globals(ee, ctx.rng);
        seed_1caf08_moveset(ee, ctx.rng, kSelf);
        // The 0x3561A0 direction sequence installed by the < 0x9C3 branch.
        ee.w32(0x3561A0, u32(ctx.rng.range(0, 3)));
        ee.w32(0x3561A0 + 4, 0x4100);
        // The context record, its 0x8049 pair list and the move-check action list.
        const u32 D = 0x6600;
        ee.w32(kSelf + 0xC0, D);
        ee.w16(D + 0x14, u16(ctx.rng.range(0, 0x2000)));
        ee.w8(D + 0x1D, u8(ctx.rng.range(0, 0x30)));
        ee.w8(D + 0x1E, u8(ctx.rng.range(0, 0x60)));
        ee.w32(D + 0x24, 0x6700);
        for (u32 i = 0; i < 3; i++) {
            ee.w16(0x6700 + 4 * i,
                   u16(ctx.rng.chance(0.3) ? 0x8049 : ctx.rng.range(1, 0x100)));
            ee.w16(0x6700 + 4 * i + 2, u16(ctx.rng.range(0, 0xFFFF)));
        }
        ee.w16(0x6700 + 12, 0); // the pair-list terminator
        ee.w32(D + 0xC, 0x6B00);
        for (u32 k = 0; k < 2; k++) {
            const u32 e = 0x6B00 + 0x14 * k;
            ee.w16(e, u16(ctx.rng.range(0, 0x7FFF)));
            ee.w16(e + 8, u16(ctx.rng.range(0, 0x7FFF)));
            ee.w8(e + 0x10, u8(ctx.rng.range(0, 2)));
            ee.w8(e + 0x11, u8(ctx.rng.range(0, 0x40)));
            queue_stub_reqs(ee, ctx.rng, 0x7300 + 0x40 * k);
            ee.w32(e + 4, 0x7300 + 0x40 * k);
        }
        for (const u32 t : {0x6B28u, 0x6B3Cu}) {
            ee.w16(t, 0x8000);
            ee.w16(t + 8, u16(ctx.rng.range(0, 0x3F)));
            ee.w16(t + 4, 0x107);
        }
        // The AI gates.
        ee.w32(kAi + 0x13C, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0xB8, u32(ctx.rng.range(0, 0x40)));
        ee.w32(kAi + 0x94, u32(ctx.rng.range(-10, 10)));
        ee.w32(kAi + 0x90, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0xDC, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0xE4, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0xBC, u32(ctx.rng.range(0, 0x20)));
        ee.w32(kAi + 0xC0, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x74, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x2BC, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0xB4, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x2C, u32(ctx.rng.range(0, 0x40)));
        ee.w32(kAi + 0x294, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x2A0, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x29C, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x2AC, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x320, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x3C4, u32(ctx.rng.range(0, 3)));
        ee.w32(kAi + 0x58, u32(ctx.rng.range(-4, 4)));
        // The 0x1CD410 block's guard reads these as signed and enters only when both are
        // negative, so seed negatives often enough to exercise the rand inside it.
        ee.w32(kAi + 0x5C, u32(ctx.rng.range(-6, 2)));
        ee.w32(kAi + 0x60, u32(ctx.rng.range(-6, 2)));
        ee.w32(kAi + 0x32C,
               ctx.rng.chance(0.3) ? 0x7402u : u32(ctx.rng.range(0, 0x1000)));
        for (const u32 off : {0x380u, 0x382u, 0x35Au, 0x350u, 0x352u, 0x354u, 0x376u})
            ee.w16(kAi + off, u16(ctx.rng.range(-0x400, 0x1400)));
        // The self gates.
        ee.w16(kSelf + 0x82, u16(ctx.rng.range(0, 0x5000)));
        ee.w8(kSelf + 0x261, u8(ctx.rng.range(0, 2)));
        ee.w16(kSelf + 0x94, u16(ctx.rng.range(0, 0x60)));
        const s32 entry = ctx.rng.chance(0.4) ? s32(ctx.rng.range(-8, 8))
                                              : s32(ctx.rng.range(0, 0x1200));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CD318, {Arg::integer(entry)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_move_request_1cd318(std::span<u8>(port),
                                                            u32(entry), queue_req_cb))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_behavior_1cdf00, "fn_001CDF00 vs t4r::fight::ai_behavior_1cdf00") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, 0x6800);
        seed_b4x_queue(ee, ctx.rng);
        seed_direction_globals(ee, ctx.rng);
        seed_1caf08_moveset(ee, ctx.rng, kSelf);
        ee.w32(0x3561A0, u32(ctx.rng.range(0, 3)));
        ee.w32(0x3561A0 + 4, 0x4100);
        // The context record, its 0x8049 pair list and the move-check action list.
        const u32 D = 0x6600;
        ee.w32(kSelf + 0xC0, D);
        ee.w16(D + 0x14, u16(ctx.rng.range(0, 0x2000)));
        ee.w8(D + 0x1D, u8(ctx.rng.range(0, 0x30)));
        ee.w8(D + 0x1E, u8(ctx.rng.range(0, 0x60)));
        ee.w32(D + 0x24, 0x6700);
        for (u32 i = 0; i < 3; i++) {
            ee.w16(0x6700 + 4 * i,
                   u16(ctx.rng.chance(0.3) ? 0x8049 : ctx.rng.range(1, 0x100)));
            ee.w16(0x6700 + 4 * i + 2, u16(ctx.rng.range(0, 0xFFFF)));
        }
        ee.w16(0x6700 + 12, 0); // the pair-list terminator
        ee.w32(D + 0xC, 0x6B00);
        for (u32 k = 0; k < 2; k++) {
            const u32 e = 0x6B00 + 0x14 * k;
            ee.w16(e, u16(ctx.rng.range(0, 0x7FFF)));
            ee.w16(e + 8, u16(ctx.rng.range(0, 0x7FFF)));
            ee.w8(e + 0x10, u8(ctx.rng.range(0, 2)));
            ee.w8(e + 0x11, u8(ctx.rng.range(0, 0x40)));
            queue_stub_reqs(ee, ctx.rng, 0x7300 + 0x40 * k);
            ee.w32(e + 4, 0x7300 + 0x40 * k);
        }
        for (const u32 t : {0x6B28u, 0x6B3Cu}) {
            ee.w16(t, 0x8000);
            ee.w16(t + 8, u16(ctx.rng.range(0, 0x3F)));
            ee.w16(t + 4, 0x107);
        }
        // The queue-pick world: fired count, the record-gate bytes and the record bits.
        // Widen the scan window and bias the fired flags so ai_queue_nth_fired succeeds
        // (the leaf must reach the pick).
        ee.w32(kAi + 0xA4, 6);
        const u32 nf = u32(ctx.rng.range(1, 4));
        ee.w32(kAi + 0xA8, nf);
        for (u32 i = 0; i < 6; i++)
            ee.w16(fight::kAiQueue + 12 * i, u16(ctx.rng.chance(0.7) ? 1 : 0));
        ee.w16(kAi + 0x3A6,
               u16(ctx.rng.chance(0.5) ? 0x1000 : ctx.rng.range(-1, 0x1000)));
        for (u32 i = 0; i < 6; i++) {
            const u32 obj = 0x5800 + 0x40 * i;
            // Bias the record-gate bytes toward a passing gate (0x10 == 1, 2 <= b12 < b11,
            // b11 != 0xFF) so the no-fire pick path (the one where the tail header survives
            // ai_fire_action's AI+0x84 overwrite) is reached.
            if (ctx.rng.chance(0.6)) {
                const u32 b11 = u32(ctx.rng.range(4, 0xFE));
                ee.w8(obj + 0x10, 1);
                ee.w8(obj + 0x11, u8(b11));
                ee.w8(obj + 0x12, u8(ctx.rng.range(2, s64(b11))));
            } else {
                ee.w8(obj + 0x10, u8(ctx.rng.range(0, 3)));
                ee.w8(obj + 0x11, u8(ctx.rng.range(0, 0x100)));
                ee.w8(obj + 0x12, u8(ctx.rng.range(0, 0x100)));
            }
            const u32 sub = 0x5100 + 0x40 * i;
            if (ctx.rng.chance(0.3))
                ee.w32(sub + 0x28, 0x00100000u | u32(ctx.rng.range(0, 0xFFFF)));
            if (ctx.rng.chance(0.3))
                ee.w32(sub + 4, ee.r32(sub + 4) | 0x00080000u);
        }
        // The demo state and its gate fields. The `deep` mode passes every leaf gate so the
        // request/pick/tail paths get real coverage; the random mode keeps the early returns.
        const bool deep = ctx.rng.chance(0.6);
        ee.w32(0x2A8BF8, deep ? u32(ctx.rng.range(0, 9))
                              : (ctx.rng.chance(0.4) ? 9u : u32(ctx.rng.range(0, 12))));
        ee.w32(0x357D38, ctx.rng.chance(0.5) ? 4u : u32(ctx.rng.range(0, 6)));
        ee.w16(0x6800 + 0x14C,
               u16(deep || ctx.rng.chance(0.8) ? 0 : ctx.rng.range(1, 4)));
        ee.w16(kAi + 0x428,
               u16(ctx.rng.chance(0.4) ? ctx.rng.range(0x1C71, 0x2000)
                                       : ctx.rng.range(0, 0x1C70)));
        ee.w32(kAi + 0x42C, ctx.rng.chance(0.5) ? 0 : u32(ctx.rng.range(1, 4)));
        // The scripted-self gate inputs (0x1B3F80).
        ee.w32(0x357D44, u32(ctx.rng.range(0, 0x14)));
        ee.w32(0x357830, u32(ctx.rng.range(0, 0x16)));
        ee.w32(0x3577F8, ctx.rng.chance(0.3) ? kSelf : u32(ctx.rng.range(0, 0x100)));
        ee.w32(0x2A9420, 0x7000);
        ee.w8(0x2A9420 + 0x19D, u8(ctx.rng.range(0, 2)));
        ee.w32(0x7000 + 0x68, ctx.rng.chance(0.4) ? kSelf : u32(ctx.rng.range(0, 0x100)));
        ee.w32(0x2A9424, 0x7100);
        ee.w32(0x7100 + 0x68, ctx.rng.chance(0.4) ? kSelf : u32(ctx.rng.range(0, 0x100)));
        ee.w16(kSelf + 0x2E4,
               u16(deep || ctx.rng.chance(0.5) ? ctx.rng.range(0x5A, 0x100)
                                               : ctx.rng.range(0, 0x59)));
        // The leaf gates, biased so the deep request/pick paths are reached often enough
        // for the tail mutations to bite (the early returns still fire on the tail of the
        // distributions).
        ee.w32(kAi + 0x430, deep ? 5u
                                 : (ctx.rng.chance(0.5) ? u32(ctx.rng.range(3, 4))
                                                        : u32(ctx.rng.range(0, 8))));
        ee.w32(kAi + 0x18, u32(deep ? ctx.rng.range(0, 3) : ctx.rng.range(0, 6)));
        ee.w32(kAi + 0x6C, u32(deep ? ctx.rng.range(-3, 1) : ctx.rng.range(-3, 4)));
        ee.w32(kAi + 0x5C, u32(deep ? ctx.rng.range(0, 5) : ctx.rng.range(0, 9)));
        ee.w32(kAi + 0x2BC, deep || ctx.rng.chance(0.75) ? 0 : 1u);
        if (deep || ctx.rng.chance(0.7)) {
            ee.w32(kAi + 0x250, 0);
            ee.w32(kAi + 0x254, 1);
        } else {
            ee.w32(kAi + 0x250, u32(ctx.rng.range(0, 3)));
            ee.w32(kAi + 0x254, u32(ctx.rng.range(0, 3)));
        }
        ee.w32(kAi + 0x48, deep ? 0 : (ctx.rng.chance(0.5) ? 0 : u32(ctx.rng.range(1, 3))));
        ee.w32(kAi + 0x94, u32(ctx.rng.range(-2, 3)));
        ee.w32(kAi + 0x29C, ctx.rng.chance(0.5) ? 0 : 1u);
        ee.w32(kAi + 0x1C, u32(ctx.rng.range(0, 6)));
        ee.w32(kAi + 0x32C, ctx.rng.chance(0.3) ? 0x7402u : u32(ctx.rng.range(0, 8)));
        ee.w32(kAi + 0x320,
               ctx.rng.chance(0.5) ? 0x00080000u : u32(ctx.rng.range(0, 0x10)));
        ee.w32(kAi + 0x8C, ctx.rng.chance(0.4) ? u32(ctx.rng.range(-4, 4))
                                               : u32(ctx.rng.range(0, 0x1200)));
        // The tail header: absent, the 0x3029 code, the 0x2821 code, or an unrelated code.
        switch (ctx.rng.range(0, 4)) {
        case 0:
            ee.w32(kAi + 0x84, 0);
            break;
        case 1:
            ee.w32(kAi + 0x84, 0x6E00);
            ee.w16(0x6E00 + 4, 0x3029);
            break;
        case 2:
            ee.w32(kAi + 0x84, 0x6E10);
            ee.w16(0x6E10 + 4, 0x2821);
            break;
        default:
            ee.w32(kAi + 0x84, 0x6E10);
            ee.w16(0x6E10 + 4, u16(ctx.rng.range(0, 0x2000)));
            break;
        }
        // The 0x1CD318 gates (as in its own test).
        ee.w32(kAi + 0x13C, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0xB8, u32(ctx.rng.range(0, 0x40)));
        ee.w32(kAi + 0x90, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0xDC, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0xE4, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0xBC, u32(ctx.rng.range(0, 0x20)));
        ee.w32(kAi + 0xC0, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x74, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0xB4, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x2C, u32(ctx.rng.range(0, 0x40)));
        ee.w32(kAi + 0x294, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x2A0, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x2AC, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x3C4, u32(ctx.rng.range(0, 3)));
        ee.w32(kAi + 0x58, u32(ctx.rng.range(-4, 4)));
        // The 0x1CD410 block's guard reads these as signed and enters only when both are
        // negative, so seed negatives often enough to exercise the rand inside it.
        ee.w32(kAi + 0x5C, u32(ctx.rng.range(-6, 2)));
        ee.w32(kAi + 0x60, u32(ctx.rng.range(-6, 2)));
        for (const u32 off : {0x380u, 0x382u, 0x35Au, 0x350u, 0x352u, 0x354u, 0x376u})
            ee.w16(kAi + off, u16(ctx.rng.range(-0x400, 0x1400)));
        ee.w16(kSelf + 0x82, u16(ctx.rng.range(0, 0x5000)));
        ee.w8(kSelf + 0x261, u8(ctx.rng.range(0, 2)));
        ee.w16(kSelf + 0x94, u16(ctx.rng.range(0, 0x60)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001CDF00, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_behavior_1cdf00(std::span<u8>(port), queue_req_cb))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(fight_ai_frame_update_1c6200, "fn_001C6200 vs t4r::fight::ai_frame_update_1c6200") {
    ctx.iterations = std::min(ctx.iterations, 300);
    const auto fbits = [](float v) { return ee::from_host(v); };
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 CORE = 0x6800, D = 0x6600;
        // The moveset world for the demo tail's 0x1A0308 chain (also seeds the rand states).
        seed_1caf08_moveset(ee, ctx.rng, CORE);
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, CORE);
        // The opponent context: sometimes the moveset chain's record so the matched path
        // (CORE+0xC0 == 0x1A0308(CORE, id)) is reachable.
        u32 E = 0x6A00;
        bool matched = false;
        if (ctx.rng.chance(0.3)) {
            std::vector<u8> tmp(kRam);
            ee.read_bytes(0, tmp.data(), kRam);
            const u32 rec = fight::moveset_record_alt(std::span<u8>(tmp), CORE, 0x8001u);
            if (rec + 0x40u < kRam) {
                E = rec;
                matched = true;
            }
        }
        ee.w32(CORE + 0xC0, E);
        ee.w32(kSelf + 0xC0, D);
        // The D context.
        u32 d28 = u32(ctx.rng.range(0, 0xFFFF));
        if (ctx.rng.chance(0.5))
            d28 |= 0x00100000u;
        if (ctx.rng.chance(0.4))
            d28 |= 4u;
        ee.w32(D + 0x28, d28);
        ee.w32(D + 0x4, ctx.rng.chance(0.5) ? 0x00200000u : 0u);
        ee.w32(D + 0x8, ctx.rng.chance(0.5) ? 0x00200000u : 0u);
        ee.w8(D + 0x30, u8(ctx.rng.range(0, 0x40)));
        ee.w8(D + 0x31, u8(ctx.rng.range(0, 0x40)));
        ee.w16(D + 0x14, u16(ctx.rng.range(0, 0x100)));
        // The E context.
        ee.w8(E + 0x30, u8(ctx.rng.range(0, 0x40)));
        ee.w8(E + 0x31, u8(ctx.rng.range(0, 0x40)));
        ee.w32(E + 8, ctx.rng.chance(0.5) ? 0x00400000u : u32(ctx.rng.range(0, 0xFF)));
        ee.w32(E + 0xC, 0x6F00);
        ee.w8(0x6F00 + 0x11, u8(ctx.rng.range(0, 0x40)));
        ee.w16(E + 0x14, u16(ctx.rng.chance(0.2) ? 0x3187 : ctx.rng.range(0, 0x100)));
        ee.w8(CORE + 0x173, u8(ctx.rng.range(0, 2)));
        // SELF.
        ee.w16(kSelf + 0x82,
               u16(ctx.rng.chance(0.3) ? ctx.rng.range(0x3001, 0x6000) : ctx.rng.range(0, 0x2000)));
        ee.w16(kSelf + 0x94, u16(ctx.rng.range(0, 0x40)));
        ee.w8(kSelf + 0x173, u8(ctx.rng.range(0, 2)));
        ee.w32(kSelf + 0x20C, fbits(ctx.rng.uniform(-100, 100)));
        for (u32 i = 0; i < 3; i++)
            ee.w32(kSelf + 0x6B0 + 4 * i, ctx.rng.chance(0.5) ? 0u : fbits(ctx.rng.uniform(1, 50)));
        ee.w32(kSelf + 0xE00, fbits(ctx.rng.uniform(-500, 500)));
        ee.w32(kSelf + 0xE08, fbits(ctx.rng.uniform(-500, 500)));
        ee.w8(kSelf + 0x27D, u8(ctx.rng.range(0, 0x10)));
        // CORE.
        ee.w32(CORE + 0x6BC, u32(ctx.rng.range(0, 200)));
        ee.w32(CORE + 0x6C0, u32(ctx.rng.range(0, 2000)));
        ee.w16(CORE + 0x82,
               u16(ctx.rng.chance(0.3) ? ctx.rng.range(0x6001, 0x7000) : ctx.rng.range(0, 0x6000)));
        ee.w16(CORE + 0x94, u16(ctx.rng.range(0, 0x40)));
        ee.w8(CORE + 0x261, u8(ctx.rng.range(0, 2)));
        const u32 c4c = ctx.rng.chance(0.7) ? u32(ctx.rng.range(1, 4)) : 0u;
        ee.w32(CORE + 0x4C, c4c);
        // lw CORE+0xF08 + 0x18C runs before the xori check, so the small index 6 is only
        // reachable when CORE+0x4C != 0 skips that load.
        ee.w32(CORE + 0xF08, (c4c != 0 && ctx.rng.chance(0.3)) ? 6u : 0x6900u);
        // The anchor paths need aligned pointers: lw(0x6900+0x18C) + 0x2B0 and
        // lw(n+0x24) + n*64 + 0x30, so the node ids must be multiples of 4.
        ee.w32(0x6900 + 0x18C, u32(4 * ctx.rng.range(0, 0x40)));
        for (u32 v = 0; v <= 0xFC; v += 4)
            ee.w32(v + 0x24, u32(4 * ctx.rng.range(0x400, 0x800)));
        ee.w32(CORE + 0xF0C, u32(ctx.rng.range(0, 0x100)));
        ee.w32(CORE + 0x20, fbits(ctx.rng.uniform(-200, 200)));
        for (u32 i = 0; i < 3; i++)
            ee.w32(CORE + 0x6B0 + 4 * i, ctx.rng.chance(0.5) ? 0u : fbits(ctx.rng.uniform(1, 50)));
        ee.w32(CORE + 0xE00, fbits(ctx.rng.uniform(-500, 500)));
        ee.w32(CORE + 0xE08, fbits(ctx.rng.uniform(-500, 500)));
        ee.w32(CORE + 0x68, matched && ctx.rng.chance(0.5) ? kSelf : 0x6D00u);
        ee.w8(0x6D00 + 0x27D, u8(ctx.rng.range(0, 0x10)));
        // The bone id->node table (node_index(4) on the CORE+0xF08 == 6 path): multiples of 4.
        for (u32 i = 0; i < 0x6Fu; i++)
            ee.w16(0x2B0AC8 + 2 * i, u16(4 * ctx.rng.range(0, 0x3F)));
        // The gp float constants. 0x355124/0x355128 scale the wobble accumulator for the
        // sinf at 0x297B30, bit-exact only for arguments up to ~201, so keep those small.
        for (u32 i = 0; i < 11; i++)
            ee.w32(0x355124 + 4 * i, i < 2 ? fbits(ctx.rng.uniform(-0.001f, 0.001f))
                                           : fbits(ctx.rng.uniform(-50, 50)));
        ee.w32(0x356060, fbits(ctx.rng.uniform(-100, 100)));
        // The demo state and the mode getter (demo_active = mode 9 && sub-state 4).
        ee.w32(0x2A8BF8, u32(ctx.rng.chance(0.4) ? 9 : ctx.rng.range(0, 12)));
        ee.w32(0x357D38, u32(ctx.rng.chance(0.5) ? 4 : ctx.rng.range(0, 6)));
        ee.w32(0x357D44, u32(ctx.rng.range(0, 0x14)));
        ee.w32(kAi + 0x31C, ctx.rng.chance(0.4) ? 0x00080000u : u32(ctx.rng.range(-0x40, 0x40)));
        // The AI block: the plain words get small random values, then the biased fields.
        for (const u32 off :
             {0x14u, 0x20u, 0x24u, 0x28u, 0x2Cu, 0x30u, 0x34u, 0x44u, 0x48u, 0x4Cu, 0x54u, 0x64u,
              0x68u, 0x70u, 0x78u, 0x7Cu, 0x8Cu, 0x90u, 0x94u, 0xB4u, 0xB8u, 0xBCu, 0xC0u, 0xD8u,
              0xDCu, 0xE0u, 0xE4u, 0xE8u, 0xF0u, 0x13Cu, 0x250u, 0x268u, 0x290u, 0x294u, 0x298u,
              0x2A0u, 0x2A4u, 0x2B0u, 0x2B4u, 0x2BCu, 0x31Cu, 0x428u})
            ee.w32(kAi + off, u32(ctx.rng.range(-0x40, 0x40)));
        for (u32 k = 0; k <= 20; k++)
            ee.w32(kAi + 0x2C0 + 4 * k, u32(ctx.rng.range(0, 3)));
        ee.w32(kAi + 0x18, u32(ctx.rng.range(0, 6)));
        ee.w32(kAi + 0x1C, u32(ctx.rng.range(0, 6)));
        const s32 h74 = ctx.rng.range(0, 3);
        ee.w32(kAi + 0x74, h74 == 0 ? 0u : (h74 == 1 ? kSelf : D));
        ee.w32(kAi + 0x80, ctx.rng.chance(0.5) ? D : u32(ctx.rng.range(0, 0x100)));
        ee.w32(kAi + 0x278, ctx.rng.chance(0.5) ? E : u32(ctx.rng.range(0, 0x100)));
        ee.w32(kAi + 0x28C, ctx.rng.chance(0.6) ? 1u : 0u);
        ee.w32(kAi + 0x29C, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x2AC, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(0, 2)));
        u32 w320;
        if (ctx.rng.chance(0.6)) {
            const u32 ids[3] = {0x2821u, 0x3029u, 0x1052u};
            w320 = ids[size_t(ctx.rng.range(0, 2))];
        } else {
            w320 = u32(ctx.rng.range(0, 0x40));
        }
        ee.w32(kAi + 0x320, w320 | (ctx.rng.chance(0.4) ? 0x00400000u : 0u) |
                                 u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x328,
               u32(ctx.rng.range(0, 0x10)) | (ctx.rng.chance(0.4) ? 0x00400000u : 0u) |
                   (ctx.rng.chance(0.3) ? 0x00080000u : 0u));
        ee.w32(kAi + 0x32C,
               u32(ctx.rng.chance(0.2) ? 0x7402 : ctx.rng.range(0, 0x10)) |
                   (ctx.rng.chance(0.4) ? 0x00200000u : 0u) |
                   (ctx.rng.chance(0.3) ? 0x00080000u : 0u) | u32(ctx.rng.range(0, 8)));
        u32 w330;
        if (ctx.rng.chance(0.6)) {
            const u32 opts[6] = {0x10Fu, 0x217u, 0x31Fu, 0x412u, 0x607u, 0x706u};
            w330 = opts[size_t(ctx.rng.range(0, 5))];
        } else {
            w330 = u32(ctx.rng.range(0, 0x800));
        }
        ee.w32(kAi + 0x330, w330);
        for (const u32 off : {0x3ACu, 0x3AEu, 0x3B0u, 0x3B2u, 0x3B6u, 0x3B8u, 0x3BAu, 0x3BCu,
                              0x3BEu})
            ee.w16(kAi + off, u16(ctx.rng.range(-100, 400)));
        ee.w16(kAi + 0x3C2, u16(ctx.rng.range(-100, 100)));
        ee.w16(kAi + 0x380, u16(ctx.rng.range(-0x400, 0x1400)));
        for (const u32 off : {0x352u, 0x354u, 0x35Au, 0x35Cu})
            ee.w16(kAi + off, u16(ctx.rng.range(0, 0x100)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x001C6200, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))),
                      u64(s64(fight::ai_frame_update_1c6200(std::span<u8>(port)))),
                      [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

namespace {

// The shared seeding for the 0x1D1360/0x1D2190 pair: the frame_decide context (entry table,
// queue slots, self/core contexts) plus the gate-ladder words the state pick reads. The core
// context at 0x4100 carries the state id that the 58-id tree and the 0x6DB9 gates test.
void seed_1d1360_world(Ee& ee, Rng& rng, u32 core) {
    ee.w32(0x356178, kAi);
    ee.w32(0x35617C, kSelf);
    ee.w32(0x356180, core);
    seed_move_list(ee, rng);
    for (u32 i = 0; i < 10; i++) {
        const u32 req = 0x5C00 + 0x20 * i;
        queue_stub_reqs(ee, rng, req);
        ee.w32((i < 4 ? 0x5300u + 0x14 * i : 0x5500u + 0x14 * (i - 4)) + 4, req);
    }
    // The self context carries the entry table; the core context carries the state id.
    ee.w32(kSelf + 0xC0, 0x4000);
    ee.w32(0x400C, 0x5300);
    ee.w16(0x4014, u16(rng.range(0, 0x3F0))); // never in the 0x1C50B8 set
    ee.w32(core + 0xC0, 0x4100);
    static constexpr u16 kTreeIds[] = {0x0135u, 0x194Cu, 0x6FFAu, 0x9D64u, 0xC1BFu};
    ee.w16(0x4114, u16(rng.chance(0.3)
                           ? kTreeIds[size_t(rng.range(0, 4))]
                           : (rng.chance(0.15) ? 0x6DB9 : rng.range(0, 0x800))));
    ee.w8(0x4130, u8(rng.chance(0.5) ? 0 : rng.range(1, 3)));
    ee.w8(0x4131, u8(rng.range(0, 0x40)));
    ee.w8(0x411D, u8(rng.chance(0.5) ? 0 : rng.range(1, 2)));
    ee.w32(0x4128, rng.chance(0.3) ? 0x80000000u : u32(rng.range(0, 0x100)));
    ee.w16(core + 0x94, u16(rng.range(0, 0x40)));
    ee.w16(core + 0x82, u16(rng.range(0, 0x8000)));
    ee.w16(core + 0x80, u16(rng.range(0, 0x200)));
    ee.w16(core + 0x14C, u16(rng.chance(0.7) ? 0 : rng.range(1, 4)));
    ee.w8(core + 0x261, u8(rng.chance(0.8) ? 0 : rng.range(1, 2)));
    ee.w32(core + 0xDA8, u32(rng.range(-5, 5)));
    // SELF: the scripted gate, the character row (9 reaches the charid-9 block), flags.
    ee.w16(kSelf + 0x2E4, u16(rng.chance(0.7) ? rng.range(0, 0x59) : rng.range(0x5A, 0x200)));
    ee.w32(kSelf + 0x40, rng.chance(0.2) ? 9u : u32(rng.range(0, 5)));
    ee.w8(kSelf + 0x261, u8(rng.chance(0.8) ? 0 : rng.range(1, 2)));
    ee.w16(kSelf + 0x82, u16(rng.range(0, 0x8000)));
    ee.w16(kSelf + 0x88, u16(rng.chance(0.5) ? 0 : rng.range(1, 3)));
    ee.w16(kSelf + 0xC8, u16(rng.chance(0.5) ? 0x2821 : rng.range(0, 3)));
    ee.w32(kSelf + 0xDA8, u32(rng.range(-5, 5)));
    // The demo state, the mode getter and the 0x197B18 value (small divisors for the mod
    // gates in the demo-gated blocks).
    static constexpr u32 kModes[] = {9u, 7u, 8u, 0u, 3u};
    const u32 mode = kModes[size_t(rng.range(0, 4))];
    ee.w32(0x2A8BF8, mode);
    ee.w32(0x357D38, mode == 9 ? u32(rng.chance(0.5) ? 4 : 1) : 4u);
    ee.w32(0x357D44, rng.chance(0.2) ? 0x13u : u32(rng.range(0, 0x14)));
    static constexpr u32 kGetter[] = {0u, 1u, 2u, 3u, 4u, 6u};
    ee.w32(0x357D68, kGetter[size_t(rng.range(0, 5))]);
    // The 0x357858 float gate: below, at and above the 0xB86 limit; negative; +Inf.
    static constexpr u32 kGates[] = {0x41B00000u, 0x45930000u, 0x45B86000u, 0x42C80000u,
                                     0xC0000000u, 0x7F800000u};
    ee.w32(0x357858, kGates[size_t(rng.range(0, 5))]);
    // The AI gate ladder.
    ee.w32(kAi + 0x310, u32(rng.chance(0.3) ? rng.range(-0x10, -1) : rng.range(0, 0x100)));
    ee.w32(kAi + 0x314, u32(rng.range(0, 0x40)));
    ee.w32(kAi + 0x318, u32(rng.chance(0.85) ? rng.range(0, 0xB3) : rng.range(0xB4, 0x200)));
    ee.w32(kAi + 0x320,
           u32(rng.chance(0.8) ? rng.range(0, 0xFFFF) | 0x404 : rng.range(0, 0xFFFF)) |
               (rng.chance(0.3) ? 0x00400000u : 0u));
    ee.w32(kAi + 0x324, u32(rng.chance(0.7) ? 0 : rng.range(1, 3)));
    ee.w32(kAi + 0x328,
           u32(rng.range(0, 0xFFFF)) | (rng.chance(0.3) ? 0x00400000u : 0u) |
               (rng.chance(0.3) ? 0x10000u : 0u));
    ee.w32(kAi + 0x32C, u32(rng.range(0, 0xFFFF) | (rng.chance(0.4) ? 0x10000 : 0) |
                                 (rng.chance(0.4) ? 0x200000 : 0) |
                                 (rng.chance(0.3) ? 0x100000 : 0) | u32(rng.range(0, 1) & 2)));
    static constexpr u32 kStates[] = {0x412u, 0x217u, 0x607u, 0x706u, 0x10Fu, 0x31Fu};
    ee.w32(kAi + 0x330,
           rng.chance(0.6) ? kStates[size_t(rng.range(0, 5))] : u32(rng.range(0, 0x800)));
    for (u32 i = 0; i < 4; i++)
        ee.w16(kAi + 0x334 + 2 * i, u16(rng.range(-0x8000, 0x7FFF)));
    ee.w32(kAi + 0x18, u32(rng.range(0, 6)));
    ee.w32(kAi + 0x1C, u32(rng.range(0, 6)));
    ee.w32(kAi + 0x2C, u32(rng.range(0, 0x12)));
    ee.w32(kAi + 0x8C, u32(rng.chance(0.5) ? rng.range(-0x40, -1) : rng.range(0, 0x40)));
    ee.w32(kAi + 0x98, u32(rng.chance(0.5) ? rng.range(-5, -1) : rng.range(0, 5)));
    // The counter words around their gates (the 0x1F/0x1E limits and the 4..10 window).
    ee.w32(kAi + 0x298, u32(rng.chance(0.5) ? rng.range(0, 10) : rng.range(0, 0x40)));
    ee.w32(kAi + 0x2A0, u32(rng.chance(0.5) ? rng.range(0x1C, 0x22) : rng.range(0, 0x40)));
    ee.w32(kAi + 0x27C, rng.chance(0.3) ? 0x4100u : u32(rng.range(0, 0x100)));
    ee.w32(kAi + 0x288, u32(rng.range(0, 3)));
    ee.w32(kAi + 0x2B0, u32(rng.chance(0.5) ? rng.range(-0x40, -1) : rng.range(0, 0x40)));
    ee.w32(kAi + 0x2BC, u32(rng.chance(0.7) ? 0 : rng.range(1, 3)));
    ee.w32(kAi + 0xE8, u32(rng.range(0, 3)));
    ee.w32(kAi + 0xF0, u32(rng.chance(0.4) ? 1 : rng.range(0, 9)));
    // A negative AI+0xC8 routes the state pick to the F0 != 0 -> selector 4 path.
    ee.w32(kAi + 0xC8, rng.chance(0.3) ? u32(rng.range(-0x100, -1)) : u32(rng.range(0, 0x100)));
    ee.w32(kAi + 0x29C, u32(rng.chance(0.5)));
    ee.w32(kAi + 0x2AC, u32(rng.chance(0.5)));
    ee.w32(kAi + 0x3C4, u32(rng.range(0, 4)));
    ee.w16(kAi + 0x428, u16(rng.chance(0.5) ? rng.range(0, 0x1C70) : rng.range(0x1C71, 0x3000)));
    ee.w32(kAi + 0x42C, rng.chance(0.5) ? 0u : u32(rng.range(1, 3)));
    for (const u32 off : {0x356u, 0x358u, 0x35Au, 0x35Cu, 0x35Eu, 0x374u, 0x380u, 0x394u,
                          0x398u, 0x3A8u, 0x3AAu})
        ee.w16(kAi + off, u16(rng.range(-0x400, 0x1400)));
    for (u32 k = 0; k < 0x14; k++)
        ee.w32(kAi + 0x2C0 + 4 * k, u32(rng.chance(0.3) ? 0x4100 : rng.range(0, 0x7FFFFFFF)));
    ee.w32(kAi + 0xA4, u32(rng.range(0, 0x30)));
    ee.w32(kAi + 0xA8, u32(rng.chance(0.5) ? 0 : rng.range(1, 4)));
    // The arm-idle test words, the context pointers and the direction-pick words.
    ee.w32(kAi, rng.u32_());
    ee.w16(kAi + 4, u16(rng.u32_()));
    ee.w16(kAi + 6, u16(rng.u32_()));
    ee.w32(kAi + 0x74, rng.chance(0.4) ? 0u : (rng.chance(0.5) ? kSelf : 0x4100u));
    ee.w32(kAi + 0x90, u32(rng.range(0, 3)));
    ee.w32(kAi + 0x94, u32(rng.range(0, 2)));
    ee.w32(kAi + 0xC0, rng.chance(0.5) ? 0x4100u : 0u);
    ee.w32(kAi + 0x40C, u32(rng.range(0, 1)));
    ee.w32(kAi + 0x410, u32(rng.range(0, 1)));
    ee.w16(kAi + 0x41C, u16(rng.range(-40, 40)));
    ee.w16(kAi + 0x41E, u16(rng.range(-40, 40)));
    // Queue slots: valid sub pointers and payload blocks for the scan callbacks.
    for (u32 i = 0; i < 0x30; i++) {
        ee.w32(kAiQueue + 12 * i, u32(rng.range(0, 1)));
        ee.w32(kAiQueue + 12 * i + 4, 0x5E00);
        ee.w32(kAiQueue + 12 * i + 8, 0x5500);
    }
    for (u32 s = 0; s < 6; s++)
        ee.w16(0x5500 + 0x14 * s, u16(rng.chance(0.3) ? 0x8001 : rng.range(0, 0x40)));
    ee.w8(0x5E1D, u8(rng.chance(0.5) ? 0 : rng.range(1, 2)));
    ee.w8(0x5E30, u8(rng.chance(0.5) ? 0 : rng.range(1, 2)));
    ee.w32(0x5E04, u32(rng.range(0, 0xFFFF) | (rng.chance(0.5) ? 1u : 0u) |
                         (rng.chance(0.3) ? 0x00020000u : 0u)));
    ee.w32(0x5E08, rng.u32_());
    // The 0x1A43A0 req-chain walk needs a terminated node list at sub+0x18 (the last node's
    // chain starts with the 0x107 terminator, so the walk always ends).
    ee.w32(0x5E18, 0x5F00);
    for (u32 k = 0; k < 3; k++) {
        const u32 reqs = 0x5F40 + 0x40 * k;
        if (k == 2)
            ee.w16(reqs, 0x107);
        else
            queue_stub_reqs(ee, rng, reqs);
        ee.w32(0x5F00 + 12 * k, reqs);
        ee.w16(0x5F00 + 12 * k + 4, u16(rng.range(-3, 3)));
    }
    // The RNG: the main LCG base pointer and both seed states.
    ee.w32(0x304B94, 0x4800);
    ee.w32(0x4858, u32(rng.range(0, 0x7FFFFFFF)));
    ee.w32(0x3569D8, u32(rng.range(0, 0x7FFFFFFF)));
    // Bias: force the state pick's selector-4 exit (negative AI+0xC8, AI+0xF0 in [3, 8])
    // with the 0x2BC staging gate open and a small timer, so the F0 machine's cases run.
    if (rng.chance(0.12)) {
        ee.w32(kAi + 0xF0, rng.chance(0.5) ? 5u : u32(rng.range(3, 8)));
        ee.w32(kAi + 0xC8, u32(-1));
        ee.w32(kAi + 0x2BC, 0);
        ee.w32(kAi + 0x94, 1);
        ee.w8(0x4130, 0); // keep the stance block from rewriting AI+0xF0 to 2
        ee.w32(0x357858, 0x41B00000u); // 22.0, under the 0xB87 gate
        ee.w16(kSelf + 0x2E4, 0x100);  // past the scripted gate
        ee.w32(0x2A8BF8, 0);           // not a demo frame
    }
}

} // namespace

DIFF_TEST(fight_ai_state_pick_1d1360, "fn_001D1360 vs t4r::fight::ai_state_pick_1d1360") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 core = 0x2800;
        seed_1d1360_world(ee, ctx.rng, core);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001D1360, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(r.v0.lo),
            u64(u32(fight::ai_state_pick_1d1360(std::span<u8>(port), kAi, kSelf, core))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_fight_dispatch_1d2190,
          "fn_001D2190 vs t4r::fight::ai_fight_dispatch_1d2190") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 core = 0x2800;
        seed_1d1360_world(ee, ctx.rng, core);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001D2190, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(r.v0.lo),
            u64(u32(fight::ai_fight_dispatch_1d2190(std::span<u8>(port), kAi, kSelf, core,
                                                    queue_req_cb))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

// Extra seeding for the reaction cluster: the AI+0xC4/0x44/0x48/0x54..0x68 timer words,
// the switch indices past the table ends and the 0x1D2BB8 window edges.
void seed_1d05f0_extra(Ee& ee, Rng& rng, u32 core) {
    seed_direction_globals(ee, rng);
    ee.w32(kAi + 0xC4, u32(rng.chance(0.8) ? rng.range(-0x40, -1) : rng.range(0, 4)));
    ee.w32(kAi + 0x44,
           u32(rng.chance(0.4) ? rng.range(-0x40, -1)
                               : (rng.chance(0.5) ? rng.range(0, 0x1D) : rng.range(0x1E, 0x40))));
    ee.w32(kAi + 0x48, u32(rng.range(0, 4)));
    for (const u32 off : {0x54u, 0x60u, 0x64u, 0x68u})
        ee.w32(kAi + off, u32(rng.chance(0.5) ? rng.range(-0x40, -1) : rng.range(0, 0x40)));
    ee.w16(kAi + 8, u16(rng.u32_()));
    ee.w32(kAi + 0x30, u32(rng.chance(0.5) ? rng.range(0, 0x2D0) : rng.range(0x2D1, 0x400)));
    ee.w32(kAi + 0x294, u32(rng.chance(0.5)));
    ee.w32(kAi + 0x3CC, u32(rng.chance(0.3) ? 0 : rng.range(1, 3)));
    ee.w32(kAi + 0x414, u32(rng.chance(0.5)));
    ee.w16(kAi + 0x418, u16(rng.chance(0.5) ? 0 : rng.range(1, 3)));
    ee.w16(kAi + 0x386, u16(rng.range(-0x400, 0x1400)));
    const s32 g = rng.range(-40, 40), h = rng.chance(0.4) ? g : rng.range(-40, 40);
    ee.w16(kAi + 0x424, u16(g));
    ee.w16(kAi + 0x426, u16(h));
    // Past the 6-entry table ends (the return-0 guard) some of the time.
    ee.w32(kAi + 0x18, u32(rng.chance(0.8) ? rng.range(0, 5) : rng.range(6, 9)));
    ee.w32(kAi + 0x1C, u32(rng.chance(0.8) ? rng.range(0, 5) : rng.range(6, 9)));
    // The 0x1D2BB8 lhu core+0x80 window edges (0x101, 0x7FFF/0x8000, 0xFFEE/0xFFEF).
    static constexpr u16 kWin[] = {0x0000u, 0x0FFu, 0x100u, 0x101u, 0x102u, 0x7FFFu, 0x8000u,
                                   0x8001u, 0xFFEEu, 0xFFEFu, 0xFFFFu};
    ee.w16(core + 0x80, kWin[size_t(rng.range(0, 10))]);
}

DIFF_TEST(fight_ai_reaction_delay_1d02e0,
          "fn_001D02E0 vs t4r::fight::ai_reaction_delay_1d02e0") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 core = 0x2800;
        seed_1d1360_world(ee, ctx.rng, core);
        seed_1d05f0_extra(ee, ctx.rng, core);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001D02E0, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(r.v0.lo), u64(s64(fight::ai_reaction_delay_1d02e0(std::span<u8>(port), kAi))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_side_flag_1d2bb8, "fn_001D2BB8 vs t4r::fight::ai_side_flag_1d2bb8") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 core = 0x2800;
        ee.w32(0x356178, kAi);
        ee.w32(0x35617C, kSelf);
        ee.w32(0x356180, core);
        ee.w32(0x304B94, 0x4800);
        ee.w32(0x4858, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        ee.w32(core + 0xDA8, u32(ctx.rng.range(-5, 5)));
        ee.w32(kSelf + 0xDA8, u32(ctx.rng.range(-5, 5)));
        static constexpr u16 kWin[] = {0x0000u, 0x0FFu, 0x100u, 0x101u, 0x102u, 0x7FFFu,
                                       0x8000u, 0x8001u, 0xFFEEu, 0xFFEFu, 0xFFFFu};
        ee.w16(core + 0x80, kWin[size_t(ctx.rng.range(0, 10))]);
        ee.w32(kAi + 0x40C, u32(ctx.rng.range(0, 2)));
        ee.w32(kAi + 0x410, u32(ctx.rng.range(0, 2)));
        // Equal pairs some of the time: the 0x41C == 0x41E fall-through to the 0x424/0x426
        // compare, and the lo == hi edge of both compares, must be hit.
        const s32 c = ctx.rng.range(-40, 40), e = ctx.rng.chance(0.4) ? c : ctx.rng.range(-40, 40);
        const s32 g = ctx.rng.range(-40, 40), h = ctx.rng.chance(0.4) ? g : ctx.rng.range(-40, 40);
        ee.w16(kAi + 0x41C, u16(c));
        ee.w16(kAi + 0x41E, u16(e));
        ee.w16(kAi + 0x424, u16(g));
        ee.w16(kAi + 0x426, u16(h));
        ee.w16(kAi + 6, u16(ctx.rng.u32_()));
        const s32 p = ctx.rng.chance(0.4) ? -1 : s32(ctx.rng.range(0, 3));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001D2BB8, {Arg::integer(p)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(r.v0.lo),
            u64(u32(fight::ai_side_flag_1d2bb8(std::span<u8>(port), kAi, kSelf, core, p))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

DIFF_TEST(fight_ai_reaction_update_1d05f0,
          "fn_001D05F0 vs t4r::fight::ai_reaction_update_1d05f0") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 core = 0x2800;
        seed_1d1360_world(ee, ctx.rng, core);
        seed_1d05f0_extra(ee, ctx.rng, core);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001D05F0, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(
            u64(r.v0.lo),
            u64(s64(fight::ai_reaction_update_1d05f0(std::span<u8>(port), kAi, kSelf, core))),
            [&] { return "return"; });
        compare_all(ctx, orig, port);
    }
}

// A compact synthetic wall world for the core's wall scan, same shape as diff_wall_scan.cpp's:
// a holder of type 3/9 objects whose sublists carry quads facing the fighter plus noise
// records. The pool at 0x60000 keeps clear of the AI world's tables (0x4000..0x6A00).
static void seed_core_wall_world(Ee& ee, Rng& r, float px, float pz, float facing) {
    constexpr u32 kScenes = 0x2C6E88, kList = 0x2C5600;
    const auto fb = [](float v) { return ee::from_host(v); };
    const auto noise = [&](u32 a, u32 n) {
        for (u32 b = 0; b < n; b += 4)
            ee.w32(a + b, r.u32_());
    };
    noise(kList, 0x820); // stale list slots; the 0x2C5040 tables stay
    u32 at = 0x60000;
    const auto take = [&](u32 n) {
        const u32 a = at;
        at += (n + 15) & ~15u;
        return a;
    };
    const auto wall = [&](u32 e) {
        noise(e, 0x50);
        for (const u32 off : {0x40u, 0x48u}) // keep the normal's x and z away from zero
            if ((ee.r32(e + off) & 0x7F800000u) == 0)
                ee.w32(e + off, fb(1.0f));
        if (r.chance(0.4))
            return; // plain noise record
        const float th = facing - float(r.range(0, 7)) * 0.7853982f; // one of the eight
        // Some walls sit beyond the near ring, so only the far radius can hit them.
        const float d = r.chance(0.12) ? 0.0f
                          : r.chance(0.3) ? r.uniform(1600, 3500)
                                          : r.uniform(60, 1400);
        const float w = r.uniform(200, 600), h = r.uniform(150, 400);
        const float ux = std::sin(th), uz = std::cos(th);  // fighter -> wall
        const float vx = std::cos(th), vz = -std::sin(th); // in-plane horizontal
        const float cx = px + d * ux, cz = pz + d * uz;
        const auto corner = [&](u32 off, float a, float y) {
            ee.w32(e + off + 0, fb(cx + a * vx));
            ee.w32(e + off + 4, fb(100.0f + y));
            ee.w32(e + off + 8, fb(cz + a * vz));
            ee.w32(e + off + 12, fb(r.uniform(-2, 2)));
        };
        corner(0x00, w, -h);
        corner(0x10, w, h);
        corner(0x20, -w, h);
        corner(0x30, -w, -h);
        ee.w32(e + 0x40, fb(ux)); // the plane normal is -(x, ., z)
        ee.w32(e + 0x48, fb(uz));
    };
    const u32 root = take(0x80);
    for (u32 k = 0; k < 16; k++)
        ee.w32(root + 4 * k, k % 5 == 0 ? 0x3F800000u : 0u); // identity
    const u32 g = take(0xC + 0x1C);
    ee.w32(g, 1);
    ee.w32(g + 4, 1);
    ee.w32(g + 8, fb(400));
    const u32 inert = take(0x80);
    ee.w32(inert + 0x44, 0);
    ee.w32(g + 0xC, inert);
    ee.w32(g + 0xC + 4, g + 0xC);
    ee.w32(root + 0x44, g);
    const u32 holder = take(0x80), n = u32(r.range(1, 4)), arr = take(0x80 * n);
    ee.w32(holder + 0x3C, n);
    ee.w32(holder + 0x40, arr);
    for (u32 k = 0; k < n; k++) {
        const u32 o = arr + 0x80 * k;
        noise(o, 0x80);
        ee.w8(o + 0x5C, 1);
        const float th = r.uniform(-3.15f, 3.15f), d = r.uniform(0, 1300);
        ee.w32(o + 0x60, fb(px + d * std::sin(th)));
        ee.w32(o + 0x68, fb(pz + d * std::cos(th)));
        ee.w32(o + 0x6C, fb(r.uniform(0, 400)));
        const u32 id = r.chance(0.75) ? u32(r.range(0, 1) ? 3 : 9)
                                      : u32(r.chance(0.5) ? r.range(0, 7) : r.range(0xB, 0x40));
        ee.w32(o + 0x40, id);
        const u32 owner = take(0x80);
        noise(owner, 0x80);
        if (r.chance(0.5))
            ee.w32(owner + 0x6C, 0);
        ee.w32(o + 0x58, r.chance(0.1) ? 0u : owner);
        if (id != 3 && id != 9)
            continue;
        const u32 sub = take(0x30 + 6 * 0x50);
        noise(sub, 0x30 + 6 * 0x50);
        const s32 count = s32(r.range(0, 5));
        ee.w32(sub + (id == 3 ? 0x10u : 0x0u), u32(count));
        ee.w32(o + 0x44, sub);
        for (s32 i = 0; i < count; i++)
            wall(sub + (id == 3 ? 0x20u : 0x10u) + 0x50 * u32(i));
    }
    ee.w32(kScenes, holder);
    ee.w32(kScenes + 8, root);
}

DIFF_TEST(fight_ai_core_1c3e60, "fn_001C3E60 vs t4r::fight::ai_core_1c3e60") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ctx.iterations = std::min(ctx.iterations, 120);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 CORE = 0x6800;
        seed_1d1360_world(ee, ctx.rng, CORE);
        // The context words the core snapshots into AI+0x31C..0x330: non-zero, so a wrong
        // snapshot value or a lost delay-slot store shows up. lw AI+0x320's low half doubles
        // as the tick's a1, so it hits the 0x1052 compare sometimes.
        ee.w32(0x4004, ctx.rng.chance(0.25) ? 0x1052u : u32(ctx.rng.range(1, 0x3FFF)));
        ee.w32(0x4008, ctx.rng.u32_());
        ee.w32(0x4104, u32(ctx.rng.range(1, 0xFFFF)));
        ee.w32(0x4108, u32(ctx.rng.range(1, 0xFFFF)));
        // The pose the wall scan reads.
        const float px = ctx.rng.uniform(-800, 800), pz = ctx.rng.uniform(-800, 800);
        const float facing = ctx.rng.uniform(-3.14f, 3.14f);
        ee.w32(kSelf + 0x20, ee::from_host(facing));
        ee.w32(kSelf + 0xE00, ee::from_host(px));
        ee.w32(kSelf + 0xE04, ee::from_host(ctx.rng.uniform(-200, 200)));
        ee.w32(kSelf + 0xE08, ee::from_host(pz));
        ee.w32(kSelf + 0xE0C, ee::from_host(ctx.rng.uniform(-2, 2)));
        seed_core_wall_world(ee, ctx.rng, px, pz, facing);
        // The state-id change counter and the state history.
        ee.w16(kSelf + 0x94, u16(ctx.rng.range(0, 0x50)));
        ee.w32(kAi + 0x3C, u32(ctx.rng.range(-8, 8)));
        ee.w16(kAi + 4, u16(ctx.rng.range(0, 0xFFFF)));
        for (u32 i = 0; i < 22; i++)
            ee.w32(kAi + 0x430 + 4 * i, ctx.rng.chance(0.1) ? 9u : u32(ctx.rng.range(0, 0x64)));
        ee.w32(0x356174, ctx.rng.chance(0.3)
                           ? ee.r32(kAi + 0x430)
                           : u32(ctx.rng.chance(0.1) ? 9 : ctx.rng.range(0, 0x64)));
        // The prob-callback slots: the ROM getter fn_00257D70 returns AI+0, which also
        // serves as the queue scan selector.
        ee.w32(kAi + 0xAC, ctx.rng.chance(0.15) ? 0u : 0x00257D70u);
        ee.w32(kAi + 0xB0, ctx.rng.chance(0.15) ? 0u : 0x00257D70u);
        const u32 cbret = [&] {
            switch (ctx.rng.range(0, 7)) {
                case 0: return 0xFFFFFFFDu; // -3: the queue pick
                case 1: return 0xFFFFFFFEu; // -2
                case 2: return 0xFFFFFFFFu; // -1
                case 3: return 0x2000u;
                case 4: return 0x8000u;
                default: return u32(ctx.rng.range(-1000, 1000));
            }
        }();
        ee.w32(kAi + 0x00, cbret);
        ee.w32(kAi + 0xC4, u32(ctx.rng.range(-4, 2)));
        ee.w16(kAi + 0x374, u16(ctx.rng.range(-1, 5000)));
        ee.w32(kAi + 0xB4, 0x001CA2D0u); // the constant-1 cancel leaf
        // The step-direction gate: sometimes an armed sequence.
        if (ctx.rng.chance(0.25)) {
            ee.w32(kAi + 0xC, 0x7400);
            ee.w16(0x7402, u16(ctx.rng.range(0, 6)));
            ee.w32(0x7404, 0x7500);
            for (u32 i = 0; i < 8; i++) {
                ee.w16(0x7500 + 4 * i, u16(ctx.rng.range(0, 0x3FF)));
                ee.w16(0x7500 + 4 * i + 2, u16(ctx.rng.range(0, 0xF)));
            }
        } else
            ee.w32(kAi + 0xC, 0);
        ee.w16(kAi + 0x10, u16(ctx.rng.range(0, 8)));
        // The round gate fires about a quarter of the time; the demo gate sometimes on.
        ee.w32(kSelf + 0x6D0, ctx.rng.chance(0.25) ? 1u : 0u);
        ee.w32(0x35601C, ctx.rng.chance(0.25) ? u32(ctx.rng.chance(0.5) ? 0 : 24)
                                              : u32(ctx.rng.range(1, 23)));
        if (ctx.rng.chance(0.2)) {
            ee.w32(0x2A8BF8, 9);
            ee.w32(0x357D38, 4);
        }
        // The action queue and its payload records.
        const u32 n = u32(ctx.rng.range(0, 8));
        ee.w32(kAi + 0xA4, n);
        ee.w32(kAi + 0xA8, u32(ctx.rng.range(0, s32(n))));
        for (u32 i = 0; i < 8; i++) {
            const u16 fired = ctx.rng.chance(0.6)
                                  ? u16(ctx.rng.range(1, 2))
                                  : u16(ctx.rng.chance(0.3) ? 0xFFFF : 0);
            ee.w16(kAiQueue + 12 * i, fired);
            ee.w32(kAiQueue + 12 * i + 4, 0x4900 + 0x40 * i);
            // The sub-entry with the terminated 0x1A43A0 node chain (0x5E18 -> 0x5F00).
            ee.w32(kAiQueue + 12 * i + 8, 0x5E00);
            ee.w32(0x4900 + 0x40 * i + 8,
                   ctx.rng.chance(0.5) ? u32(0x00400000 | ctx.rng.range(0, 0xFFFF))
                                       : u32(ctx.rng.range(0, 0xFFFF)));
            ee.w32(0x4900 + 0x40 * i + 0x30,
                   ctx.rng.chance(0.7) ? u32(ctx.rng.range(1, 0xFF)) : 0);
            // The 0x1A43A0 walk starts at payload+0x18: point it at the terminated chain.
            ee.w32(0x4900 + 0x40 * i + 0x18, 0x5F00);
        }
        for (u32 i = 0; i < 8; i++) // the fill's records, same walk guard
            ee.w32(0x5800 + 0x34 * i + 0x18, 0x5F00);
        for (u32 i = 0; i < 16; i++) // the pick/select scratch, garbage
            ee.w32(0x6000 + 4 * i, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001C3E60, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo),
                      u64(u32(fight::ai_core_1c3e60(
                          std::span<u8>(port), kAi, kSelf, CORE, 0x6000, queue_req_cb,
                          [&](u32 a, u32) { return s32(rd32(port, a)); }, cancel_true))),
                      [&] { return "return"; });
        std::copy(base.begin() + 0x6000, base.begin() + 0x6040, port.begin() + 0x6000);
        compare_all(ctx, orig, port);
    }
    ctx.ee.unhle(0x001B5088);
}

DIFF_TEST(ai_frame_input, "fn_001C3940 vs t4r::fight::ai_frame_input") {
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(queue_req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    // The 0x1C6200 pose print's atan2f: the port calls sdk::atan2f directly, and the
    // wrapper's errno write on the (0, 0) domain error is not ported (sdk_libm.md).
    ctx.ee.hle(
        0x00297EA8, [](Ee& e) { e.fpr[0] = sdk::atan2f(e.fpr[12], e.fpr[13]); }, "atan2f");
    ctx.iterations = std::min(ctx.iterations, 120);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 CORE = 0x6800;
        seed_1d1360_world(ee, ctx.rng, CORE);
        ee.w32(0x4004, ctx.rng.chance(0.25) ? 0x1052u : u32(ctx.rng.range(1, 0x3FFF)));
        ee.w32(0x4008, ctx.rng.u32_());
        ee.w32(0x4104, u32(ctx.rng.range(1, 0xFFFF)));
        ee.w32(0x4108, u32(ctx.rng.range(1, 0xFFFF)));
        const float px = ctx.rng.uniform(-800, 800), pz = ctx.rng.uniform(-800, 800);
        const float facing = ctx.rng.uniform(-3.14f, 3.14f);
        ee.w32(kSelf + 0x20, ee::from_host(facing));
        ee.w32(kSelf + 0xE00, ee::from_host(px));
        ee.w32(kSelf + 0xE04, ee::from_host(ctx.rng.uniform(-200, 200)));
        ee.w32(kSelf + 0xE08, ee::from_host(pz));
        ee.w32(kSelf + 0xE0C, ee::from_host(ctx.rng.uniform(-2, 2)));
        seed_core_wall_world(ee, ctx.rng, px, pz, facing);
        ee.w16(kSelf + 0x94, u16(ctx.rng.range(0, 0x50)));
        ee.w32(kAi + 0x3C, u32(ctx.rng.range(-8, 8)));
        ee.w16(kAi + 4, u16(ctx.rng.range(0, 0xFFFF)));
        for (u32 i = 0; i < 22; i++)
            ee.w32(kAi + 0x430 + 4 * i, ctx.rng.chance(0.1) ? 9u : u32(ctx.rng.range(0, 0x64)));
        ee.w32(0x356174, ctx.rng.chance(0.3)
                           ? ee.r32(kAi + 0x430)
                           : u32(ctx.rng.chance(0.1) ? 9 : ctx.rng.range(0, 0x64)));
        ee.w32(kAi + 0xAC, ctx.rng.chance(0.15) ? 0u : 0x00257D70u);
        ee.w32(kAi + 0xB0, ctx.rng.chance(0.15) ? 0u : 0x00257D70u);
        const u32 cbret = [&] {
            switch (ctx.rng.range(0, 7)) {
                case 0: return 0xFFFFFFFDu;
                case 1: return 0xFFFFFFFEu;
                case 2: return 0xFFFFFFFFu;
                case 3: return 0x2000u;
                case 4: return 0x8000u;
                default: return u32(ctx.rng.range(-1000, 1000));
            }
        }();
        ee.w32(kAi + 0x00, cbret);
        ee.w32(kAi + 0xC4, u32(ctx.rng.range(-4, 2)));
        ee.w16(kAi + 0x374, u16(ctx.rng.range(-1, 5000)));
        ee.w32(kAi + 0xB4, 0x001CA2D0u);
        if (ctx.rng.chance(0.25)) {
            ee.w32(kAi + 0xC, 0x7400);
            ee.w16(0x7402, u16(ctx.rng.range(0, 6)));
            ee.w32(0x7404, 0x7500);
            for (u32 i = 0; i < 8; i++) {
                ee.w16(0x7500 + 4 * i, u16(ctx.rng.range(0, 0x3FF)));
                ee.w16(0x7500 + 4 * i + 2, u16(ctx.rng.range(0, 0xF)));
            }
        } else
            ee.w32(kAi + 0xC, 0);
        ee.w16(kAi + 0x10, u16(ctx.rng.range(0, 8)));
        ee.w32(kSelf + 0x6D0, ctx.rng.chance(0.25) ? 1u : 0u);
        ee.w32(0x35601C, ctx.rng.chance(0.25) ? u32(ctx.rng.chance(0.5) ? 0 : 24)
                                              : u32(ctx.rng.range(1, 23)));
        if (ctx.rng.chance(0.2)) {
            ee.w32(0x2A8BF8, 9);
            ee.w32(0x357D38, 4);
        }
        const u32 n = u32(ctx.rng.range(0, 8));
        ee.w32(kAi + 0xA4, n);
        ee.w32(kAi + 0xA8, u32(ctx.rng.range(0, s32(n))));
        for (u32 i = 0; i < 8; i++) {
            const u16 fired = ctx.rng.chance(0.6)
                                  ? u16(ctx.rng.range(1, 2))
                                  : u16(ctx.rng.chance(0.3) ? 0xFFFF : 0);
            ee.w16(kAiQueue + 12 * i, fired);
            ee.w32(kAiQueue + 12 * i + 4, 0x4900 + 0x40 * i);
            ee.w32(kAiQueue + 12 * i + 8, 0x5E00);
            ee.w32(0x4900 + 0x40 * i + 8,
                   ctx.rng.chance(0.5) ? u32(0x00400000 | ctx.rng.range(0, 0xFFFF))
                                       : u32(ctx.rng.range(0, 0xFFFF)));
            ee.w32(0x4900 + 0x40 * i + 0x30,
                   ctx.rng.chance(0.7) ? u32(ctx.rng.range(1, 0xFF)) : 0);
            ee.w32(0x4900 + 0x40 * i + 0x18, 0x5F00);
        }
        for (u32 i = 0; i < 8; i++)
            ee.w32(0x5800 + 0x34 * i + 0x18, 0x5F00);
        for (u32 i = 0; i < 16; i++)
            ee.w32(0x6000 + 4 * i, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        // The wrapper fields: port 0, self = kSelf, the two context fighters.
        ee.w16(kSelf + 0x3E, 0);
        ee.w32(0x2A9420, kSelf);
        ee.w32(kSelf + 0x60, kSelf);
        ee.w32(kSelf + 0x68, CORE);
        ee.w32(kSelf + 0x4C, ctx.rng.chance(0.3) ? 6u : u32(ctx.rng.range(0, 9)));
        const u32 sout = 0x7000, eout = 0x7004;
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r =
            ee.call(0x001C3940, {Arg::ptr(kSelf), Arg::ptr(sout), Arg::ptr(eout)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port_ram = base;
        const u32 ours = fight::ai_frame_input(
            port_ram, kSelf, sout, eout,
            fight::AiCoreCallHooks{[](std::span<u8> ram, u32, const u32* a, u32) -> u32 {
                return u32(fight::ai_core_1c3e60(
                    ram, rd32(ram, 0x356178), rd32(ram, 0x35617C), rd32(ram, 0x356180),
                    0x6000, queue_req_cb,
                    [ram](u32 ai, u32) { return s32(rd32(ram, ai)); }, cancel_true));
            }});
        std::copy(base.begin() + 0x6000, base.begin() + 0x6040, port_ram.begin() + 0x6000);
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(ours), [&] { return "return"; });
        compare_all(ctx, orig, port_ram);
    }
    ctx.ee.unhle(0x001B5088);
    ctx.ee.unhle(0x00297EA8);
}

DIFF_TEST(ai_frame_input_ports,
          "fn_001C3940 port addressing vs t4r::fight::ai_frame_input") {
    // The AI core stubbed out: this pins the globals and the edge stores for every port.
    ctx.ee.hle(0x001C3E60, [](Ee& e) { e.set_v0(0); }, "ai_core");
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 port = u32(ctx.rng.range(0, 3));
        const u32 f = 0x3400;
        ee.w16(f + 0x3E, u16(port));
        ee.w32(0x2A9420 + 4 * port, f);
        ee.w32(f + 0x60, 0x3500);
        ee.w32(f + 0x68, 0x3600);
        ee.w32(f + 0x4C, ctx.rng.chance(0.3) ? 6u : u32(ctx.rng.range(0, 9)));
        if (ctx.rng.chance(0.3)) {
            ee.w32(0x2A8BF8, 9);
            ee.w32(0x357D38, 4);
        }
        for (const u32 a : {kAi + 0x480 * port}) {
            ee.w16(a + 6, u16(ctx.rng.range(0, 0xFFFF)));
            ee.w16(a + 8, u16(ctx.rng.range(0, 0xFFFF)));
        }
        const u32 sout = 0x7000, eout = 0x7004;
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r =
            ee.call(0x001C3940, {Arg::ptr(f), Arg::ptr(sout), Arg::ptr(eout)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port_ram = base;
        const u32 ours = fight::ai_frame_input(
            port_ram, f, sout, eout,
            fight::AiCoreCallHooks{[](std::span<u8>, u32, const u32*, u32) -> u32 {
                return 0;
            }});
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(ours), [&] { return "return"; });
        compare_all(ctx, orig, port_ram);
    }
    ctx.ee.unhle(0x001C3E60);
}

DIFF_TEST(ai_frame_input_thunk,
          "fn_001C3A08 vs t4r::fight::ai_frame_input (through the thunk)") {
    // The thunk is a plain tail call; same fixture as ai_frame_input_ports.
    ctx.ee.hle(0x001C3E60, [](Ee& e) { e.set_v0(0); }, "ai_core");
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 port = u32(ctx.rng.range(0, 3));
        const u32 f = 0x3400;
        ee.w16(f + 0x3E, u16(port));
        ee.w32(0x2A9420 + 4 * port, f);
        ee.w32(f + 0x60, 0x3500);
        ee.w32(f + 0x68, 0x3600);
        ee.w32(f + 0x4C, ctx.rng.chance(0.3) ? 6u : u32(ctx.rng.range(0, 9)));
        if (ctx.rng.chance(0.3)) {
            ee.w32(0x2A8BF8, 9);
            ee.w32(0x357D38, 4);
        }
        const u32 a = kAi + 0x480 * port;
        ee.w16(a + 6, u16(ctx.rng.range(0, 0xFFFF)));
        ee.w16(a + 8, u16(ctx.rng.range(0, 0xFFFF)));
        const u32 sout = 0x7000, eout = 0x7004;
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r =
            ee.call(0x001C3A08, {Arg::ptr(f), Arg::ptr(sout), Arg::ptr(eout)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port_ram = base;
        const u32 ours = fight::ai_frame_input(
            port_ram, f, sout, eout,
            fight::AiCoreCallHooks{[](std::span<u8>, u32, const u32*, u32) -> u32 {
                return 0;
            }});
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), u64(ours), [&] { return "return"; });
        compare_all(ctx, orig, port_ram);
    }
    ctx.ee.unhle(0x001C3E60);
}

} // namespace t4r::diff
