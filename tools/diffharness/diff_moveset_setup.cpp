// Differential test for the moveset setup 0x19FA08 (t4r::fight::moveset_setup,
// core/fight/moveset_setup.cpp). It starts from the user's own fight save state (T4R_FIGHT_STATE; game
// data, never committed; skipped without it). The moveset there is already set up, so the test first
// runs the original's own decompressor 0x205FD0(side, h) to restore the raw record from the staging
// buffer that is still resident, then runs both from that RAM. Facts: docs/specs/fighter_setup.md §2.3.

#include "harness.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

#include "fight/moveset_setup.h"

namespace t4r::diff {

namespace {
std::vector<u32> s_mlog;
u32 s_tab = 0, s_demo = 0;
u32 ms_hook(std::span<u8>, u32 addr, const u32* args, u32 n) {
    s_mlog.push_back(addr);
    for (u32 i = 0; i < n; i++)
        s_mlog.push_back(args[i]);
    return addr == 0x1B2348 ? s_tab : s_demo;
}
} // namespace

DIFF_TEST(fight_moveset_setup, "fn_0019FA08 vs t4r::fight::moveset_setup (save-state movesets)") {
    const char* path = std::getenv("T4R_FIGHT_STATE");
    std::vector<u8> state(Ee::kRamSize);
    std::ifstream in(path ? path : "", std::ios::binary);
    if (!path || !in.read(reinterpret_cast<char*>(state.data()), std::streamsize(state.size()))) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a fight EE RAM image");
        return;
    }
    ctx.iterations = std::max(ctx.iterations, 16);
    std::vector<u8> ours(Ee::kRamSize);
    u32 raw_ok = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        const u32 side = u32(r.range(0, 1));
        const u32 f = rd32(ram, 0x2A9420 + 4 * side);
        const u32 id = rd16(ram, f + 0x3E);
        const u32 h = rd32(ram, 0x1B213C0 + 4 * (id + 0x24));
        const u32 data = rd32(ram, 0x1B213C0 + 4 * (id + 0x26));
        const u32 ext = 0x39B400;
        // The staging buffer 0x205FA0(side) may have been reused (P0's is cleared in stance_a).
        if (ram[0x71E300 + 0x21980 * side] != 0 && !r.chance(0.1)) { // else: already set up
            ee.call(0x205FD0, {Arg::integer(side), Arg::ptr(h), Arg::integer(0)}, 200'000'000);
            if (rd16(ram, h + 2) != 0) {
                ctx.check(false, "iteration " + std::to_string(it) + ": the record did not decompress raw");
                continue;
            }
            raw_ok++;
        }
        s_tab = 0x35B240 + 0x300 * u32(r.range(0, 3));
        s_demo = r.chance(0.5) ? 1 : 0;
        std::memcpy(ours.data(), ram.data(), Ee::kRamSize);
        std::span<u8> o(ours);
        s_mlog.clear();
        fight::moveset_setup(o, f, h, data, ext, fight::MovesetSetupHooks{ms_hook});
        const std::vector<u32> log_ours = s_mlog;
        s_mlog.clear();
        for (u32 a : {0x1B2348u, 0x25C028u})
            ee.hle(a, [a](Ee& e) {
                const u32 av[1] = {e.g32(4)};
                e.set32(2, ms_hook({}, a, av, a == 0x1B2348 ? 1 : 0));
            });
        std::string what;
        try {
            ee.call(0x19FA08, {Arg::ptr(f), Arg::integer(side), Arg::ptr(h), Arg::ptr(data), Arg::ptr(ext)},
                    100'000'000);
        } catch (const std::exception& ex) {
            what = std::string(" trap: ") + ex.what();
        }
        std::string first;
        u32 nd = 0;
        for (u32 a = 0; a < 0x1FF0000; a += 4)
            if (rd32(ram, a) != rd32(o, a) && !nd++)
                first = " first @" + hex32(a) + " orig " + hex32(rd32(ram, a)) + " ours " + hex32(rd32(o, a));
        ctx.check(what.empty() && nd == 0 && log_ours == s_mlog,
                  "iteration " + std::to_string(it) + " side " + std::to_string(side) + first + " (" +
                      std::to_string(nd) + " words)" + (log_ours == s_mlog ? "" : " calls differ") + what);
    }
    ctx.note(std::to_string(raw_ok) + " iterations set up a raw record");
}

DIFF_TEST(player_set_moveset, "fn_0020B160 vs t4r::fight::player_set_moveset") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x330000, ms = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        const u32 i = u32(ctx.rng.range(0, 1));
        ee.w32(0x2A9420 + 4 * i, f);
        ee.w32(0x2A9420 + 4 * (1 - i), 0x331000);
        for (const u32 off : {0x54u, 0x58u, 0xB8u})
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < 8; k++) ee.w32(ms + 0x17C + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 o = 0xEAC; o <= 0xEE8; o += 4) ee.w32(f + o, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);  // snapshot before: the original writes into f
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x0020B160, {Arg::integer(i), Arg::ptr(ms)});
        fight::player_set_moveset(ram, i, ms);
        ctx.sample();
        for (const u32 off : {0x54u, 0x58u, 0xB8u})
            ctx.expect_eq(ee.r32(f + off), rd32(ByteSpan(ram), f + off), [&] { return "moveset"; });
        for (u32 k = 0; k < 8; k++) {
            const u32 dst = (u32[]){0xEBC, 0xEC0, 0xEAC, 0xEB0, 0xED4, 0xED8, 0xEE4, 0xEE8}[k];
            ctx.expect_eq(ee.r32(f + dst), rd32(ByteSpan(ram), f + dst), [&] { return "bank"; });
        }
    }
}

DIFF_TEST(flow_set_moveset_25_slot_1f,
          "fn_0020B1C8 vs t4r::fight::flow_set_moveset_25_slot_1f") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x330000, ms = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));
        const u32 slot = 0x2C1148 + 0x54 * 0x1F;
        ee.w32(0x1B33A90, ctx.rng.chance(0.5) ? u32(ctx.rng.range(1, 0xFFFFFFFF)) : 0u);
        ee.w32(0x2A9424, f);
        ee.w32(0x1B213C0 + 4 * 0x25, ms);
        for (u32 k = 0; k < 8; k++) ee.w32(ms + 0x17C + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (const u32 off : {0x54u, 0x58u, 0xB8u}) ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 o = 0xEAC; o <= 0xEE8; o += 4) ee.w32(f + o, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w16(f + 0x40, u16(ctx.rng.range(-2000, 2000)));
        for (const u32 off : {0x10u, 0x1Cu, 0x20u, 0x30u})
            ee.w32(slot + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x1B34000);  // snapshot before: the original writes f and the slot
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = ee.call(0x0020B1C8, {}).v0.lo;
        const u32 ours = fight::flow_set_moveset_25_slot_1f(ram);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "flag"; });
        const std::pair<u32, u32> regions[] = {
            {0x330000, 0x1000}, {0x340000, 0x1000}, {slot, 0x54}, {0x2A9420, 8}};
        for (auto [at, len] : regions)
            for (u32 q = at; q < at + len; q += 4)
                ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q), [&] { return "word @" + hex32(q); });
    }
}

} // namespace t4r::diff
