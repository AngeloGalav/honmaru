// Differential tests for the broad phase 0x1952B0 (t4r::fight::scene_circle_query, core/fight/body.cpp):
// synthetic scenes (grids, groups, nested grids, loose objects; no game data), and the real stage of
// the user's own mid-fight save state when T4R_FIGHT_STATE names one. Facts only
// (docs/specs/juggle_walls.md §5.6).

#include "harness.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

#include "base/ee_float.h"
#include "fight/body.h"

namespace t4r::diff {

namespace {

constexpr u32 kScenes = 0x2C6E88, kList = 0x2C5600, kListBytes = 0x820;
constexpr u32 kPool = 0x40000, kPoolEnd = 0xA0000, kQuery = 0x30000;

u32 fb(float v) { return t4r::ee::from_host(v); }

// A bump allocator over the synthetic area, filled with noise first.
struct World {
    Ee& ee;
    Rng& r;
    bool lattice = false; // exact grid-aligned values, so the comparisons meet their ties
    u32 at = kPool;
    std::vector<u32> objects;
    float side = 0;
    u32 take(u32 n) {
        const u32 a = at;
        at += (n + 15) & ~15u;
        if (at > kPoolEnd)
            throw std::runtime_error("synthetic world too large");
        return a;
    }
    void matrix(u32 a) {
        if (lattice) {
            for (u32 k = 0; k < 16; k++)
                ee.w32(a + 4 * k, k % 5 == 0 ? 0x3F800000u : 0u);
            return;
        }
        const float t = r.uniform(0, 6.2831853f), c = std::cos(t), s = std::sin(t);
        const float m[16] = {c, 0, -s, 0, 0, 1, 0, 0, s, 0, c, 0, r.uniform(-300, 300), r.uniform(-20, 20),
                             r.uniform(-300, 300), 1};
        for (u32 k = 0; k < 16; k++)
            ee.w32(a + 4 * k, r.chance(0.02) ? fb(r.uniform(-2, 2)) : fb(m[k]));
    }
    // A ring of nodes {object, next} closing on `head` (whose +4 is the first node).
    void ring(u32 head, const std::vector<u32>& members) {
        u32 prev = head;
        for (u32 o : members) {
            const u32 n = take(8);
            ee.w32(n, o);
            ee.w32(prev + 4, n);
            prev = n;
        }
        ee.w32(prev + 4, head);
    }
    u32 grid(int depth) {
        const bool big = depth == 0 && r.chance(0.05);
        const s32 nx = s32(big ? r.range(6, 9) : r.range(1, depth ? 3 : 5));
        const s32 nz = s32(big ? r.range(6, 9) : r.range(1, depth ? 3 : 5));
        const bool crowd = big;
        const u32 g = take(0xC + 0x1C * u32(nx * nz));
        ee.w32(g, u32(nx));
        ee.w32(g + 4, u32(nz));
        const float sd = lattice ? float(32 << r.range(0, 3)) : r.uniform(40, 400);
        if (depth == 0)
            side = sd;
        ee.w32(g + 8, fb(sd));
        for (s32 i = 0; i < nx * nz; i++) {
            const u32 cell = g + 0xC + 0x1C * u32(i);
            std::vector<u32> members;
            const int n = crowd ? int(r.range(4, 8)) : int(r.range(0, 4));
            for (int k = 0; k < n; k++)
                members.push_back(!objects.empty() && r.chance(0.2) ? objects[r.range(0, u32(objects.size() - 1))]
                                                                     : object(depth));
            if (members.empty())
                ee.w32(cell, inert()); // an empty ring visits the cell's own first word
            ring(cell, members);
        }
        return g;
    }
    u32 inert() {
        const u32 o = take(0x80);
        ee.w32(o + 0x44, 0);
        return o;
    }
    u32 object(int depth) {
        static constexpr u32 kTypes[] = {2, 3, 9, 6, 6, 9, 0, 1, 7, 4, 5};
        u32 type = kTypes[r.range(0, depth >= 2 ? 8 : 10)];
        const u32 o = take(0x80);
        for (u32 b = 0; b < 0x80; b += 4)
            ee.w32(o + b, u32(r.range(0, 0xFFFFFFFF)));
        matrix(o);
        ee.w32(o + 0x40, type);
        ee.w8(o + 0x5C, u8(r.range(0, 255)));
        if (type == 4) {
            const u32 head = take(8);
            ee.w32(head, inert());
            std::vector<u32> members;
            for (int k = int(r.range(1, 3)); k > 0; k--)
                members.push_back(object(depth + 1));
            ring(head, members);
            ee.w32(o + 0x44, head);
        } else if (type == 5) {
            ee.w32(o + 0x44, grid(depth + 1));
        } else {
            ee.w32(o + 0x44, r.chance(0.05) ? 0u : u32(r.range(1, 0xFFFFFFFF)));
        }
        objects.push_back(o);
        return o;
    }
    u32 loose() {
        const u32 holder = take(0x80), n = r.range(0, 6), arr = take(0x80 * n);
        ee.w32(holder + 0x3C, n);
        ee.w32(holder + 0x40, arr);
        for (u32 k = 0; k < n; k++) {
            const u32 o = arr + 0x80 * k;
            for (u32 b = 0; b < 0x80; b += 4)
                ee.w32(o + b, u32(r.range(0, 0xFFFFFFFF)));
            ee.w8(o + 0x5C, u8(r.range(0, 255)));
            if (lattice) {
                ee.w32(o + 0x60, fb(16.0f * float(s32(r.range(0, 40)) - 20)));
                ee.w32(o + 0x68, r.chance(0.5) ? 0u : fb(16.0f * float(s32(r.range(0, 40)) - 20)));
                ee.w32(o + 0x6C, fb(16.0f * float(r.range(0, 12))));
            } else {
                ee.w32(o + 0x60, fb(r.uniform(-500, 500)));
                ee.w32(o + 0x68, fb(r.uniform(-500, 500)));
                ee.w32(o + 0x6C, fb(r.uniform(0, 200)));
            }
        }
        return holder;
    }
};

bool same(Ee& ee, const std::vector<u8>& ours, u32 from, u32 to) {
    return std::memcmp(ee.host_ptr(from, to - from), ours.data() + from, to - from) == 0;
}

void query(Rng& r, u32 (&t)[4], u32& rho, float span) {
    t[0] = fb(r.uniform(-span, span));
    t[1] = r.chance(0.8) ? 0u : fb(r.uniform(-50, 50));
    t[2] = fb(r.uniform(-span, span));
    t[3] = r.chance(0.9) ? 0x3F800000u : fb(r.uniform(-2, 2));
    rho = fb(r.chance(0.1) ? r.uniform(0, 3000) : r.chance(0.1) ? 1e5f : r.uniform(0, 250));
}

void put_query(Ee& ee, Rng& r, const u32 (&t)[4], u32 rho) {
    for (u32 b = 0; b < 0x80; b += 4)
        ee.w32(kQuery + b, u32(r.range(0, 0xFFFFFFFF)));
    for (u32 k = 0; k < 4; k++)
        ee.w32(kQuery + 0x30 + 4 * k, t[k]);
    ee.w32(kQuery + 0x40, rho);
    ee.w32(kQuery + 0x70, 2);
}

} // namespace

DIFF_TEST(fight_scene_circle_query, "fn_001952B0 vs t4r::fight::scene_circle_query (synthetic scenes)") {
    ctx.iterations = std::max(ctx.iterations, 3000);
    std::vector<u8> ours(Ee::kRamSize);
    u64 listed = 0, capped = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        World w{ee, r};
        w.lattice = r.chance(0.3);
        for (u32 b = kList; b < kList + kListBytes; b += 4)
            ee.w32(b, u32(r.range(0, 0xFFFFFFFF)));
        const u32 scene = r.range(0, 2);
        const u32 root = w.take(0x80);
        w.matrix(root);
        ee.w32(root + 0x44, w.grid(0));
        ee.w32(kScenes + 12 * scene, w.loose());
        ee.w32(kScenes + 12 * scene + 8, root);
        u32 t[4], rho;
        query(r, t, rho, 900);
        if (w.lattice) { // x and the radius on quarters of a cell
            const float q = w.side / 4;
            t[0] = fb(q * float(s32(r.range(0, 80)) - 40));
            t[1] = 0;
            // z on sixteenths of a cell: a z just past the reach of an edge cell reaches its corner test.
            t[2] = r.chance(0.3) ? 0u : fb(q / 4 * float(s32(r.range(0, 320)) - 160));
            t[3] = 0x3F800000;
            rho = fb(q * float(r.range(0, 12)));
        }
        put_query(ee, r, t, rho);
        std::memcpy(ours.data(), ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        fight::scene_circle_query(std::span<u8>(ours), scene, t, rho);
        ee.call(0x1952B0, {Arg::integer(scene), Arg::ptr(kQuery)});
        const u32 n = ee.r32(kList + 0x814);
        listed += n;
        capped += n == 0xFF;
        ctx.check(same(ee, ours, kList, kList + kListBytes) && same(ee, ours, kPool, kPoolEnd) &&
                      same(ee, ours, kScenes, kScenes + 36),
                  "iteration " + std::to_string(it) + ": list or objects differ (count orig " + std::to_string(n) +
                      " ours " + std::to_string(rd32(ours, kList + 0x814)) + ")");
    }
    ctx.note("entries listed " + std::to_string(listed) + ", queries hitting the 255 cap " + std::to_string(capped));
}

DIFF_TEST(scene_loose_objects, "fn_001951C8 vs t4r::fight::scene_loose_objects") {
    constexpr u32 kFull = 0x2C6000, kHold = 0x4000, kArr = 0x5000, kQ = 0x6000;
    auto fb = [](float f) { u32 v; std::memcpy(&v, &f, 4); return v; };
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 n = u32(r.range(0, 6));
        for (u32 a = kArr; a < kArr + 6 * 0x80; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < n; k++) {  // lattice positions so the ties meet exactly
            const u32 o = kArr + 0x80 * k;
            ee.w8(o + 0x5C, u8(r.range(0, 3)));
            ee.w32(o + 0x60, fb(16.0f * float(s32(r.range(-20, 20)))));
            ee.w32(o + 0x68, fb(16.0f * float(s32(r.range(-20, 20)))));
            ee.w32(o + 0x6C, fb(16.0f * float(r.range(0, 12))));
        }
        ee.w32(kHold + 0x3C, n);
        ee.w32(kHold + 0x40, kArr);
        ee.w32(kQ + 0x30, fb(16.0f * float(s32(r.range(-20, 20)))));
        ee.w32(kQ + 0x38, fb(16.0f * float(s32(r.range(-20, 20)))));
        ee.w32(kQ + 0x40, fb(16.0f * float(r.range(0, 24))));
        for (u32 a = kList; a < kList + kListBytes; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(kList + 0x814, 0);  // the broad phase leaves the list empty; this walk appends
        ee.w32(kList + 0x7F8, kList);
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original writes the list
        const u64 orig = ee.call(0x001951C8, {Arg::ptr(kHold), Arg::ptr(kQ)}).v0.lo;
        std::vector<u8> port(kFull);
        std::copy(base.begin(), base.end(), port.begin());
        const u32 ours = fight::scene_loose_objects(port, kHold, kQ);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "v0"; });
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(scene_holder_object, "fn_00209E58 vs t4r::fight::scene_holder_object") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 s = u32(ctx.rng.range(0, 64));
        ee.w32(0x2C6E88 + 12 * s, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                                  (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        std::vector<u8> ram(0x2C8000);  // the window reaches the last scene entry
        ee.read_bytes(0, ram.data(), ram.size());
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00209E58, {Arg::integer(s)}).v0.lo);
        ctx.sample();
        ctx.expect_eq(orig, fight::scene_holder_object(ByteSpan(ram), s), [&] { return "holder"; });
    }
}

