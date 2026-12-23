// Differential test for the per-frame movement 0x1AF168 (t4r::fight::fighter_movement,
// core/fight/movement.cpp). It starts from the user's own mid-fight save state (T4R_FIGHT_STATE; game
// data, never committed; skipped without it) and randomizes the fields the routine reads: the
// fighter's movement fields, its move record, the opponent's, the frame-rate global and the demo
// mode. The calls into other subsystems are stubbed and logged on both sides. Facts only
// (docs/specs/juggle_walls.md §6).

#include "harness.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

#include "base/ee_float.h"
#include "fight/fighters.h"
#include "fight/movement.h"

namespace t4r::diff {

namespace {

constexpr u32 kTable = 0x30000; // the drift table the test points +0x2B8 at

std::vector<u32> s_log_ours;
u32 s_ret = 0; // what the stubbed 0x1B2DE8 returns

u32 log_ours(std::span<u8>, u32 addr, const u32* args, u32 n, const u32* fargs, u32 nf) {
    s_log_ours.push_back(addr);
    for (u32 i = 0; i < n; i++)
        s_log_ours.push_back(args[i]);
    for (u32 i = 0; i < nf; i++)
        s_log_ours.push_back(fargs[i]);
    return addr == 0x1B2DE8 ? s_ret : 0;
}

struct Stub {
    u32 addr, ni, nf;
};
constexpr Stub kStubs[] = {{0x1B2DE8, 1, 0}, {0x1A7200, 2, 0}, {0x1A7180, 2, 0}, {0x1A71E0, 2, 0},
                           {0x1A7060, 1, 0}, {0x1B0EC0, 1, 0}, {0x1B11E0, 1, 0}, {0x241AD8, 2, 0},
                           {0x216538, 1, 0}, {0x1B2118, 1, 3}};

u32 fb(float v) { return t4r::ee::from_host(v); }

} // namespace

DIFF_TEST(fight_fighter_movement, "fn_001AF168 vs t4r::fight::fighter_movement (randomized save-state fighters)") {
    const char* path = std::getenv("T4R_FIGHT_STATE");
    std::vector<u8> state(Ee::kRamSize);
    std::ifstream in(path ? path : "", std::ios::binary);
    if (!path || !in.read(reinterpret_cast<char*>(state.data()), std::streamsize(state.size()))) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a mid-fight EE RAM image");
        return;
    }
    ctx.iterations = std::max(ctx.iterations, 4000);
    std::vector<u8> ours(Ee::kRamSize);
    std::vector<u32> log_orig;
    Ee& ee = ctx.ee;
    std::array<int, 64> states{};
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        ee.reset();
        ee.clear_hle();
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        const u32 f = fight::fighter_at(ram, r.range(0, 1));
        const u32 o = rd32(ram, f + 0x60); // the opponent (in a demo the test points +0x68 at it too)
        const u32 rec = rd32(ram, f + 0xC0);
        auto b8 = [&](u32 a, u32 lo, u32 hi) { ram[a] = u8(r.range(lo, hi)); };
        auto h16 = [&](u32 a, s32 lo, s32 hi) { wr16(ram, a, u16(s32(r.range(0, u32(hi - lo))) + lo)); };
        auto maybe = [&](double p) { return r.chance(p); };
        // The move-state and turning fields.
        const u32 st = maybe(0.9) ? r.range(0, 46) : r.range(47, 60);
        ram[f + 0x182] = u8(st);
        states[st < 63 ? st : 63]++;
        b8(f + 0x172, 0, 3);
        if (maybe(0.5))
            wr32(ram, f + 0xBC, rec);
        wr32(ram, f + 0xD0, u32(s32(r.range(0, 4000)) - 2000));
        wr32(ram, f + 0xD4, u32(s32(r.range(0, 4000)) - 2000));
        h16(f + 0x94, -2, 60);
        for (u32 k : {0x1Cu, 0x1Du, 0x1Eu, 0x2Eu, 0x30u, 0x31u})
            ram[rec + k] = maybe(0.15) ? 0 : u8(r.range(0, 45));
        wr16(ram, rec + 0x16, maybe(0.5) ? 0 : u16(r.range(0, 0xFFFF)));
        if (maybe(0.35)) { // the frame on one of the record's boundary frames (or 0, 1)
            static constexpr u32 kAt[] = {0x1C, 0x1D, 0x1E, 0x30, 0x31};
            const u32 k = r.range(0, 6);
            wr16(ram, f + 0x94, k < 5 ? ram[rec + kAt[k]] : u16(k - 5));
        }
        wr32(ram, rec + 0x28, u32(r.range(0, 0xFFFFFFFF)));
        wr16(ram, rec + 0x4, u16(r.range(0, 0xFFFF)));
        b8(rec + 0x2C, 0, 0x80);
        wr32(ram, f + 0xFC, maybe(0.6) ? 0u : fb(r.uniform(-900, 900)));
        b8(f + 0x18D, 0, 1);
        h16(f + 0x162, 0, 0xFFFF);
        h16(f + 0x2BC, 0, maybe(0.7) ? 0 : 4);
        wr32(ram, f + 0x30C, fb(r.uniform(-20, 20)));
        wr32(ram, f + 0x310, fb(r.uniform(-20, 20)));
        h16(f + 0x14C, -1, 2);
        h16(f + 0x2BE, maybe(0.6) ? 0 : -3, maybe(0.6) ? 0 : 12);
        h16(f + 0x2C0, -0x900, 0x900);
        h16(f + 0x16C, 0, maybe(0.7) ? 0 : 4);
        h16(f + 0x16E, 0, 0xFFFF);
        wr32(ram, f + 0x20, fb(r.uniform(-3.3f, 3.3f)));
        h16(f + 0x2AE, -1, maybe(0.6) ? 0 : 3);
        wr32(ram, f + 0x2E8, maybe(0.3) ? 0u : fb(r.uniform(-30, 30)));
        h16(f + 0x2B0, -1, maybe(0.6) ? 0 : 3);
        for (u32 k = 0; k < 16; k++)
            wr16(ram, kTable + 2 * k, u16(s32(r.range(0, 200)) - 100));
        wr32(ram, f + 0x2B8, kTable + 2 * r.range(0, 8));
        h16(f + 0x2CC, -2, 5);
        h16(f + 0x2B2, 0, 0xFFFF);
        b8(f + 0x26F, 0, 1);
        b8(f + 0x270, 0, 1);
        wr32(ram, f + 0x2EC, fb(r.uniform(-50, 50)));
        wr32(ram, f + 0x2F0, fb(r.uniform(-80, 80)));
        wr32(ram, f + 0x304, fb(r.uniform(-20, 300)));
        wr32(ram, f + 0x4, fb(r.uniform(-20, 300)));
        for (u32 k : {0x7Cu, 0x7Eu, 0xEu, 0x8Au, 0x8Cu})
            h16(f + k, 0, 0xFFFF);
        h16(f + 0x82, 0, 0x7FFF);
        h16(f + 0x9A, -1, 12);
        for (u32 k : {0x261u, 0x17Du, 0x25Fu, 0x19Du, 0x18Au, 0x1A1u, 0x185u, 0x176u, 0x257u, 0x173u})
            b8(f + k, 0, 1);
        wr16(ram, f + 0x42, maybe(0.6) ? 7 : u16(r.range(0, 10)));
        wr16(ram, f + 0x88, maybe(0.5) ? 2 : u16(r.range(0, 4)));
        wr32(ram, f + 0x6C, fb(r.uniform(-100, 100)));
        wr32(ram, f + 0x74, fb(r.uniform(-100, 100)));
        wr32(ram, f + 0xE0, u32(s32(r.range(0, 6000)) - 3000));
        wr32(ram, f + 0xE4, u32(s32(r.range(0, 6000)) - 3000));
        h16(f + 0x152, 0, 1);
        h16(f + 0x15A, 0, 1);
        h16(f + 0x148, -1, 0);
        b8(f + 0x181, 0, 3);
        wr16(ram, f + 0x158, maybe(0.3) ? 5 : u16(r.range(0, 8)));
        ram[f + 0x171] = maybe(0.3) ? 14 : u8(r.range(0, 20));
        wr32(ram, f + 0xC8, u32(r.range(0, 0xFFFFFFFF)));
        h16(f + 0x2C4, -2, 40);
        h16(f + 0x2C2, -2, 3);
        b8(f + 0x17F, 0, 4);
        wr16(ram, f + 0x6CC, u16(r.range(0, 0xFFFF)) & u16(maybe(0.5) ? 0xFFFF : 0x3F));
        for (u32 k : {0x2C8u, 0x2CAu, 0x2CEu, 0x2D0u, 0x2C6u, 0x2ACu})
            h16(f + k, -1, 3);
        for (u32 k : {0x2D6u, 0x2E0u, 0x2D8u, 0x2DAu, 0x2E4u})
            wr16(ram, f + k, maybe(0.3) ? (maybe(0.5) ? 0 : 0xFFFF) : u16(r.range(0, 0xFFFF)));
        h16(f + 0x3C, 0, 1);
        wr32(ram, f + 0x4C, r.range(0, 6));
        // The root offset table (+0xF08)+0x18C, 0x90 bytes an entry, when the fighter has one.
        const u32 owner = rd32(ram, f + 0xF08);
        const bool table = owner && owner < Ee::kRamSize - 0x200 && rd32(ram, owner + 0x18C) &&
                           rd32(ram, owner + 0x18C) < Ee::kRamSize - 0x400;
        wr16(ram, f + 0x160, u16(table && maybe(0.5) ? r.range(0, 3) : 0xFFFF));
        // The opponent and the globals.
        h16(o + 0x2C6, 0, maybe(0.5) ? 0 : 5);
        b8(o + 0x170, 0, 6);
        b8(o + 0x257, 0, 1);
        static constexpr float kRates[] = {30.34f, 60, 1199, 1200, 2500, 3071, 3072, 5000, 0, 2143};
        wr32(ram, 0x356060, fb(kRates[r.range(0, 9)]));
        if (maybe(0.2)) {
            wr32(ram, 0x2A8BF8, 9);
            wr32(ram, 0x357D38, 4);
            wr32(ram, f + 0x68, o);
        }
        wr32(ram, 0x3579E0, u32(r.range(0, 0xFFFFFFFF)));
        s_ret = r.range(0, 1);

