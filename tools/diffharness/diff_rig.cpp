// Differential test for the rig fill 0x1FFD78 (t4r::fight::rig_fill, core/fight/rig.cpp) and 0x253F50.
// It starts from the user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped
// without it), where the rigs and their CHRTK4 containers are resident, scrambles what the routine
// writes (node parents and translations, the rest tables, the sample-node links, the root matrix) and
// sometimes the bone table's parents and values, then runs both. Facts: docs/specs/fighter_setup.md §2.

#include "harness.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

#include "base/ee_float.h"
#include "fight/rig.h"

namespace t4r::diff {

DIFF_TEST(fight_rig_fill, "fn_001FFD78 vs t4r::fight::rig_fill (save-state rigs)") {
    const char* path = std::getenv("T4R_FIGHT_STATE");
    std::vector<u8> state(Ee::kRamSize);
    std::ifstream in(path ? path : "", std::ios::binary);
    if (!path || !in.read(reinterpret_cast<char*>(state.data()), std::streamsize(state.size()))) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a fight EE RAM image");
        return;
    }
    ctx.iterations = std::max(ctx.iterations, 60);
    std::vector<u8> ours(Ee::kRamSize);
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        const u32 f = rd32(ram, 0x2A9420 + 4 * r.range(0, 1));
        const u32 rig = rd32(ram, f + 0xF08), c = rd32(ram, rig + 0x200);
        const u32 n = rd32(ram, rig + 0x178), nodes = rd32(ram, rig + 0x18C);
        const u32 table = rd32(ram, rig + 0x204);
        auto junk = [&](u32 a, u32 len) {
            for (u32 o = 0; o < len; o += 4)
                if (r.chance(0.5))
                    wr32(ram, a + o, u32(r.range(0, 0x7FFFFFFF)));
        };
        for (u32 k = 0; k < n; k++)
            junk(nodes + 0x90 * k + 0x30, 0x10), junk(nodes + 0x90 * k + 0x80, 4);
        junk(rd32(ram, rig + 0x1A0), 12 * n);
        junk(rd32(ram, rig + 0x1A4), 12 * n);
        for (u32 k = 0; k < 22; k++)
            junk(0x1D40EA0 + 0x90 * k + 0x80, 4), junk(0x1D41B00 + 0x90 * k + 0x80, 4);
        junk(rd32(ram, rig + 0x188), 0x40);
        if (r.chance(0.3)) // other bone tables: shuffled parents (in range or -1) and values
            for (u32 k = 1; k < n; k++) {
                if (r.chance(0.2))
                    wr32(ram, table + 32 * k, u32(r.chance(0.2) ? -1 : s32(r.range(0, int(k) - 1))));
                if (r.chance(0.2))
                    wr32(ram, table + 32 * k + 4 + 4 * u32(r.range(0, 5)), ee::from_host(r.uniform(-500, 500)));
            }
        if (r.chance(0.2))
            wr32(ram, rig + 0x178, u32(r.range(1, int(n))));
        std::memcpy(ours.data(), ram.data(), Ee::kRamSize);
        const u32 mine = fight::rig_fill(std::span<u8>(ours), rig, c);
        u32 theirs = 0;
        std::string what;
        try {
            theirs = ee.call(0x1FFD78, {Arg::ptr(rig), Arg::ptr(c)}).f0;
        } catch (const std::exception& ex) {
            what = std::string(" trap: ") + ex.what();
        }
        std::string first;
        u32 nd = 0;
        for (u32 a = 0; a < 0x1FF0000; a += 4)
            if (rd32(ram, a) != rd32(std::span<u8>(ours), a) && !nd++)
                first = " first @" + hex32(a) + " orig " + hex32(rd32(ram, a)) + " ours " +
                        hex32(rd32(std::span<u8>(ours), a));
        ctx.check(what.empty() && nd == 0 && mine == theirs,
                  "iteration " + std::to_string(it) + first + " (" + std::to_string(nd) + " words)" +
                      (mine == theirs ? "" : " return differs") + what);
    }
}

namespace {
std::vector<u32> s_log;
u32 s_heap_next = 0;
u32 rig_hook(std::span<u8>, u32 addr, const u32* args, u32 n) {
    s_log.push_back(addr);
    for (u32 i = 0; i < n; i++)
        s_log.push_back(args[i]);
    if (addr != 0x213E70)
        return 0;
    const u32 a = (s_heap_next + args[3] - 1) & ~(args[3] - 1);
    s_heap_next = a + args[1];
    return a;
}
} // namespace

