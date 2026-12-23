// Differential test for the stage floor query (core/fight/stage.cpp) against the original at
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
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(kPoint, ram.data() + kPoint, 0x20);
        ee.read_bytes(kCells, ram.data() + kCells, at - kCells + 0x40);
        ee.read_bytes(kScene, ram.data() + kScene, 0x20);
        ee.read_bytes(0x356C08, ram.data() + 0x356C08, 4);
        const u32 orig = ee.call(0x00189D18, {Arg::integer(point)}).f0;
        const u32 ours = fight::stage_floor_height(ram, point);
        inside += orig != 0xFF7FFFFF && orig != 0;
        ctx.expect_eq(orig, ours, [&] {
            return "cells=" + std::to_string(ncells) + " point=" + std::to_string(point);
        });
    }
    ctx.note("found a floor in " + std::to_string(inside) + ", collision off " + std::to_string(off));
}

namespace {

// The layer queries 0x18A750 (lowest) and 0x18A228 (highest) on synthetic layers.
template <class Port>
void layer_test(DiffContext& ctx, u32 addr, Port port, u32 empty) {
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
        if (addr == 0x18A228)
            ee.w32(0x356BEC, r.chance(0.9) ? 0xFF7FFFFFu : f(r.uniform(-60, 60)));
        const u32 orig = ee.call(addr, {Arg::integer(point), Arg::integer(layer)}).f0;
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(kPoint, ram.data() + kPoint, 0x20);
        ee.read_bytes(kCells, ram.data() + kCells, at - kCells + 0x40);
        ee.read_bytes(kLayers, ram.data() + kLayers, 0x40);
        ee.read_bytes(kArray, ram.data() + kArray, 0x20);
        ee.read_bytes(0x356C08, ram.data() + 0x356C08, 4);
        ee.read_bytes(0x356BEC, ram.data() + 0x356BEC, 4);
        const u32 ours = port(ram, point, layer);
        inside += orig != empty;
        ctx.expect_eq(orig, ours, [&] {
            return "cells=" + std::to_string(ncells) + " point=" + std::to_string(point);
        });
    }
    ctx.note("found a height in " + std::to_string(inside) + ", collision off " + std::to_string(off));
}

} // namespace

DIFF_TEST(fight_stage_layer_min_height, "fn_0018A750 vs t4r::fight::stage_layer_min_height") {
    layer_test(ctx, 0x18A750, fight::stage_layer_min_height, 0x7F7FFFFF);
}

DIFF_TEST(fight_stage_layer_max_height, "fn_0018A228 vs t4r::fight::stage_layer_max_height") {
    layer_test(ctx, 0x18A228, fight::stage_layer_max_height, 0xFF7FFFFF);
}

