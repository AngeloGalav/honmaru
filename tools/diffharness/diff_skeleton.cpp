// Differential test for the body against the stage 0x187808 (t4r::fight::body_collision,
// core/fight/skeleton.cpp). It starts from the user's own mid-fight save state (T4R_FIGHT_STATE; game
// data, never committed; skipped without it) and randomizes what the routine reads: the fighter's
// fields and move record, the pose (the whole body moved up or down so the bone steps fire), the
// per-side tables (anchor, planted feet, bone steps, head) and the globals. The motion sample
// 0x253E28 is stubbed and logged on both sides; asinf's error path (|x| > 1) likewise, while the
// original's in-domain asinf runs the original kernel. Facts only (docs/specs/juggle_walls.md §7).

#include "harness.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

#include "base/ee_float.h"
#include "fight/skeleton.h"

namespace t4r::diff {

namespace {

std::vector<u32> s_log_ours;
constexpr u32 kAsinOut = 0x3F000000; // what the stubbed error path returns (0.5)

u32 log_ours(std::span<u8>, u32 addr, const u32* args, u32 n, const u32* fargs, u32 nf) {
    s_log_ours.push_back(addr);
    for (u32 i = 0; i < n; i++)
        s_log_ours.push_back(args[i]);
    for (u32 i = 0; i < nf; i++)
        s_log_ours.push_back(fargs[i]);
    return addr == 0x297DA8 ? kAsinOut : 0;
}

u32 fb(float v) { return t4r::ee::from_host(v); }

} // namespace

DIFF_TEST(fight_body_collision, "fn_00187808 vs t4r::fight::body_collision (randomized save-state fighters)") {
    const char* path = std::getenv("T4R_FIGHT_STATE");
    std::vector<u8> state(Ee::kRamSize);
    std::ifstream in(path ? path : "", std::ios::binary);
    if (!path || !in.read(reinterpret_cast<char*>(state.data()), std::streamsize(state.size()))) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a mid-fight EE RAM image");
        return;
    }
    ctx.iterations = std::max(ctx.iterations, 3000);
    std::vector<u8> ours(Ee::kRamSize);
    std::vector<u32> log_orig;
    Ee& ee = ctx.ee;
    u32 pauses = 0, samples = 0, objects = 0, asin_err = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        ee.reset();
        ee.clear_hle();
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        const u32 f = rd32(ram, 0x2A9420 + 4 * r.range(0, 1)); // the two players (P0, P1)
        const u32 rec = rd32(ram, f + 0xC0);
        const u32 s = rd32(ram, rd32(ram, f + 0xF08) + 0x18C);
        auto maybe = [&](double p) { return r.chance(p); };
        auto rf = [&](u32 a, float lo, float hi) { wr32(ram, a, fb(r.uniform(lo, hi))); };
        auto rv = [&](u32 a, float lo, float hi) {
            for (u32 i = 0; i < 3; i++)
                rf(a + 4 * i, lo, hi);
        };
        // The modes.
        static constexpr u32 kModes[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0xE, 0x10, 0x11, 0x14};
        wr32(ram, 0x357830, kModes[r.range(0, 13)]);
        wr32(ram, 0x357784, maybe(0.2) ? 1 : 0);
        const bool paused = maybe(0.12);
        wr32(ram, 0x3580A0, paused && maybe(0.5) ? 1 : 0);
        wr32(ram, 0x3580AC, paused && !rd32(ram, 0x3580A0) ? 1 : (paused && maybe(0.5) ? 1 : 0));
        pauses += paused;
        wr32(ram, 0x357400, maybe(0.1) ? 1 : 0);
        if (maybe(0.15)) {
            wr32(ram, 0x2A8BF8, 9);
            wr32(ram, 0x357D38, maybe(0.7) ? 4 : 3);
        }
        wr32(ram, 0x357414, maybe(0.8) ? 0xFF7FFFFFu : fb(r.uniform(-50, 80)));
        // The move record.
        ram[rec + 0x30] = maybe(0.2) ? 0 : u8(r.range(1, 40));
        ram[rec + 0x31] = u8(r.range(1, 40));
        static constexpr u8 kFeet[] = {8, 12, 16, 20, 8, 12, 16, 20, 3, 0};
        ram[rec + 0x2C] = kFeet[r.range(0, 9)];
        ram[rec + 0x2E] = kFeet[r.range(0, 9)];
        wr32(ram, rec + 0x28, (rd32(ram, rec + 0x28) & ~0x08000000u) | (maybe(0.1) ? 0x08000000u : 0));
        objects += (rd32(ram, rec + 0x28) >> 27) & 1;
        wr16(ram, rec + 0x14, maybe(0.3) ? 0xA010 : u16(r.range(0, 0xFFFF)));
        // The fighter.
        wr16(ram, f + 0x9C, u16(s32(r.range(0, 5)) - 1));
        rf(f + 0xA4, 0, 45);
        if (maybe(0.3))
            wr32(ram, f + 0xA4, ee::from_int(s32(ram[rec + (maybe(0.5) ? 0x30 : 0x31)])));
        static constexpr u16 kMoves[] = {0x706, 0x412, 0x800, 0x705, 0x413, 0};
        wr16(ram, f + 0x154, kMoves[r.range(0, 5)]);
        wr16(ram, f + 0x15E, u16(r.range(0, 0xFFFF) & ~0x3C00u) | (maybe(0.5) ? 0x400 : u16(r.range(0, 15) << 10)));
        wr16(ram, f + 0x40, maybe(0.3) ? 0xD : u16(r.range(0, 20)));
        ram[f + 0x18F] = maybe(0.15);
        ram[f + 0x261] = maybe(0.15);
        ram[f + 0x18E] = maybe(0.15);
        wr16(ram, f + 0x14C, maybe(0.5) ? 0 : u16(r.range(1, 3)));
        rf(f + 0x34, 900, 1800);
        rf(f + 0x4, -20, 20);
        wr32(ram, f + 0xC8, maybe(0.7) ? 0 : r.range(1, 0xFFFF));
        rf(f + 0xE44, -100, 300);
        // The pose: the whole body moved up or down (bone 0's local translation), turned about y by a
        // random angle, sometimes tilted or squashed flat (every bone near the root's height), and
        // now and then bone 13 or bone 1 stood upright (row 0 along the parent's y).
        wr32(ram, s + 0x34, ee::add(rd32(ram, s + 0x34), fb(r.uniform(-160, 60))));
        {
            const float a = r.uniform(-3.14159f, 3.14159f), ca = std::cos(a), sa = std::sin(a);
            float m[3][3] = {{ca, 0, -sa}, {0, 1, 0}, {sa, 0, ca}};
            if (maybe(0.25)) { // a tilt about x
                const float b = r.uniform(-0.6f, 0.6f), cb = std::cos(b), sb = std::sin(b);
                const float t[3][3] = {{1, 0, 0}, {0, cb, sb}, {0, -sb, cb}};
                float p[3][3];
                for (int i = 0; i < 3; i++)
                    for (int j = 0; j < 3; j++)
                        p[i][j] = m[i][0] * t[0][j] + m[i][1] * t[1][j] + m[i][2] * t[2][j];
                std::memcpy(m, p, sizeof m);
            }
            if (maybe(0.2)) // squashed flat
                for (int i = 0; i < 3; i++)
                    m[i][1] *= 0.02f;
            // Upright: bone 0's rotation replaced by a pure yaw (its y row is the world's y), and
            // bone 13 or 1 stood along it.
            const bool upright = maybe(0.15);
            for (u32 row = 0; row < 3; row++) {
                float v[3];
                for (u32 j = 0; j < 3; j++)
                    v[j] = upright ? (row == j ? 1.0f : 0.0f) : ee::to_host(rd32(ram, s + 0x10 * row + 4 * j));
                for (u32 j = 0; j < 3; j++)
                    wr32(ram, s + 0x10 * row + 4 * j,
                         fb(upright ? (row == 1 ? (j == 1 ? 1.0f : 0.0f) : (row == 0 ? std::array<float, 3>{ca, 0, -sa}[j]
                                                                                    : std::array<float, 3>{sa, 0, ca}[j]))
                                    : v[0] * m[0][j] + v[1] * m[1][j] + v[2] * m[2][j]));
            }
            if (maybe(0.3)) // somewhere else on the stage
                for (u32 j : {0u, 8u})
                    wr32(ram, s + 0x30 + j, ee::add(rd32(ram, s + 0x30 + j), fb(r.uniform(-2500, 2500))));
            for (u32 b : {13u, 1u})
                if (upright && maybe(0.5)) {
                    static constexpr float kUp[3][4] = {{0, 1, 0, 0}, {-1, 0, 0, 0}, {0, 0, 1, 0}};
                    for (u32 row = 0; row < 3; row++)
                        for (u32 j = 0; j < 4; j++)
                            wr32(ram, s + 0x90 * b + 0x10 * row + 4 * j, fb(kUp[row][j]));
                }
        }
        // The per-side tables, both sides.
        for (u32 k = 0; k < 2; k++) {
            const u32 T = 0x1CE6C50 + 0x14 * k;
            rf(T, -60, 200);
            rf(T + 4, -30, 0);
            for (u32 o : {8u, 0xCu})
                wr32(ram, T + o, maybe(0.3) ? 0 : fb(r.uniform(-0.7f, 0.7f)));
            rf(T + 0x10, -40, 160);
            const u32 F = 0x1CE6C80 + 0x70 * k;
            for (u32 o = 0; o < 0x60; o += 0x10)
                rv(F + o, -40, 40);
            rf(F + 0x60, 0, 40);
            ram[F + 0x64] = maybe(0.5), ram[F + 0x65] = maybe(0.5);
            ram[F + 0x66] = u8(r.range(0, 3)), ram[F + 0x67] = u8(r.range(0, 3));
            for (u32 b = 0; b < 7; b++)
                rv(0x1CE6630 + 0x310 * k + 0x70 * b + 0x50, maybe(0.5) ? -0.5f : -30, maybe(0.5) ? 0.5f : 30);
            const u32 R = 0x1CE6DA0 + 0x54 * k;
            wr32(ram, R + 0x48, r.range(0, 0xFFFF) | (maybe(0.5) ? 0x400 : 0));
            for (u32 o : {0u, 4u})
                wr32(ram, 0x1CE6D60 + 16 * k + o, r.range(0, 0xFF));
            for (u32 o : {0u, 4u})
                wr32(ram, 0x1CE6D80 + 16 * k + o, r.range(0, 0xFF));
            rv(0x1CE6E50 + 16 * k, -120, 120);
            wr32(ram, 0x357B00 + 4 * k, fb(r.uniform(-0.8f, 0.8f)));
            rf(0x357B20 + 4 * k, 20, 140);
            rf(0x357B18 + 4 * k, 5, 40);
            rf(0x357B10 + 4 * k, 900, 1800);
        }
        // The motion sample's bones (the stubbed 0x253E28 leaves them as they are).
        for (u32 b : {6u, 8u, 10u, 12u, 14u, 16u, 18u, 20u})
            rv(0x1D40EA0 + 0x90 * b + 0x70, -150, 150);