DIFF_TEST(fight_rig_attach, "fn_001FFEC8/1FFBC8 vs t4r::fight::rig_attach/rig_alloc (save-state rigs)") {
    const char* path = std::getenv("T4R_FIGHT_STATE");
    std::vector<u8> state(Ee::kRamSize);
    std::ifstream in(path ? path : "", std::ios::binary);
    if (!path || !in.read(reinterpret_cast<char*>(state.data()), std::streamsize(state.size()))) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a fight EE RAM image");
        return;
    }
    ctx.iterations = std::max(ctx.iterations, 60);
    std::vector<u8> ours(Ee::kRamSize);
    constexpr u32 kHeap = 0x1E80000; // past the program's bss: the hooked heap hands out blocks here
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        const u32 f = rd32(ram, 0x2A9420 + 4 * r.range(0, 1));
        const u32 rig = rd32(ram, f + 0xF08), c = rd32(ram, rig + 0x200);
        wr32(ram, rig + 0x1EC, r.chance(0.7) ? 0 : 1);
        for (u32 o : {0x64u, 0x68u})
            if (r.chance(0.3))
                wr32(ram, c + o, u32(r.range(0, 200)));
        for (u32 k = 0; k < 20; k++)
            if (r.chance(0.2))
                wr32(ram, c + 0x88 + 4 * k, r.chance(0.3) ? 0 : u32(r.range(0, 0x40000)));
        std::memcpy(ours.data(), ram.data(), Ee::kRamSize);
        s_log.clear();
        s_heap_next = kHeap;
        const u32 mine = fight::rig_attach(std::span<u8>(ours), rig, c, fight::RigHooks{rig_hook});
        const std::vector<u32> log_ours = s_log;
        s_log.clear();
        s_heap_next = kHeap;
        for (u32 a : {0x213E70u, 0x2006D8u})
            ee.hle(a, [a](Ee& e) {
                const u32 args[4] = {e.g32(4), e.g32(5), e.g32(6), e.g32(7)};
                e.set32(2, rig_hook({}, a, args, a == 0x213E70 ? 4 : 3));
            });
        u32 theirs = 1;
        std::string what;
        try {
            theirs = u32(ee.call(0x1FFEC8, {Arg::ptr(rig), Arg::ptr(c)}).v0.lo);
        } catch (const std::exception& ex) {
            what = std::string(" trap: ") + ex.what();
        }
        std::string first;
        u32 nd = 0;
        for (u32 a = 0; a < 0x1FF0000; a += 4)
            if (rd32(ram, a) != rd32(std::span<u8>(ours), a) && !nd++)
                first = " first @" + hex32(a) + " orig " + hex32(rd32(ram, a)) + " ours " +
                        hex32(rd32(std::span<u8>(ours), a));
        ctx.check(what.empty() && nd == 0 && mine == theirs && log_ours == s_log,
                  "iteration " + std::to_string(it) + first + " (" + std::to_string(nd) + " words)" +
                      (mine == theirs ? "" : " return differs") + (log_ours == s_log ? "" : " calls differ") + what);
    }
}

