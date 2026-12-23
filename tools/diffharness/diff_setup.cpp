// Differential tests for the move-setup leaves (core/fight/setup.cpp) — the helpers called only
// by the move-setup step fn @ 0x1A25A8 — against the originals at 0x1A09B0, 0x1A0AD0, 0x1A0C28,
// 0x1A0C88, 0x1A1350 and 0x1A13D0. Synthetic fighters, reaction records and reaction blocks in
// emulated RAM — no game data; the compared span covers only the synthetic window (these six
// touch no globals). Facts only.

#include "harness.h"

#include <vector>

#include "fight/setup.h"

namespace t4r::diff {

namespace {
constexpr u32 kSpan = 0x20000; // fighters at 0x11000/0x12000, records at 0x15000, block at 0x16000

// Byte-for-byte comparison of the two RAM images, reporting the first difference.
void compare_ram(DiffContext& ctx, const std::vector<u8>& orig, const std::vector<u8>& port) {
    for (u32 i = 0; i < kSpan; i++)
        if (orig[i] != port[i]) {
            ctx.expect_eq(u64(orig[i]), u64(port[i]), [&] { return "ram @" + std::to_string(i); });
            return;
        }
}
} // namespace

DIFF_TEST(reaction_frame_count, "fn_001A09B0 vs t4r::fight::reaction_frame_count") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x11000, rec = 0x15000;
        ee.w32(f + 0x334, rec);
        ee.w8(rec + 0x1C, u8(ctx.rng.range(0, 0xff)));
        const u32 cls = ctx.rng.chance(0.7) ? u32(ctx.rng.range(0x5C, 0x5E)) : u32(ctx.rng.range(0, 0x3f));
        ee.w16(f + 0x324, u16(cls));
        ee.w16(f + 0x2CE, u16(ctx.rng.range(-5, 5)));
        ee.w16(f + 0x31E, u16(ctx.rng.chance(0.5) ? cls : ctx.rng.range(0, 0x3f)));
        ee.w16(f + 0x2CC, u16(ctx.rng.range(0, 0xffff)));
        std::vector<u8> base(kSpan);
        ee.read_bytes(0, base.data(), kSpan);
        ee.call(0x001A09B0, {Arg::integer(f)});
        std::vector<u8> orig(kSpan);
        ee.read_bytes(0, orig.data(), kSpan);
        std::vector<u8> port = base;
        ctx.sample();
        fight::reaction_frame_count(std::span<u8>(port), f);
        compare_ram(ctx, orig, port);
    }
}

DIFF_TEST(reaction_exit_ok, "fn_001A0AD0 vs t4r::fight::reaction_exit_ok") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x11000, rec = 0x15000;
        ee.w32(f + 0x334, rec);
        ee.w8(f + 0x178, u8(ctx.rng.range(0, 5)));
        ee.w8(rec + 0x1C, u8(ctx.rng.range(0, 0xff)));
        ee.w8(rec + 0x30, u8(ctx.rng.chance(0.3) ? 0 : ctx.rng.range(0, 0xff)));
        ee.w8(rec + 0x31, u8(ctx.rng.range(0, 0xff)));
        ee.w16(f + 0x94, u16(ctx.rng.range(-300, 300)));
        std::vector<u8> base(kSpan);
        ee.read_bytes(0, base.data(), kSpan);
        const u64 orig = ee.call(0x001A0AD0, {Arg::integer(f)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, fight::reaction_exit_ok(ByteSpan(base), f),
                      [&] { return "exit"; });
    }
}

DIFF_TEST(move_clock, "fn_001A0C28 vs t4r::fight::move_clock") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x11000, rec = 0x15000;
        ee.w32(f + 0xC0, rec);
        ee.w32(f + 0x334, rec);
        ee.w32(rec + 0x28, u32(ctx.rng.range(0, 0xffffffff)));
        ee.w8(rec + 0x1C, u8(ctx.rng.range(0, 0xff)));
        ee.w16(f + 0x2C2, u16(ctx.rng.range(-0x60, 0x60)));
        ee.w16(f + 0x286, u16(ctx.rng.range(-0x60, 0x60)));
        std::vector<u8> base(kSpan);
        ee.read_bytes(0, base.data(), kSpan);
        const u64 orig = ee.call(0x001A0C28, {Arg::integer(f)}).v0.lo;
        std::vector<u8> orig_ram(kSpan);
        ee.read_bytes(0, orig_ram.data(), kSpan);
        std::vector<u8> port = base;
        ctx.sample();
        const u64 ours = fight::move_clock(std::span<u8>(port), f);
        ctx.expect_eq(orig, ours, [&] { return "clock"; });
        compare_ram(ctx, orig_ram, port);
    }
}

