#include "fight/stage.h"

#include "base/certain.h"
#include "base/ee_float.h"

namespace t4r::fight {

namespace {

constexpr u32 kCollisionOff = 0x356C08; // u32: non-zero = no floor queries (height 0.0)
constexpr u32 kScene = 0x1B3D710;       // the stage collision object (the original's 0x213F88)
constexpr u32 kNoFloor = 0xFF7FFFFF;    // -max float, the starting height
constexpr u32 kLayers = 0x1B3D770;      // {s32 count, u32 cell-pointer array} per layer (0x213F98)
constexpr u32 kNoCeiling = 0x7F7FFFFF;  // +max float (u32@0x356BF0), the layer query's start
constexpr u32 kLayerFloorStart = 0x356BEC; // -max float, the upper layer query's start (read each call)
constexpr u32 kInsideTolerance = 0x3A83126F; // 0.001
constexpr u32 kOne = 0x3F800000;

// x-z squared distance from the point to a circle centre, against its squared radius at +0x0C.
[[gnu::noinline]] bool in_circle_exact(ByteSpan ram, const StagePoint& pt, u32 circle) {
    const u32 far = rd32(ram, circle + 0x0C);
    const u32 dx = ee::sub(pt.x, rd32(ram, circle + 0));
    const u32 dz = ee::sub(pt.z, rd32(ram, circle + 8));
    return ee::compare(ee::madd(ee::mul(dx, dx), dz, dz), far) <= 0;
}
[[gnu::always_inline]] inline bool in_circle(ByteSpan ram, const StagePoint& pt, u32 circle) { // asked over a thousand times a frame
    const ee::Side side = ee::square_distance(std::bit_cast<float>(pt.x), std::bit_cast<float>(pt.z), rdf(ram, circle), rdf(ram, circle + 8), rdf(ram, circle + 0x0C));
    return __builtin_expect(side != ee::Side::unknown, 1) ? side == ee::Side::within : in_circle_exact(ram, pt, circle);
}

// |(b - a) x (c - a)| in x-z, accumulated as the original does: (bx - ax)(cz - az) first, then the
// other product subtracted with the multiply-add.
u32 cross_abs(u32 ax, u32 az, u32 bx, u32 bz, u32 cx, u32 cz) {
    const u32 acc = ee::mul(ee::sub(bx, ax), ee::sub(cz, az));
    return ee::abs(ee::msub(acc, ee::sub(bz, az), ee::sub(cx, ax)));
}

// Whether a polygon of n corners holds the point, by the sums below in floats, when that is certain: every product's error is under 2^-18 of
// its size with the console's rounding and the float's together, and the sums of eight corners keep all of it under 2^-15 of the sizes' sum.
ee::Side inside(ByteSpan ram, const StagePoint& pt, u32 v, s32 n) {
    if (n < 3 || n > 8)
        return ee::Side::unknown;
    float x[8], z[8], area = 0, fan = 0, size = 0;
    for (s32 i = 0; i < n; i++)
        x[i] = std::bit_cast<float>(rd32(ram, v + 16 * u32(i))), z[i] = std::bit_cast<float>(rd32(ram, v + 16 * u32(i) + 8));
    const auto add = [&](float& to, s32 a, s32 b, float cx, float cz) {
        const float p = (x[b] - x[a]) * (cz - z[a]), q = (z[b] - z[a]) * (cx - x[a]);
        to += std::fabs(p - q), size += std::fabs(p) + std::fabs(q);
    };
    for (s32 i = 0; i < n - 2; i++)
        add(area, i, i + 1, x[n - 1], z[n - 1]);
    const float px = std::bit_cast<float>(pt.x), pz = std::bit_cast<float>(pt.z);
    for (s32 i = 0; i < n; i++)
        add(fan, i, i + 1 < n ? i + 1 : 0, px, pz);
    if (!(size > 1e-10f && size < 1e30f))
        return ee::Side::unknown;
    const float over = std::fabs(area - fan) - area * 0.001f, doubt = size * 0x1p-15f;
    return over > doubt ? ee::Side::beyond : over < -doubt ? ee::Side::within : ee::Side::unknown;
}

// One polygon {+0x10 normal (x, y, z), +0x1C vertex count, +0x20 vertices (16-byte stride)}: the
// plane height at the point when its x-z outline contains it (the triangle fan areas from the
// point equal the polygon's own fan area within 0.1 %).
bool polygon_height(ByteSpan ram, const StagePoint& pt, u32 poly, u32& height) {
    const u32 v = poly + 0x20;
    const s32 n = s32(rd32(ram, poly + 0x1C));
    auto vx = [&](s32 i) { return rd32(ram, v + 16 * u32(i) + 0); };
    auto vz = [&](s32 i) { return rd32(ram, v + 16 * u32(i) + 8); };
    const u32 px = pt.x, pz = pt.z;
    const ee::Side side = inside(ram, pt, v, n);
    if (side == ee::Side::beyond)
        return false;
    // The polygon's area: the fan from its last vertex.
    u32 area = 0;
    for (s32 i = 0; side == ee::Side::unknown && i < n - 2; i++)
        area = ee::add(area, cross_abs(vx(i), vz(i), vx(i + 1), vz(i + 1), vx(n - 1), vz(n - 1)));
    // The fan from the point over every edge, the closing edge last.
    u32 fan = 0;
    if (side == ee::Side::unknown) {
        s32 i = 0;
        for (; i < n - 1; i++)
            fan = ee::add(fan, cross_abs(vx(i), vz(i), vx(i + 1), vz(i + 1), px, pz));
        fan = ee::add(fan, cross_abs(vx(i), vz(i), vx(0), vz(0), px, pz));
    }
    if (side == ee::Side::unknown && ee::compare(ee::abs(ee::sub(area, fan)), ee::abs(ee::mul(area, kInsideTolerance))) > 0)
        return false;
    // y = (n . v0 - nx px - nz pz) / ny, with the reciprocal of ny.
    const u32 nx = rd32(ram, poly + 0x10), ny = rd32(ram, poly + 0x14), nz = rd32(ram, poly + 0x18);
    u32 acc = ee::mul(nx, vx(0));
    acc = ee::madd(acc, ny, rd32(ram, v + 4));
    u32 d = ee::madd(acc, nz, vz(0));
    const u32 inv = ee::div(kOne, ny);
    // (The plane step reads the point through the unaligned pointer.)
    d = ee::sub(d, ee::mul(nx, pt.raw_x));
    d = ee::sub(d, ee::mul(nz, pt.raw_z));
    height = ee::mul(d, inv);
    return true;
}

// The polygons of one cell that pass their gates (count 1: the cell's circle only; count >= 2: each
// polygon's own circle too; the next polygon follows the vertices). better(best, h) keeps h.
template <class Keep>
void cell_heights(ByteSpan ram, const StagePoint& pt, u32 cell, u32& best, Keep better) {
    if (!in_circle(ram, pt, cell))
        return;
    const s32 count = s32(rd32(ram, cell + 0x14));
    u32 h;
    if (count == 1) {
        if (polygon_height(ram, pt, cell + 0x20, h) && better(best, h))
            best = h;
        return;
    }
    u32 poly = cell + 0x20;
    for (s32 left = count; left > 0; left--) {
        if (in_circle(ram, pt, poly) && polygon_height(ram, pt, poly, h) && better(best, h))
            best = h;
        poly += 0x20 + rd32(ram, poly + 0x1C) * 16;
    }
}

} // namespace

u32 stage_layer_min_height_at(ByteSpan ram, const StagePoint& pt, u32 layer) {
    if (rd32(ram, kCollisionOff) != 0)
        return kNoCeiling;
    u32 best = kNoCeiling;
    const u32 entry = kLayers + 8 * layer;
    const s32 count = s32(rd32(ram, entry));
    const u32 cells = rd32(ram, entry + 4);
    for (s32 i = 0; i < count; i++)
        cell_heights(ram, pt, rd32(ram, cells + 4 * u32(i)), best,
                     [](u32 b, u32 h) { return ee::compare(h, b) < 0; });
    return best;
}

u32 stage_layer_max_height_at(ByteSpan ram, const StagePoint& pt, u32 layer) {
    u32 best = rd32(ram, kLayerFloorStart);
    if (rd32(ram, kCollisionOff) != 0)
        return 0;
    const u32 entry = kLayers + 8 * layer;
    const s32 count = s32(rd32(ram, entry));
    const u32 cells = rd32(ram, entry + 4);
    for (s32 i = 0; i < count; i++)
        cell_heights(ram, pt, rd32(ram, cells + 4 * u32(i)), best,
                     [](u32 b, u32 h) { return ee::compare(b, h) < 0; });
    return best;
}

u32 stage_object_height_at(std::span<u8> ram, u32 out, const StagePoint& pt, u32 mask) {
    constexpr u32 kHighMask = 0x1B001, kLowOffMask = 0x4002;
    const u32 list = rd32(ram, 0x3579D8); // the original's 0x213F80
    u32 high = rd32(ram, 0x356BF8), low = rd32(ram, 0x356BF4);
    u32 high_flags = 0, low_flags = 0;
    if (rd32(ram, kCollisionOff) != 0) {
        if (out)
            wr32(ram, out, 0);
        if (mask & kHighMask)
            return 0;
        if (mask & kLowOffMask)
            return low;
    }
    s32 left = s32(rd32(ram, list + 0x30));
    u32 obj = rd32(ram, list + 0x34);
    const auto keep = [&](u32 h, u32 flags) {
        if (ee::compare(high, h) < 0) {
            high = h;
            high_flags = flags;
        }
        if (ee::compare(h, low) < 0) {
            low = h;
            low_flags = flags;
        }
    };
    for (; left > 0; left--, obj += rd32(ram, obj + 0x18)) {
        const u32 flags = rd32(ram, obj + 0x10);
        if (!(flags & mask) || !in_circle(ram, pt, obj))
            continue;
        const s32 count = s32(rd32(ram, obj + 0x14));
        u32 h;
        if (count == 1) {
            if (polygon_height(ram, pt, obj + 0x20, h))
                keep(h, flags);
            continue;
        }
        u32 poly = obj + 0x20;
        for (s32 k = count; k > 0; k--) {
            if (in_circle(ram, pt, poly) && polygon_height(ram, pt, poly, h))
                keep(h, flags);
            poly += 0x20 + rd32(ram, poly + 0x1C) * 16;
        }
    }
    if (mask & kHighMask) {
        if (out)
            wr32(ram, out, high_flags);
        return high;
    }
    if (out)
        wr32(ram, out, low_flags);
    return low;
}

u32 stage_floor_height_at(ByteSpan ram, const StagePoint& pt) {
    if (rd32(ram, kCollisionOff) != 0)
        return 0;
    u32 best = kNoFloor;
    // Cells: {+0x00 centre and squared radius, +0x14 polygon count, +0x1C next, +0x20 polygons}.
    for (u32 cell = rd32(ram, kScene + 0x1C); cell != 0; cell = rd32(ram, cell + 0x1C))
        cell_heights(ram, pt, cell, best, [](u32 b, u32 h) { return ee::compare(b, h) < 0; });
    return best;
}

StagePoint stage_point(ByteSpan ram, u32 point) {
    const u32 a = point & ~15u; // the gates load the point as a quadword
    return {rd32(ram, a + 0), rd32(ram, a + 8), rd32(ram, point + 0), rd32(ram, point + 8)};
}

u32 stage_floor_height(ByteSpan ram, u32 point) { return stage_floor_height_at(ram, stage_point(ram, point)); }
u32 stage_layer_min_height(ByteSpan ram, u32 point, u32 layer) {
    return stage_layer_min_height_at(ram, stage_point(ram, point), layer);
}

u32 stage_min_height_56(ByteSpan ram, u32 point) {
    if (rd32(ram, kCollisionOff) == 1) return rd32(ram, 0x356C44);  // +max float, no query
    const u32 a = stage_layer_min_height(ram, point, 5);
    const u32 b = stage_layer_min_height(ram, point, 6);
    return ee::compare(b, a) < 0 ? b : a;  // c.lt.s f0, f20: NaN keeps layer 5's value
}
u32 stage_layer_max_height(ByteSpan ram, u32 point, u32 layer) {
    return stage_layer_max_height_at(ram, stage_point(ram, point), layer);
}
u32 stage_max_height_floor_1_4(ByteSpan ram, u32 point) {
    if (rd32(ram, kCollisionOff) == 1) return 0;  // mtc1 $zero, $f20: no query
    u32 best = stage_floor_height(ram, point);
    const u32 l1 = stage_layer_max_height(ram, point, 1);
    if (ee::compare(best, l1) < 0) best = l1;  // c.lt.s f20, f21
    const u32 l4 = stage_layer_max_height(ram, point, 4);
    if (ee::compare(best, l4) < 0) best = l4;  // c.lt.s f20, f0
    return best;
}
u32 stage_object_height(std::span<u8> ram, u32 out, u32 point, u32 mask) {
    return stage_object_height_at(ram, out, stage_point(ram, point), mask);
}

} // namespace t4r::fight
