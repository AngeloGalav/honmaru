// Differential test: the hitbox builder port (src/fight/hitbox.cpp) against the original at
// 0x1B4340 — docs/specs/frame_data.md "Hit and hurt boxes". Synthetic fighters, box lists,
// skeletons, node arrays and the two static tables in emulated RAM — no game data; the RAM image
// (the interpreter stack excluded) is compared after each call. The image spans up to the offset
// table at 0x1CE6630 (the port indexes RAM by EE address), so iterations are capped to stay fast.
// Facts only.

#include "harness.h"

#include <vector>

#include "fight/hitbox.h"

namespace t4r::diff {

namespace {
constexpr u32 kWin = 0x357E00; // fighters, lists, skeleton, nodes, the id->node table (0x2B0AC8)
constexpr u32 kTab = 0x1CE6600; // offset table (fighter+0x3e is kept < 8)
constexpr u32 kBig = 0x1CE7F00; // the port's span: past the offset table's last read (0x1CE7E28)
} // namespace

DIFF_TEST(hitbox_build, "fn_001B4340 vs t4r::fight::hitbox_build") {
    ctx.iterations = std::min(ctx.iterations, 300);
    u32 fighter = 0x11000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        auto flt = [&] { return u32(ctx.rng.range(0, 0xffffffff)); };
        // Pass mode: 0 (move record), 6 (node array) or something that does nothing.
        ee.w32(fighter + 0x4c, ctx.rng.chance(0.4) ? 0 : ctx.rng.chance(0.5) ? 6 : flt());
        ee.w16(fighter + 0x3e, u16(ctx.rng.range(0, 7))); // character index, kept small
        ee.w8(fighter + 0x17d, u8(ctx.rng.range(0, 31)));
        ee.w32(fighter + 0xc0, 0x14000); // box list at +0x2c
        for (u32 i = 0; i < 32; i++) {
            u32 id = ctx.rng.chance(0.3) ? u32(ctx.rng.range(0x6f, 0x72))
                                         : u32(ctx.rng.range(0, 0x6e));
            ee.w8(0x1402c + 2 * i, u8(id));
            ee.w8(0x1402c + 2 * i + 1, u8(ctx.rng.chance(0.25) ? 1 : 0)); // skip flag
        }
        ee.w32(fighter + 0xf08, 0x15000);
        ee.w32(0x1518c, 0x16000); // skeleton; bone world points at +id*0x90+0x70
        for (u32 o = 0; o < 0x3F00; o += 4)
            ee.w32(0x16000 + o, flt());
        ee.w32(fighter + 0xf0c, 0x1a000);
        ee.w32(0x1a024, 0x1b000); // node array; world points at +idx*0x40+0x30
        for (u32 o = 0; o < 0x1100; o += 4)
            ee.w32(0x1b000 + o, flt());
        for (u32 o : {0x610u, 0x620u, 0xe00u}) // special bones and the root position
            for (u32 k = 0; k < 4; k++)
                ee.w32(fighter + o + 4 * k, flt());
        for (u32 i = 0; i < 111; i++) // fn_1B4F08's id->node map, indices kept small
            ee.w16(0x2B0AC8 + 2 * i, u16(ctx.rng.range(0, 0x3f)));
        for (u32 o = 0; o < kBig - kTab; o += 4) // the offset table
            ee.w32(kTab + o, flt());

        std::vector<u8> base(kBig);
        ee.read_bytes(0, base.data(), kBig);
        ee.call(0x001B4340, {Arg::integer(fighter)});
        std::vector<u8> orig(kBig);
        ee.read_bytes(0, orig.data(), kBig);
        std::vector<u8> port = base;
        ctx.sample();
        fight::hitbox_build(std::span<u8>(port), fighter);
        for (u32 i = 0; i < kBig; i++) {
            // The interesting ranges only: the fighters' window and the offset table.
            if (i >= kWin && i < kTab)
                i = kTab - 1;
            // The emulated stack at 0x1ff000..0x200000 is written by the original's prologue only.
            if (i >= 0x1ff000 && i < 0x200000)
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
