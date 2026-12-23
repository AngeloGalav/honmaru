// Differential test for the body pose writer 0x182D28 (t4r::fight::body_write, core/fight/body_pose.cpp)
// and its euler helper 0x18D9E0. It starts from the user's own mid-fight save state (T4R_FIGHT_STATE;
// game data, never committed; skipped without it) and randomizes what the routine reads: the decoded
// motion records (unit quaternions, channel 6's x), the rest rotations of nodes 2, 17 and 21, the
// fighter matrix and the node translations. Facts only (docs/formats/skeleton.md §5.8).

#include "harness.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

#include "base/ee_float.h"
#include "fight/body_pose.h"

namespace t4r::diff {

namespace {
u32 fb(float v) { return t4r::ee::from_host(v); }
} // namespace

DIFF_TEST(fight_euler_matrix, "fn_0018D9E0 vs t4r::fight::euler_matrix") {
    for (int it = 0; it < std::max(ctx.iterations, 20000); ++it) {
        Rng& r = ctx.rng;
        Ee& ee = ctx.ee;
        ee.reset();
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        const u32 e = 0x100000, dst = 0x100100;
        for (u32 k = 0; k < 3; k++) {
            const int kind = r.range(0, 9);
            const float a = kind == 0 ? 0.0f : kind == 1 ? -0.0f : kind == 2 ? 1.5707964f * float(r.range(-2, 2))
                                                                         : r.uniform(-3.5f, 3.5f);
            wr32(ram, e + 4 * k, fb(a));
        }
        for (u32 k = 0; k < 16; k++)
            wr32(ram, dst + 4 * k, fb(r.uniform(-5, 5)));
        std::vector<u8> ours(ram.begin(), ram.begin() + 0x200000);
        u32 vf9[4] = {0, 0, 0, 0};
        fight::euler_matrix(std::span<u8>(ours), dst, e, vf9);
        ee.call(0x18D9E0, {Arg::ptr(dst), Arg::ptr(e)});
        bool same = true;
        for (u32 k = 0; k < 16; k++)
            same &= rd32(ram, dst + 4 * k) == rd32(std::span<u8>(ours), dst + 4 * k) ||
                    // the y step's stale vf9 times +0: only a zero's sign may differ
                    ((rd32(ram, dst + 4 * k) | rd32(std::span<u8>(ours), dst + 4 * k)) & 0x7FFFFFFFu) == 0;
        ctx.check(same, "iteration " + std::to_string(it) + " angles " + hex32(rd32(ram, e)) + " " +
                            hex32(rd32(ram, e + 4)) + " " + hex32(rd32(ram, e + 8)));
    }
}

DIFF_TEST(euler_matrix_zyx, "fn_0018DB50 vs t4r::fight::euler_matrix_zyx") {
    for (int it = 0; it < std::max(ctx.iterations, 20000); ++it) {
        Rng& r = ctx.rng;
        Ee& ee = ctx.ee;
        ee.reset();
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        const u32 e = 0x100000, dst = 0x100100;
        for (u32 k = 0; k < 3; k++) {
            const int kind = r.range(0, 9);
            const float a = kind == 0 ? 0.0f : kind == 1 ? -0.0f : kind == 2 ? 1.5707964f * float(r.range(-2, 2))
                                                                         : r.uniform(-3.5f, 3.5f);
            wr32(ram, e + 4 * k, fb(a));
        }
        for (u32 k = 0; k < 16; k++)
            wr32(ram, dst + 4 * k, fb(r.uniform(-5, 5)));
        std::vector<u8> ours(ram.begin(), ram.begin() + 0x200000);
        fight::euler_matrix_zyx(std::span<u8>(ours), dst, e);
        ee.call(0x18DB50, {Arg::ptr(dst), Arg::ptr(e)});
        bool same = true;
        for (u32 k = 0; k < 12; k++)  // rows 0..2; row 3 is never written
            same &= rd32(ram, dst + 4 * k) == rd32(std::span<u8>(ours), dst + 4 * k);
        same &= rd32(ram, dst + 0x30) == rd32(std::span<u8>(ours), dst + 0x30);
        ctx.check(same, "iteration " + std::to_string(it) + " angles " + hex32(rd32(ram, e)) + " " +
                            hex32(rd32(ram, e + 4)) + " " + hex32(rd32(ram, e + 8)));
    }
}

DIFF_TEST(fight_body_write, "fn_00182D28 vs t4r::fight::body_write (randomized save-state fighters)") {
    const char* path = std::getenv("T4R_FIGHT_STATE");
    std::vector<u8> state(Ee::kRamSize);
    std::ifstream in(path ? path : "", std::ios::binary);
    if (!path || !in.read(reinterpret_cast<char*>(state.data()), std::streamsize(state.size()))) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a mid-fight EE RAM image");
        return;
    }
    ctx.iterations = std::max(ctx.iterations, 2000);
    std::vector<u8> ours(Ee::kRamSize);
    constexpr u32 kRecs = 0x2DBA50;
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        const u32 f = rd32(ram, 0x2A9420 + 4 * r.range(0, 1));
        const u32 rig = rd32(ram, f + 0xF08);
        const u32 nodes = rd32(ram, rig + 0x18C), euler = rd32(ram, rig + 0x1A0);
        // The decoded motion: unit quaternions (sometimes the identity), translations for 0, 1, 6.
        for (u32 c = 0; c < 23; c++) {
            float q[4];
            if (r.chance(0.1)) {
                q[0] = q[1] = q[2] = 0, q[3] = 1;
            } else {
                float n = 0;
                for (float& x : q)
                    x = r.uniform(-1, 1), n += x * x;
                n = std::sqrt(n);
                for (float& x : q)
                    x /= n;
            }
            for (u32 l = 0; l < 4; l++)
                wr32(ram, kRecs + 0x10 * c + 4 * l, fb(q[l]));
        }
        wr32(ram, kRecs + 0x60, fb(r.chance(0.5) ? -400.0f : r.chance(0.2) ? 0.0f : r.uniform(-600, 200)));
        for (u32 k : {2u, 17u, 21u})
            for (u32 l = 0; l < 3; l++)
                if (r.chance(0.5))
                    wr32(ram, euler + 12 * k + 4 * l, fb(r.chance(0.3) ? 0.0f : r.uniform(-3.2f, 3.2f)));
        for (u32 k = 0; k < 16; k++)
            if (r.chance(0.3))
                wr32(ram, f + (r.chance(0.5) ? 0xDD0 : 0xE10) + 4 * k, fb(r.uniform(-2000, 2000)));
        for (u32 b : {1u, 2u, 13u})
            for (u32 l = 0; l < 3; l++)
                if (r.chance(0.3))
                    wr32(ram, nodes + 0x90 * b + 0x30 + 4 * l, fb(r.uniform(-200, 200)));

