// Differential tests for the sound request path (docs/specs/sound.md §6.3): sound_request_queue
// (0x224140), sound_request (0x224758) and sound_play (0x2248A0), core/fight/frame.cpp. Synthetic
// driver state, no game data: the five bank records at 0x1CCA86C, the bank descriptors at 0x31B190
// (overwritten in the interpreter's copy of .data), their sample entries below .text, the 36 channel
// records, the stride-16 address table at 0x1CCA6B8 + 0x1B4 and the command list. Each test compares
// v0 and every word of the regions the routines read or write.

#include "harness.h"

#include <utility>
#include <vector>

#include "fight/frame.h"
#include "ps2float.h"

namespace t4r::diff {

namespace {

constexpr u32 kB = 0x1CCA6B8;        // the driver block (channel records, address table, counters)
constexpr u32 kSamples = 0x100000;   // the sample entries, 8 bytes each (below .text)
constexpr u32 kCommands = 0x120000;  // the command list the driver block points at
constexpr u32 kSnap = 0x1CCB000;

using Region = std::pair<u32, u32>;
const std::vector<Region> kRegions = {
    {kSamples, kSamples + 0x4000},
    {kCommands, kCommands + 0x200},
    {0x2CC780, 0x2CC7C0},  // the gain tables
    {0x2DFB80, 0x2DFE00},  // the 0x269998 list and its control word
    {0x31B190, 0x31B190 + 55 * 16},
    {0x356C00, 0x356C20},  // the collision-off flag
    {kB, kB + 0x900},
};

// A driver state where the id ranges of a few banks are small enough that random ids hit them.
void seed(Ee& ee, Rng& r) {
    for (u32 b = 0; b < 55; b++) {
        const u32 d = 0x31B190 + 16 * b;
        const u32 count = u32(r.range(1, 0x40));
        ee.w32(d, kSamples + 8 * 0x40 * (b % 8));
        ee.w16(d + 8, u16(r.range(0, 4)));
        ee.w16(d + 0xA, u16(r.chance(0.5) ? r.range(0, 0x40) : r.range(0, 0x2B0)));
        ee.w16(d + 0xC, u16(count));
    }
    for (u32 k = 0; k < 8 * 0x40; k++) {
        const u32 s = kSamples + 8 * k;
        ee.w32(s, r.u32_() & 0xFFFF0);
        ee.w16(s + 4, u16(r.u32_()));
        ee.w8(s + 6, u8(r.chance(0.2) ? 0 : r.range(0, 0xFF)));
        static const u8 kClass[] = {1, 2, 3, 6, 7, 8, 9, 10, 0x14, 0x30};
        ee.w8(s + 7, kClass[r.range(0, 9)]);
    }
    for (u32 k = 0; k < 36; k++) {
        const u32 e = kB + 12 * k;
        ee.w16(e, u16(r.range(0, 12)));
        ee.w16(e + 0xA, u16(r.range(0, 3)));
    }
    for (u32 k = 0; k < 104; k++) {  // the {bank, address} pairs at +0x1B4 / +0x1B8
        ee.w32(kB + 0x1B4 + 16 * k, u32(r.chance(0.3) ? r.range(0, 54) : r.range(55, 200)));
        ee.w32(kB + 0x1B8 + 16 * k, r.u32_() & 0x1FFFF0);
    }
    // The five bank records at 0x1CCA86C are entries 0..4 of that table (sound.md §6.3).
    for (u32 i = 0; i < 5; i++) {
        const u32 e = 0x1CCA86C + 16 * i;
        ee.w32(e, u32(r.chance(0.2) ? -1 : s32(r.range(0, 54))));
        ee.w32(e + 8, r.chance(0.2) ? 1u : 0u);
    }
    if (r.chance(0.5)) // the gain tables, read by kind (0 or 3): real values or random ones
        for (u32 k = 0; k < 4; k++) {
            ee.w32(0x2CC790 + 4 * k, u32(s32(r.range(-0x200, 0x200))));
            ee.w32(0x2CC7A0 + 4 * k, ps2f::from_host(float(r.range(-1500, 1500)) / 1000.0f));
        }
    ee.w32(kB + 0x21C, u32(r.range(0, 13)));
    ee.w32(kB + 0x228, kCommands + 0x18 * u32(r.range(0, 4)));
    ee.w32(kB + 0x234, 0);
    ee.w32(0x356C08, r.chance(0.5) ? 1u : u32(r.range(0, 3)));
    ee.w32(0x2DFBBC, r.chance(0.5) ? 0x2DFC18u : 0u);
}

u32 random_volume(Rng& r) {
    static const float kV[] = {1.0f, 0.5f, 0.0f, 0.75f, 1.25f, 0.3f};
    return ps2f::from_host(r.chance(0.6) ? kV[r.range(0, 5)] : float(r.range(-2000, 2000)) / 1000.0f);
}

u32 random_id(Rng& r) {
    return r.chance(0.8) ? u32(r.range(0, 0x2C0)) : (r.chance(0.5) ? r.u32_() & 0xFFFF : r.u32_());
}

std::vector<u8> snapshot(Ee& ee) {
    std::vector<u8> ram(kSnap);
    ee.read_bytes(0, ram.data(), ram.size());
    return ram;
}

void compare(DiffContext& ctx, Ee& ee, const std::vector<u8>& ours) {
    for (const auto& [lo, hi] : kRegions)
        for (u32 a = lo; a < hi; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ours), a), [&] { return "word @" + hex32(a); });
}

} // namespace

