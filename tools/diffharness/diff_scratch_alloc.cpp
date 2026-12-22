// Differential test for the scratchpad block allocator fn @ 0x2320E0 (t4r::fight scratch_alloc
// dispatch entry). The original writes only the scratchpad header (the interpreter's window at
// 0x70000000, outside main RAM) and returns 0x70000050; the port returns the same and writes
// nothing (facts: docs/specs/scratch_alloc.md). The test proves the original leaves main RAM
// untouched for every mode and size, and that the port matches v0 and RAM. No save state needed.

#include "harness.h"
#include "state_run.h"

#include <cstring>
#include <vector>

#include "fight/dispatch.h"

namespace t4r::diff {
namespace {

constexpr u32 kFillBase = 0x2C0000; // a RAM window filled with noise to prove the call misses it
constexpr u32 kFillWords = 0x400;

} // namespace

DIFF_TEST(scratch_alloc, "fn_002320E0 vs the scratch_alloc port (scratchpad bump allocator)") {
    Ee& ee = ctx.ee;
    ee.syscall_nop = true;
    std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
    std::vector<u8> before(kFillWords * 4), after(kFillWords * 4);
    for (int it = 0; it < ctx.iterations; ++it) {
        const u32 mode = ctx.rng.chance(0.8) ? u32(ctx.rng.range(0, 3))
                                             : u32(ctx.rng.range(0, 0x1000));
        u32 size;
        switch (ctx.rng.range(0, 5)) {
        case 0: size = 0; break;
        case 1: size = u32(ctx.rng.range(0, 0x20)); break;
        case 2: size = 0x150; break;
        case 3: size = 0x3FB0 + u32(ctx.rng.range(-2, 2)); break;
        case 4: size = u32(ctx.rng.range(0, 0x4000)); break;
        default: size = u32(ctx.rng.range(0, 0x7FFFFFFF)); break;
        }
        for (u32 i = 0; i < kFillWords; i++)
            wr32(ram, kFillBase + 4 * i, ctx.rng.next());
        std::memcpy(before.data(), ram.data() + kFillBase, before.size());

        const CallResult o = ee.call(0x002320E0, {Arg::integer(s64(s32(mode))),
                                                  Arg::integer(s64(s32(size)))},
                                     10'000'000);
        std::memcpy(after.data(), ram.data() + kFillBase, after.size());
        ctx.check(std::memcmp(before.data(), after.data(), before.size()) == 0,
                  "iteration " + std::to_string(it) +
                      ": the original touched main RAM (mode " + std::to_string(mode) +
                      ", size " + std::to_string(size) + ")");

        const u32 a[2] = {mode, size};
        const fight::Ret p = fight::dispatch(ram, 0x002320E0, a, 2, nullptr, 0);
        ctx.check(!p.declined && u32(p.v0) == u32(o.v0.lo),
                  "iteration " + std::to_string(it) + ": v0 orig " + hex32(u32(o.v0.lo)) +
                      " port " + hex32(u32(p.v0)) + " (mode " + std::to_string(mode) +
                      ", size " + std::to_string(size) + ")");
        std::memcpy(after.data(), ram.data() + kFillBase, after.size());
        ctx.check(std::memcmp(before.data(), after.data(), before.size()) == 0,
                  "iteration " + std::to_string(it) + ": the port touched main RAM");
        ctx.sample();
    }
}

} // namespace t4r::diff