        std::memcpy(ours.data(), ram.data(), Ee::kRamSize);
        fight::body_write(std::span<u8>(ours), f, kRecs, nodes);
        std::string what;
        try {
            ee.call(0x182D28, {Arg::integer(rd16(ram, f + 0x3E)), Arg::ptr(f), Arg::ptr(kRecs), Arg::ptr(nodes)});
        } catch (const std::exception& ex) {
            what = std::string(" trap: ") + ex.what();
        }
        std::string first;
        u32 ndiff = 0;
        for (u32 a = 0; a < 0x1FF0000; a += 4) {
            const u32 o = rd32(ram, a), m = rd32(std::span<u8>(ours), a);
            if (o == m || ((o | m) & 0x7FFFFFFFu) == 0 && a >= nodes && a < nodes + 0x90 * 23)
                continue; // a zero's sign in a node may follow the stale VU0 register (euler_matrix)
            if (!ndiff++)
                first = " first @" + hex32(a) + " (nodes+" + hex32(a - nodes) + ") orig " + hex32(o) + " ours " + hex32(m);
        }
        ctx.check(what.empty() && ndiff == 0, "iteration " + std::to_string(it) + first + " (" +
                                                  std::to_string(ndiff) + " words)" + what);
    }
}

} // namespace t4r::diff
