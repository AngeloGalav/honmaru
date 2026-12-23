// Differential test: the applied-damage port (core/fight/damage.cpp) against the original routine
// at 0x1A4858 (docs/specs/frame_data.md "Damage"). Synthetic defender/attacker/hit-slot/record
// layouts and mode globals in emulated RAM — no game data — with random flag combinations; the
// whole RAM image (layout + globals, the interpreter stack excluded) is compared after each call.
// Facts only.

#include "harness.h"

#include <vector>

#include "fight/damage.h"

namespace t4r::diff {

DIFF_TEST(hit_apply_damage, "fn_001A4858 vs t4r::fight::hit_apply_damage") {
    static constexpr u32 kWin = 0x360000; // covers the globals at 0x2a8bf8 .. 0x357d38
    ctx.ee.allow_calls({0x001A4500, 0x0025C028, 0x001978A0, 0x001AC4E0});
    // The emulated stack at 0x1fff00..0x200000 is written by the original's prologue only.
    auto cmp = [&](const std::vector<u8>& a, const std::vector<u8>& b) {
        for (u32 i = 0; i < kWin; i++)
            if (i < 0x1ff000 || i >= 0x200000)
                if (a[i] != b[i]) {
                    ctx.expect_eq(u64(b[i]), u64(a[i]),
                                  [&] { return "ram @" + std::to_string(i); });
                    return;
                }
    };
    int scaled = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        u32 defender = 0x11000, attacker = 0x12000, slot = 0x13000, record = 0x14000;
        ee.w32(0x2a8bf8, u32(std::vector<u32>{4, 7, 9, 0x1f}[size_t(ctx.rng.range(0, 3))]));
        ee.w32(0x357d38, ctx.rng.chance(0.5) ? 4 : u32(ctx.rng.range(0, 0x20)));
        ee.w32(0x354cdc, u32(ctx.rng.range(0, 0xffffffff)));
        ee.w32(0x354ce0, u32(ctx.rng.range(0, 0xffffffff)));
        ee.w16(attacker + 0x152, u16(ctx.rng.range(0, 300))); // raw damage
        ee.w32(attacker + 0x2c8, ctx.rng.chance(0.5) ? 0 : u32(ctx.rng.range(1, 0xffff)));
        ee.w16(defender + 0x152, u16(ctx.rng.range(0, 300)));
        ee.w16(defender + 0x2c8, u16(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 0x3fff)));
        ee.w32(defender + 0xc0, record);
        ee.w16(defender + 0x94, u16(ctx.rng.chance(0.1) ? 0 : ctx.rng.range(1, 300)));
        ee.w32(defender + 0x4c, ctx.rng.chance(0.5) ? 0 : u32(ctx.rng.range(1, 0xffff)));
        ee.w8(defender + 0x19d, u8(ctx.rng.range(0, 2)));
        ee.w16(defender + 0x15a, u16(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 8)));
        ee.w8(record + 0x30, u8(ctx.rng.chance(0.2) ? 0 : ctx.rng.range(1, 40)));
        ee.w16(slot + 0x20, u16(ctx.rng.range(0, 0xffff)));
        ee.w16(slot + 0x24, u16(ctx.rng.range(0, 0xffff)));
        ee.w16(slot + 0x26, u16(ctx.rng.range(0, 0xffff)));
        for (u32 off : {0x29u, 0x2au, 0x2cu, 0x2du, 0x2eu})
            ee.w8(slot + off, u8(ctx.rng.range(0, 2)));
        std::vector<u8> base(kWin), before(kWin), orig(kWin), port(kWin);
        ee.read_bytes(0, base.data(), kWin);
        before = base;

        ee.call(0x001A4858,
                {Arg::integer(defender), Arg::integer(attacker), Arg::integer(slot)});
        ee.read_bytes(0, orig.data(), kWin);
        port = before;
        fight::hit_apply_damage(std::span<u8>(port), defender, attacker, slot);
        scaled += u16(rd16(ByteSpan(orig), 0x13000 + 0x26)) !=
                  u16(rd16(ByteSpan(before), 0x13000 + 0x26));
        cmp(orig, port);
    }
    ctx.note("slot+0x26 changed in " + std::to_string(scaled) + " of " +
             std::to_string(ctx.iterations));
}

DIFF_TEST(damage_health_adjust, "fn_001A46C0 vs t4r::fight::damage_health_adjust") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000, opp = 0x341000;  // outside .text
        for (u32 x : {f, opp}) {  // state biased to 1/2/3, +0x28A sometimes zero
            ee.w8(x + 0x26C, u8(ctx.rng.chance(0.75) ? ctx.rng.range(1, 3) : ctx.rng.range(0, 255)));
            ee.w16(x + 0x28A, u16(ctx.rng.chance(0.4) ? 0 : ctx.rng.range(-32768, 32767)));
            ee.w16(x + 0x152, u16(ctx.rng.range(-32768, 32767)));
        }
        ee.w16(f + 0x14C, u16(ctx.rng.range(-32768, 32767)));  // negative takes the opp path
        ee.w32(f + 0x60, opp);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 orig = u32(ee.call(0x001A46C0, {Arg::ptr(f)}).v0.lo);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(fight::damage_health_adjust(ByteSpan(ram), f))),
                      [&] { return "result"; });
    }
}

} // namespace t4r::diff
