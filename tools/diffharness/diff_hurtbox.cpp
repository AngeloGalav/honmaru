// Differential test: the hurtbox builder port (core/fight/hurtbox.cpp) against the original at
// 0x1B4538 — docs/specs/frame_data.md "Hit and hurt boxes". Synthetic fighters, box lists,
// skeletons (including the +0x700 matrix), node arrays and the static tables in emulated RAM —
// no game data; the RAM image (the interpreter stack excluded) is compared after each call.
// fighter+0x40 == 4 exercises the VU0 matrix path on both sides. Facts only.

#include "harness.h"

#include <vector>

#include "fight/hurtbox.h"

namespace t4r::diff {

namespace {
constexpr u32 kWin = 0x357E00; // fighters, lists, skeleton, nodes, tables (0x2AFD08, 0x30B1F0)
constexpr u32 kTab = 0x1CE6600; // offset table (fighter+0x3e is kept < 8)
constexpr u32 kBig = 0x1CE7F00; // the port's span: past the offset table's last read
} // namespace

DIFF_TEST(hurtbox_build, "fn_001B4538 vs t4r::fight::hurtbox_build") {
    ctx.iterations = std::min(ctx.iterations, 300);
    u32 fighter = 0x11000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        auto flt = [&] { return u32(ctx.rng.range(0, 0xffffffff)); };
        // Mode: 0 (skeleton), 6 (node array), another < 8 (collapse to own position) or >= 8.
        ee.w32(fighter + 0x4c, ctx.rng.chance(0.35) ? 0 : ctx.rng.chance(0.5) ? 6
                             : ctx.rng.chance(0.5) ? u32(ctx.rng.range(1, 7))
                                                   : u32(ctx.rng.range(8, 0xffff)));
        ee.w16(fighter + 0x40, u16(ctx.rng.chance(0.5) ? 4 : ctx.rng.range(0, 8)));
        ee.w16(fighter + 0x3e, u16(ctx.rng.range(0, 7)));
        ee.w8(fighter + 0x17d, u8(ctx.rng.range(0, 31)));
        ee.w32(fighter + 0xc0, 0x14000); // box list at +0x2c: two bone ids per entry, 0 = none
        for (u32 i = 0; i < 32; i++)
            for (u32 k = 0; k < 2; k++)
                ee.w8(0x1402c + 2 * i + k,
                      u8(ctx.rng.chance(0.25) ? 0 : ctx.rng.range(1, 0x72)));
        ee.w32(fighter + 0xf08, 0x15000);
        ee.w32(0x1518c, 0x16000); // skeleton; bones at +id*0x90+0x70, matrix at +0x700
        for (u32 o = 0; o < 0x3F00; o += 4)
            ee.w32(0x16000 + o, flt());
        ee.w32(fighter + 0xf0c, 0x1a000);
        ee.w32(0x1a024, 0x1b000); // node array; world points at +idx*0x40+0x30
        for (u32 o = 0; o < 0x1100; o += 4)
            ee.w32(0x1b000 + o, flt());
        for (u32 o : {0x610u, 0x620u, 0xe00u})
            for (u32 k = 0; k < 4; k++)
                ee.w32(fighter + o + 4 * k, flt());
        for (u32 i = 0; i < 111; i++) // fn_1B4F08's id->node map, indices kept small
            ee.w16(0x2B0AC8 + 2 * i, u16(ctx.rng.range(0, 0x3f)));
        for (u32 i = 0; i < 14; i++) // sphere bones
            ee.w32(0x2AFD08 + 4 * i, u32(ctx.rng.range(0, 0x6e)));
        for (u32 i = 0; i < 8; i++) // radius-source bones
            ee.w32(0x2AFC90 + 4 * i, u32(ctx.rng.range(0, 0x6e)));
        for (u32 o = 0; o < 0x20; o += 4) // the two VU0 translation vectors
            ee.w32(0x30B1F0 + o, flt());
        for (u32 o = 0; o < kBig - kTab; o += 4) // the offset table
            ee.w32(kTab + o, flt());

        std::vector<u8> base(kBig);
        ee.read_bytes(0, base.data(), kBig);
        ee.call(0x001B4538, {Arg::integer(fighter)});
        std::vector<u8> orig(kBig);
        ee.read_bytes(0, orig.data(), kBig);
        std::vector<u8> port = base;
        ctx.sample();
        fight::hurtbox_build(std::span<u8>(port), fighter);
        for (u32 i = 0; i < kBig; i++) {
            if (i >= kWin && i < kTab) // only the two interesting ranges
                i = kTab - 1;
            if (i >= 0x1ff000 && i < 0x200000) // the interpreter's stack
                continue;
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

} // namespace t4r::diff