DIFF_TEST(fight_rig_build, "fn_00200298 vs t4r::fight::rig_build (save-state kind-0x12 slots)") {
    const char* path = std::getenv("T4R_FIGHT_STATE");
    std::vector<u8> state(Ee::kRamSize);
    std::ifstream in(path ? path : "", std::ios::binary);
    if (!path || !in.read(reinterpret_cast<char*>(state.data()), std::streamsize(state.size()))) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a fight EE RAM image");
        return;
    }
    ctx.iterations = std::max(ctx.iterations, 40);
    std::vector<u8> ours(Ee::kRamSize);
    constexpr u32 kHeap = 0x1E80000;
    u32 built = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        const u32 side = u32(r.range(0, 1));
        const u32 rig = rd32(ram, rd32(ram, 0x2A9420 + 4 * side) + 0xF08);
        u32 data = 0;
        for (u32 k = 0; k < 120 && !data; k++) { // the side's kind-0x12 slot (fighter_setup.md §1)
            const u32 sl = 0x2C1148 + 0x54 * k;
            if (rd16(ram, sl + 2) == 0x12 && rd16(ram, sl + 6) == side)
                data = rd32(ram, sl + 0x34);
        }
        if (!data) {
            ctx.note("no kind-0x12 slot for side " + std::to_string(side));
            continue;
        }
        // Variants: a level block missing, a bad magic or version, levels already set.
        if (r.chance(0.2))
            wr32(ram, data + 8 * u32(r.range(3, 5)) + 8, 0);
        if (const u32 c = fight::record_block(ram, 0, 3, data); c && r.chance(0.15))
            ram[c + u32(r.chance(0.5) ? 2 : 12)] ^= 1;
        wr32(ram, rig + 0x1EC, u32(r.range(0, 2)));
        std::memcpy(ours.data(), ram.data(), Ee::kRamSize);
        s_log.clear();
        s_heap_next = kHeap;
        fight::rig_build(std::span<u8>(ours), rig, data, fight::RigHooks{rig_hook});
        const std::vector<u32> log_ours = s_log;
        built += !log_ours.empty();
        s_log.clear();
        s_heap_next = kHeap;
        for (u32 a : {0x213E70u, 0x2006D8u})
            ee.hle(a, [a](Ee& e) {
                const u32 args[4] = {e.g32(4), e.g32(5), e.g32(6), e.g32(7)};
                e.set32(2, rig_hook({}, a, args, a == 0x213E70 ? 4 : 3));
            });
        std::string what;
        try {
            ee.call(0x200298, {Arg::ptr(rig), Arg::ptr(data)});
        } catch (const std::exception& ex) {
            what = std::string(" trap: ") + ex.what();
        }
        std::string first;
        u32 nd = 0;
        for (u32 a = 0; a < 0x1FF0000; a += 4)
            if (rd32(ram, a) != rd32(std::span<u8>(ours), a) && !nd++)
                first = " first @" + hex32(a) + " orig " + hex32(rd32(ram, a)) + " ours " +
                        hex32(rd32(std::span<u8>(ours), a));
        ctx.check(what.empty() && nd == 0 && log_ours == s_log,
                  "iteration " + std::to_string(it) + first + " (" + std::to_string(nd) + " words)" +
                      (log_ours == s_log ? "" : " calls differ") + what);
    }
    ctx.note(std::to_string(built) + " iterations built a rig");
}

