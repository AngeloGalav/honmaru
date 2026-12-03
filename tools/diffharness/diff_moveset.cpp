// Differential test: the moveset record map port (src/fight/moveset.cpp) against the original
// routine at 0x1A0250 (docs/formats/skeleton.md §5.3). A synthetic fighter/header/record layout
// is built in emulated RAM just below the program load address — no game data — and random move
// ids (in range, out of range, and indirect with bit 0x8000) are mapped by both sides. The port
// reads a window [0, kWin) of EE RAM, so the layout uses absolute low addresses. Facts only.

#include "harness.h"

#include <vector>

#include "fight/moveset.h"

namespace t4r::diff {

DIFF_TEST(moveset_record, "fn_001A0250 vs t4r::fight::moveset_record") {
    static constexpr u32 kWin = 0x20000; // below the program load at 0x180080
    ctx.ee.allow_calls({0x001A0360});
    int indirects = 0, fallbacks = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        auto hdr = [&](u32 h, u32 arr, u32 count) {
            ee.w32(h + 0x11c, arr);
            ee.w32(h + 0x120, count);
            for (u32 i = 0; i < 8; i++)
                ee.w32(h + 0x14 + 4 * i, u32(ctx.rng.range(0, s64(count) - 1)));
        };
        u32 fa = 0x11000, fb = 0x12000;
        u32 ho = 0x14000, hc = 0x15000, hp = 0x16000, hpc = 0x17000;
        u32 count_own = u32(ctx.rng.range(1, 0x80)), count_ctx = u32(ctx.rng.range(1, 0x80));
        u32 count_opp = u32(ctx.rng.range(1, 0x80)), count_oppc = u32(ctx.rng.range(1, 0x80));
        hdr(ho, 0x18000, count_own);
        hdr(hc, 0x1A000, count_ctx);
        hdr(hp, 0x1C000, count_opp);
        hdr(hpc, 0x1E000, count_oppc);
        ee.w32(fa + 0x54, ho);
        ee.w32(fa + 0x60, fb);
        ee.w32(fa + 0xb8, ctx.rng.chance(0.5) ? ho : hc);
        ee.w32(fb + 0x54, hp);
        ee.w32(fb + 0x60, fa);
        ee.w32(fb + 0xb8, ctx.rng.chance(0.5) ? hp : hpc);

        u32 ctx_count = ee.r32(ee.r32(fa + 0xb8) + 0x120);
        u32 id;
        switch (int(ctx.rng.range(0, 2))) {
        case 0: id = u32(ctx.rng.range(0, s64(ctx_count) - 1)); break;
        case 1: id = ctx_count + u32(ctx.rng.range(0, 0x100)); break;
        default: id = u32(ctx.rng.range(0, 7)) | 0x8000u; break;
        }
        indirects += (id & 0x8000) != 0;
        fallbacks += (id & 0x8000) == 0 && s32(id) >= s32(ctx_count);

        u64 orig = ee.call(0x001A0250, {Arg::integer(fa), Arg::integer(id)}).v0.lo;

        std::vector<u8> img(kWin);
        ee.read_bytes(0, img.data(), kWin);
        u32 ours = fight::moveset_record(ByteSpan(img), fa, id);
        ctx.expect_eq(orig, ours, [&] {
            return "id=" + std::to_string(id) + " ctx_count=" + std::to_string(ctx_count) +
                   " own=" + std::to_string(count_own);
        });
    }
    ctx.note("indirect ids " + std::to_string(indirects) + ", fallback ids " + std::to_string(fallbacks));
}

DIFF_TEST(move_attr_entry, "fn_001A13A8 vs t4r::fight::move_attr_entry") {
    static constexpr u32 kWin = 0x20000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        u32 record = 0x11000, table = 0x18000, attrs = 0x19000;
        u32 n = u32(ctx.rng.range(1, 8));
        u32 hit = ctx.rng.chance(0.75) ? u32(ctx.rng.range(0, s64(n) - 1)) : n; // n: only the 0 terminator
        for (u32 i = 0; i <= n; i++) {
            u32 key = i == hit ? 0x107u : (i == n ? 0u : u32(ctx.rng.range(1, 0x106)));
            ee.w32(attrs + 0x10 * i, key);
            ee.w32(table + 12 * i, attrs + 0x10 * i);
            ee.w32(table + 12 * i + 4, u32(ctx.rng.range(0, 0x3fff)));
            ee.w32(table + 12 * i + 8, attrs + 0x10 * i);
        }
        ee.w32(record + 0x18, table);
        u64 orig = ee.call(0x001A13A8, {Arg::integer(0), Arg::integer(0), Arg::integer(record)}).v0.lo;
        std::vector<u8> img(kWin);
        ee.read_bytes(0, img.data(), kWin);
        u32 ours = fight::move_attr_entry(ByteSpan(img), record);
        ctx.expect_eq(orig, ours, [&] {
            return "n=" + std::to_string(n) + " hit=" + std::to_string(hit);
        });
    }
}

} // namespace t4r::diff
