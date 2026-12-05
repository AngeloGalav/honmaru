// Differential test for the stage floor query (src/fight/stage.cpp) against the original at
// 0x189D18. Synthetic collision cells and polygons — no game data. Facts only
// (docs/specs/stage_floor.md).

#include "harness.h"

#include <cmath>
#include <vector>

#include "base/ee_float.h"
#include "fight/stage.h"

namespace t4r::diff {

DIFF_TEST(fight_stage_floor_height, "fn_00189D18 vs t4r::fight::stage_floor_height") {
    ctx.iterations = std::max(ctx.iterations, 3000);
    constexpr u32 kScene = 0x1B3D710, kCells = 0x40000, kPoint = 0x30000;
    int inside = 0, off = 0;
    std::vector<u8> ram(0x2000000); // the port's image: only the regions the query reads are copied
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto f = [&](float v) { return t4r::ee::from_host(v); };
        const bool coll_off = r.chance(0.05);
        off += coll_off;
        ee.w32(0x356C08, coll_off ? u32(r.range(1, 5)) : 0u);
        // The query point, usually aligned (the callers pass fighter+0xE00).
        const float px = r.uniform(-200, 200), pz = r.uniform(-200, 200);
        const u32 point = kPoint + (r.chance(0.1) ? u32(r.range(1, 15)) & ~3u : 0u);
        for (u32 b = 0; b < 0x20; b += 4)
            ee.w32(kPoint + b, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(point + 0, f(px));
        ee.w32(point + 4, f(r.uniform(-50, 50)));
        ee.w32(point + 8, f(pz));
        // Cells: a linked list, each with one or several polygons around the point.
        const int ncells = int(r.range(0, 5));
        u32 at = kCells, prev = kScene + 0x1C;
        ee.w32(prev, 0);
        auto polygon = [&](u32 poly, float cx, float cz) {
            // A convex polygon (vertices on a circle in order), sometimes degenerate or wild.
            const int n = int(r.chance(0.05) ? r.range(0, 2) : r.range(3, 7));
            const float rad = r.uniform(5, 150), a0 = r.uniform(0, 6.28f);
            ee.w32(poly + 0x00, f(cx + r.uniform(-20, 20)));
            ee.w32(poly + 0x04, f(r.uniform(-10, 10)));
            ee.w32(poly + 0x08, f(cz + r.uniform(-20, 20)));
            ee.w32(poly + 0x0C, f(r.chance(0.2) ? r.uniform(0, 100) : rad * rad * r.uniform(1, 4)));
            ee.w32(poly + 0x10, f(r.uniform(-0.5f, 0.5f)));
            ee.w32(poly + 0x14, r.chance(0.03) ? 0u : f(r.uniform(0.3f, 1.0f) * (r.chance(0.1) ? -1 : 1)));
            ee.w32(poly + 0x18, f(r.uniform(-0.5f, 0.5f)));
            ee.w32(poly + 0x1C, u32(n));
            for (int k = 0; k < n; k++) {
                const float a = a0 + 6.2831853f * float(k) / float(n);
                const u32 v = poly + 0x20 + 16 * u32(k);
                ee.w32(v + 0, f(cx + rad * std::cos(a) * (r.chance(0.1) ? r.uniform(0.5f, 1.5f) : 1.0f)));
                ee.w32(v + 4, f(r.uniform(-20, 20)));
                ee.w32(v + 8, f(cz + rad * std::sin(a)));
                ee.w32(v + 12, u32(r.range(0, 0xFFFFFFFF)));
            }
            return 0x20 + 16 * u32(n);
        };
        for (int c = 0; c < ncells; c++) {
            const u32 cell = at;
            ee.w32(prev, cell);
            const float cx = px + r.uniform(-120, 120), cz = pz + r.uniform(-120, 120);
            ee.w32(cell + 0x00, f(cx));
            ee.w32(cell + 0x04, f(r.uniform(-10, 10)));
            ee.w32(cell + 0x08, f(cz));
            ee.w32(cell + 0x0C, f(r.chance(0.15) ? r.uniform(0, 100) : r.uniform(20000, 90000)));
            const s32 count = s32(r.chance(0.4) ? 1 : r.chance(0.1) ? r.range(-2, 0) : r.range(2, 4));
            ee.w32(cell + 0x14, u32(count));
            u32 poly = cell + 0x20;
            if (count == 1) {
                poly += polygon(poly, cx, cz);
                // The cell's +0x00..+0x0F doubles as nothing else; its next link is +0x1C.
            } else {
                for (s32 k = 0; k < count; k++)
                    poly += polygon(poly, cx + r.uniform(-60, 60), cz + r.uniform(-60, 60));
            }
            ee.w32(cell + 0x1C, 0);
            prev = cell + 0x1C;
            at = (poly + 0x40) & ~15u;
        }
        const u32 orig = ee.call(0x00189D18, {Arg::integer(point)}).f0;
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(kPoint, ram.data() + kPoint, 0x20);
        ee.read_bytes(kCells, ram.data() + kCells, at - kCells + 0x40);
        ee.read_bytes(kScene, ram.data() + kScene, 0x20);
        ee.read_bytes(0x356C08, ram.data() + 0x356C08, 4);
        const u32 ours = fight::stage_floor_height(ram, point);
        inside += orig != 0xFF7FFFFF && orig != 0;
        ctx.expect_eq(orig, ours, [&] {
            return "cells=" + std::to_string(ncells) + " point=" + std::to_string(point);
        });
    }
    ctx.note("found a floor in " + std::to_string(inside) + ", collision off " + std::to_string(off));
}

DIFF_TEST(fight_stage_layer_min_height, "fn_0018A750 vs t4r::fight::stage_layer_min_height") {
    ctx.iterations = std::max(ctx.iterations, 3000);
    constexpr u32 kLayers = 0x1B3D770, kCells = 0x40000, kArray = 0x3F000, kPoint = 0x30000;
    int inside = 0, off = 0;
    std::vector<u8> ram(0x2000000); // the port's image: only the regions the query reads are copied
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto f = [&](float v) { return t4r::ee::from_host(v); };
        const bool coll_off = r.chance(0.05);
        off += coll_off;
        ee.w32(0x356C08, coll_off ? u32(r.range(1, 5)) : 0u);
        // The query point, usually aligned (the callers pass fighter+0xE00).
        const float px = r.uniform(-200, 200), pz = r.uniform(-200, 200);
        const u32 point = kPoint + (r.chance(0.1) ? u32(r.range(1, 15)) & ~3u : 0u);
        for (u32 b = 0; b < 0x20; b += 4)
            ee.w32(kPoint + b, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(point + 0, f(px));
        ee.w32(point + 4, f(r.uniform(-50, 50)));
        ee.w32(point + 8, f(pz));
        // Cells: a pointer array of the layer, each cell with one or several polygons around the point.
        const u32 layer = u32(r.range(0, 7));
        const int ncells = int(r.range(0, 5));
        u32 at = kCells;
        for (u32 l = 0; l < 8; l++) {
            ee.w32(kLayers + 8 * l, u32(r.range(0, 3)));
            ee.w32(kLayers + 8 * l + 4, 0); // only the queried layer's array is ever read
        }
        ee.w32(kLayers + 8 * layer, u32(r.chance(0.05) ? r.range(-2, 0) : ncells));
        ee.w32(kLayers + 8 * layer + 4, kArray);
        auto polygon = [&](u32 poly, float cx, float cz) {
            // A convex polygon (vertices on a circle in order), sometimes degenerate or wild.
            const int n = int(r.chance(0.05) ? r.range(0, 2) : r.range(3, 7));
            const float rad = r.uniform(5, 150), a0 = r.uniform(0, 6.28f);
            ee.w32(poly + 0x00, f(cx + r.uniform(-20, 20)));
            ee.w32(poly + 0x04, f(r.uniform(-10, 10)));
            ee.w32(poly + 0x08, f(cz + r.uniform(-20, 20)));
            ee.w32(poly + 0x0C, f(r.chance(0.2) ? r.uniform(0, 100) : rad * rad * r.uniform(1, 4)));
            ee.w32(poly + 0x10, f(r.uniform(-0.5f, 0.5f)));
            ee.w32(poly + 0x14, r.chance(0.03) ? 0u : f(r.uniform(0.3f, 1.0f) * (r.chance(0.1) ? -1 : 1)));
            ee.w32(poly + 0x18, f(r.uniform(-0.5f, 0.5f)));
            ee.w32(poly + 0x1C, u32(n));
            for (int k = 0; k < n; k++) {
                const float a = a0 + 6.2831853f * float(k) / float(n);
                const u32 v = poly + 0x20 + 16 * u32(k);
                ee.w32(v + 0, f(cx + rad * std::cos(a) * (r.chance(0.1) ? r.uniform(0.5f, 1.5f) : 1.0f)));
                ee.w32(v + 4, f(r.uniform(-20, 20)));
                ee.w32(v + 8, f(cz + rad * std::sin(a)));
                ee.w32(v + 12, u32(r.range(0, 0xFFFFFFFF)));
            }
            return 0x20 + 16 * u32(n);
        };
        for (int c = 0; c < ncells; c++) {
            const u32 cell = at;
            ee.w32(kArray + 4 * u32(c), cell);
            const float cx = px + r.uniform(-120, 120), cz = pz + r.uniform(-120, 120);
            ee.w32(cell + 0x00, f(cx));
            ee.w32(cell + 0x04, f(r.uniform(-10, 10)));
            ee.w32(cell + 0x08, f(cz));
            ee.w32(cell + 0x0C, f(r.chance(0.15) ? r.uniform(0, 100) : r.uniform(20000, 90000)));
            const s32 count = s32(r.chance(0.4) ? 1 : r.chance(0.1) ? r.range(-2, 0) : r.range(2, 4));
            ee.w32(cell + 0x14, u32(count));
            u32 poly = cell + 0x20;
            if (count == 1) {
                poly += polygon(poly, cx, cz);
                // The cell's +0x00..+0x0F doubles as nothing else; its next link is +0x1C.
            } else {
                for (s32 k = 0; k < count; k++)
                    poly += polygon(poly, cx + r.uniform(-60, 60), cz + r.uniform(-60, 60));
            }
            at = (poly + 0x40) & ~15u;
        }
        const u32 orig = ee.call(0x0018A750, {Arg::integer(point), Arg::integer(layer)}).f0;
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(kPoint, ram.data() + kPoint, 0x20);
        ee.read_bytes(kCells, ram.data() + kCells, at - kCells + 0x40);
        ee.read_bytes(kLayers, ram.data() + kLayers, 0x40);
        ee.read_bytes(kArray, ram.data() + kArray, 0x20);
        ee.read_bytes(0x356C08, ram.data() + 0x356C08, 4);
        const u32 ours = fight::stage_layer_min_height(ram, point, layer);
        inside += orig != 0x7F7FFFFF;
        ctx.expect_eq(orig, ours, [&] {
            return "cells=" + std::to_string(ncells) + " point=" + std::to_string(point);
        });
    }
    ctx.note("found a height in " + std::to_string(inside) + ", collision off " + std::to_string(off));
}

} // namespace t4r::diff