// The small model-kind handlers (fighter_setup.md §2.2), each against its original on scrambled
// save-state rigs.
DIFF_TEST(fight_rig_kinds, "fn_002000F8/2001F0/243C18/1FF438/243CA8/243B80/1A0378 vs t4r::fight::rig_*") {
    const char* path = std::getenv("T4R_FIGHT_STATE");
    std::vector<u8> state(Ee::kRamSize);
    std::ifstream in(path ? path : "", std::ios::binary);
    if (!path || !in.read(reinterpret_cast<char*>(state.data()), std::streamsize(state.size()))) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a fight EE RAM image");
        return;
    }
    ctx.iterations = std::max(ctx.iterations, 70);
    std::vector<u8> ours(Ee::kRamSize);
    constexpr u32 kHeap = 0x1E80000;
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        const u32 side = u32(r.range(0, 1));
        const u32 f = rd32(ram, 0x2A9420 + 4 * side), rig = rd32(ram, f + 0xF08);
        u32 slot = 0, data = 0;
        for (u32 k = 0; k < 120 && !slot; k++) {
            const u32 sl = 0x2C1148 + 0x54 * k;
            if (rd16(ram, sl + 2) == 0x13 && rd16(ram, sl + 6) == side)
                slot = sl, data = rd32(ram, sl + 0x34);
        }
        const int which = r.range(0, 6);
        // Scrambles per routine.
        if (which == 2) {
            wr32(ram, rig + 0x17C, u32(r.range(0, 50)));
            const u32 t = rd32(ram, rig + 0x204) + 0xDE0;
            for (u32 k = 0; k < 50; k++)
                if (r.chance(0.1))
                    wr32(ram, t + 32 * k + 0x1C, u32(r.range(990, 1010)));
        }
        if (which == 3 && r.chance(0.6)) { // block 9 not yet relocated
            const u32 b = fight::record_block(ram, 0, 9, data);
            if (b) {
                ram[b + 0x10] = 0;
                for (u32 o : {0x30u, 0x34u, 0x38u, 0x3Cu})
                    if (r.chance(0.3))
                        wr32(ram, b + o, r.chance(0.4) ? 0 : u32(r.range(0, 0x4000)));
            }
        }
        if (which == 4 || which == 5)
            wr32(ram, rig + 0x180, r.chance(0.3) ? 0 : u32(r.range(1, 12)));
        std::memcpy(ours.data(), ram.data(), Ee::kRamSize);
        std::span<u8> o(ours);
        s_log.clear();
        s_heap_next = kHeap;
        const fight::RigHooks H{rig_hook};
        const u32 slot_rig = 0x1E70000; // the rig pointer cell for rig_create
        u32 mine = 0, addr = 0;
        std::vector<Arg> args;
        switch (which) {
        case 0: fight::rig_create(o, slot_rig, slot, 13 * side, f + 0xDD0, H); addr = 0x2000F8;
            args = {Arg::ptr(slot_rig), Arg::ptr(slot), Arg::integer(13 * side), Arg::ptr(f + 0xDD0)}; break;
        case 1: fight::rig_textures(o, rig, data, H); addr = 0x2001F0; args = {Arg::ptr(rig), Arg::ptr(data)}; break;
        case 2: fight::rig_extras_split(o, rig); addr = 0x243C18; args = {Arg::ptr(rig)}; break;
        case 3: fight::rig_block9(o, rig, data); addr = 0x1FF438; args = {Arg::ptr(rig), Arg::ptr(data)}; break;
        case 4: fight::rig_extras_alloc(o, rig, slot, H); addr = 0x243CA8;
            args = {Arg::ptr(rig), Arg::integer(0), Arg::ptr(slot)}; break;
        case 5: fight::rig_extras_bind(o, rig); addr = 0x243B80; args = {Arg::ptr(rig)}; break;
        default: {
            const s16 id = s16(r.range(-40, 40));
            mine = u32(fight::char_clamp(id)); addr = 0x1A0378; args = {Arg::integer(id)}; break;
        }
        }
        const std::vector<u32> log_ours = s_log;
        s_log.clear();
        s_heap_next = kHeap;
        for (u32 a : {0x213E70u, 0x2006D8u, 0x214320u, 0x20C570u, 0x280620u})
            ee.hle(a, [a](Ee& e) {
                const u32 n = a == 0x213E70 ? 4 : a == 0x214320 || a == 0x280620 ? 1 : 3;
                const u32 av[4] = {e.g32(4), e.g32(5), e.g32(6), e.g32(7)};
                e.set32(2, rig_hook({}, a, av, n));
            });
        u32 theirs = 0;
        std::string what;
        try {
            theirs = u32(ee.call(addr, args).v0.lo);
        } catch (const std::exception& ex) {
            what = std::string(" trap: ") + ex.what();
        }
        std::string first;
        u32 nd = 0;
        for (u32 a = 0; a < 0x1FF0000; a += 4)
            if (rd32(ram, a) != rd32(o, a) && !nd++)
                first = " first @" + hex32(a) + " orig " + hex32(rd32(ram, a)) + " ours " + hex32(rd32(o, a));
        const bool ret_ok = addr != 0x1A0378 || s32(theirs) == s32(mine);
        ctx.check(what.empty() && nd == 0 && log_ours == s_log && ret_ok,
                  "iteration " + std::to_string(it) + " fn " + hex32(addr) + first + " (" + std::to_string(nd) +
                      " words)" + (log_ours == s_log ? "" : " calls differ") + (ret_ok ? "" : " return differs") + what);
    }
}

DIFF_TEST(rig_extra_bind_one, "fn_00243B48 vs t4r::fight::rig_extra_bind_one") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 rig = 0x340000, rec = 0x340100, arr = 0x341000, ids = 0x342000;
        const s32 n = s32(ctx.rng.range(-2, 8));
        ee.w32(rig + 0x180, u32(n));
        ee.w32(rig + 0x1C8, arr);
        for (u32 i = 0; i < 8; i++) {
            ee.w32(arr + 0x60 * i + 0x50, ids + 0x10 * i);
            ee.w16(ids + 0x10 * i, u16(s16(ctx.rng.range(-3, 6))));
            ee.w32(arr + 0x60 * i + 0x4C, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        ee.w32(rec, u32(s32(ctx.rng.range(-1, 7))));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x00243B48, {Arg::ptr(rig), Arg::ptr(rec)});
        fight::rig_extra_bind_one(ram, rig, rec);
        ctx.sample();
        for (u32 i = 0; i < 8; i++) {
            const u32 addr = arr + 0x60 * i + 0x4C;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "bound"; });
        }
    }
}

