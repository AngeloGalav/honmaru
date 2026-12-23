// Differential test: the reaction selection ports (core/fight/reaction.cpp) against the originals
// at 0x1A0B68 (class), 0x1B19B8 (indirect id) and 0x1A21D0 (picker) — docs/specs/frame_data.md
// "Reactions". Synthetic defender/attacker/reaction-block/record layouts in emulated RAM — no game
// data — with random state bits; the whole RAM image is compared after each call. Facts only.

#include "harness.h"

#include <vector>

#include "fight/reaction.h"

namespace t4r::diff {

DIFF_TEST(reaction_class, "fn_001A0B68 vs t4r::fight::reaction_class") {
    static constexpr u32 kWin = 0x20000;
    ctx.ee.allow_calls({0x001A0B28});
    u32 fighter = 0x11000, queued = 0x15000;
    int transformed = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(fighter + 0x334, queued);
        ee.w16(fighter + 0x322, u16(ctx.rng.range(0, 60)));
        ee.w8(queued + 0x1c, u8(ctx.rng.range(0, 60)));
        ee.w8(queued + 0x30, u8(ctx.rng.chance(0.4) ? 0 : ctx.rng.range(1, 40)));
        ee.w8(queued + 0x31, u8(ctx.rng.range(0, 60)));
        u16 key;
        switch (int(ctx.rng.range(0, 3))) {
        case 0: key = u16(ctx.rng.range(0, 0x3f)); break;                    // low-bit cases
        case 1: key = u16(0x400 | ctx.rng.range(0, 0x3f)); break;            // the 0x400 class
        case 2: key = u16(ctx.rng.range(0, 0x3fff)); break;                   // anything
        default: key = u16(ctx.rng.range(0, 0xffff)); break;                  // incl. sign bit
        }
        std::vector<u8> img(kWin);
        ee.read_bytes(0, img.data(), kWin);
        u64 orig = ee.call(0x001A0B68, {Arg::integer(fighter), Arg::integer(key)}).v0.lo & 0xffff;
        std::vector<u8> port = img;
        u32 ours = fight::reaction_class(std::span<u8>(port), fighter, key);
        transformed += u16(orig) != key;
        ctx.expect_eq(orig, ours, [&] {
            return "key=" + std::to_string(key) + " r30=" + std::to_string(ee.r8(queued + 0x30));
        });
        ctx.expect_eq(1, int(img == port), [&] { return "ram changed"; });
    }
    ctx.note("class transformed the key in " + std::to_string(transformed) + " of " +
             std::to_string(ctx.iterations));
}

DIFF_TEST(queued_in_window, "fn_001A0B28 vs t4r::fight::queued_in_window") {
    static constexpr u32 kWin = 0x20000;
    const u32 fighter = 0x11000, queued = 0x15000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(fighter + 0x334, queued);
        ee.w16(fighter + 0x322, u16(ctx.rng.range(-3, 60)));
        ee.w8(queued + 0x1c, u8(ctx.rng.range(0, 60)));
        ee.w8(queued + 0x30, u8(ctx.rng.chance(0.4) ? 0 : ctx.rng.range(1, 40)));
        ee.w8(queued + 0x31, u8(ctx.rng.range(0, 60)));
        std::vector<u8> img(kWin);
        ee.read_bytes(0, img.data(), kWin);
        const u64 orig = ee.call(0x001A0B28, {Arg::integer(fighter)}).v0.lo & 1;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::queued_in_window(ByteSpan(img), fighter) ? 1 : 0),
                      [&] { return "in-window"; });
    }
}

