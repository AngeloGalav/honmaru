// Differential tests for the AI wall scan 0x1B9898 (t4r::fight::ai_wall_scan) and its entry
// test 0x1B96E8 (t4r::fight::wall_entry_test), core/fight/body.cpp. Synthetic scenes only: a
// loose-object holder whose objects are wall records (types 3 and 9) with structured quads
// facing the fighter plus noise entries, so the plane gate, the line/plane intersection and
// the quad test all run. Noise normals are kept non-degenerate: the atan2 wrapper's errno
// write on atan2(0, 0) is not ported (docs/specs/sdk_libm.md). Facts in docs/specs/ai.md.

#include "harness.h"

#include <cmath>
#include <cstring>
#include <vector>

#include "base/ee_float.h"
#include "fight/body.h"

namespace t4r::diff {

namespace {

constexpr u32 kScenes = 0x2C6E88, kList = 0x2C5600;
constexpr u32 kPool = 0x40000, kPoolEnd = 0xA0000;
constexpr u32 kSelf = 0x300000, kAi = 0x301000;
constexpr u32 kCompare = 0x367000; // the interpreter's stack sits far above this

u32 fb(float v) { return t4r::ee::from_host(v); }

void noise_at(Ee& ee, Rng& r, u32 a, u32 n) {
    for (u32 b = 0; b < n; b += 4)
        ee.w32(a + b, u32(r.range(0, 0xFFFFFFFF)));
}

struct World {
    Ee& ee;
    Rng& r;
    float px = 0, pz = 0, facing = 0;
    u32 at = kPool;
    u64 walls = 0; // structured walls planted
    u32 take(u32 n) {
        const u32 a = at;
        at += (n + 15) & ~15u;
        if (at > kPoolEnd)
            throw std::runtime_error("synthetic world too large");
        return a;
    }
    // A wall entry record at `e`: a quad centred on the fighter's eye line at distance d,
    // its normal facing the fighter, corners wound so the original's edge test accepts the
    // centre. With `plain` the record is noise instead, minus degenerate normals.
    void wall(u32 e, bool plain) {
        noise_at(ee, r, e, 0x50);
        for (const u32 off : {0x40u, 0x48u}) // keep the normal's x and z away from zero
            if ((ee.r32(e + off) & 0x7F800000u) == 0)
                ee.w32(e + off, fb(1.0f));
        if (!plain) {
            const float th = facing - float(r.range(0, 7)) * 0.7853982f; // one of the eight
            // d = 0 puts a corner exactly in the fighter's vertical line: the gate product hits 0.
            const float d = r.chance(0.12) ? 0.0f : r.uniform(60, 1400), w = r.uniform(200, 600),
                      h = r.uniform(150, 400);
            const float ux = std::sin(th), uz = std::cos(th);  // fighter -> wall
            const float vx = std::cos(th), vz = -std::sin(th); // in-plane horizontal
            const float cx = px + d * ux, cz = pz + d * uz;    // centre, at the raised height
            auto corner = [&](u32 off, float a, float y) {     // a = +-w along v
                ee.w32(e + off + 0, fb(cx + a * vx));
                ee.w32(e + off + 4, fb(100.0f + y));
                ee.w32(e + off + 8, fb(cz + a * vz));
                ee.w32(e + off + 12, fb(r.uniform(-2, 2)));
            };
            corner(0x00, w, -h); // corner 0: +w, down (the plane point)
            corner(0x10, w, h);  // corner 1: same side, up
            corner(0x20, -w, h); // corner 2: across, up
            corner(0x30, -w, -h);// corner 3: across, down
            ee.w32(e + 0x40, fb(ux)); // normal data: the plane normal is -(x, ., z)
            ee.w32(e + 0x48, fb(uz));
            walls++;
        }
    }
    // A listed object: type 3 or 9 with a sublist of wall entries, or another type.
    void object(u32 arr, u32 k) {
        const u32 o = arr + 0x80 * k;
        noise_at(ee, r, o, 0x80);
        ee.w8(o + 0x5C, 1); // the broad phase lists it when its circle meets the query
        const float th = r.uniform(-3.15f, 3.15f), d = r.uniform(0, 1300);
        ee.w32(o + 0x60, fb(px + d * std::sin(th)));
        ee.w32(o + 0x68, fb(pz + d * std::cos(th)));
        ee.w32(o + 0x6C, fb(r.uniform(0, 400)));
        const u32 id = r.chance(0.75) ? u32(r.range(0, 1) ? 3 : 9)
                                      : u32(r.chance(0.5) ? r.range(0, 7) : r.range(0xB, 0x40));
        ee.w32(o + 0x40, id);
        const u32 owner = take(0x80);
        noise_at(ee, r, owner, 0x80);
        if (r.chance(0.5))
            ee.w32(owner + 0x6C, 0);
        ee.w32(o + 0x58, r.chance(0.1) ? 0u : owner);
        if (id != 3 && id != 9)
            return;
        const u32 sub = take(0x30 + 6 * 0x50);
        noise_at(ee, r, sub, 0x30 + 6 * 0x50);
        const s32 count = s32(r.range(0, 5));
        const u32 cnt_at = id == 3 ? 0x10u : 0x0u, base = id == 3 ? 0x20u : 0x10u;
        ee.w32(sub + cnt_at, u32(count));
        ee.w32(o + 0x44, sub);
        for (s32 i = 0; i < count; i++)
            wall(sub + base + 0x50 * u32(i), r.chance(0.4));
    }
    void scene() {
        const u32 root = take(0x80);
        for (u32 k = 0; k < 16; k++)
            ee.w32(root + 4 * k, k % 5 == 0 ? 0x3F800000u : 0u); // identity
        const u32 g = take(0xC + 0x1C);
        ee.w32(g, 1);
        ee.w32(g + 4, 1);
        ee.w32(g + 8, fb(400));
        const u32 inert = take(0x80); // the empty cell's ring visits its own first word
        ee.w32(inert + 0x44, 0);
        ee.w32(g + 0xC, inert);
        ee.w32(g + 0xC + 4, g + 0xC);
        ee.w32(root + 0x44, g);
        const u32 holder = take(0x80), n = u32(r.range(1, 5)), arr = take(0x80 * n);
        ee.w32(holder + 0x3C, n);
        ee.w32(holder + 0x40, arr);
        for (u32 k = 0; k < n; k++)
            object(arr, k);
        ee.w32(kScenes, holder);
        ee.w32(kScenes + 8, root);
    }
};

bool same(Ee& ee, const std::vector<u8>& ours) {
    return std::memcmp(ee.host_ptr(0, kCompare), ours.data(), kCompare) == 0;
}

} // namespace

DIFF_TEST(fight_ai_wall_scan_1b9898, "fn_001B9898 vs t4r::fight::ai_wall_scan") {
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> ours(kCompare);
    u64 hit_iters = 0, mark_iters = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        World w{ee, r};
        w.px = r.uniform(-800, 800);
        w.pz = r.uniform(-800, 800);
        w.facing = r.uniform(-3.14f, 3.14f);
        noise_at(ee, r, kList, 0x820); // stale list, end and centre words (0x2C5040's table stays)
        noise_at(ee, r, kAi, 0x600);
        noise_at(ee, r, kSelf, 0x40);
        ee.w32(kSelf + 0x20, fb(w.facing));
        ee.w32(kSelf + 0xE00, fb(w.px));
        ee.w32(kSelf + 0xE04, fb(r.uniform(-200, 200)));
        ee.w32(kSelf + 0xE08, fb(w.pz));
        ee.w32(kSelf + 0xE0C, fb(r.uniform(-2, 2)));
        w.scene();
        std::memcpy(ours.data(), ee.host_ptr(0, kCompare), kCompare);
        fight::ai_wall_scan(std::span<u8>(ours), kSelf, kAi);
        ee.call(0x001B9898, {Arg::ptr(kSelf), Arg::ptr(kAi)});
        u32 slots = 0;
        for (u32 s7 = 0; s7 < 2; s7++)
            for (u32 s5 = 0; s5 < 8; s5++)
                slots |= ee.r32(kAi + 0x3CC + 0x20 * s7 + 4 * s5);
        hit_iters += slots != 0;
        mark_iters += ee.r32(kAi + 0x414) != 0;
        ctx.check(same(ee, ours), "iteration " + std::to_string(it) + ": RAM differs");
    }
    ctx.note("iterations with a filled slot " + std::to_string(hit_iters) + "/" +
             std::to_string(ctx.iterations) + ", with the 0x414 mark " + std::to_string(mark_iters));
}

