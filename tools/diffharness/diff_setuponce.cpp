// Differential tests for the once-per-type static-setup apply (core/fight/frame.cpp) against the
// original at 0x202208, including its callees buffer_table_get (0x205CE8), flow_set_1b3d6c0_4
// (0x213F40), flow_copy_1b3d6c0_0_8 (0x213E08), rec48_1cdb1b0_clear9 (0x23A4C0),
// flow_clear_357338_pair (0x23F660) and flow_clear_node_pool (0x2332E8). Synthetic record,
// flags, heap, buffer table, rec48 records and node pool — no game data. Facts only.

#include "harness.h"

#include <vector>

#include "fight/frame.h"

namespace t4r::diff {
namespace {
constexpr u32 kRec = 0x11000;    // the setup record
constexpr u32 kFull = 0x39C000;  // low RAM: record, node globals, mode, flag table (0x39B230)
constexpr u32 kBand = 0x8000;    // the flagged-record band the node-pool clear walks
}  // namespace

DIFF_TEST(flow_setup_once_39b230, "fn_00202208 vs t4r::fight::flow_setup_once_39b230") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        // The record: type byte, kind, the two indices and the +0x3C offset.
        s32 type;
        if (r.chance(0.15))
            type = -1;
        else if (r.chance(0.6))
            type = s32(r.range(0, 5));
        else if (r.chance(0.5))
            type = s32(r.range(6, 127));
        else
            type = s32(r.range(-128, -2));
        const u32 want = type == 2 ? 4u : type == 3 ? 0x3Du : type == 5 ? 0x44u : 0x13u;
        const u32 kind = r.chance(0.6) ? want : u32(r.range(0, 0xFFFF));
        ee.w16(kRec + 2, u16(kind));                    // the kind gate (lh)
        ee.w16(kRec + 4, u16(r.range(-0x40, 0x40)));    // the buffer-table index (lh)
        ee.w16(kRec + 6, u16(r.range(-4, 8)));          // the rec48 index (lh)
        ee.w32(kRec + 0x3C, u32(r.range(0, 0xFFFFFFFF)));
        // The flag table: the six type flags plus the bands a negative or large index hits.
        for (u32 a = 0x39B030; a < 0x39B430; a += 4)
            ee.w32(a, r.chance(0.5) ? 0u : u32(r.range(1, 0xFFFFFFFF)));
        // The buffer-pointer table window, the six heap entries, the rec48 record window.
        for (u32 a = 0x1B212C0; a < 0x1B214C0; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1B3D6C0; a < 0x1B3D740; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1CDB0C0; a < 0x1CDB340; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        // The node-pool globals, the mode (flow_copy_1b3d6c0_0_8 gates on it) and the
        // flagged-group headers the pool clear walks (same setup as the flow_clear_node_pool test).
        for (const u32 o : {0x357264u, 0x357268u, 0x35726Cu, 0x357274u, 0x357278u, 0x357330u,
                            0x357334u, 0x357A68u, 0x357384u, 0x357D38u})
            ee.w32(o, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 g = 0; g < 39; g++) {
            ee.w32(0x1CDAFA0 + 0x10 * g, u32(r.range(0, 2)));
            ee.w32(0x1CDAFA0 + 0x10 * g + 4, kBand);
            ee.w32(0x1CDAFA0 + 0x10 * g + 0xC, r.chance(0.3) ? 1u : 0u);
        }
        for (u32 a = kBand; a < kBand + 2 * 0x40; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1CD7B60; a < 0x1CD7C40; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        ee.w8(kRec + 8, u8(type));

        std::vector<u8> port(0x2000000);
        ee.read_bytes(0, port.data(), kFull);
        ee.read_bytes(0x1B212C0, port.data() + 0x1B212C0, 0x1B214C0 - 0x1B212C0);
        ee.read_bytes(0x1B3D6C0, port.data() + 0x1B3D6C0, 0x80);
        ee.read_bytes(0x1CD7B60, port.data() + 0x1CD7B60, 0x1CDF680 - 0x1CD7B60);
        ee.read_bytes(0x1CDB0C0, port.data() + 0x1CDB0C0, 0x1CDB340 - 0x1CDB0C0);
        const auto res = ee.call(0x00202208, {Arg::integer(kRec)});
        const u32 ours = fight::flow_setup_once_39b230(port, kRec);
        ctx.expect_eq(u64(s64(res.v0_s32())), u64(s64(s32(ours))), [&] { return "v0"; });
        ctx.sample();
        const std::pair<u32, u32> ranges[] = {
            {0, kFull},        {kRec, kRec + 0x40}, {0x1B212C0, 0x1B214C0},
            {0x1B3D6C0, 0x1B3D740}, {0x1CD7B60, 0x1CDF680}, {0x1CDB0C0, 0x1CDB340}};
        for (auto [lo, hi] : ranges)
            for (u32 a = lo; a < hi; a += 4)
                ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a),
                              [&] { return "word @" + hex32(a); });
    }
}
}  // namespace t4r::diff