DIFF_TEST(sound_request_queue, "fn_00224140 vs t4r::fight::sound_request_queue") {
    ctx.iterations = std::min(ctx.iterations, 1500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        seed(ee, r);
        const u32 id = random_id(r), a1 = u32(r.range(0, 1)), mode = u32(r.range(0, 3));
        const u32 mute = r.chance(0.5) ? 0u : u32(r.range(1, 3));
        const u32 kind = r.chance(0.5) ? 0u : 3u, quiet = r.chance(0.7) ? 0u : 1u;
        const u32 f12 = random_volume(r), f13 = random_volume(r);
        std::vector<u8> ours = snapshot(ee);
        const CallResult o = ee.call(0x00224140,
                                     {Arg::integer(id), Arg::integer(a1), Arg::integer(mode),
                                      Arg::integer(mute), Arg::integer(kind), Arg::integer(quiet),
                                      Arg::fbits(f12), Arg::fbits(f13)});
        const u32 v = fight::sound_request_queue(ours, id, a1, mode, mute, f12, f13, kind, quiet);
        ctx.sample();
        ctx.expect_eq(u64(o.v0.lo & 0xFFFFFFFFu), u64(v), [&] { return "return"; });
        compare(ctx, ee, ours);
    }
}

DIFF_TEST(sound_request, "fn_00224758 vs t4r::fight::sound_request") {
    ctx.iterations = std::min(ctx.iterations, 1500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        seed(ee, r);
        const u32 id = random_id(r), a1 = u32(r.range(0, 1));
        const u32 flags = r.chance(0.5) ? 0x100u : (r.u32_() & 0x3FF);
        const u32 a3 = r.chance(0.7) ? 0u : u32(r.range(1, 2));
        const u32 f12 = random_volume(r), f13 = random_volume(r);
        std::vector<u8> ours = snapshot(ee);
        const CallResult o = ee.call(0x00224758, {Arg::integer(id), Arg::integer(a1), Arg::integer(flags),
                                                  Arg::integer(a3), Arg::fbits(f12), Arg::fbits(f13)});
        const u32 v = fight::sound_request(ours, id, a1, flags, a3, f12, f13);
        ctx.sample();
        ctx.expect_eq(u64(o.v0.lo & 0xFFFFFFFFu), u64(v), [&] { return "return"; });
        compare(ctx, ee, ours);
    }
}

DIFF_TEST(sound_play, "fn_002248A0 vs t4r::fight::sound_play") {
    ctx.iterations = std::min(ctx.iterations, 1000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        seed(ee, r);
        const u32 id = random_id(r), a1 = u32(r.range(0, 1));
        const u32 flags = r.chance(0.6) ? 0x100u : (r.u32_() & 0x3FF);
        std::vector<u8> ours = snapshot(ee);
        const CallResult o = ee.call(0x002248A0, {Arg::integer(id), Arg::integer(a1), Arg::integer(flags)});
        const u32 v = fight::sound_play(ours, id, a1, flags);
        ctx.sample();
        ctx.expect_eq(u64(o.v0.lo & 0xFFFFFFFFu), u64(v), [&] { return "return"; });
        compare(ctx, ee, ours);
    }
}

} // namespace t4r::diff