        std::memcpy(ours.data(), ram.data(), Ee::kRamSize);
        s_log_ours.clear();
        const u32 frame = ee.stack_top - 0x390;
        fight::body_collision(std::span<u8>(ours), f, frame, fight::SkeletonHooks{log_ours});

        log_orig.clear();
        ee.hle(0x253E28, [&log_orig](Ee& e) {
            log_orig.push_back(0x253E28);
            log_orig.push_back(e.g32(4));
            log_orig.push_back(e.fpr[12]);
        });
        ee.hle(0x297DA8, [&log_orig](Ee& e) {
            const u32 x = e.fpr[12];
            if ((x & 0x7FFFFFFFu) > 0x3F800000u) {
                log_orig.push_back(0x297DA8);
                log_orig.push_back(x);
                e.fpr[0] = kAsinOut;
                return;
            }
            const u32 sp = e.g32(29);
            e.fpr[0] = e.call_nested(0x298658, {Arg::fbits(x)}, sp - 0x60).f0;
        });
        std::string what;
        try {
            ee.call(0x187808, {Arg::ptr(f)});
        } catch (const std::exception& ex) {
            what = std::string(" trap: ") + ex.what();
        }
        samples += std::count(log_orig.begin(), log_orig.end(), 0x253E28u) > 0;
        asin_err += std::count(log_orig.begin(), log_orig.end(), 0x297DA8u) > 0;
        const bool ram_same = std::memcmp(ram.data(), ours.data(), 0x1FF0000) == 0;
        std::string first;
        if (!ram_same)
            for (u32 a = 0; a < 0x1FF0000; a += 4)
                if (rd32(ram, a) != rd32(std::span<u8>(ours), a)) {
                    first = " first @" + hex32(a) + " (s+" + hex32(a - s) + ") orig " + hex32(rd32(ram, a)) + " ours " +
                            hex32(rd32(std::span<u8>(ours), a));
                    if (!std::getenv("T4R_ALL_DIFFS"))
                        break;
                    std::fprintf(stderr, "  %s\n", first.c_str());
                }
        ctx.check(what.empty() && ram_same && log_orig == s_log_ours,
                  "iteration " + std::to_string(it) + (ram_same ? "" : " RAM differs") + first +
                      (log_orig == s_log_ours ? "" : " calls differ") + what);
    }
    ctx.note("pauses " + std::to_string(pauses) + ", motion samples " + std::to_string(samples) + ", object floors " +
             std::to_string(objects) + ", asinf errors " + std::to_string(asin_err));
}