DIFF_TEST(fight_ai_wall_entry_1b96e8, "fn_001B96E8 vs t4r::fight::wall_entry_test") {
    ctx.iterations = std::min(ctx.iterations, 600);
    std::vector<u8> ours(kCompare);
    u64 nonzero = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        World w{ee, r};
        w.px = r.uniform(-800, 800);
        w.pz = r.uniform(-800, 800);
        w.facing = r.uniform(-3.14f, 3.14f);
        const u32 pos = 0x50000, centre = 0x50010, entry = 0x50020;
        w.wall(entry, r.chance(0.5));
        ee.w32(pos + 0, fb(w.px));
        ee.w32(pos + 4, fb(r.uniform(-200, 200)));
        ee.w32(pos + 8, fb(w.pz));
        ee.w32(pos + 12, fb(r.uniform(-2, 2)));
        const float th = w.facing - float(r.range(0, 7)) * 0.7853982f, rho = r.uniform(100, 4000);
        ee.w32(centre + 0, fb(w.px + rho * std::sin(th)));
        ee.w32(centre + 4, fb(r.uniform(-200, 200)));
        ee.w32(centre + 8, fb(w.pz + rho * std::cos(th)));
        ee.w32(centre + 12, fb(r.uniform(-2, 2)));
        std::memcpy(ours.data(), ee.host_ptr(0, kCompare), kCompare);
        const u32 mine = fight::wall_entry_test(std::span<u8>(ours), pos, centre, entry);
        const u64 orig = ee.call(0x001B96E8, {Arg::ptr(pos), Arg::ptr(centre), Arg::ptr(entry)}).v0.lo;
        nonzero += u32(orig) != 0;
        ctx.check(u32(orig) == mine && same(ee, ours),
                  "iteration " + std::to_string(it) + ": v0 " + std::to_string(orig) + " vs " +
                      std::to_string(mine));
    }
    ctx.note("non-zero results " + std::to_string(nonzero) + "/" + std::to_string(ctx.iterations));
}

} // namespace t4r::diff