DIFF_TEST(reaction_indirect, "fn_001B19B8 vs t4r::fight::reaction_indirect") {
    static constexpr u32 kWin = 0x30A6C0; // covers the id table at 0x30A6B0
    u32 defender = 0x11000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 o = 0; o < 12; o += 2)
            ee.w16(0x30A6B0 + o, u16(ctx.rng.range(0, 0xffff)));
        ee.w32(defender + 0xc8, u32(ctx.rng.range(0, 0xffffffff))); // bit 9 varies
        ee.w16(defender + 0x88, u16(s16(ctx.rng.range(-3, 6))));    // incl. negative directions
        ee.w16(defender + 0x15a, u16(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 4)));
        ee.w16(defender + 0x158, u16(ctx.rng.range(0, 8)));
        ee.w8(defender + 0x331, u8(ctx.rng.range(0, 1)));
        ee.w16(defender + 0x328, u16(ctx.rng.range(0, 0xffff)));
        std::vector<u8> base(kWin);
        ee.read_bytes(0, base.data(), kWin);
        ee.call(0x001B19B8, {Arg::integer(defender), Arg::integer(0x12000)});
        std::vector<u8> orig(kWin);
        ee.read_bytes(0, orig.data(), kWin);
        std::vector<u8> port = base;
        fight::reaction_indirect(std::span<u8>(port), defender);
        for (u32 i = 0; i < kWin; i++)
            if ((i < 0x1ff000 || i >= 0x200000) && orig[i] != port[i]) {
                ctx.expect_eq(u64(port[i]), u64(orig[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
    }
}

DIFF_TEST(reaction_pick, "fn_001A21D0 vs t4r::fight::reaction_pick") {
    static constexpr u32 kWin = 0x30A6C0; // covers the indirect id table at 0x30A6B0
    ctx.ee.allow_calls({0x001A0B68, 0x001A0B28, 0x001A0250, 0x001A0360, 0x001B19B8});
    u32 defender = 0x11000, attacker = 0x12000, react = 0x14000, queued = 0x15000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        // Moveset headers for the record map (as in the moveset_record test).
        auto hdr = [&](u32 h, u32 arr, u32 count) {
            ee.w32(h + 0x11c, arr);
            ee.w32(h + 0x120, count);
            for (u32 i = 0; i < 8; i++)
                ee.w32(h + 0x14 + 4 * i, u32(ctx.rng.range(0, s64(count) - 1)));
        };
        hdr(0x18000, 0x1A000, u32(ctx.rng.range(1, 0x80)));
        hdr(0x19000, 0x1B000, u32(ctx.rng.range(1, 0x80)));
        ee.w32(defender + 0x54, 0x18000);
        ee.w32(defender + 0xb8, ctx.rng.chance(0.5) ? 0x18000 : 0x19000);
        ee.w32(defender + 0x60, attacker);
        ee.w32(attacker + 0x54, 0x18000);
        ee.w32(attacker + 0xb8, 0x19000);
        ee.w32(attacker + 0x60, defender);
        // Reaction ids constrained to the record-map window (in range, indirect, or fallback) —
        // arbitrary-id behaviour is covered by the moveset_record test.
        auto move_id = [&] {
            switch (int(ctx.rng.range(0, 2))) {
            case 0: return u16(ctx.rng.range(0, 0x7f));
            case 1: return u16(0x8000 | ctx.rng.range(0, 7));
            default: return u16(ctx.rng.range(0x81, 0x100));
            }
        };
        // Reaction block: fourteen ids at +0x34..+0x4e, other bytes random too.
        for (u32 o = 0x34; o < 0x50; o += 2)
            ee.w16(react + o, move_id());
        for (u32 o = 0; o < 0x34; o += 2)
            ee.w16(react + o, u16(ctx.rng.range(0, 0xffff)));
        // Queued move record (the walk's target of +0x334) with random window bytes.
        ee.w8(queued + 0x1c, u8(ctx.rng.range(0, 60)));
        ee.w8(queued + 0x30, u8(ctx.rng.chance(0.3) ? 0 : ctx.rng.range(1, 40)));
        ee.w8(queued + 0x31, u8(ctx.rng.range(0, 60)));
        // Defender state bits.
        ee.w32(defender + 0xc8, u32(ctx.rng.range(0, 0xffff)));
        ee.w8(defender + 0x256, u8(ctx.rng.range(0, 1)));
        ee.w8(defender + 0x261, u8(ctx.rng.range(0, 1)));
        ee.w8(defender + 0x25a, u8(ctx.rng.range(0, 1)));
        ee.w16(defender + 0x32c, u16(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 8)));
        ee.w16(defender + 0x88, u16(ctx.rng.range(0, 4))); // includes the no-key direction
        ee.w16(defender + 0x322, u16(ctx.rng.range(0, 60)));
        ee.w16(defender + 0x94, u16(ctx.rng.range(0, 60)));
        ee.w16(defender + 0x328, move_id());
        ee.w32(defender + 0x330, u32(ctx.rng.range(0, 0xffffffff)));
        ee.w32(defender + 0x334, queued);
        ee.w32(defender + 0x338, react);
        // Indirect-id inputs: the table at 0x30A6B0, the direction state and +0x15a.
        for (u32 o = 0; o < 12; o += 2)
            ee.w16(0x30A6B0 + o, u16(ctx.rng.range(0, 0xffff)));
        ee.w16(defender + 0x15a, u16(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 4)));
        ee.w16(defender + 0x158, u16(ctx.rng.range(0, 8)));

        std::vector<u8> base(kWin);
        ee.read_bytes(0, base.data(), kWin);
        ee.call(0x001A21D0, {Arg::integer(defender), Arg::integer(attacker)});
        std::vector<u8> orig(kWin);
        ee.read_bytes(0, orig.data(), kWin);
        std::vector<u8> port = base;
        fight::reaction_pick(std::span<u8>(port), defender, attacker);
        for (u32 i = 0; i < kWin; i++)
            if ((i < 0x1ff000 || i >= 0x200000) && orig[i] != port[i]) {
                ctx.expect_eq(u64(port[i]), u64(orig[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
    }
}

} // namespace t4r::diff