DIFF_TEST(fight_rot_z, "fn_0018DCC0 vs t4r::fight::rot_z") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x330000;  // outside .text, 16-aligned (the original stores quads)
        // Mostly the +-pi the callers (atan2f, head pitch) hand over, plus random finite bits.
        u32 mag;
        switch (ctx.rng.range(0, 3)) {
        case 0: mag = std::bit_cast<u32>(float(ctx.rng.range(0, 6283185)) / 1e6f); break;
        case 1: mag = u32(ctx.rng.range(0x30000000, 0x42000000)); break;
        default: mag = u32(ctx.rng.range(0, 0x7F7FFFFF)); break;
        }
        const u32 a = mag | (u32(ctx.rng.range(0, 1)) << 31);
        for (u32 o = 0; o < 0x40; o += 4)  // pre-fill, row 3 must stay
            ee.w32(dst + o, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x356000);  // covers the pi/2 word at 0x355BBC
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x0018DCC0, {Arg::ptr(dst), Arg::fbits(a)});
        fight::rot_z(ram, dst, a);
        ctx.sample();
        for (u32 o = 0; o < 0x40; o += 4)
            ctx.expect_eq(ee.r32(dst + o), rd32(ByteSpan(ram), dst + o),
                          [&] { return "word @" + hex32(dst + o); });
    }
}

} // namespace t4r::diff
