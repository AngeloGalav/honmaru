// Differential tests for the 0x39AE40 fade-record tick (core/fight/frame.cpp) against the
// original at 0x1FA858, including its callees flow_paused (0x1A8F70), sdk::cosf (0x297988) and
// flow_push_record_3568fc (0x1FA710). Synthetic records, table, queue and buffer — no game data.
// The float constants at 0x35539C (π) and 0x3553A0 (π/45) are the loaded disc values and are
// never randomised. Facts only.

#include "harness.h"

#include <vector>

#include "fight/frame.h"

namespace t4r::diff {

namespace {
constexpr u32 kRam = 0x1B21800;  // reaches the buffer_table_get(0x64) slot at 0x1B21550
constexpr u32 kBuf = 0x1B21600;  // the buffer the append writes (8 entries of 0x28)

// Compare the two windows the routine can touch: the table/queue/counter/pause/records block and
// the append buffer.
void compare_windows(DiffContext& ctx, const std::vector<u8>& orig, const std::vector<u8>& port) {
    // Whole words: a byte compare at a 4-byte stride sees only one byte in four.
    const auto word = [](const std::vector<u8>& m, u32 a) { return rd32(ByteSpan(m), a); };
    for (u32 a = 0x310200; a < 0x39AEB0; a += 4)
        if (word(orig, a) != word(port, a)) {
            ctx.expect_eq(word(orig, a), word(port, a), [&] { return "ram @" + hex32(a); });
            return;
        }
    for (u32 a = kBuf; a < kBuf + 0x140; a += 4)
        if (word(orig, a) != word(port, a)) {
            ctx.expect_eq(word(orig, a), word(port, a), [&] { return "buf @" + hex32(a); });
            return;
        }
}
} // namespace

DIFF_TEST(flow_39ae40_fade_tick, "fn_001FA858 vs t4r::fight::flow_39ae40_fade_tick") {
    ctx.iterations = std::min(ctx.iterations, 600);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        // The frame counter: often near the 300 gate so the loop actually runs.
        ee.w32(0x35792C, r.chance(0.6) ? u32(r.range(295, 305)) : u32(r.range(0, 600)));
        // The two pause words of flow_paused: paused about a third of the time.
        const u32 paused = r.chance(0.33) ? 1u : 0u;
        ee.w32(0x3580AC, r.chance(0.5) ? paused : 0u);
        ee.w32(0x3580A0, r.chance(0.5) ? paused : 0u);
        // The append queue count and the buffer_table_get(0x64) slot.
        ee.w32(0x3568FC, u32(r.range(0, 9)));
        ee.w32(0x1B21550, kBuf);
        // The five records at 0x39AE40 (stride 0x14): id, state, counter, angle, result.
        for (u32 s = 0; s < 5; ++s) {
            const u32 rec = 0x39AE40 + s * 0x14;
            ee.w32(rec + 0x00, u32(r.range(0, 6)));            // id (a0): <5 appends, 5 blocked
            ee.w32(rec + 0x04, u32(r.range(-2, 3)));           // state: <0, 0, 1, >=2 all hit
            ee.w32(rec + 0x08, u32(r.range(-3, 50)));          // counter
            ee.w32(rec + 0x0C, u32(r.range(0, 0x3F800000)));   // angle (finite float bits)
            ee.w32(rec + 0x10, u32(r.range(0, 0x3F800000)));   // result
        }
        // The tbl at 0x310210 (stride 0x10): +4 and +8 are the appended a2 and a3.
        for (u32 s = 0; s < 5; ++s) {
            const u32 tbl = 0x310210 + s * 0x10;
            ee.w32(tbl + 0x04, u32(r.range(0, 0xffffffff)));
            ee.w32(tbl + 0x08, u32(r.range(0, 0xffffffff)));
        }
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        ee.call(0x001FA858, {});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        fight::flow_39ae40_fade_tick(std::span<u8>(port));
        compare_windows(ctx, orig, port);
    }
}

} // namespace t4r::diff
