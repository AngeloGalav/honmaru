// Differential test: the moveset record map port (core/fight/moveset.cpp) against the original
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

namespace {
// Synthetic requirement predicate (reaches every list shape; the real evaluator runs in
// move_hit_condition_e2e), installed as an HLE stub on both sides.
bool req_pred(u16 id, u16 param) { return (u32(id) * 31u + param) % 7u != 0; }
bool req_cb(std::span<u8> ram, u32 req, u32, u32) { return req_pred(rd16(ram, req), rd16(ram, req + 2)); }
} // namespace

DIFF_TEST(move_hit_condition, "fn_001A4298 vs t4r::fight::move_hit_condition") {
    static constexpr u32 kWin = 0x20000;
    ctx.ee.hle(
        0x001B5088,
        [](Ee& e) {
            u32 r = u32(e.a(0));
            e.set_v0(req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    int chosen = 0, total_entries = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        u32 attacker = 0x11000, defender = 0x12000, record = 0x13000, entries = 0x18000;
        u32 n = u32(ctx.rng.range(1, 6));
        for (u32 i = 0; i < n; i++) {
            u32 list = 0x1A000 + 0x100 * i;
            u32 k = i == n - 1 ? 0 : u32(ctx.rng.range(0, 4)); // last entry always passes
            for (u32 j = 0; j < k; j++) {
                u16 id;
                switch (int(ctx.rng.range(0, 3))) {
                case 0: id = 0x18; break;
                case 1: id = 0xe9; break;
                case 2: id = u16(ctx.rng.range(1, 0x106)); break;
                default: id = u16(ctx.rng.range(0x108, 0xffff)); break; // must not terminate
                }
                ee.w32(list + 4 * j, u32(id) | u32(ctx.rng.range(0, 0xffff)) << 16);
            }
            ee.w32(list + 4 * k, 0x107); // requirement-list terminator
            ee.w32(entries + 12 * i, list);
            ee.w32(entries + 12 * i + 4, u32(ctx.rng.range(0, 0xffffffff)));
            ee.w32(entries + 12 * i + 8, u32(ctx.rng.range(0x1000, 0x1fff)));
        }
        ee.w32(record + 0x18, entries);
        ee.w16(attacker + 0x152, u16(ctx.rng.range(0, 0xffff))); // garbage to be overwritten
        ee.w16(attacker + 0x32c, u16(ctx.rng.range(0, 0xffff)));
        ee.w16(defender + 0x32c, u16(ctx.rng.range(0, 0xffff)));
        ee.w16(defender + 0x32e, u16(ctx.rng.range(0, 0xffff)));
        std::vector<u8> base(kWin);
        ee.read_bytes(0, base.data(), kWin);

        u64 orig = ee.call(0x001A4298, {Arg::integer(attacker), Arg::integer(defender),
                                        Arg::integer(record)})
                       .v0.lo;
        std::vector<u8> orig_img(kWin);
        ee.read_bytes(0, orig_img.data(), kWin);
        std::vector<u8> port_img = base;
        u32 ours = fight::move_hit_condition(std::span<u8>(port_img), attacker, defender, record,
                                             req_cb);
        chosen += (orig - entries) / 12;
        total_entries += int(n);
        ctx.expect_eq(orig, ours, [&] { return "entry"; });
        for (u32 b = 0; b < kWin; b++)
            ctx.expect_eq(u64(orig_img[b]), u64(port_img[b]),
                          [&] { return "ram byte +" + std::to_string(b); });
    }
    ctx.ee.unhle(0x001B5088);
    ctx.note("chosen entry index " + std::to_string(double(chosen) / total_entries) + " of list");
}

DIFF_TEST(bank_entry_u16, "fn_00185650 vs t4r::fight::bank_entry_u16") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 bank = 0x340000;  // outside .text; odd banks trap on the first lhu
        ee.w16(bank + 0, u16(ctx.rng.range(0, 0xFFFF)));
        ee.w16(bank + 2, u16(ctx.rng.range(0, 6)));  // the entry count
        ee.w16(bank + 4, u16(ctx.rng.range(0, 0x210)));
        ee.w16(bank + 6, u16(ctx.rng.range(0, 0x210)));
        for (u32 i = 0; i < 8; i++)  // the directory: byte offsets into the bank, sometimes odd
            ee.w32(bank + 8 + 4 * i,
                   2 * u32(ctx.rng.range(0, 0x40)) + (ctx.rng.chance(0.3) ? 1u : 0u));
        for (u32 p = bank + 0x28; p < bank + 0x100; p += 2)
            ee.w16(p, u16(ctx.rng.range(0, 0xFFFF)));
        const s32 idx = ctx.rng.range(-2, 9);
        const u64 orig = ee.call(0x00185650, {Arg::ptr(bank), Arg::integer(u32(idx))}).v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 ours = fight::bank_entry_u16(ByteSpan(ram), bank, u32(idx));
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(u32(orig)))), u64(s64(s32(ours))), [&] { return "v0"; });
    }
}

} // namespace t4r::diff