DIFF_TEST(move_clock_blend, "fn_001A0C88 vs t4r::fight::move_clock_blend") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a = 0x11000, b = 0x12000, rec_a = 0x15000, rec_b = 0x15100;
        ee.w32(a + 0x334, rec_a);
        ee.w32(b + 0x334, rec_b);
        ee.w8(rec_a + 0x1C, u8(ctx.rng.range(0, 0xff)));
        ee.w8(rec_b + 0x1C, u8(ctx.rng.range(0, 0xff)));
        ee.w8(rec_b + 0x1F, u8(ctx.rng.chance(0.4) ? 0 : ctx.rng.range(1, 0xff)));
        ee.w16(a + 0x2C2, u16(ctx.rng.range(-0x60, 0x160)));
        ee.w16(a + 0x2C4, u16(ctx.rng.range(-0x60, 0x160)));
        std::vector<u8> base(kSpan);
        ee.read_bytes(0, base.data(), kSpan);
        ee.call(0x001A0C88, {Arg::integer(a), Arg::integer(b)});
        std::vector<u8> orig(kSpan);
        ee.read_bytes(0, orig.data(), kSpan);
        std::vector<u8> port = base;
        ctx.sample();
        fight::move_clock_blend(std::span<u8>(port), a, b);
        compare_ram(ctx, orig, port);
    }
}

DIFF_TEST(pos_from_source, "fn_001A1350 vs t4r::fight::pos_from_source") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x11000;
        ee.w32(f + 0x4C, ctx.rng.chance(0.5) ? u32(ctx.rng.range(0, 7)) : u32(ctx.rng.range(0, 0xffffffff)));
        for (u32 o : {0x00u, 0x08u, 0x14u, 0x1Cu, 0xE00u, 0xE08u})
            ee.w32(f + o, u32(ctx.rng.range(0, 0xffffffff)));
        std::vector<u8> base(kSpan);
        ee.read_bytes(0, base.data(), kSpan);
        ee.call(0x001A1350, {Arg::integer(f)});
        std::vector<u8> orig(kSpan);
        ee.read_bytes(0, orig.data(), kSpan);
        std::vector<u8> port = base;
        ctx.sample();
        fight::pos_from_source(std::span<u8>(port), f);
        compare_ram(ctx, orig, port);
    }
}

DIFF_TEST(reaction_block_apply, "fn_001A13D0 vs t4r::fight::reaction_block_apply") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x11000, block = 0x16000;
        ee.w32(f + 0x338, block);
        for (u32 i = 0; i < 4; i++) {
            const u32 sub = 0x17000 + i * 0x40;
            ee.w32(block + i * 4, sub);
            for (u32 o = 0; o < 0x0C; o += 4)
                ee.w32(sub + o, u32(ctx.rng.range(0, 0xffffffff)));
        }
        for (u32 o : {0x1Cu, 0x1Eu, 0x20u, 0x22u, 0x28u, 0x2Au, 0x2Cu, 0x2Eu})
            ee.w16(block + o, u16(ctx.rng.range(-0x4000, 0x4000)));
        for (u32 o : {0x0Eu, 0x7Cu, 0x7Eu, 0x8Au})
            ee.w16(f + o, u16(ctx.rng.range(-0x8000, 0x7fff)));
        ee.w32(f + 0x4C, u32(ctx.rng.range(0, 8)));
        const u32 anim = ctx.rng.chance(0.6) ? u32(ctx.rng.range(0x1C, 0x1E)) : u32(ctx.rng.range(0, 0x3f));
        std::vector<u8> base(kSpan);
        ee.read_bytes(0, base.data(), kSpan);
        ee.call(0x001A13D0, {Arg::integer(f), Arg::integer(anim)});
        std::vector<u8> orig(kSpan);
        ee.read_bytes(0, orig.data(), kSpan);
        std::vector<u8> port = base;
        ctx.sample();
        fight::reaction_block_apply(std::span<u8>(port), f, anim);
        compare_ram(ctx, orig, port);
    }
}

DIFF_TEST(setup_clears, "fn_001A4C18/1B94B0/189798 vs t4r::fight::setup_clear_*") {
    constexpr u32 f = 0x11000, kRow = 0x1CE6C50;
    std::vector<u8> port(0x2000000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 b = 0; b < 0x200; b += 4)
            ee.w32(f + b, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const s16 slot = s16(ctx.rng.range(-2, 5));
        ee.w16(f + 0x3C, u16(slot));
        for (u32 b = 0; b < 0x100; b += 4)
            ee.w32(kRow - 0x40 + b, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::fill(port.begin(), port.end(), u8(0));
        ee.read_bytes(f, port.data() + f, 0x200);
        ee.read_bytes(kRow - 0x40, port.data() + kRow - 0x40, 0x100);
        const int which = int(ctx.rng.range(0, 2));
        const u32 addr = which == 0 ? 0x001A4C18 : which == 1 ? 0x001B94B0 : 0x00189798;
        ee.call(addr, {Arg::integer(f)});
        if (which == 0) fight::setup_clear_104(port, f);
        if (which == 1) fight::setup_clear_118(port, f);
        if (which == 2) fight::setup_clear_pad_row(port, f);
        ctx.sample();
        for (u32 base : {f, kRow - 0x40})
            for (u32 b = 0; b < (base == f ? 0x200u : 0x100u); b++)
                if (ee.r8(base + b) != port[base + b]) {
                    ctx.expect_eq(ee.r8(base + b), port[base + b],
                                  [&] { return "byte @" + std::to_string(base + b); });
                    return;
                }
    }
}

} // namespace t4r::diff
