// Differential test: the input pipeline ports (src/fight/input.cpp) against the originals at
// 0x197590/0x197668/0x197770/0x197800 — docs/specs/input.md. Synthetic button tables, globals and
// hold counters in emulated RAM — no game data — with random raw pad words; the whole RAM image
// (the interpreter stack excluded) is compared after each call. The pad read 0x221540 is an HLE
// stub returning the test's raw values. Facts only.

#include "harness.h"

#include <vector>

#include "fight/input.h"

namespace t4r::diff {

namespace {
// The synthetic pad read: raw[port], set by the test before each call.
u32 g_pad_raw[2];

// The window covers the button tables (0x2A8F70/0x2A8FB0), the globals (0x35600C..0x35605C) and
// the hold counters (0x357D18).
constexpr u32 kWin = 0x357E00;

void compare_ram(DiffContext& ctx, const std::vector<u8>& orig, const std::vector<u8>& port) {
    for (u32 i = 0; i < kWin; i++) {
        // The emulated stack at 0x1ff000..0x200000 is written by the original's prologue only.
        if (i >= 0x1ff000 && i < 0x200000)
            continue;
        if (orig[i] != port[i]) {
            ctx.expect_eq(u64(port[i]), u64(orig[i]), [&] { return "ram @" + std::to_string(i); });
            return;
        }
    }
}

// Random button tables (both), random globals, random countdown.
void seed_inputs(DiffContext& ctx, Ee& ee) {
    for (u32 a = 0x2A8F00; a < 0x2A9000; a += 2)
        ee.w16(a, u16(ctx.rng.range(0, 0xffff)));
    for (u32 a = 0x356000; a < 0x356100; a += 4)
        ee.w32(a, u32(ctx.rng.range(0, 0xffffffff)));
    ee.w32(0x35600C, ctx.rng.chance(0.5) ? 0 : u32(ctx.rng.range(1, 0x7fff)));
    ee.w32(0x356010, u32(s32(ctx.rng.chance(0.3) ? ctx.rng.range(-8, 0)
                                                  : ctx.rng.range(1, 40))));
}

// Random hold counters, biased to the pulse thresholds (0x14, 0x18).
void seed_counters(DiffContext& ctx, Ee& ee) {
    for (u32 p = 0; p < 2; p++)
        for (u32 j = 0; j < 16; j++)
            ee.w8(0x357D18 + 0x10 * p + j,
                  u8(ctx.rng.chance(0.5) ? ctx.rng.range(0, 0x1f) : ctx.rng.range(0, 255)));
}
} // namespace

DIFF_TEST(input_remap, "fn_00197590 vs t4r::fight::input_remap") {
    ctx.ee.allow_calls({0x00197560});
    int cancelled = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        seed_inputs(ctx, ee);
        u32 port = u32(ctx.rng.range(0, 1));
        u32 raw = u32(ctx.rng.range(0, 0xffffffff)); // the top half must be ignored
        std::vector<u8> base(kWin);
        ee.read_bytes(0, base.data(), kWin);
        ee.call(0x00197590, {Arg::integer(raw), Arg::integer(port)});
        std::vector<u8> orig(kWin);
        ee.read_bytes(0, orig.data(), kWin);
        std::vector<u8> port_img = base;
        fight::input_remap(std::span<u8>(port_img), port, raw);
        compare_ram(ctx, orig, port_img);
        if (rd32(std::span<const u8>(orig), 0x356040 + 4 * port) !=
            rd32(std::span<const u8>(base), 0x356040 + 4 * port))
            cancelled++;
    }
    ctx.note("mapped state changed in " + std::to_string(cancelled) + " of " +
             std::to_string(ctx.iterations));
}

DIFF_TEST(input_buttons, "fn_00197668 vs t4r::fight::input_buttons") {
    int pulsed = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        seed_inputs(ctx, ee);
        seed_counters(ctx, ee);
        u32 port = u32(ctx.rng.range(0, 1));
        u32 raw = u32(ctx.rng.range(0, 0xffff));
        std::vector<u8> base(kWin);
        ee.read_bytes(0, base.data(), kWin);
        ee.call(0x00197668, {Arg::integer(raw), Arg::integer(port)});
        std::vector<u8> orig(kWin);
        ee.read_bytes(0, orig.data(), kWin);
        std::vector<u8> port_img = base;
        fight::input_buttons(std::span<u8>(port_img), port, raw);
        compare_ram(ctx, orig, port_img);
        if (rd32(std::span<const u8>(orig), 0x356030 + 4 * port) != 0)
            pulsed++;
    }
    ctx.note("pulse bits set in " + std::to_string(pulsed) + " of " + std::to_string(ctx.iterations));
}

DIFF_TEST(input_frame, "fn_00197800 vs t4r::fight::input_frame") {
    ctx.ee.allow_calls({0x00197590, 0x00197668, 0x00197770, 0x00197560});
    ctx.ee.hle(0x001DDF80, [](Ee&) {}, "demo_skip");   // not ported: menu/demo handlers
    ctx.ee.hle(0x001DE2C8, [](Ee&) {}, "start_handler");
    ctx.ee.hle(
        0x00221540,
        [](Ee& e) { e.set_v0(g_pad_raw[e.a(0) & 1]); },
        "pad_read");
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        seed_inputs(ctx, ee);
        seed_counters(ctx, ee);
        g_pad_raw[0] = u32(ctx.rng.range(0, 0xffff));
        g_pad_raw[1] = u32(ctx.rng.range(0, 0xffff));
        std::vector<u8> base(kWin);
        ee.read_bytes(0, base.data(), kWin);
        ee.call(0x00197800);
        std::vector<u8> orig(kWin);
        ee.read_bytes(0, orig.data(), kWin);
        std::vector<u8> port_img = base;
        fight::input_frame(std::span<u8>(port_img), g_pad_raw[0], g_pad_raw[1]);
        compare_ram(ctx, orig, port_img);
    }
    ctx.ee.unhle(0x00221540);
    ctx.ee.unhle(0x001DDF80);
    ctx.ee.unhle(0x001DE2C8);
}

DIFF_TEST(input_pad_accessors, "fn_00197A48/197A68/197BF0/197C08 vs the pad accessors") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 p = 0; p < 4; p++)
            ee.w32(0x357D84 + 4 * p, ctx.rng.chance(0.4) ? 0 : u32(ctx.rng.range(1, 0xffff)));
        s32 stop = s32(ctx.rng.range(-1, 3));
        u32 val = u32(ctx.rng.range(0, 0xffffffff));
        std::vector<u8> base(kWin);
        ee.read_bytes(0, base.data(), kWin);
        u32 a = u32(ee.call(0x00197A48).v0.lo);
        u32 b = u32(ee.call(0x00197BF0, {Arg::integer(2)}).v0.lo);
        u32 c = u32(ee.call(0x00197C08, {Arg::integer(stop)}).v0.lo);
        ee.call(0x00197A68, {Arg::integer(val)});
        std::vector<u8> orig(kWin);
        ee.read_bytes(0, orig.data(), kWin);
        ctx.expect_eq(a, fight::pad_active_p2(base), [] { return "pad_active_p2"; });
        ctx.expect_eq(b, fight::pad_active(base, 2), [] { return "pad_active"; });
        ctx.expect_eq(c, fight::pad_present_scan(base, stop),
                      [&] { return "pad_present_scan stop=" + std::to_string(stop); });
        std::vector<u8> port_img = base;
        fight::global_357D58_set(port_img, val);
        compare_ram(ctx, orig, port_img);
    }
}

} // namespace t4r::diff
