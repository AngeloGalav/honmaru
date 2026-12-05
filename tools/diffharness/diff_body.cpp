// Differential tests for the fighter body against the stage (src/fight/body.cpp) against the
// original. Synthetic stages and states, no game data. Facts only (docs/specs/juggle_walls.md).

#include "harness.h"

#include <vector>

#include "base/ee_float.h"
#include "fight/body.h"

namespace t4r::diff {

namespace {

constexpr u32 kTables = 0x1CE6600, kTablesEnd = 0x1CE6F00;
constexpr u32 kVecs = 0x30000;                  // P, A, B
constexpr u32 kFloorCell = 0x40000, kCeilCell = 0x41000, kObj = 0x42000, kObjList = 0x43000;
constexpr u32 kLayerArray = 0x43100;

// A one-polygon cell (count 1) at height y, a square of half side L around (cx, cz), slightly tilted.
void square_cell(Ee& ee, Rng& r, u32 cell, float cx, float cz, float y, float L) {
    auto f = [](float v) { return t4r::ee::from_host(v); };
    ee.w32(cell + 0x00, f(cx));
    ee.w32(cell + 0x04, 0);
    ee.w32(cell + 0x08, f(cz));
    ee.w32(cell + 0x0C, f(r.chance(0.1) ? 1.0f : 4.0f * L * L));
    ee.w32(cell + 0x14, 1);
    const u32 poly = cell + 0x20;
    const float tx = r.chance(0.5) ? 0.0f : r.uniform(-0.05f, 0.05f);
    ee.w32(poly + 0x10, f(tx));
    ee.w32(poly + 0x14, f(1.0f));
    ee.w32(poly + 0x18, 0);
    ee.w32(poly + 0x1C, 4);
    const float xs[4] = {-L, L, L, -L}, zs[4] = {-L, -L, L, L};
    for (u32 k = 0; k < 4; k++) {
        ee.w32(poly + 0x20 + 16 * k + 0, f(cx + xs[k]));
        ee.w32(poly + 0x20 + 16 * k + 4, f(y));
        ee.w32(poly + 0x20 + 16 * k + 8, f(cz + zs[k]));
        ee.w32(poly + 0x20 + 16 * k + 12, 0);
    }
}

} // namespace

DIFF_TEST(fight_body_bone_step, "fn_001873B8 vs t4r::fight::body_bone_step") {
    ctx.iterations = std::max(ctx.iterations, 6000);
    std::vector<u8> ram(0x2000000);
    int moved = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto f = [](float v) { return t4r::ee::from_host(v); };
        const float cx = r.uniform(-500, 500), cz = r.uniform(-500, 500), y = r.uniform(-50, 50);
        // The three vectors near (cx, y, cz).
        const u32 P = kVecs, A = kVecs + 0x10, B = r.chance(0.3) ? 0u : kVecs + 0x20;
        for (u32 v : {P, A, kVecs + 0x20u}) {
            ee.w32(v + 0, f(cx + r.uniform(-30, 30)));
            ee.w32(v + 4, f(y + r.uniform(-60, 60)));
            ee.w32(v + 8, f(cz + r.uniform(-30, 30)));
            ee.w32(v + 12, r.chance(0.5) ? f(1.0f) : f(r.uniform(-2, 2)));
        }
        // Stage: floor (linked list), layer 1 (ceiling), masked object list.
        ee.w32(0x356C08, r.chance(0.05) ? 1u : 0u);
        ee.w32(0x1B3D710 + 0x1C, r.chance(0.1) ? 0u : kFloorCell);
        square_cell(ee, r, kFloorCell, cx, cz, y + r.uniform(-40, 40), r.uniform(20, 400));
        ee.w32(kFloorCell + 0x1C, 0);
        square_cell(ee, r, kCeilCell, cx, cz, y + r.uniform(-60, 60), r.uniform(20, 400));
        ee.w32(0x1B3D770 + 8, r.chance(0.1) ? 0u : 1u);
        ee.w32(0x1B3D770 + 12, kLayerArray);
        ee.w32(kLayerArray, kCeilCell);
        square_cell(ee, r, kObj, cx, cz, y + r.uniform(-40, 40), r.uniform(20, 400));
        ee.w32(kObj + 0x10, (r.chance(0.8) ? 1u : 2u) | (r.chance(0.5) ? 0x400u : 0u));
        ee.w32(kObj + 0x18, 0x100);
        ee.w32(kObjList + 0x30, r.chance(0.1) ? 0u : 1u);
        ee.w32(kObjList + 0x34, kObj);
        ee.w32(0x3579D8, kObjList);
        for (u32 a : {0x356BECu, 0x356BF8u})
            ee.w32(a, 0xFF7FFFFF);
        ee.w32(0x356BF4, 0x7F7FFFFF);
        ee.w32(0x357404, f(r.chance(0.7) ? 30.0f : r.uniform(0, 60)));
        ee.w32(0x357408, f(r.chance(0.7) ? 900.0f : r.uniform(0, 3000)));
        // Per-bone state: small pushes, the held point near Q, the held heights near the floor.
        const u32 side = u32(r.range(0, 1)), bone = u32(r.range(0, 6));
        for (u32 a = kTables; a < kTablesEnd; a += 4)
            ee.w32(a, r.chance(0.5) ? 0u : u32(r.range(0, 0xFFFFFFFF)));
        const u32 S = 0x1CE6630 + side * 0x310 + bone * 0x70;
        for (u32 k = 0; k < 8; k++)
            ee.w32(S + 4 * k, f(r.chance(0.3) ? 0.0f : r.uniform(-8, 8)));
        for (u32 k = 0x50; k < 0x60; k += 4)
            ee.w32(S + k, f(r.uniform(-5, 5)));
        if (r.chance(0.3)) { // no push at all: P only moves when a floor or ceiling bites
            for (u32 k = 0; k < 0x20; k += 4)
                ee.w32(S + k, 0);
            for (u32 k = 0x50; k < 0x60; k += 4)
                ee.w32(S + k, 0);
        }
        ee.w32(S + 0x40, f(cx + r.uniform(-40, 40)));
        ee.w32(S + 0x48, f(cz + r.uniform(-40, 40)));
        for (u32 k : {0x44u, 0x4Cu, 0x60u})
            ee.w32(S + k, f(y + r.uniform(-60, 60)));
        const u32 flag = r.chance(0.5) ? 0u : 1u;
        const u32 rr = f(r.chance(0.3) ? 0.0f : r.uniform(-20, 40));
        // The port's image: every region the step reads, copied before the call.
        std::fill(ram.begin(), ram.end(), u8(0));
        const std::pair<u32, u32> regions[] = {{kVecs, 0x30}, {kFloorCell, 0x4000}, {0x1B3D700, 0x100},
                                               {0x356B00, 0x200}, {0x357400, 0x10}, {0x3579D8, 4},
                                               {kTables, kTablesEnd - kTables}};
        for (auto [at, len] : regions)
            ee.read_bytes(at, ram.data() + at, len);
        const u32 orig = u32(ee.call(0x1873B8, {Arg::integer(P), Arg::integer(A), Arg::integer(B), Arg::integer(side),
                                                Arg::integer(bone), Arg::integer(flag), Arg::fbits(rr)})
                                 .v0.lo);
        const u32 ours = fight::body_bone_step(ram, P, A, B, side, bone, flag, rr);
        ctx.expect_eq(orig, ours, [] { return std::string("return"); });
        for (auto [at, len] : {std::pair<u32, u32>{kVecs, 0x30}, {kTables, kTablesEnd - kTables}}) {
            for (u32 k = 0; k < len; k++) {
                const u8 o = ee.r8(at + k), m = ram[at + k];
                if (o != m) {
                    ctx.expect_eq(u64(o), u64(m), [&] {
                        char t[64];
                        snprintf(t, sizeof t, "byte @0x%X (side %u bone %u flag %u B %u)", at + k, side, bone, flag, B);
                        return std::string(t);
                    });
                    break;
                }
            }
        }
        moved += orig != 0;
    }
    ctx.note("moved " + std::to_string(moved));
}

} // namespace t4r::diff