DIFF_TEST(rig_extra_param_init, "fn_00243D00 vs t4r::fight::rig_extra_param_init") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        for (u32 k = 0; k < 0x18; k += 4) ee.w32(p + k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 tag = u32(ctx.rng.range(-32768, 32767));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x00243D00, {Arg::ptr(p), Arg::integer(s64(s32(tag)))});
        fight::rig_extra_param_init(ram, p, u16(tag));
        ctx.sample();
        for (u32 k = 0; k < 0x18; k += 4)  // +0x14.. catches writes past the entry
            ctx.expect_eq(ee.r32(p + k), rd32(ByteSpan(ram), p + k), [&] { return "word"; });
    }
}

DIFF_TEST(rig_1b348d0_addr, "fn_001FEF68 vs t4r::fight::rig_1b348d0_addr") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 e = 0x330000, v = ctx.rng.chance(0.25) ? 0u : 0x331000;
        const s32 s = ctx.rng.chance(0.8) ? ctx.rng.range(0, 5) : ctx.rng.range(-3, 8);
        ee.w32(0x1CC9420 + 8, ctx.rng.chance(0.2) ? u32(ctx.rng.range(1, 0xFFFF)) : 0u);
        for (s32 i = 0; i < 4; ++i)
            ee.w32(0x1B348D0 + 4 * u32(i), ctx.rng.chance(0.2) ? 0u : e + 0x100 * u32(i));
        ee.w32(e + 0x80, v);
        ee.w32(v + 0x74, u32(ctx.rng.range(0, 0xFFFF)));  // v == 0 makes this u32@0x74
        ee.w32(0x74, u32(ctx.rng.range(0, 0xFFFF)));
        std::vector<u8> ram(0x1CCB000);  // covers the gate table, the block and the chain
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 orig = u32(ee.call(0x001FEF68, {Arg::integer(s)}).v0.lo);
        const u32 ours = fight::rig_1b348d0_addr(ByteSpan(ram), u32(s));
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "addr"; });
    }
}

DIFF_TEST(rig_extra_param_find_or_add,
          "fn_00243D48 vs t4r::fight::rig_extra_param_find_or_add") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 list = 0x340000;  // outside .text
        const s32 count = ctx.rng.range(-1, 4);  // the blez path (count ≤ 0) included
        ee.w32(list, u32(count));
        for (s32 k = 0; k < std::max(count, 0); k++) {  // existing entries with random tags
            const u32 e = list + 4 + 0x14 * u32(k);
            ee.w16(e + 0, u16(ctx.rng.range(0, 6)));
            for (u32 o = 2; o < 0x14; o += 2) ee.w16(e + o, u16(ctx.rng.range(0, 0xFFFF)));
        }
        const u32 tag = u32(ctx.rng.range(0, 8));  // sometimes matches, sometimes not
        std::vector<u8> ram(0x359000);  // snapshot before: the original may add an entry
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 orig =
            u32(ee.call(0x00243D48, {Arg::ptr(list), Arg::integer(s64(s32(tag)))}).v0.lo);
        const u32 ours = fight::rig_extra_param_find_or_add(ram, list, tag);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "entry"; });
        for (u32 a = list; a < list + 4 + 0x14 * 8; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word @" + hex32(a); });
    }
}

DIFF_TEST(obj_60_record_addr, "fn_00245428 vs t4r::fight::obj_60_record_addr") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 d = 0x340000, idx = 0x340040;  // outside .text
        const s32 n = s32(ctx.rng.range(0, 6));
        ee.w32(d + 0x0C, u32(n));
        ee.w32(d + 0x18, 0x341000u);
        ee.w32(d + 0x24, 0x344000u);
        const s32 i = s32(ctx.rng.range(-2, 9));
        ee.w32(idx, u32(i));
        std::vector<u8> ram(0x359000);  // snapshot before: the original overwrites the index
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x00245428, {Arg::ptr(d), Arg::ptr(idx)});
        fight::obj_60_record_addr(ram, d, idx);
        ctx.sample();
        ctx.expect_eq(ee.r32(idx), rd32(ByteSpan(ram), idx), [&] { return "address"; });
    }
}

DIFF_TEST(obj_60_record_addr_2, "fn_00245470 vs t4r::fight::obj_60_record_addr") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 d = 0x340000, idx = 0x340040;  // outside .text
        const s32 n = s32(ctx.rng.range(0, 6));
        ee.w32(d + 0x0C, u32(n));
        ee.w32(d + 0x18, 0x341000u);
        ee.w32(d + 0x24, 0x344000u);
        ee.w32(idx, u32(ctx.rng.range(-2, 9)));
        std::vector<u8> ram(0x359000);  // snapshot before: the original overwrites the index
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x00245470, {Arg::ptr(d), Arg::ptr(idx)});
        fight::obj_60_record_addr(ram, d, idx);
        ctx.sample();
        ctx.expect_eq(ee.r32(idx), rd32(ByteSpan(ram), idx), [&] { return "address"; });
    }
}