        std::memcpy(ours.data(), ram.data(), Ee::kRamSize);
        s_log_ours.clear();
        fight::fighter_movement(std::span<u8>(ours), f, fight::MovementHooks{log_ours});

        log_orig.clear();
        for (const Stub& s : kStubs)
            ee.hle(s.addr, [s, &log_orig](Ee& e) {
                log_orig.push_back(s.addr);
                for (u32 i = 0; i < s.ni; i++)
                    log_orig.push_back(e.g32(4 + int(i)));
                for (u32 i = 0; i < s.nf; i++)
                    log_orig.push_back(e.fpr[12 + i]);
                e.set32(2, s.addr == 0x1B2DE8 ? s_ret : 0);
            });
        std::string what;
        try {
            ee.call(0x1AF168, {Arg::ptr(f)});
        } catch (const std::exception& ex) {
            what = std::string(" trap: ") + ex.what();
        }
        const bool ram_same = std::memcmp(ram.data(), ours.data(), 0x1FF0000) == 0;
        std::string first;
        if (!ram_same)
            for (u32 a = 0; a < 0x1FF0000; a += 4)
                if (rd32(ram, a) != rd32(std::span<u8>(ours), a)) {
                    first = " first @" + hex32(a) + " (f+" + hex32(a - f) + ") orig " + hex32(rd32(ram, a)) + " ours " +
                            hex32(rd32(std::span<u8>(ours), a));
                    break;
                }
        ctx.check(what.empty() && ram_same && log_orig == s_log_ours,
                  "iteration " + std::to_string(it) + " state " + std::to_string(st) + (ram_same ? "" : " RAM differs") +
                      first + (log_orig == s_log_ours ? "" : " calls differ") + what);
    }
    std::string hist;
    for (u32 i = 0; i < 64; i++)
        if (states[i])
            hist += " " + std::to_string(i) + ":" + std::to_string(states[i]);
    ctx.note("states" + hist);
}

} // namespace t4r::diff