DIFF_TEST(fight_stage_min_height_56, "fn_00218670 vs t4r::fight::stage_min_height_56") {
    // The lower of layers 5 and 6 (0x18A750 twice + c.lt.s). The layer walk itself is covered
    // by fight_stage_layer_min_height; this test covers the gates and the pick.
    ctx.iterations = std::max(ctx.iterations, 2000);
    constexpr u32 kLayers = 0x1B3D770, kCells = 0x40000, kArray = 0x3F000, kPoint = 0x30000;
    int off1 = 0, hit = 0;
    std::vector<u8> ram(0x2000000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto f = [&](float v) { return t4r::ee::from_host(v); };
        const u32 coll = r.chance(0.15) ? u32(r.range(0, 3)) : 0u;  // the == 1 gate
        off1 += coll == 1;
        ee.w32(0x356C08, coll);
        ee.w32(0x356C44, r.chance(0.8) ? 0x7F7FFFFFu : u32(r.range(0, 0xFFFFFFFF)));
        const float px = r.uniform(-200, 200), pz = r.uniform(-200, 200);
        for (u32 b = 0; b < 0x20; b += 4)
            ee.w32(kPoint + b, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(kPoint + 0, f(px));
        ee.w32(kPoint + 4, f(r.uniform(-50, 50)));
        ee.w32(kPoint + 8, f(pz));
        u32 at = kCells;
        for (u32 l = 0; l < 8; l++) {
            ee.w32(kLayers + 8 * l, 0u);
            ee.w32(kLayers + 8 * l + 4, 0u);
        }
        for (const u32 layer : {5u, 6u}) {  // each layer: 0..2 cells, 1..2 polygons each
            const int ncells = r.chance(0.25) ? 0 : int(r.range(1, 3));
            ee.w32(kLayers + 8 * layer, u32(ncells));
            ee.w32(kLayers + 8 * layer + 4, kArray);
            for (int c = 0; c < ncells; c++) {
                const u32 cell = at;
                ee.w32(kArray + 4 * u32(c), cell);
                const float cx = px + r.uniform(-120, 120), cz = pz + r.uniform(-120, 120);
                ee.w32(cell + 0x00, f(cx));
                ee.w32(cell + 0x04, f(r.uniform(-10, 10)));
                ee.w32(cell + 0x08, f(cz));
                ee.w32(cell + 0x0C, f(r.uniform(20000, 90000)));
                const s32 count = s32(r.range(1, 3));
                ee.w32(cell + 0x14, u32(count));
                u32 poly = cell + 0x20;
                for (s32 k = 0; k < count; k++) {  // convex polygon, vertices on a circle
                    const int n = int(r.range(3, 6));
                    const float rad = r.uniform(20, 120), a0 = r.uniform(0, 6.28f);
                    const float hx = cx + r.uniform(-20, 20), hz = cz + r.uniform(-20, 20);
                    ee.w32(poly + 0x00, f(hx));
                    ee.w32(poly + 0x04, f(r.uniform(-10, 10)));
                    ee.w32(poly + 0x08, f(hz));
                    ee.w32(poly + 0x0C, f(rad * rad * r.uniform(1, 4)));
                    ee.w32(poly + 0x10, f(r.uniform(-0.5f, 0.5f)));
                    ee.w32(poly + 0x14, f(r.uniform(0.3f, 1.0f) * (r.chance(0.1) ? -1 : 1)));
                    ee.w32(poly + 0x18, f(r.uniform(-0.5f, 0.5f)));
                    ee.w32(poly + 0x1C, u32(n));
                    for (int v = 0; v < n; v++) {
                        const float a = a0 + 6.2831853f * float(v) / float(n);
                        const u32 vp = poly + 0x20 + 16 * u32(v);
                        ee.w32(vp + 0, f(hx + rad * std::cos(a)));
                        ee.w32(vp + 4, f(r.uniform(-20, 20)));
                        ee.w32(vp + 8, f(hz + rad * std::sin(a)));
                        ee.w32(vp + 12, u32(r.range(0, 0xFFFFFFFF)));
                    }
                    poly += 0x20 + 16 * u32(n);
                }
                at = (poly + 0x40) & ~15u;
            }
        }
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(kPoint, ram.data() + kPoint, 0x20);
        ee.read_bytes(kCells, ram.data() + kCells, at - kCells + 0x40);
        ee.read_bytes(kLayers, ram.data() + kLayers, 0x40);
        ee.read_bytes(kArray, ram.data() + kArray, 0x20);
        ee.read_bytes(0x356C08, ram.data() + 0x356C08, 4);
        ee.read_bytes(0x356C44, ram.data() + 0x356C44, 4);
        const u32 orig = ee.call(0x00218670, {Arg::integer(kPoint)}).f0;
        const u32 ours = fight::stage_min_height_56(ram, kPoint);
        hit += orig != 0x7F7FFFFF;
        ctx.expect_eq(orig, ours, [&] { return "coll=" + std::to_string(coll); });
    }
    ctx.note("collision==1 " + std::to_string(off1) + ", found a height " + std::to_string(hit));
}

DIFF_TEST(fight_stage_max_height_floor_1_4,
          "fn_002185D0 vs t4r::fight::stage_max_height_floor_1_4") {
    // The highest of the floor height and the layer-1 and layer-4 maxima. The walks themselves are
    // covered by fight_stage_floor_height and fight_stage_layer_max_height; this test covers the
    // == 1 gate and the c.lt.s max chain.
    ctx.iterations = std::max(ctx.iterations, 2000);
    constexpr u32 kScene = 0x1B3D710, kLayers = 0x1B3D770, kCells = 0x40000, kArray = 0x3F000,
                  kPoint = 0x30000;
    int off1 = 0, hit = 0;
    std::vector<u8> ram(0x2000000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto f = [&](float v) { return t4r::ee::from_host(v); };
        const u32 coll = r.chance(0.15) ? u32(r.range(0, 3)) : 0u;  // the == 1 gate
        off1 += coll == 1;
        ee.w32(0x356C08, coll);
        ee.w32(0x356BEC, r.chance(0.8) ? 0xFF7FFFFFu : u32(r.range(0, 0xFFFFFFFF)));
        const float px = r.uniform(-200, 200), pz = r.uniform(-200, 200);
        for (u32 b = 0; b < 0x20; b += 4)
            ee.w32(kPoint + b, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(kPoint + 0, f(px));
        ee.w32(kPoint + 4, f(r.uniform(-50, 50)));
        ee.w32(kPoint + 8, f(pz));
        for (u32 l = 0; l < 8; l++) {
            ee.w32(kLayers + 8 * l, 0u);
            ee.w32(kLayers + 8 * l + 4, 0u);
        }
        u32 at = kCells;
        auto make_cell = [&](float cx, float cz) {  // one cell, 1..2 convex polygons
            const u32 cell = at;
            const s32 count = s32(r.range(1, 3));
            ee.w32(cell + 0x00, f(cx));
            ee.w32(cell + 0x04, f(r.uniform(-10, 10)));
            ee.w32(cell + 0x08, f(cz));
            ee.w32(cell + 0x0C, f(r.uniform(20000, 90000)));
            ee.w32(cell + 0x14, u32(count));
            u32 poly = cell + 0x20;
            for (s32 k = 0; k < count; k++) {
                const int n = int(r.range(3, 6));
                const float rad = r.uniform(20, 120), a0 = r.uniform(0, 6.28f);
                const float hx = cx + r.uniform(-20, 20), hz = cz + r.uniform(-20, 20);
                ee.w32(poly + 0x00, f(hx));
                ee.w32(poly + 0x04, f(r.uniform(-10, 10)));
                ee.w32(poly + 0x08, f(hz));
                ee.w32(poly + 0x0C, f(rad * rad * r.uniform(1, 4)));
                ee.w32(poly + 0x10, f(r.uniform(-0.5f, 0.5f)));
                ee.w32(poly + 0x14, f(r.uniform(0.3f, 1.0f) * (r.chance(0.1) ? -1 : 1)));
                ee.w32(poly + 0x18, f(r.uniform(-0.5f, 0.5f)));
                ee.w32(poly + 0x1C, u32(n));
                for (int v = 0; v < n; v++) {
                    const float a = a0 + 6.2831853f * float(v) / float(n);
                    const u32 vp = poly + 0x20 + 16 * u32(v);
                    ee.w32(vp + 0, f(hx + rad * std::cos(a)));
                    ee.w32(vp + 4, f(r.uniform(-20, 20)));
                    ee.w32(vp + 8, f(hz + rad * std::sin(a)));
                    ee.w32(vp + 12, u32(r.range(0, 0xFFFFFFFF)));
                }
                poly += 0x20 + 16 * u32(n);
            }
            at = (poly + 0x40) & ~15u;
            return cell;
        };
        u32 prev = kScene + 0x1C;  // the floor cells, linked from the scene
        ee.w32(prev, 0);
        for (int c = r.range(0, 3); c > 0; c--) {
            const u32 cell = make_cell(px + r.uniform(-120, 120), pz + r.uniform(-120, 120));
            ee.w32(prev, cell);
            prev = cell + 0x1C;
            ee.w32(prev, 0);
        }
        for (const u32 layer : {1u, 4u}) {  // each layer: 0..2 cells through kArray
            const int ncells = r.chance(0.25) ? 0 : int(r.range(1, 3));
            ee.w32(kLayers + 8 * layer, u32(ncells));
            ee.w32(kLayers + 8 * layer + 4, kArray);
            for (int c = 0; c < ncells; c++)
                ee.w32(kArray + 4 * u32(c), make_cell(px + r.uniform(-120, 120),
                                                      pz + r.uniform(-120, 120)));
        }
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(kPoint, ram.data() + kPoint, 0x20);
        ee.read_bytes(kCells, ram.data() + kCells, at - kCells + 0x40);
        ee.read_bytes(kLayers, ram.data() + kLayers, 0x40);
        ee.read_bytes(kArray, ram.data() + kArray, 0x20);
        ee.read_bytes(kScene, ram.data() + kScene, 0x40);
        ee.read_bytes(0x356C08, ram.data() + 0x356C08, 4);
        ee.read_bytes(0x356BEC, ram.data() + 0x356BEC, 4);
        const u32 orig = ee.call(0x002185D0, {Arg::integer(kPoint)}).f0;
        const u32 ours = fight::stage_max_height_floor_1_4(ram, kPoint);
        hit += orig != 0;
        ctx.expect_eq(orig, ours, [&] { return "coll=" + std::to_string(coll); });
    }
    ctx.note("collision==1 " + std::to_string(off1) + ", non-zero result " + std::to_string(hit));
}

DIFF_TEST(fight_stage_object_height, "fn_0018AC68 vs t4r::fight::stage_object_height") {
    ctx.iterations = std::max(ctx.iterations, 4000);
    constexpr u32 kList = 0x3E000, kObjs = 0x40000, kPoint = 0x30000, kOut = 0x31000;
    constexpr u32 kBits[] = {0x1, 0x2, 0x1000, 0x2000, 0x4000, 0x8000, 0x10000, 0x20, 0x400};
    int found = 0;
    std::vector<u8> ram(0x2000000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto f = [&](float v) { return t4r::ee::from_host(v); };
        auto bits = [&](int n) {
            u32 m = 0;
            for (int k = 0; k < n; k++)
                m |= kBits[r.range(0, 8)];
            return m;
        };
        ee.w32(0x356C08, r.chance(0.08) ? 1u : 0u);
        ee.w32(0x356BF4, r.chance(0.9) ? 0x7F7FFFFFu : f(r.uniform(-60, 60)));
        ee.w32(0x356BF8, r.chance(0.9) ? 0xFF7FFFFFu : f(r.uniform(-60, 60)));
        const float px = r.uniform(-200, 200), pz = r.uniform(-200, 200);
        const u32 point = kPoint + (r.chance(0.1) ? u32(r.range(1, 15)) & ~3u : 0u);
        for (u32 b = 0; b < 0x20; b += 4)
            ee.w32(kPoint + b, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(point + 0, f(px));
        ee.w32(point + 4, f(r.uniform(-50, 50)));
        ee.w32(point + 8, f(pz));
        const u32 out = r.chance(0.2) ? 0u : kOut;
        ee.w32(kOut, u32(r.range(0, 0xFFFFFFFF)));
        const u32 mask = r.chance(0.1) ? u32(r.range(0, 0xFFFFFFFF)) : bits(int(r.range(1, 3)));
        auto polygon = [&](u32 poly, float cx, float cz) {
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
        const int nobj = int(r.range(0, 6));
        ee.w32(kList + 0x30, u32(r.chance(0.05) ? r.range(-2, 0) : nobj));
        ee.w32(kList + 0x34, kObjs);
        ee.w32(0x3579D8, kList);
        u32 at = kObjs;
        for (int c = 0; c < nobj; c++) {
            const u32 obj = at;
            const float cx = px + r.uniform(-120, 120), cz = pz + r.uniform(-120, 120);
            ee.w32(obj + 0x00, f(cx));
            ee.w32(obj + 0x04, f(r.uniform(-10, 10)));
            ee.w32(obj + 0x08, f(cz));
            ee.w32(obj + 0x0C, f(r.chance(0.15) ? r.uniform(0, 100) : r.uniform(20000, 90000)));
            ee.w32(obj + 0x10, r.chance(0.6) ? (mask & bits(1)) | bits(1) : bits(2));
            const s32 count = s32(r.chance(0.4) ? 1 : r.chance(0.1) ? r.range(-2, 0) : r.range(2, 4));
            ee.w32(obj + 0x14, u32(count));
            u32 poly = obj + 0x20;
            if (count == 1)
                poly += polygon(poly, cx, cz);
            else
                for (s32 k = 0; k < count; k++)
                    poly += polygon(poly, cx + r.uniform(-60, 60), cz + r.uniform(-60, 60));
            const u32 size = ((poly - obj) + 15) & ~15u;
            ee.w32(obj + 0x18, size + 0x10 * u32(r.range(0, 2)));
            at = obj + ee.r32(obj + 0x18);
        }
        std::fill(ram.begin(), ram.end(), u8(0));
        for (u32 a : {kPoint, kOut, kList, 0x356BF0u, 0x356C08u, 0x3579D8u})
            ee.read_bytes(a, ram.data() + a, 0x40);
        ee.read_bytes(kObjs, ram.data() + kObjs, at - kObjs + 0x40);
        const u32 orig = ee.call(0x0018AC68, {Arg::integer(out), Arg::integer(point), Arg::integer(mask)}).f0;
        const u32 orig_out = ee.r32(kOut);
        const u32 ours = fight::stage_object_height(ram, out, point, mask);
        found += orig != 0x7F7FFFFF && orig != 0xFF7FFFFF;
        ctx.expect_eq(orig, ours, [&] { return "objects=" + std::to_string(nobj) + " mask=" + std::to_string(mask); });
        ctx.expect_eq(orig_out, rd32(std::span<const u8>(ram), kOut), [&] { return std::string("out flags"); });
    }
    ctx.note("found a height in " + std::to_string(found));
}

} // namespace t4r::diff