DIFF_TEST(scene_root_object, "fn_00209E38 vs t4r::fight::scene_root_object") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 s = u32(ctx.rng.range(0, 64));
        ee.w32(0x2C6E88 + 12 * s + 8, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                                      (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        std::vector<u8> ram(0x2C8000);  // the window reaches the last scene entry
        ee.read_bytes(0, ram.data(), ram.size());
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00209E38, {Arg::integer(s)}).v0.lo);
        ctx.sample();
        ctx.expect_eq(orig, fight::scene_root_object(ByteSpan(ram), s), [&] { return "root"; });
    }
}

DIFF_TEST(fight_scene_circle_query_stage, "fn_001952B0 vs t4r::fight::scene_circle_query (the save state's stage)") {
    const char* path = std::getenv("T4R_FIGHT_STATE");
    std::vector<u8> state(Ee::kRamSize);
    std::ifstream in(path ? path : "", std::ios::binary);
    if (!path || !in.read(reinterpret_cast<char*>(state.data()), std::streamsize(state.size()))) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a mid-fight EE RAM image");
        return;
    }
    ctx.iterations = std::max(ctx.iterations, 1000);
    std::vector<u8> ours(Ee::kRamSize);
    u64 listed = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        ee.reset();
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        u32 t[4], rho;
        query(r, t, rho, 6000);
        put_query(ee, r, t, rho);
        std::memcpy(ours.data(), ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        fight::scene_circle_query(std::span<u8>(ours), 0, t, rho);
        ee.call(0x1952B0, {Arg::integer(0), Arg::ptr(kQuery)});
        listed += ee.r32(kList + 0x814);
        ctx.check(same(ee, ours, 0, 0x1FF0000), "iteration " + std::to_string(it) + ": RAM differs");
    }
    ctx.note("entries listed " + std::to_string(listed));
}

} // namespace t4r::diff
