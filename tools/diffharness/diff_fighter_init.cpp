// Differential test for the fighter-object init 0x1BA088 and the start placement 0x259E00
// (t4r::fight::fighter_objects / fighter_place, core/fight/fighter_init.cpp). It starts from the user's
// own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped without it), whose kind-9
// record (the side-less movesets) is resident and already set up. The test gives the stage descriptor
// a random start table and the extra-fighter count 0x3560E0 a random value, so the placement loop runs.
// Facts: docs/specs/fighter_setup.md §2.4.

#include "harness.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

#include "base/ee_float.h"
#include "fight/fighter_init.h"

namespace t4r::diff {

namespace {
std::vector<u32> s_flog;
u32 s_fdemo = 0, s_floor = 0;
u32 fi_hook(std::span<u8>, u32 addr, const u32* args, u32 n) {
    s_flog.push_back(addr);
    for (u32 i = 0; i < n; i++)
        s_flog.push_back(args[i]);
    switch (addr) {
    case 0x25C028: return s_fdemo;
    case 0x189D18: return s_floor;
    case 0x1B2348: return 0x35B240;
    default: return 0;
    }
}
} // namespace

DIFF_TEST(fight_fighter_init, "fn_001BA088/00259E00 vs t4r::fight::fighter_objects/fighter_place") {
    const char* path = std::getenv("T4R_FIGHT_STATE");
    std::vector<u8> state(Ee::kRamSize);
    std::ifstream in(path ? path : "", std::ios::binary);
    if (!path || !in.read(reinterpret_cast<char*>(state.data()), std::streamsize(state.size()))) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a fight EE RAM image");
        return;
    }
    ctx.iterations = std::max(ctx.iterations, 40);
    std::vector<u8> ours(Ee::kRamSize);
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        u32 data = 0;
        for (u32 k = 0; k < 120 && !data; k++) {
            const u32 sl = 0x2C1148 + 0x54 * k;
            if (rd16(ram, sl + 2) == 9)
                data = rd32(ram, sl + 0x34);
        }
        if (!data) {
            ctx.note("no kind-9 slot");
            return;
        }
        const u32 data2 = rd32(ram, 0x1B213C0 + 4 * 10);
        const u32 ext = 0x39B400;
        // A start table for the extra fighters (P0 and P1 stand in for them).
        const u32 D = rd32(ram, 0x1B33B10), table = 0x1E70000;
        wr32(ram, D + 0x4C, table);
        for (u32 e = 0; e < 2; e++) {
            const u32 t = table + 0x70 * e;
            for (u32 k = 0; k < 3; k++) {
                wr32(ram, t + 0x30 + 4 * k, ee::from_host(float(r.uniform(-3000, 3000))));
                wr32(ram, t + 0x40 + 4 * k, ee::from_host(float(r.uniform(-9.5, 9.5))));
            }
            wr32(ram, t + 0x64, r.chance(0.2) ? 0 : u32(r.range(1, 40)));
        }
        wr32(ram, 0x3560E0, u32(r.range(0, 2)));
        wr32(ram, 0x357D5C, u32(r.range(0, 7)));
        s_fdemo = r.chance(0.5);
        s_floor = ee::from_host(float(r.uniform(-50, 50)));
        const u32 side = u32(r.range(0, 1));
        const u32 f = r.chance(0.15) ? 0 : rd32(ram, 0x2A9420);
        if (s_fdemo && side)
            wr32(ram, rd32(ram, 0x2A9420) + 0x4C, 6); // the floor path of the placement
        const u32 scratch = Ee::kStackTop - 0x1320 + 0x320; // the original's stack fighter
        std::memcpy(ours.data(), ram.data(), Ee::kRamSize);
        std::span<u8> o(ours);
        s_flog.clear();
        fight::fighter_objects(o, f, data, data2, ext, scratch, fight::FighterInitHooks{fi_hook});
        const std::vector<u32> log_ours = s_flog;
        s_flog.clear();
        for (u32 a : {0x1B2348u, 0x25C028u, 0x189D18u, 0x199D88u})
            ee.hle(a, [a](Ee& e) {
                const u32 av[1] = {e.g32(4)};
                const u32 v = fi_hook({}, a, av, a == 0x25C028 ? 0 : 1);
                if (a == 0x189D18)
                    e.fpr[0] = v;
                else
                    e.set32(2, v);
            });
        std::string what;
        try {
            ee.call(0x1BA088, {Arg::ptr(f), Arg::ptr(data), Arg::ptr(data2), Arg::ptr(ext)}, 100'000'000);
        } catch (const std::exception& ex) {
            what = std::string(" trap: ") + ex.what();
        }
        std::string first;
        u32 nd = 0;
        for (u32 a = 0; a < 0x1FF0000; a += 4)
            if (rd32(ram, a) != rd32(o, a) && !nd++)
                first = " first @" + hex32(a) + " orig " + hex32(rd32(ram, a)) + " ours " + hex32(rd32(o, a));
        ctx.check(what.empty() && nd == 0 && log_ours == s_flog,
                  "iteration " + std::to_string(it) + first + " (" + std::to_string(nd) + " words)" +
                      (log_ours == s_flog ? "" : " calls differ") + what);
    }
}

} // namespace t4r::diff
