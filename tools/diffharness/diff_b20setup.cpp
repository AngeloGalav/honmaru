// Differential tests for the 0x1B33B20 record setup (core/fight/frame.cpp) against the original
// at 0x20CBE8, including its callees flow_get_1b33b08 (0x20CAB8), arr20_alloc_clear_20cb60
// (0x20CB60) with heap_alloc (0x213E70) and arr20_clear_10 (0x20CBB0). Synthetic block, entries,
// node list and heap — no game data. Facts only.

#include "harness.h"

#include <vector>

#include "fight/frame.h"

namespace t4r::diff {

namespace {
constexpr u32 kRam = 0x1D00000;   // reaches the heap block near 0x1C10000
constexpr u32 kBlk = 0x1B40000;   // the s5 block from flow_get_1b33b08(2)
constexpr u32 kEnt = 0x1B41000;   // the stride-0x70 source entries at u32@(s5+0x54)
constexpr u32 kNode = 0x1B42000;  // the stride-0x10 list nodes at u32@(s5+0x5C)
constexpr u32 kHeap = 0x1C10000;  // the heap slot 2 cursor

// A random node key from the list just built.
u32 rand_node_key(Ee& ee, Rng& r, int len) { return ee.r32(kNode + 0x10 * u32(r.range(0, len - 1))); }

// Compare every window the routine (and its callees) can touch.
void compare_windows(DiffContext& ctx, const std::vector<u8>& orig, const std::vector<u8>& port) {
    const std::pair<u32, u32> ranges[] = {
        {0, 8},          {0x1B33B00, 0x1B33B40}, {0x1B34700, 0x1B348D0}, {0x1B3D6C0, 0x1B3D6F0},
        {kBlk, kBlk + 0x60}, {kEnt, kEnt + 0x400}, {kNode, kNode + 0x60},
        {0x1C0FE00, 0x1C11000},
    };
    for (auto [lo, hi] : ranges)
        for (u32 a = lo; a < hi; a += 4)
            // Whole words: a byte compare at a 4-byte stride sees only one byte in four.
            if (rd32(ByteSpan(orig), a) != rd32(ByteSpan(port), a)) {
                ctx.expect_eq(rd32(ByteSpan(orig), a), rd32(ByteSpan(port), a),
                              [&] { return "ram @" + hex32(a); });
                return;
            }
}
} // namespace

DIFF_TEST(flow_setup_1b33b20, "fn_0020CBE8 vs t4r::fight::flow_setup_1b33b20") {
    ctx.iterations = std::min(ctx.iterations, 600);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        // heap_alloc needs a mode whose (mode - 4) index is allowed: 4 -> 0.
        ee.w32(0x357D38, 4);
        // Heap slot 2 at 0x1B3D6C0 + 24: {?, limit, cursor}.
        ee.w32(0x1B3D6DC, 0x1C00000);
        ee.w32(0x1B3D6E0, kHeap + u32(r.range(0, 4)) * 0x10);
        // The not-found walk reads u32@0: keep it a random key, not the reset fill.
        ee.w32(0, u32(r.range(-0x400000, 0x400000)));
        // The two records' words, then the block pointer at 0x1B33B18.
        for (u32 a = 0x1B33B00; a < 0x1B33B30; a += 4) ee.w32(a, u32(r.range(0, 64)));
        for (u32 a = 0x1B34710; a < 0x1B348D0; a += 4) ee.w32(a, u32(r.range(0, 64)));
        const bool have_blk = r.chance(0.85);
        ee.w32(0x1B33B18, have_blk ? kBlk : 0u);
        if (!have_blk) {
            // s5 = 0: the routine returns 0 after the header copies.
        } else {
            // n = 0, a small negative (the blez path) or a real count.
            const s32 n = r.chance(0.2) ? s32(r.range(-2, 0)) : s32(r.range(1, 9));
            ee.w32(kBlk + 0x50, u32(n));
            ee.w32(kBlk + 0x54, kEnt);
            // The node list: 0..5 nodes, keys around the 0x1869F/0x30D3F store bounds.
            const u32 keys[] = {0x100u, 0x1869Fu, 0x186A0u, 0x20000u, 0x30D3Fu, 0x30D40u, 0u};
            const int len = int(r.range(0, 6));
            for (int i = 0; i < len; ++i) {
                ee.w32(kNode + 0x10 * u32(i), keys[r.range(0, 6)]);
                ee.w32(kNode + 0x10 * u32(i) + 8, kNode + 0x10 * u32(i + 1));
            }
            if (len > 0) ee.w32(kNode + 0x10 * u32(len - 1) + 8, 0);
            ee.w32(kBlk + 0x5C, len > 0 && !r.chance(0.15) ? kNode : 0u);
            // The source entries: keys that hit a node two thirds of the time.
            for (int i = 0; i < 8; ++i) {
                const u32 e = kEnt + 0x70 * u32(i);
                ee.w32(e + 0x64, r.chance(0.65) && len > 0 ? rand_node_key(ee, r, len)
                                                           : u32(r.range(0x400000, 0x500000)));
            }
        }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const u64 orig_ret = ee.call(0x0020CBE8, {}).v0.lo;
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        const s32 ours = fight::flow_setup_1b33b20(std::span<u8>(port));
        ctx.expect_eq(u64(s64(s32(u32(orig_ret)))), u64(s64(ours)), [&] { return "v0"; });
        compare_windows(ctx, orig, port);
    }
}

} // namespace t4r::diff