DIFF_TEST(rig_compose_extras_tail, "fn_00258D50 vs t4r::fight::rig_compose_extras_tail") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x330000, sk = 0x331000, base = 0x340000;  // outside .text
        const u32 count = u32(ctx.rng.range(0, 6));
        ee.w32(f + 0xF08, sk);
        ee.w32(sk + 0x184, count);
        ee.w32(sk + 0x19C, base);
        for (u32 i = 0; i < 6; i++) {
            const u32 b = base + 0x90 * i;
            for (u32 k = 0; k < 0x90; k += 4)
                ee.w32(b + k, ctx.rng.chance(0.1) ? u32(ctx.rng.range(0, 0xFFFFFFFF))
                                                  : u32(ctx.rng.range(0x3F000000, 0x42C00000)));
            ee.w32(b + 0x80, base + 0x90 * u32(ctx.rng.range(0, 6)));
        }
        std::vector<u8> ram(0x359000);  // snapshot before: the original writes the world matrices
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x00258D50, {Arg::ptr(f)});
        fight::rig_compose_extras_tail(ram, f);
        ctx.sample();
        for (u32 k = 0; k < 6 * 0x90; k += 4)
            ctx.expect_eq(ee.r32(base + k), rd32(ByteSpan(ram), base + k),
                          [&] { return "word @" + hex32(base + k); });
    }
}

DIFF_TEST(rig_compose_world_22, "fn_00182A28 vs t4r::fight::rig_compose_world_22") {
    ctx.iterations = std::min(ctx.iterations, 300);  // 22 matrix products per iteration
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 rig = 0x340000;  // outside .text, 16-aligned
        for (u32 i = 0; i < 22; i++) {
            const u32 b = rig + 0x90 * i;
            for (u32 k = 0; k < 0x90; k += 4)
                ee.w32(b + k, ctx.rng.chance(0.1) ? u32(ctx.rng.range(0, 0xFFFFFFFF))
                                                  : u32(ctx.rng.range(0x3F000000, 0x42C00000)));
            ee.w32(b + 0x80, rig + 0x90 * u32(ctx.rng.range(0, 22)));  // any parent, any order
        }
        std::vector<u8> ram(0x359000);  // snapshot before: the original writes the world matrices
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x00182A28, {Arg::integer(0x330000), Arg::ptr(rig)});
        fight::rig_compose_world_22(ram, rig);
        ctx.sample();
        for (u32 k = 0; k < 22 * 0x90; k += 4)
            ctx.expect_eq(ee.r32(rig + k), rd32(ByteSpan(ram), rig + k),
                          [&] { return "word @" + hex32(rig + k); });
    }
}

DIFF_TEST(rig_block9_update, "fn_00243728 vs t4r::fight::rig_block9_update") {
    ctx.iterations = std::min(ctx.iterations, 300); // four matrix products per record
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 rig = 0x360000, b9 = 0x361000, arr = 0x362000, pool = 0x363000;
        auto flt = [&] {
            return r.chance(0.15) ? u32(r.range(0, 0xFFFFFFFF))
                                  : u32(r.range(0x3D000000, 0x43000000));
        };
        for (u32 a = rig; a < pool + 0x100; a += 4)
            ee.w32(a, flt());
        const s32 n = s32(r.range(-1, 4));
        ee.w32(rig + 0x1CC, b9);
        ee.w32(rig + 0x1D0, arr);
        ee.w32(b9 + 0x30, u32(n));
        for (s32 k = 0; k < 4; k++)
            ee.w32(arr + u32(k) * 0x130 + 0x120, pool + 0x40 * u32(r.range(0, 3)));
        std::vector<u8> ram(0x364000);
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x00243728, {Arg::ptr(rig)});
        std::vector<u8> orig(ram.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = ram;
        fight::rig_block9_update(port, rig);
        ctx.sample();
        for (u32 q = rig; q < ram.size(); q++) {
            if (orig[q] != port[q]) {
                ctx.expect_eq(u64(orig[q]), u64(port[q]), [&] { return "byte @" + hex32(q); });
                break;
            }
        }
    }
}

} // namespace t4r::diff
