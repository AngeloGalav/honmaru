// Differential test: the facing port (core/fight/facing.cpp) against the original at 0x1A54A0 —
// docs/specs/frame_data.md "Facing". Synthetic fighters, positions, facing constants and zone
// tables in emulated RAM — no game data; the whole RAM image (the interpreter stack excluded) is
// compared after each call. The original runs its real atan2 chain (ported in core/sdk/atan2.cpp);
// positions are kept away from the atan2 (0, 0) domain-error path, whose errno write the port
// does not reproduce. Facts only.

#include "harness.h"

#include <vector>

#include "fight/facing.h"

#include "base/ee_float.h"

namespace t4r::diff {

namespace {
constexpr u32 kWin = 0x357E00; // covers the constants (0x354D08), replay globals and fighters
} // namespace

DIFF_TEST(facing_update, "fn_001A54A0 vs t4r::fight::facing_update") {
    ctx.ee.allow_calls({0x0025C028, 0x001978A0,           // replay mode and its input accessor
                        0x00297EA8, 0x002989F8, 0x002976E0, 0x00297A70, 0x0029A3A0}); // atan2 chain
    u32 fighter = 0x11000, other = 0x12000, opp = 0x13000, header = 0x18000;
    int dirs[4] = {0, 0, 0, 0};
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        // Any float bits are fair game: the harness and the ports share one float model.
        auto flt = [&] { return u32(ctx.rng.range(0, 0xffffffff)); };
        for (u32 o = 0; o < 0x2C; o += 4)
            ee.w32(0x354D08 + o, flt());
        ee.w32(0x2a8bf8, u32(ctx.rng.chance(0.3) ? 9 : ctx.rng.range(0, 20)));
        ee.w32(0x357d38, u32(ctx.rng.chance(0.3) ? 4 : ctx.rng.range(0, 20)));
        ee.w32(fighter + 0xb8, header);
        for (u32 o = 0; o < 0x98 + 8 * 32; o += 2)
            ee.w16(header + o, u16(ctx.rng.range(0, 0xffff)));
        ee.w8(fighter + 0x18c, u8(ctx.rng.range(0, 31)));
        ee.w32(fighter + 0x20, flt());
        ee.w32(fighter + 0x20c, flt());
        ee.w16(fighter + 0x7e, u16(ctx.rng.range(0, 0xffff)));
        ee.w8(fighter + 0x19d, u8(ctx.rng.range(0, 2)));
        ee.w32(fighter + 0x68, opp);
        // atan2(0, 0) would take the wrapper's domain-error path (errno write, not ported):
        // re-roll the positions if either opponent would give two zero integer differences.
        auto both_zero = [&](u32 src) {
            return t4r::ee::to_int(t4r::ee::sub(ee.r32(src + 0xe00), ee.r32(fighter + 0xe00))) ==
                       0 &&
                   t4r::ee::to_int(t4r::ee::sub(ee.r32(src + 0xe08), ee.r32(fighter + 0xe08))) == 0;
        };
        do {
            for (u32 f : {fighter, other, opp})
                for (u32 o : {0xe00u, 0xe08u})
                    ee.w32(f + o, flt());
        } while (both_zero(other) || both_zero(opp));

        std::vector<u8> base(kWin);
        ee.read_bytes(0, base.data(), kWin);
        ee.call(0x001A54A0, {Arg::integer(fighter), Arg::integer(other)});
        std::vector<u8> orig(kWin);
        ee.read_bytes(0, orig.data(), kWin);
        std::vector<u8> port = base;
        fight::facing_update(std::span<u8>(port), fighter, other);
        for (u32 i = 0; i < kWin; i++)
            if ((i < 0x1ff000 || i >= 0x200000) && orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        u32 d = rd16(std::span<const u8>(orig), fighter + 0x88);
        dirs[d & 3]++;
    }
    ctx.note("directions 0..3: " + std::to_string(dirs[0]) + "/" + std::to_string(dirs[1]) + "/" +
             std::to_string(dirs[2]) + "/" + std::to_string(dirs[3]));
}

} // namespace t4r::diff
