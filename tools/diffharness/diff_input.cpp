// Differential test: the input pipeline ports (core/fight/input.cpp) against the originals at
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

DIFF_TEST(pad_active_set, "fn_00197BD8 vs t4r::fight::pad_active_set") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 port = u32(ctx.rng.range(0, 3));
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        for (u32 p = 0; p < 4; ++p)
            ee.w32(0x357D84 + 4 * p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00197BD8, {Arg::integer(port), Arg::integer(v)});
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::pad_active_set(ram, port, v);
        ctx.sample();
        for (u32 p = 0; p < 4; ++p) {
            const u32 addr = 0x357D84 + 4 * p;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr),
                          [&] { return "word " + std::to_string(p); });
        }
    }
}

DIFF_TEST(global_357D58_get, "fn_00197A78 vs t4r::fight::global_357D58_get") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357D58, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00197A78, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::global_357D58_get(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(input_rings_clear, "fn_0019D838 vs t4r::fight::input_rings_clear") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 obj = 0x5000;
        for (u32 a = 0; a < 0xE00; a += 2) // the whole touched span +0x6D8..+0xD7F
            ee.w16(obj + a, u16(ctx.rng.range(0, 0xFFFF)));
        std::vector<u8> mem(0x6000);
        ee.read_bytes(0, mem.data(), mem.size());
        ee.call(0x0019D838, {Arg::ptr(obj)});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        fight::input_rings_clear(port, obj);
        for (u32 i = 0; i < mem.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(input_history_record, "fn_0019D8D8 vs t4r::fight::input_history_record") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 obj = 0x5000;
        for (u32 a = 0x6D8; a < 0xD80; a += 2) // the touched span
            ee.w16(obj + a, u16(r.range(0, 0xFFFF)));
        ee.w32(obj + 0x6D8, r.chance(0.5) ? 0u : u32(r.range(1, 3))); // the gate
        ee.w32(obj + 0x6E0, u32(r.range(0, 0x1F))); // the 25-slot index (0x18.. wraps)
        ee.w32(obj + 0x6DC, u32(r.range(0, 0x101))); // the ring index (0xFF.. wraps)
        std::vector<u8> mem(0x6000);
        ee.read_bytes(0, mem.data(), mem.size());
        const u64 orig_ret = ee.call(0x0019D8D8, {Arg::ptr(obj)}).v0.lo;
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        const u32 ours = fight::input_history_record(port, obj);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(input_sync_round_reset, "fn_0019B0D8 vs t4r::fight::input_sync_round_reset") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 f = 0x5000, pad = 0x360000; // the pad/AI block, above .text
        ee.w16(f + 0x3E, u16(r.range(0, 3))); // the port (3 hits the >= 2 gate)
        ee.w32(0x3577C0, pad);
        for (u32 a = pad; a < pad + 0x500; a += 4)
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(0x2AC868, r.chance(0.5) ? 0u : 1u); // the replay flag
        ee.w32(0x356040, u32(r.range(0, 10)));
        ee.w32(0x356044, u32(r.range(0, 10)));
        ee.w32(0x356078, u32(r.range(0, 0xFFFFFFFF)));
        const u32 act = u32(r.range(0, 12));
        std::vector<u8> mem(0x361000);
        ee.read_bytes(0, mem.data(), mem.size());
        const u64 orig_ret =
            ee.call(0x0019B0D8, {Arg::ptr(f), Arg::integer(act)}).v0.lo;
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port_mem = mem;
        const u32 ours = fight::input_sync_round_reset(port_mem, f, act);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000)
                continue; // the interpreter stack
            if (orig[i] != port_mem[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port_mem[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(input_reacquire, "fn_0019E700 vs t4r::fight::input_reacquire") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 obj = 0x5000;
        for (u32 a = 0; a < 0xE00; a += 2)
            ee.w16(obj + a, u16(ctx.rng.range(0, 0xFFFF)));
        ee.w32(0x356040, u32(ctx.rng.range(0, 0xFFFFFFFF))); // kMapped[0]
        ee.w32(0x356044, u32(ctx.rng.range(0, 0xFFFFFFFF))); // kMapped[1]
        std::vector<u8> mem(0x357000);
        ee.read_bytes(0, mem.data(), mem.size());
        ee.call(0x0019E700, {Arg::ptr(obj)});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        fight::input_reacquire(port, obj);
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000)
                continue; // the interpreter stack
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(input_reacquire_thunk, "fn_00197EC0 vs t4r::fight::input_reacquire") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 obj = 0x5000;
        for (u32 a = 0; a < 0xE00; a += 2)
            ee.w16(obj + a, u16(ctx.rng.range(0, 0xFFFF)));
        ee.w32(0x356040, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x356044, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> mem(0x357000);
        ee.read_bytes(0, mem.data(), mem.size());
        ee.call(0x00197EC0, {Arg::ptr(obj)});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        fight::input_reacquire(port, obj);
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000)
                continue; // the interpreter stack
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

} // namespace t4r::diff

namespace t4r::diff {

// The command matcher (input.md, "The command matcher"): direction words drawn from the side's own
// keypad table (so every keypad match is reachable), random buttons and edges, the attack latch
// bytes often clear, and last frame's +0x6CC / +0x6D4 sometimes neutral or equal to this frame.
DIFF_TEST(input_command_match, "fn_0019DA48 vs t4r::fight::input_command_match") {
    ctx.iterations = std::min(ctx.iterations, 3000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 obj = 0x5000;
        for (u32 a = 0; a < 0xE00; a += 2)
            ee.w16(obj + a, u16(r.range(0, 0xFFFF)));
        const u32 side = r.chance(0.85) ? u32(r.range(0, 1)) : u32(r.range(2, 5));
        auto dir = [&] {
            if (r.chance(0.15))
                return u32(r.range(0, 0xF)) << 12;
            return u32(ee.r16(0x30A090 + 0x12 * (side & 1) + 2 * u32(r.range(0, 8))));
        };
        const u32 mapped = dir() | (r.u32_() & 0xFFFF0FFFu);
        const u32 edge = (r.chance(0.5) ? dir() : 0u) | (r.u32_() & 0x0FFFu & (r.chance(0.5) ? 0xFFu : 0u));
        if (r.chance(0.5))
            ee.w32(obj + 0x268, ee.r32(obj + 0x268) & 0xFF000000u);
        ee.w8(obj + 0x179, r.chance(0.5) ? 0 : u8(r.range(1, 0xFF)));
        if (r.chance(0.3))
            ee.w16(obj + 0x6CC, u16(r.chance(0.5) ? 0x20 : 0));
        if (r.chance(0.3))
            ee.w32(obj + 0x6D4, mapped);
        std::vector<u8> mem(0x357000);
        ee.read_bytes(0, mem.data(), mem.size());
        ee.call(0x0019DA48, {Arg::ptr(obj), Arg::integer(side), Arg::integer(mapped), Arg::integer(edge)});
        std::vector<u8> port = mem;
        fight::input_command_match(port, obj, side, mapped, edge);
        ctx.sample();
        for (u32 a = obj; a < obj + 0xE00; a += 4)
            ctx.expect_eq(u64(ee.r32(a)), u64(rd32(ByteSpan(port), a)), [&] { return "word @" + hex32(a); });
    }
}

} // namespace t4r::diff

namespace t4r::diff {

namespace {

// The live tick's callees, stubbed on both sides (HLE in the interpreter, the call hook for the
// port) with the same scripted results: call k returns a value derived from script[k]. The calls
// are logged with their arguments, so the test also checks which callees run, in what order.
constexpr u32 kTickF = 0x100000, kTickOther = 0x101000, kTickRec = 0x110000, kTickMove = 0x111000;
const u32 kTickCallees[] = {0x2164F0, 0x1AA100, 0x19C028, 0x1AA0E0, 0x1AA308, 0x1BB590, 0x197A28,
                            0x1A90A0, 0x25C028, 0x25C570, 0x25C560, 0x1B2B30, 0x1B2B38, 0x1AC398,
                            0x1AC3A8, 0x1A0308, 0x19BF80, 0x1AD4B0, 0x1AA150, 0x19E7C8, 0x1AC2E8,
                            0x1C3A08, 0x253FD0, 0x253FF0, 0x1B3F80, 0x2A2538, 0x19D8D8};

struct TickScript {
    std::vector<u32> vals;
    size_t k = 0;
    std::vector<std::vector<u32>> log;
};
TickScript* g_tick = nullptr;

// One stubbed call: the result, and the writes the pointer-taking callees make.
u32 tick_stub(std::span<u8> ram, u32 addr, const u32* a, u32 n) {
    TickScript& s = *g_tick;
    const u32 v = s.vals[s.k++ % s.vals.size()];
    std::vector<u32> entry{addr};
    entry.insert(entry.end(), a, a + n);
    s.log.push_back(entry);
    switch (addr) {
    case 0x19C028: return kTickRec;
    case 0x1AA150: return v % 14;
    case 0x1AC2E8: return v % 17;
    case 0x1BB590: return (v & 1) ? 0x15 : v % 0x20;
    case 0x197A28: { static const u32 k[] = {0x13, 0xE, 0xF, 5}; return k[v % 4]; }
    case 0x2A2538: case 0x253FD0: return v;
    case 0x1A0308: return (v & 1) ? rd32(ram, kTickF + 0xC0) : v;
    case 0x1C3A08:
        wr16(ram, a[1], u16(v));
        wr16(ram, a[2], u16(v >> 16));
        return 0;
    case 0x19E7C8:
        wr32(ram, a[2], v * 3);
        wr32(ram, a[3], v * 5);
        return 0;
    case 0x253FF0:
        wr32(ram, a[1], v * 7);
        wr32(ram, a[2], v * 9);
        return 0;
    default: return v & 1;
    }
}

} // namespace

DIFF_TEST(input_live_tick, "fn_0019F200 vs t4r::fight::input_live_tick") {
    ctx.iterations = std::min(ctx.iterations, 4000);
    constexpr u32 kSnap = 0x2000000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        TickScript script;
        for (int i = 0; i < 48; i++)
            script.vals.push_back(r.chance(0.5) ? u32(r.range(0, 3)) : r.u32_());
        // The fighters and the replay record.
        for (u32 a = 0; a < 0xF20; a += 4) {
            ee.w32(kTickF + a, r.u32_());
            ee.w32(kTickOther + a, r.u32_());
        }
        for (u32 a = 0; a < 0x20; a += 4) {
            ee.w32(kTickRec + a, r.u32_());
            ee.w32(kTickMove + a, r.u32_());
        }
        ee.w8(kTickF + 0x19D, u8(r.chance(0.95) ? r.range(0, 4) : r.range(5, 7)));
        ee.w16(kTickF + 0x3C, u16(r.range(0, 1)));
        ee.w16(kTickF + 0x3E, u16(r.range(0, 1)));
        ee.w8(kTickF + 0x19E, u8(r.range(0, 3)));
        ee.w8(kTickF + 0x19B, u8(r.range(0, 1)));
        ee.w16(kTickF + 0x2E4, u16(r.range(0x50, 0x60)));
        ee.w32(kTickF + 0x6BC, r.chance(0.2) ? 0u : u32(s32(r.range(-5, 100))));
        ee.w32(kTickF + 0xC8, r.u32_() & (r.chance(0.5) ? 4u : ~4u));
        ee.w32(kTickF + 0xC0, kTickMove);
        if (r.chance(0.5))
            ee.w16(kTickF + 0x15C, ee.r16(kTickMove + 0x10));
        ee.w8(kTickF + 0x179, r.chance(0.5) ? 0 : 1);
        ee.w32(0x2A9420, kTickF);
        ee.w32(0x2A9424, kTickOther);
        ee.w32(0x356040, r.u32_());
        ee.w32(0x356044, r.u32_());
        static const u32 kG[] = {0, 1, 7, 8, 9};
        ee.w32(0x2A8BF8, kG[r.range(0, 4)]);
        ee.w32(0x3577C8, u32(r.range(0, 2)));
        // The stack under the call: garbage the locals' upper halves may show.
        for (u32 a = 0x1FFFE00; a < 0x1FFFF00; a += 4)
            ee.w32(a, r.u32_());
        // but for the two words the computer's routine may leave unwritten, zero in every state seen (the port zeroes them)
        ee.w32(0x1FFFE84, 0);
        ee.w32(0x1FFFE88, 0);
        std::vector<u8> ours(kSnap);
        ee.read_bytes(0, ours.data(), ours.size());

        g_tick = &script;
        for (u32 a : kTickCallees)
            ee.hle(a, [a](Ee& e) {
                u32 args[4] = {u32(e.a(0)), u32(e.a(1)), u32(e.a(2)), u32(e.a(3))};
                const u32 v = [&] {
                    // Mirror tick_stub on the interpreter: run it over a scratch view.
                    TickScript& s = *g_tick;
                    const u32 val = s.vals[s.k++ % s.vals.size()];
                    std::vector<u32> entry{a};
                    const u32 n = a == 0x19E7C8 ? 4 : a == 0x1C3A08 || a == 0x253FF0 || a == 0x19BF80 ? 3
                                : a == 0x2164F0 || a == 0x1A0308 ? 2
                                : a == 0x19C028 || a == 0x1B2B38 || a == 0x1AC3A8 || a == 0x253FD0 ||
                                          a == 0x1B3F80 || a == 0x19D8D8 ? 1 : 0;
                    entry.insert(entry.end(), args, args + n);
                    s.log.push_back(entry);
                    switch (a) {
                    case 0x19C028: return kTickRec;
                    case 0x1AA150: return val % 14;
                    case 0x1AC2E8: return val % 17;
                    case 0x1BB590: return (val & 1) ? 0x15u : val % 0x20;
                    case 0x197A28: { static const u32 k[] = {0x13, 0xE, 0xF, 5}; return k[val % 4]; }
                    case 0x2A2538: case 0x253FD0: return val;
                    case 0x1A0308: return (val & 1) ? e.r32(kTickF + 0xC0) : val;
                    case 0x1C3A08: e.w16(args[1], u16(val)); e.w16(args[2], u16(val >> 16)); return 0u;
                    case 0x19E7C8: e.w32(args[2], val * 3); e.w32(args[3], val * 5); return 0u;
                    case 0x253FF0: e.w32(args[1], val * 7); e.w32(args[2], val * 9); return 0u;
                    default: return val & 1;
                    }
                }();
                e.set_v0(u64(s64(s32(v))));
            });
        ee.call(0x0019F200, {Arg::ptr(kTickF)});
        std::vector<std::vector<u32>> orig_log = script.log;
        script.k = 0;
        script.log.clear();
        fight::input_live_tick(ours, kTickF, 0x1FFFE80, tick_stub);
        g_tick = nullptr;
        ctx.sample();
        ctx.expect_eq(u64(orig_log.size()), u64(script.log.size()), [&] { return "call count"; });
        for (size_t i = 0; i < std::min(orig_log.size(), script.log.size()); i++)
            for (size_t j = 0; j < std::max(orig_log[i].size(), script.log[i].size()); j++) {
                const u32 o = j < orig_log[i].size() ? orig_log[i][j] : 0xDEADDEAD;
                const u32 p = j < script.log[i].size() ? script.log[i][j] : 0xDEADDEAD;
                ctx.expect_eq(u64(o), u64(p), [&] {
                    return "call " + std::to_string(i) + " (" + hex32(orig_log[i][0]) + ") word " + std::to_string(j);
                });
            }
        for (u32 a = kTickF; a < kTickF + 0xF20; a += 4)
            ctx.expect_eq(u64(ee.r32(a)), u64(rd32(ByteSpan(ours), a)), [&] { return "fighter @" + hex32(a); });
        for (u32 a = 0x1FFFE80; a < 0x1FFFE90; a += 4)
            ctx.expect_eq(u64(ee.r32(a)), u64(rd32(ByteSpan(ours), a)), [&] { return "local @" + hex32(a); });
    }
}

} // namespace t4r::diff

namespace t4r::diff {

namespace {

// The input step's callees, logged: 0x1B9DF8 (the extra fighter count), 0x1B9E08 (the first extra
// fighter), 0x19E700 (reacquire), 0x19F200 (the live tick).
std::vector<std::vector<u32>>* g_step_log = nullptr;
u32 g_step_count = 0;

u32 step_stub(std::span<u8>, u32 addr, const u32* a, u32 n) {
    std::vector<u32> e{addr};
    e.insert(e.end(), a, a + n);
    g_step_log->push_back(e);
    if (addr == 0x1B9DF8) return g_step_count;
    if (addr == 0x1B9E08) return 0x120000;
    return 0;
}

void step_hle(Ee& ee) {
    const std::pair<u32, u32> stubs[] = {{0x1B9DF8, 0}, {0x1B9E08, 1}, {0x19E700, 1}, {0x19F200, 1}};
    for (const auto& [addr, n] : stubs)
        ee.hle(addr, [addr = addr, n = n](Ee& e) {
            std::vector<u32> entry{addr};
            for (u32 i = 0; i < n; i++)
                entry.push_back(u32(e.a(int(i))));
            g_step_log->push_back(entry);
            e.set_v0(addr == 0x1B9DF8 ? g_step_count : addr == 0x1B9E08 ? 0x120000u : 0u);
        });
}

void step_seed(Ee& ee, Rng& r) {
    static const u32 kState[] = {0, 1, 2, 3, 7};
    for (u32 f : {0x100000u, 0x101000u})
        ee.w32(f + 0x6D0, kState[r.range(0, 4)]);
    for (u32 i = 0; i < 4; i++)
        ee.w32(0x120000 + 0xF20 * i + 0x6D0, kState[r.range(0, 4)]);
    ee.w32(0x2A9420, 0x100000);
    ee.w32(0x2A9424, 0x101000);
    static const u32 kMode[] = {0x2DFC44, 0x2DFC84, 0x2DFC18, 0};
    ee.w32(0x2DFBBC, kMode[r.range(0, 3)]);
    g_step_count = u32(r.range(0, 3));
}

void step_compare(DiffContext& ctx, const std::vector<std::vector<u32>>& o,
                  const std::vector<std::vector<u32>>& p) {
    ctx.expect_eq(u64(o.size()), u64(p.size()), [&] { return "call count"; });
    for (size_t i = 0; i < std::min(o.size(), p.size()); i++)
        for (size_t j = 0; j < std::max(o[i].size(), p[i].size()); j++)
            ctx.expect_eq(u64(j < o[i].size() ? o[i][j] : 0xDEAD), u64(j < p[i].size() ? p[i][j] : 0xDEAD),
                          [&] { return "call " + std::to_string(i) + " word " + std::to_string(j); });
}

} // namespace

DIFF_TEST(input_fighter_tick, "fn_00197DD0 vs t4r::fight::input_fighter_tick") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        step_seed(ee, ctx.rng);
        std::vector<u8> ours(0x360000);
        ee.read_bytes(0, ours.data(), ours.size());
        std::vector<std::vector<u32>> o, p;
        g_step_log = &o;
        step_hle(ee);
        ee.call(0x00197DD0, {Arg::ptr(0x100000)});
        g_step_log = &p;
        fight::input_fighter_tick(ours, 0x100000, step_stub);
        ctx.sample();
        step_compare(ctx, o, p);
    }
}

DIFF_TEST(input_fighters_tick, "fn_00197E18 vs t4r::fight::input_fighters_tick") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        step_seed(ee, ctx.rng);
        std::vector<u8> ours(0x360000);
        ee.read_bytes(0, ours.data(), ours.size());
        std::vector<std::vector<u32>> o, p;
        g_step_log = &o;
        step_hle(ee);
        ee.call(0x00197E18, {});
        g_step_log = &p;
        fight::input_fighters_tick(ours, step_stub);
        ctx.sample();
        step_compare(ctx, o, p);
    }
}

} // namespace t4r::diff
