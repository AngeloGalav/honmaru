// Differential tests for the fighter body against the stage (core/fight/body.cpp) against the
// original. Synthetic stages and states, no game data. Facts only (docs/specs/juggle_walls.md).

#include "harness.h"

#include <cmath>
#include <vector>

#include "base/ee_float.h"
#include "fight/body.h"
#include "fight/demo.h"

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

namespace {

// A random rotation (rows) with a translation in row 3, as host floats.
void random_frame(Rng& r, float m[16], float spread) {
    float q[4];
    float n = 0;
    for (float& v : q) {
        v = r.uniform(-1, 1);
        n += v * v;
    }
    n = std::sqrt(n);
    for (float& v : q)
        v /= n;
    const float w = q[0], x = q[1], y = q[2], z = q[3];
    const float rot[9] = {1 - 2 * (y * y + z * z), 2 * (x * y + w * z),     2 * (x * z - w * y),
                          2 * (x * y - w * z),     1 - 2 * (x * x + z * z), 2 * (y * z + w * x),
                          2 * (x * z + w * y),     2 * (y * z - w * x),     1 - 2 * (x * x + y * y)};
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 3; k++)
            m[4 * i + k] = rot[3 * i + k];
        m[4 * i + 3] = 0;
    }
    for (int k = 0; k < 3; k++)
        m[12 + k] = r.uniform(-spread, spread);
    m[15] = 1;
}

} // namespace

DIFF_TEST(fight_body_two_bone_ik, "fn_00186D78 vs t4r::fight::body_two_bone_ik") {
    ctx.iterations = std::max(ctx.iterations, 8000);
    std::vector<u8> ram(0x400000);
    constexpr u32 X = 0x30000, M = 0x30040, N = 0x30080, T = 0x300C0;
    int reach = 0, far = 0, near = 0, flat = 0, aligned = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto f = [](float v) { return t4r::ee::from_host(v); };
        float x[16], m[16], n[16];
        const bool ident = r.chance(0.5);
        random_frame(r, x, 200);
        if (ident)
            for (int i = 0; i < 16; i++)
                x[i] = (i % 5 == 0) ? 1.0f : 0.0f;
        random_frame(r, m, 30);
        random_frame(r, n, 30);
        if (r.chance(0.04)) // a degenerate upper frame: V vanishes
            for (int i = 0; i < 8; i++)
                m[i] = 0;
        for (int i = 0; i < 16; i++) {
            if (r.chance(0.02))
                m[i] = r.uniform(-2, 2);
            if (r.chance(0.02))
                n[i] = r.uniform(-2, 2);
        }
        const float a = r.chance(0.1) ? 0.0f : r.uniform(5, 60);
        const float b = r.chance(0.3) ? a + r.uniform(-0.01f, 0.01f) : r.uniform(5, 60);
        // The target, as an offset from M's origin in X's frame.
        float d[3];
        const int kind = int(r.range(0, 9));
        if (kind == 0) { // on top of M's origin
            for (float& v : d)
                v = r.chance(0.5) ? 0.0f : r.uniform(-0.001f, 0.001f);
        } else if (kind == 1) { // along the upper bone's current axis (the cross product vanishes)
            const float ct = 1.0f, k = r.uniform(-1.5f, 1.5f) * (a + b);
            (void)ct;
            for (int i = 0; i < 3; i++)
                d[i] = k * m[i];
        } else {
            const float len = (kind == 2) ? r.uniform(1.0f, 1.2f) * (a + b) : r.uniform(0, 1.05f) * (a + b);
            float u[3], nn = 0;
            for (float& v : u) {
                v = r.uniform(-1, 1);
                nn += v * v;
            }
            nn = std::sqrt(nn) + 1e-6f;
            for (int i = 0; i < 3; i++)
                d[i] = u[i] / nn * len;
        }
        float t[4] = {x[12], x[13], x[14], r.uniform(-2, 2)};
        for (int i = 0; i < 3; i++)
            for (int k = 0; k < 3; k++)
                t[k] += (m[12 + i] + d[i]) * x[4 * i + k];
        for (int i = 0; i < 16; i++) {
            ee.w32(X + 4 * i, f(x[i]));
            ee.w32(M + 4 * i, f(m[i]));
            ee.w32(N + 4 * i, f(n[i]));
        }
        for (int k = 0; k < 4; k++)
            ee.w32(T + 4 * k, f(t[k]));
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(X, ram.data() + X, 0x100);
        const u32 flag = r.chance(0.5) ? 1u : 0u;
        ee.call(0x186D78, {Arg::integer(X), Arg::integer(M), Arg::integer(N), Arg::integer(T), Arg::integer(flag),
                           Arg::fbits(f(a)), Arg::fbits(f(b))});
        fight::body_two_bone_ik(ram, X, M, N, T, flag, f(a), f(b));
        for (u32 k = 0; k < 0x100; k += 4) {
            const u32 o = ee.r32(X + k), p = rd32(ram, X + k);
            if (o != p) {
                ctx.expect_eq(u64(o), u64(p), [&] {
                    char s[96];
                    snprintf(s, sizeof s, "word @0x%X (kind %d flag %u a %g b %g)", X + k, kind, flag, a, b);
                    return std::string(s);
                });
                break;
            }
        }
        const float dl = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (dl * dl < 1e-5f)
            flat++;
        else if (kind == 1)
            aligned++;
        else if (dl >= a + b)
            far++;
        else if (dl <= std::fabs(a - b))
            near++;
        else
            reach++;
    }
    ctx.note("reachable " + std::to_string(reach) + ", beyond " + std::to_string(far) + ", within |a-b| " +
             std::to_string(near) + ", on the origin " + std::to_string(flat) + ", along the bone " +
             std::to_string(aligned));
}

DIFF_TEST(fight_body_layer_clamp, "fn_001B9398 vs t4r::fight::body_layer_clamp") {
    ctx.iterations = std::max(ctx.iterations, 4000);
    std::vector<u8> ram(0x2000000);
    constexpr u32 kP[2] = {0x2A95B0, 0x2AA4D0};
    int linked = 0, bumped = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto f = [](float v) { return t4r::ee::from_host(v); };
        const float cx = r.uniform(-500, 500), cz = r.uniform(-500, 500), y = r.uniform(-100, 100);
        ee.w32(0x356C08, r.chance(0.05) ? 1u : 0u);
        square_cell(ee, r, kCeilCell, cx, cz, y + r.uniform(-60, 60), r.uniform(20, 400));
        ee.w32(0x1B3D770 + 8 * 5, r.chance(0.1) ? 0u : 1u);
        ee.w32(0x1B3D770 + 8 * 5 + 4, kLayerArray);
        ee.w32(kLayerArray, kCeilCell);
        ee.w32(0x356BF0, 0x7F7FFFFF);
        ee.w32(0x2A8BF8, r.chance(0.5) ? 7u : u32(r.range(0, 9)));
        ee.w32(0x2AF5A8, u32(r.range(0, 200)));
        for (u32 p : kP) {
            ee.w32(p + 0x14C, r.chance(0.6) ? 0u : u32(r.range(1, 3)));
            ee.w8(p + 0x188, r.chance(0.3) ? 0 : 1);
            ee.w32(p + 0x4C, r.chance(0.7) ? 0u : 1u);
            ee.w8(p + 0x19D, u8(r.range(0, 2)));
            ee.w32(p + 0x654, f(r.chance(0.3) ? 0.0f : r.uniform(-30, 30)));
            ee.w32(p + 0xE00, f(cx + r.uniform(-30, 30)));
            ee.w32(p + 0xE04, f(y + r.uniform(-60, 60)));
            ee.w32(p + 0xE08, f(cz + r.uniform(-30, 30)));
        }
        std::fill(ram.begin(), ram.end(), u8(0));
        const std::pair<u32, u32> regions[] = {{kFloorCell, 0x4000}, {0x1B3D700, 0x100}, {0x355400, 0x200},
                                               {0x356B00, 0x200}, {0x2A8BF8, 4}, {0x2AF5A8, 4}, {0x2A95B0, 0x1E40}};
        for (auto [at, len] : regions)
            ee.read_bytes(at, ram.data() + at, len);
        ee.call(0x1B9398, {Arg::integer(kP[0]), Arg::integer(kP[1])});
        fight::body_layer_clamp(ram, kP[0], kP[1]);
        for (auto [at, len] : {std::pair<u32, u32>{0x2A95B0, 0x1E40}, {0x2AF5A8, 4}}) {
            for (u32 k = 0; k < len; k += 4) {
                const u32 o = ee.r32(at + k), m = rd32(ram, at + k);
                if (o != m) {
                    ctx.expect_eq(u64(o), u64(m), [&] {
                        char t[48];
                        snprintf(t, sizeof t, "word @0x%X", at + k);
                        return std::string(t);
                    });
                    break;
                }
            }
        }
        linked += (ee.r16(kP[0] + 0x14C) || ee.r16(kP[1] + 0x14C)) && ee.r8(kP[0] + 0x188) && ee.r8(kP[1] + 0x188);
        bumped += ee.r32(0x2AF5A8) == 0x78;
    }
    ctx.note("linked " + std::to_string(linked) + ", 120-frame word set " + std::to_string(bumped));
}

// The hook of the 0x1B8C18 port: the unported 0x1AC4F0 runs as the original does, in the
// interpreter, nested below the port's frame (the original's own frame is 0x40 bytes); its one
// writable word, 0x2AF5A8, is copied back into the port's RAM.
Ee* s_layer5_ee = nullptr;
std::span<u8> s_layer5_ram;

u32 layer5_call(std::span<u8>, u32 addr, const u32* a, u32 n) {
    std::vector<Arg> args;
    for (u32 i = 0; i < n; i++)
        args.push_back(Arg::integer(s64(s32(a[i]))));
    const u32 r = u32(s_layer5_ee->call_nested(addr, args, Ee::kStackTop - 0x40).v0.lo);
    s_layer5_ee->read_bytes(0x2AF5A8, s_layer5_ram.data() + 0x2AF5A8, 4);
    return r;
}

DIFF_TEST(body_step_history_shift,
          "fn_001896E0 vs t4r::fight::body_step_history_shift") {
    std::vector<u8> ram(0x2000000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 F = 0x340000, ctrl = 0x341000, m = 0x342000;  // outside .text
        const u32 side = u32(ctx.rng.range(0, 1));
        ee.w16(F + 0x3C, u16(side));
        ee.w32(F + 0xF08, ctrl);
        ee.w32(ctrl + 0x18C, m);
        for (u32 a = m; a < m + 0xC00; a += 4)  // the motion blocks
            if (ctx.rng.chance(0.6)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1CE6600; a < 0x1CE6F00; a += 4)  // the state and the A table
            if (ctx.rng.chance(0.6)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        // The port's image: every region the shift reads, copied before the call.
        std::fill(ram.begin(), ram.end(), u8(0));
        const std::pair<u32, u32> regions[] = {
            {F, 0xF10}, {ctrl + 0x18C, 4}, {m, 0xC00}, {0x1CE6600, 0x900}};
        for (auto [at, len] : regions)
            ee.read_bytes(at, ram.data() + at, len);
        const u64 orig = ee.call(0x001896E0, {Arg::ptr(F)}).v0.lo;
        const u64 got = fight::body_step_history_shift(ram, F);
        ctx.expect_eq(orig, got, [&] { return "return"; });
        for (auto [at, len] : {std::pair<u32, u32>{0x1CE6600, 0x900}}) {
            for (u32 k = 0; k < len; k++) {
                const u8 o = ee.r8(at + k), b = ram[at + k];
                if (o != b) {
                    ctx.expect_eq(u64(o), u64(b),
                                  [&] { return "byte @" + std::to_string(at + k); });
                    break;
                }
            }
        }
    }
}

DIFF_TEST(body_layer5_clamp, "fn_001B8C18 vs t4r::fight::body_layer5_clamp") {
    ctx.iterations = std::max(ctx.iterations, 4000);
    std::vector<u8> ram(0x2000000);
    s_layer5_ram = ram;
    constexpr u32 F = 0x2A95B0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        s_layer5_ee = &ee;
        Rng& r = ctx.rng;
        auto fv = [](float v) { return t4r::ee::from_host(v); };
        const float cx = r.uniform(-500, 500), cz = r.uniform(-500, 500), y = r.uniform(-100, 100);
        ee.w32(0x356C08, r.chance(0.05) ? 1u : 0u);
        square_cell(ee, r, kCeilCell, cx, cz, y + r.uniform(-60, 60), r.uniform(20, 400));
        ee.w32(0x1B3D770 + 8 * 5, r.chance(0.1) ? 0u : 1u);
        ee.w32(0x1B3D770 + 8 * 5 + 4, kLayerArray);
        ee.w32(kLayerArray, kCeilCell);
        ee.w32(0x356BF0, 0x7F7FFFFF);
        ee.w32(0x2A8BF8, r.chance(0.5) ? 7u : u32(r.range(0, 9)));
        ee.w32(0x2AF5A8, u32(r.range(0, 200)));
        ee.w32(F + 0x4C, r.chance(0.7) ? 0u : 1u);
        ee.w8(F + 0x19D, u8(r.range(0, 2)));
        ee.w32(F + 0x654, fv(r.chance(0.3) ? 0.0f : r.uniform(-30, 30)));
        ee.w32(F + 0xE00, fv(cx));
        ee.w32(F + 0xE04, fv(y + r.uniform(-60, 60)));  // sometimes below the surface, sometimes not
        ee.w32(F + 0xE08, fv(cz));
        std::fill(ram.begin(), ram.end(), u8(0));
        const std::pair<u32, u32> regions[] = {{kFloorCell, 0x4000}, {0x1B3D700, 0x100}, {0x355400, 0x200},
                                               {0x356B00, 0x200}, {0x2A8BF8, 4}, {0x2AF5A8, 4}, {0x2A95B0, 0x1E40}};
        for (auto [at, len] : regions)
            ee.read_bytes(at, ram.data() + at, len);
        ee.call(0x1B8C18, {Arg::integer(F)});
        fight::body_layer5_clamp(ram, F, layer5_call);
        for (auto [at, len] : {std::pair<u32, u32>{0x2A95B0, 0x1E40}, {0x2AF5A8, 4}}) {
            for (u32 k = 0; k < len; k += 4) {
                const u32 o = ee.r32(at + k), m = rd32(ram, at + k);
                if (o != m) {
                    ctx.expect_eq(u64(o), u64(m), [&] {
                        char t[48];
                        snprintf(t, sizeof t, "word @0x%X", at + k);
                        return std::string(t);
                    });
                    break;
                }
            }
        }
        ctx.sample();
    }
}

DIFF_TEST(fight_wall_segment_push, "fn_001B7BB0 vs t4r::fight::wall_segment_push") {
    ctx.iterations = std::max(ctx.iterations, 8000);
    std::vector<u8> ram(0x2000000);
    constexpr u32 F = 0x2A95B0, kRec = 0x44000, kOut = 0x30000;
    int pushed = 0, hits = 0, repeats = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto f = [](float v) { return t4r::ee::from_host(v); };
        const u32 i = u32(r.range(0, 5));
        const float radius = i == 5 ? 225.0f : 150.0f;
        for (u32 k = 0; k < 6; k++)
            ee.w32(0x2AFD58 + 4 * k, f(k == 5 ? 225.0f : 150.0f));
        ee.w32(0x3560D8, 0x7F7FFFFF);
        ee.w32(0x3560DC, 0xFF7FFFFF);
        // A vertical wall quad: centre, direction, half length, bottom and top.
        const float wx = r.uniform(-800, 800), wz = r.uniform(-800, 800);
        const float phi = r.chance(0.3) ? float(r.range(0, 3)) * 1.5707964f : r.uniform(-3.2f, 3.2f);
        const float dx = std::cos(phi), dz = std::sin(phi), L = r.uniform(50, 600);
        const float y0 = r.uniform(-50, 50), y1 = y0 + r.uniform(60, 400);
        float cs[4][3] = {{wx - L * dx, y0, wz - L * dz}, {wx + L * dx, y0, wz + L * dz}, {wx + L * dx, y1, wz + L * dz},
                          {wx - L * dx, y1, wz - L * dz}};
        if (r.chance(0.5))
            std::swap(cs[1], cs[3]);
        for (u32 k = 0; k < 4; k++) {
            ee.w32(kRec + 16 * k + 0, f(cs[k][0]));
            ee.w32(kRec + 16 * k + 4, f(cs[k][1]));
            ee.w32(kRec + 16 * k + 8, f(cs[k][2]));
            ee.w32(kRec + 16 * k + 12, r.chance(0.7) ? f(1.0f) : 0u);
        }
        const float sg = r.chance(0.5) ? 1.0f : -1.0f, ns = r.chance(0.8) ? 1.0f : r.uniform(0.5f, 2.0f);
        const float nx = -dz * sg * ns, nz = dx * sg * ns;
        ee.w32(kRec + 0x40, f(nx));
        ee.w32(kRec + 0x44, f(r.chance(0.8) ? 0.0f : r.uniform(-0.2f, 0.2f)));
        ee.w32(kRec + 0x48, f(nz));
        ee.w32(kRec + 0x4C, 0);
        // The point now (P) and last frame (Q): along the wall, and across its plane.
        const float hx = nx / ns, hz = nz / ns;
        auto put = [&](u32 at, float u, float h) {
            ee.w32(at + 0, f(cs[0][0] + (wx - cs[0][0]) + u * dx + h * hx));
            ee.w32(at + 4, f(r.uniform(-100, 300)));
            ee.w32(at + 8, f(cs[0][2] + (wz - cs[0][2]) + u * dz + h * hz));
            ee.w32(at + 12, r.chance(0.5) ? f(1.0f) : 0u);
        };
        const float u = r.uniform(-1.4f, 1.4f) * L;
        put(kOut, u + r.uniform(-20, 20), r.chance(0.1) ? radius : r.uniform(-120, radius + 40));
        put(F + 0x5B0 + 16 * i, u + r.uniform(-60, 60), r.chance(0.1) ? radius : r.uniform(radius - 40, radius + 200));
        // The fighter: yaw, facing references, the wall-hit fields, the anchor.
        ee.w32(F + 0x20, f(r.uniform(-4.5f, 4.5f)));
        ee.w16(F + 0x152, r.chance(0.5) ? 0 : 1);
        ee.w16(F + 0x14C, r.chance(0.7) ? 0 : 1);
        ee.w8(F + 0x170, r.chance(0.2) ? 10 : u8(r.range(0, 12)));
        ee.w16(F + 0x2B4, u16(r.range(0, 0xFFFF)));
        ee.w32(F + 0x208, f(r.uniform(0, 1.3f)));
        for (u32 k = 0; k < 6; k++)
            ee.w8(F + 0x280 + k, r.chance(0.5) ? 0 : u8(r.range(0, 15)));
        ee.w16(F + 0x290, u16(r.range(0, 0xFFFF)));
        const s16 cnt = s16(r.chance(0.1) ? r.range(-1, 0) : r.range(0, 3));
        ee.w16(F + 0x292, u16(cnt));
        // This wall's angle, as the step computes it (host floats, nearly always exact).
        const float a3 = std::atan2(-hz, hx);
        float w3 = a3 < 0 ? a3 + 6.2831855f : a3;
        const u16 s4 = u16(s16(s32(w3 * 65535.0f / 6.2831855f) + 0x4000));
        const bool rep = r.chance(0.3);
        for (u32 k = 0; k < 4; k++)
            ee.w16(F + 0x294 + 2 * k, rep && r.chance(0.6) ? s4 : u16(r.range(0, 0xFFFF)));
        if (r.chance(0.3)) // face the wall
            ee.w16(F + 0x2B4, u16(s4 + 0x8000 + s32(r.range(-0x3000, 0x3000))));
        if (r.chance(0.25)) {
            // Aim the side angle at one of the flag boundaries (+-2): side = (-yaw - wall - 0x2000) mod 0xFFFF.
            static constexpr s32 kEdges[] = {0x4390, 0xFC6F, 0x3C71, 0x838F, 0x7C71, 0xC38F, 0x390, 0xBC70, 0};
            const s32 target = kEdges[r.range(0, 8)] + s32(r.range(-2, 2));
            const float aw = std::atan2(hz, hx);
            const s32 wall = s32((aw < 0 ? aw + 6.2831855f : aw) * 65535.0f / 6.2831855f);
            s32 yaw = -(target + s16(wall) + 0x2000) % 0xFFFF;
            if (yaw < 0)
                yaw += 0xFFFF;
            ee.w32(F + 0x20, f((float(yaw) + 0.5f) * 6.2831855f / 65535.0f));
            ee.w16(F + 0x152, 0);
            ee.w16(F + 0x2B4, u16(s4 + 0x8000 + s32(r.range(-0x1000, 0x1000))));
        }
        for (u32 k = 0; k < 3; k += 2)
            ee.w32(F + 0xE00 + 4 * k, f(t4r::ee::to_host(ee.r32(kOut + 4 * k)) + r.uniform(-80, 80)));
        ee.w32(F + 0xE04, f(r.uniform(-50, 200)));
        ee.w32(F + 0xE0C, f(1.0f));

        std::fill(ram.begin(), ram.end(), u8(0));
        const std::pair<u32, u32> regions[] = {{kRec, 0x50}, {kOut, 0x10}, {F, 0xF20}, {0x2AFD40, 0x40}, {0x3560D0, 0x10}};
        for (auto [at, len] : regions)
            ee.read_bytes(at, ram.data() + at, len);
        std::vector<u8> before(ram.begin() + F + 0x200, ram.begin() + F + 0x300);
        const u32 orig = u32(ee.call(0x1B7BB0, {Arg::integer(F), Arg::integer(kRec), Arg::integer(kOut), Arg::integer(i)}).v0.lo);
        const u32 ours = fight::wall_segment_push(ram, F, kRec, kOut, i);
        ctx.expect_eq(orig, ours, [] { return std::string("return"); });
        for (auto [at, len] : {std::pair<u32, u32>{kOut, 0x10}, {F, 0xF20}}) {
            for (u32 k = 0; k < len; k += 4) {
                const u32 o = ee.r32(at + k), m = rd32(ram, at + k);
                if (o != m) {
                    ctx.expect_eq(u64(o), u64(m), [&] {
                        char t[64];
                        snprintf(t, sizeof t, "word @0x%X (point %u)", at + k, i);
                        return std::string(t);
                    });
                    break;
                }
            }
        }
        pushed += orig != 0;
        bool hit = false;
        for (u32 k = 0; k < 0x100; k++)
            hit |= ee.r8(F + 0x200 + k) != before[k];
        hits += hit;
        repeats += hit && ee.r16(F + 0x292) == u16(cnt);
    }
    ctx.note("pushed " + std::to_string(pushed) + ", wall hits " + std::to_string(hits) + " (" + std::to_string(repeats) +
             " with the wall already listed)");
}

namespace {

constexpr u32 kWallLog = 0x10400, kWallCount = 0x103F0;

// The outside calls of the wall push, on both sides: a log of (addr, 4 args); the broad phase sets
// the list's end from the count the test chose.
u32 wall_log(std::span<u8> ram, u32 addr, const u32* args, u32 n) {
    const u32 k = rd32(ram, kWallLog);
    if (k < 64) {
        const u32 e = kWallLog + 4 + 0x14 * k;
        wr32(ram, e, addr);
        for (u32 j = 0; j < 4; j++)
            wr32(ram, e + 4 + 4 * j, j < n ? args[j] : 0);
    }
    wr32(ram, kWallLog, k + 1);
    if (addr == 0x1952B0)
        wr32(ram, 0x2C5DF8, 0x2C5600 + 8 * rd32(ram, kWallCount));
    return 0;
}
const fight::WallHooks kWallStubs{wall_log};

void wall_install(Ee& ee) {
    ee.hle(
        0x1952B0,
        [](Ee& e) {
            const u32 q = e.g32(5);
            const u32 a[4] = {e.g32(4), e.r32(q + 0x30), e.r32(q + 0x38), e.r32(q + 0x40)};
            wall_log(std::span<u8>(e.host_ptr(0, 0x2000000), 0x2000000), 0x1952B0, a, 4);
            e.set_v0(0);
        },
        "wall_broad_phase");
    // The wall-hit reaction 0x1B7838 runs for real on the original side; these are its outside calls.
    ee.hle(
        0x19AFA8,
        [](Ee& e) {
            const u32 a[2] = {e.g32(4), e.g32(5)};
            wall_log(std::span<u8>(e.host_ptr(0, 0x2000000), 0x2000000), 0x19AFA8, a, 2);
            e.set_v0(0);
        },
        "wall_effect");
    ee.hle(
        0x226BE8,
        [](Ee& e) {
            const u32 a[3] = {e.g32(4), e.g32(5), e.g32(6)};
            wall_log(std::span<u8>(e.host_ptr(0, 0x2000000), 0x2000000), 0x226BE8, a, 3);
            e.set_v0(0);
        },
        "wall_sound");
}

// A vertical wall quad record (0x50 bytes) around (wx, wz), at angle phi, with half length L.
void wall_quad(Ee& ee, Rng& r, u32 rec, float wx, float wz, float phi, float L) {
    auto f = [](float v) { return t4r::ee::from_host(v); };
    const float dx = std::cos(phi), dz = std::sin(phi), y0 = r.uniform(-50, 50), y1 = y0 + r.uniform(100, 400);
    float cs[4][3] = {{wx - L * dx, y0, wz - L * dz}, {wx + L * dx, y0, wz + L * dz}, {wx + L * dx, y1, wz + L * dz},
                      {wx - L * dx, y1, wz - L * dz}};
    if (r.chance(0.5))
        std::swap(cs[1], cs[3]);
    for (u32 k = 0; k < 4; k++) {
        ee.w32(rec + 16 * k + 0, f(cs[k][0]));
        ee.w32(rec + 16 * k + 4, f(cs[k][1]));
        ee.w32(rec + 16 * k + 8, f(cs[k][2]));
        ee.w32(rec + 16 * k + 12, f(1.0f));
    }
    const float sg = r.chance(0.5) ? 1.0f : -1.0f;
    ee.w32(rec + 0x40, f(-dz * sg));
    ee.w32(rec + 0x44, 0);
    ee.w32(rec + 0x48, f(dx * sg));
    ee.w32(rec + 0x4C, 0);
}

} // namespace

DIFF_TEST(fight_wall_point_push, "fn_001B8450 vs t4r::fight::wall_point_push") {
    ctx.iterations = std::max(ctx.iterations, 6000);
    std::vector<u8> ram(0x2000000);
    constexpr u32 F = 0x2A95B0, kP = 0x30000, kOut = 0x30010, kObjs = 0x50000, kLists = 0x60000;
    constexpr u32 kReact = 0x70000, kRec = 0x72000;
    int any = 0, hooks = 0, passes2 = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        wall_install(ee);
        auto f = [](float v) { return t4r::ee::from_host(v); };
        const u32 i = u32(r.range(0, 5));
        for (u32 k = 0; k < 6; k++)
            ee.w32(0x2AFD58 + 4 * k, f(k == 5 ? 225.0f : 150.0f));
        ee.w32(0x3560D8, 0x7F7FFFFF);
        ee.w32(0x3560DC, 0xFF7FFFFF);
        // The point and its last position, and walls around it (a corner of two walls half the time).
        const float px = r.uniform(-500, 500), pz = r.uniform(-500, 500);
        ee.w32(kP + 0, f(px));
        ee.w32(kP + 4, f(r.uniform(0, 200)));
        ee.w32(kP + 8, f(pz));
        ee.w32(kP + 12, f(1.0f));
        const float mx = r.uniform(-150, 150), mz = r.uniform(-150, 150);
        ee.w32(F + 0x5B0 + 16 * i + 0, f(px + mx));
        ee.w32(F + 0x5B0 + 16 * i + 4, f(r.uniform(0, 200)));
        ee.w32(F + 0x5B0 + 16 * i + 8, f(pz + mz));
        ee.w32(F + 0x5B0 + 16 * i + 12, f(1.0f));
        const u32 nobj = u32(r.range(0, 4));
        u32 lp = kLists;
        for (u32 o = 0; o < nobj; o++) {
            const u32 obj = kObjs + 0x100 * o;
            ee.w32(0x2C5600 + 8 * o, obj);
            const u32 type = r.chance(0.8) ? (r.chance(0.5) ? 3u : 9u) : u32(r.range(0, 12));
            ee.w32(obj + 0x40, type);
            ee.w32(obj + 0x44, lp);
            const u32 hook = r.chance(0.3) ? 0u : obj + 0x80;
            ee.w32(obj + 0x58, hook);
            ee.w32(obj + 0x80 + 0x60, 0x10 + o); // the wall id the reaction dedups on
            ee.w32(obj + 0x80 + 0x6C, r.chance(0.2) ? 0u : kReact);
            const s32 n = r.chance(0.1) ? s32(r.range(-1, 0)) : s32(r.range(1, 3));
            ee.w32(type == 3 ? lp + 0x10 : lp, u32(n));
            u32 rec = type == 3 ? lp + 0x20 : lp + 0x10;
            for (s32 k = 0; k < std::max(n, 0); k++, rec += 0x50) {
                const float phi = r.chance(0.3) ? float(r.range(0, 3)) * 1.5707964f : r.uniform(-3.2f, 3.2f);
                const float off = r.uniform(-120, 120);
                wall_quad(ee, r, rec, px + off * -std::sin(phi), pz + off * std::cos(phi), phi, r.uniform(80, 600));
            }
            lp = rec + 0x40;
        }
        ee.w32(kWallCount, nobj);
        ee.w32(0x2C5DF8, 0x2C5600);
        // The fighter's wall-hit fields and the inputs of 0x1B7B58.
        ee.w32(F + 0x20, f(r.uniform(-4, 4)));
        ee.w16(F + 0x152, u16(r.chance(0.4) ? 0 : r.range(-3, 40)));
        ee.w16(F + 0x14C, r.chance(0.7) ? 0 : 1);
        ee.w8(F + 0x170, u8(r.range(0, 12)));
        ee.w16(F + 0x2B4, u16(r.range(0, 0xFFFF)));
        ee.w16(F + 0x166, u16(r.chance(0.5) ? 0 : r.range(0, 30)));
        ee.w8(F + 0x194, r.chance(0.5) ? 0 : 1);
        ee.w8(F + 0x277, 0);
        ee.w32(F + 0x208, f(r.uniform(0, 1.2f)));
        // The wall-hit reaction's inputs: the gate, the frame, the move record's window, the sound gate.
        ee.w8(F + 0x192, r.chance(0.5) ? 0 : 1);
        ee.w16(F + 0x94, u16(r.range(0, 60)));
        ee.w32(F + 0xC0, kRec);
        ee.w8(kRec + 0x30, u8(r.range(0, 40)));
        ee.w8(kRec + 0x31, u8(r.range(0, 60)));
        ee.w32(0x3560D4, r.chance(0.5) ? 0u : 1u);
        ee.w16(F + 0x292, u16(r.range(0, 3)));
        for (u32 k = 0; k < 4; k++)
            ee.w16(F + 0x294 + 2 * k, u16(r.range(0, 0xFFFF)));
        if (r.chance(0.1)) // two walls exactly half a turn apart
            ee.w16(F + 0x296, u16(ee.r16(F + 0x294) + 0x8000));
        for (u32 k = 0; k < 3; k += 2)
            ee.w32(F + 0xE00 + 4 * k, f(t4r::ee::to_host(ee.r32(kP + 4 * k)) + r.uniform(-60, 60)));
        ee.w32(F + 0xE0C, f(1.0f));
        const u32 rr = f(i == 5 ? 225.0f : 150.0f);

        std::fill(ram.begin(), ram.end(), u8(0));
        const std::pair<u32, u32> regions[] = {{kP, 0x20}, {F, 0xF20},    {0x2AFD40, 0x40}, {0x3560D0, 0x10},
                                               {kObjs, 0x400}, {kLists, 0x1000}, {0x2C5600, 0x800},
                                               {kWallCount, 0x10}, {kReact, 0x20}, {kRec, 0x40}};
        for (auto [at, len] : regions)
            ee.read_bytes(at, ram.data() + at, len);
        const u32 orig = u32(ee.call(0x1B8450, {Arg::integer(F), Arg::integer(kP), Arg::integer(kOut), Arg::integer(i),
                                                Arg::fbits(rr)})
                                 .v0.lo);
        const u32 ours = fight::wall_point_push(ram, F, kP, kOut, i, rr, kWallStubs);
        ctx.expect_eq(orig, ours, [] { return std::string("return"); });
        for (auto [at, len] : {std::pair<u32, u32>{kP, 0x20}, {F, 0xF20}, {kWallLog, 0x200}, {0x2C5DF8, 4},
                               {kReact, 0x20}, {0x3560D0, 0x10}}) {
            for (u32 k = 0; k < len; k += 4) {
                const u32 o = ee.r32(at + k), m = rd32(ram, at + k);
                if (o != m) {
                    ctx.expect_eq(u64(o), u64(m), [&] {
                        char t[64];
                        snprintf(t, sizeof t, "word @0x%X (point %u, %u objects)", at + k, i, nobj);
                        return std::string(t);
                    });
                    break;
                }
            }
        }
        any += orig != 0;
        u32 nh = 0;
        for (u32 k = 0; k < std::min(rd32(ram, kWallLog), 64u); k++)
            nh += rd32(ram, kWallLog + 4 + 0x14 * k) == 0x19AFA8;
        hooks += nh != 0;
        passes2 += nh > 1;
        ee.unhle(0x1952B0);
        ee.unhle(0x19AFA8);
        ee.unhle(0x226BE8);
    }
    ctx.note("pushed " + std::to_string(any) + ", wall-hit reactions " + std::to_string(hooks) + " (several " +
             std::to_string(passes2) + ")");
}

DIFF_TEST(fight_wall_hit_reaction, "fn_001B7838 vs t4r::fight::wall_hit_reaction") {
    ctx.iterations = std::max(ctx.iterations, 4000);
    std::vector<u8> ram(0x2000000);
    constexpr u32 F = 0x2A95B0, kHook = 0x30000, kReact = 0x30100, kRec = 0x31000;
    int full = 0, snd = 0, ins = 0, listed = 0, zero = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        // The reaction's own outside calls, logged on the original side like the wall push's.
        ee.hle(
            0x19AFA8,
            [](Ee& e) {
                const u32 a[2] = {e.g32(4), e.g32(5)};
                wall_log(std::span<u8>(e.host_ptr(0, 0x2000000), 0x2000000), 0x19AFA8, a, 2);
                e.set_v0(0);
            },
            "wall_effect");
        ee.hle(
            0x226BE8,
            [](Ee& e) {
                const u32 a[3] = {e.g32(4), e.g32(5), e.g32(6)};
                wall_log(std::span<u8>(e.host_ptr(0, 0x2000000), 0x2000000), 0x226BE8, a, 3);
                e.set_v0(0);
            },
            "wall_sound");
        auto f = [](float v) { return t4r::ee::from_host(v); };
        // The fighter's fields the reaction reads.
        const u32 copy = f(r.uniform(-4, 4));
        ee.w32(F + 0x20, copy);
        ee.w16(F + 0x94, u16(r.range(0, 60)));
        ee.w32(F + 0xC0, kRec);
        ee.w16(F + 0x152, u16(r.chance(0.3) ? 0 : r.range(-3, 40)));
        ee.w16(F + 0x166, u16(r.chance(0.5) ? 0 : r.range(0, 30)));
        ee.w8(F + 0x192, r.chance(0.5) ? 0 : 1);
        ee.w32(F + 0x208, f(r.uniform(0, 1.2f)));
        ee.w16(F + 0x290, u16(r.range(0, 0xFFFF)));
        ee.w16(F + 0x2B4, u16(r.range(0, 0xFFFF)));
        // The wall list f+0xEC (count f+0xE8) and the record table f+0x110.
        const u32 wid = u32(r.range(1, 3));
        const u32 n = u32(r.range(0, 4));
        ee.w32(F + 0xE8, n);
        for (u32 k = 0; k < 4; k++)
            ee.w32(F + 0xEC + 4 * k, u32(r.chance(0.3) ? wid : r.range(0, 3)));
        for (u32 k = 0; k < 4; k++) {
            ee.w32(F + 0x110 + 0xC * k + 0, u32(r.range(0, 0xFFFF)));
            ee.w32(F + 0x110 + 0xC * k + 4, r.chance(0.25) ? kHook : u32(r.range(0, 2)));
            ee.w32(F + 0x110 + 0xC * k + 8, r.chance(0.5) ? 0u : u32(r.range(1, 2)));
        }
        // The hook, its reaction struct, the move record's frame window and the sound gate.
        ee.w32(kHook + 0x60, wid);
        ee.w32(kHook + 0x6C, kReact);
        for (u32 k = 0; k < 8; k++)
            ee.w32(kReact + 4 * k, r.u32_());
        const u32 w30 = u32(r.range(0, 40)), w31 = u32(r.range(0, 60));
        ee.w8(kRec + 0x30, u8(w30));
        ee.w8(kRec + 0x31, u8(w31));
        ee.w32(0x3560D4, r.chance(0.5) ? 0u : 1u);
        ee.w32(kWallLog, 0);
        std::fill(ram.begin(), ram.end(), u8(0));
        const std::pair<u32, u32> regions[] = {{F, 0xF20}, {kHook, 0x80}, {kReact, 0x20},
                                               {kRec, 0x40}, {0x3560D0, 0x10}, {kWallLog, 0x200}};
        for (auto [at, len] : regions)
            ee.read_bytes(at, ram.data() + at, len);
        const u32 orig = u32(ee.call(0x1B7838, {Arg::integer(F), Arg::integer(kHook)}).v0.lo);
        const u32 ours = fight::wall_hit_reaction(ram, F, kHook, kWallStubs);
        ctx.expect_eq(orig, ours, [] { return std::string("return"); });
        for (auto [at, len] : regions) {
            for (u32 k = 0; k < len; k += 4) {
                const u32 o = ee.r32(at + k), m = rd32(ram, at + k);
                if (o != m) {
                    ctx.expect_eq(u64(o), u64(m), [&] {
                        char t[64];
                        snprintf(t, sizeof t, "word @0x%X (wid %u, n %u)", at + k, wid, n);
                        return std::string(t);
                    });
                    break;
                }
            }
        }
        // Notes: which paths ran (from the seeded inputs and the call log).
        const s32 st =
            t4r::ee::to_int(t4r::ee::mul(t4r::ee::from_int(s16(ee.r16(F + 0x152))), 0x3FC00000u));
        const bool s0 = std::max(st, s32(ee.r16(F + 0x166))) == 0;
        zero += s0;
        bool dup = false;
        for (u32 k = 0; k < n && !s0; k++)
            dup = dup || rd32(ram, F + 0xEC + 4 * k) == wid;
        listed += dup;
        if (!s0 && !dup) {
            full++;
            snd += rd32(ram, kWallLog + 4) == 0x226BE8;
            ins += ee.r16(F + 0x166) == 0 && s32(w31) >= s32(s16(ee.r16(F + 0x94))) &&
                   s32(s16(ee.r16(F + 0x94))) < s32(w30);
        }
        ee.unhle(0x19AFA8);
        ee.unhle(0x226BE8);
    }
    ctx.note("full " + std::to_string(full) + ", sound " + std::to_string(snd) + ", insert " +
             std::to_string(ins) + ", already listed " + std::to_string(listed) + ", zero strength " +
             std::to_string(zero));
}

DIFF_TEST(fight_body_wall_push, "fn_001B8798 vs t4r::fight::body_wall_push") {
    ctx.iterations = std::max(ctx.iterations, 3000);
    std::vector<u8> ram(0x2000000);
    constexpr u32 F = 0x2A95B0, kMot = 0x70000, kSkel = 0x71000, kObjs = 0x50000, kLists = 0x60000;
    constexpr u32 kReact = 0x73000, kRec = 0x74000;
    static constexpr u32 kBones[6] = {0, 0x14, 0x10, 0xC, 8, 3};
    int pushed = 0, skipped = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        wall_install(ee);
        auto f = [](float v) { return t4r::ee::from_host(v); };
        for (u32 k = 0; k < 6; k++) {
            ee.w32(0x2AFD40 + 4 * k, kBones[k]);
            ee.w32(0x2AFD58 + 4 * k, f(k == 5 ? 225.0f : 150.0f));
        }
        ee.w32(0x3560D8, 0x7F7FFFFF);
        ee.w32(0x3560DC, 0xFF7FFFFF);
        ee.w32(F + 0xF08, kMot);
        ee.w32(kMot + 0x18C, kSkel);
        // The body: six points around a centre; last frame's points shifted by one motion.
        const float cx = r.uniform(-400, 400), cz = r.uniform(-400, 400);
        const float mx = r.uniform(-120, 120), mz = r.uniform(-120, 120);
        for (u32 k = 0; k < 6; k++) {
            const u32 node = kSkel + kBones[k] * 0x90 + 0x70;
            const float x = cx + r.uniform(-40, 40), y = r.uniform(0, 180), z = cz + r.uniform(-40, 40);
            ee.w32(node + 0, f(x));
            ee.w32(node + 4, f(y));
            ee.w32(node + 8, f(z));
            ee.w32(node + 12, f(1.0f));
            ee.w32(F + 0x5B0 + 16 * k + 0, f(x + mx + r.uniform(-5, 5)));
            ee.w32(F + 0x5B0 + 16 * k + 4, f(y));
            ee.w32(F + 0x5B0 + 16 * k + 8, f(z + mz + r.uniform(-5, 5)));
            ee.w32(F + 0x5B0 + 16 * k + 12, f(1.0f));
        }
        const u32 nobj = u32(r.range(0, 3));
        u32 lp = kLists;
        for (u32 o = 0; o < nobj; o++) {
            const u32 obj = kObjs + 0x100 * o;
            ee.w32(0x2C5600 + 8 * o, obj);
            const u32 type = r.chance(0.9) ? (r.chance(0.5) ? 3u : 9u) : 0u;
            ee.w32(obj + 0x40, type);
            ee.w32(obj + 0x44, lp);
            ee.w32(obj + 0x58, r.chance(0.3) ? 0u : obj + 0x80);
            ee.w32(obj + 0x80 + 0x60, 0x10 + o); // the wall id the reaction dedups on
            ee.w32(obj + 0x80 + 0x6C, r.chance(0.2) ? 0u : kReact);
            const s32 n = s32(r.range(1, 2));
            ee.w32(type == 3 ? lp + 0x10 : lp, u32(n));
            u32 rec = type == 3 ? lp + 0x20 : lp + 0x10;
            for (s32 k = 0; k < n; k++, rec += 0x50) {
                const float phi = r.chance(0.4) ? float(r.range(0, 3)) * 1.5707964f : r.uniform(-3.2f, 3.2f);
                const float off = r.uniform(-150, 150);
                wall_quad(ee, r, rec, cx + off * -std::sin(phi), cz + off * std::cos(phi), phi, r.uniform(100, 600));
            }
            lp = rec + 0x40;
        }
        ee.w32(kWallCount, nobj);
        ee.w32(0x2C5DF8, 0x2C5600);
        ee.w32(F + 0x20, f(r.uniform(-4, 4)));
        ee.w16(F + 0x152, u16(r.chance(0.4) ? 0 : r.range(0, 40)));
        // The wall-hit reaction's inputs: the gate, the frame, the move record's window, the sound gate.
        ee.w8(F + 0x192, r.chance(0.5) ? 0 : 1);
        ee.w16(F + 0x94, u16(r.range(0, 60)));
        ee.w32(F + 0xC0, kRec);
        ee.w8(kRec + 0x30, u8(r.range(0, 40)));
        ee.w8(kRec + 0x31, u8(r.range(0, 60)));
        ee.w32(0x3560D4, r.chance(0.5) ? 0u : 1u);
        ee.w16(F + 0x14C, r.chance(0.6) ? 0 : 1);
        ee.w16(F + 0x9C, u16(r.range(0, 2)));
        ee.w16(F + 0x168, 0);
        ee.w16(F + 0x2B4, u16(r.range(0, 0xFFFF)));
        for (u32 k = 0; k < 6; k++)
            ee.w8(F + 0x280 + k, u8(r.range(0, 15)));
        ee.w32(F + 0x208, f(0.5f));
        ee.w16(F + 0x292, 2);
        ee.w32(F + 0x650, f(9.0f));
        ee.w32(F + 0xE00, f(cx));
        ee.w32(F + 0xE08, f(cz));
        ee.w32(F + 0xE0C, f(1.0f));
        ee.w32(0x2A8BF8, r.chance(0.7) ? 0u : 7u);
        ee.w32(0x2AE618, u32(r.range(0, 1)));
        ee.w32(0x2AE61C, u32(r.range(0, 1)));
        ee.w32(0x2AF140, r.chance(0.7) ? 0u : 1u);

        std::fill(ram.begin(), ram.end(), u8(0));
        const std::pair<u32, u32> regions[] = {{F, 0xF20}, {0x2AFD40, 0x40}, {0x3560D0, 0x10}, {kObjs, 0x400},
                                               {kLists, 0x1000}, {0x2C5600, 0x800}, {kWallCount, 0x10}, {kMot, 0x200},
                                               {kSkel, 0xC00}, {0x2A8BF8, 4}, {0x2AE618, 8}, {0x2AF140, 4},
                                               {kReact, 0x20}, {kRec, 0x40}};
        for (auto [at, len] : regions)
            ee.read_bytes(at, ram.data() + at, len);
        ee.call(0x1B8798, {Arg::integer(F)}, 200'000'000);
        fight::body_wall_push(ram, F, kWallStubs);
        for (auto [at, len] : {std::pair<u32, u32>{F, 0xF20}, {kWallLog, 0x400}, {kReact, 0x20}, {0x3560D0, 0x10}}) {
            for (u32 k = 0; k < len; k += 4) {
                const u32 o = ee.r32(at + k), m = rd32(ram, at + k);
                if (o != m) {
                    ctx.expect_eq(u64(o), u64(m), [&] {
                        char t[64];
                        snprintf(t, sizeof t, "word @0x%X (%u objects)", at + k, nobj);
                        return std::string(t);
                    });
                    break;
                }
            }
        }
        ctx.expect_eq(0, 0, [] { return std::string(); });
        pushed += rd32(ram, F + 0x650) != 0 || rd32(ram, F + 0x658) != 0;
        skipped += rd32(ram, F + 0x650) == f(9.0f);
        ee.unhle(0x1952B0);
        ee.unhle(0x19AFA8);
        ee.unhle(0x226BE8);
    }
    ctx.note("pushed " + std::to_string(pushed) + ", skipped (mode 7) " + std::to_string(skipped));
}

DIFF_TEST(fight_body_apply_wall_push, "fn_001B8C88 vs t4r::fight::body_apply_wall_push") {
    ctx.iterations = std::max(ctx.iterations, 6000);
    std::vector<u8> ram(0x2000000);
    constexpr u32 kF[3] = {0x2A95B0, 0x2AA4D0, 0x2AB400};
    int linked = 0, demo = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto f = [](float v) { return t4r::ee::from_host(v); };
        const bool d = r.chance(0.5);
        ee.w32(0x2A8BF8, d ? 9u : u32(r.range(0, 8)));
        ee.w32(0x357D38, d && r.chance(0.8) ? 4u : u32(r.range(0, 6)));
        for (u32 k = 0; k < 3; k++) {
            const u32 F = kF[k];
            ee.w16(F + 0x14C, r.chance(0.5) ? 0 : 1);
            ee.w8(F + 0x188, r.chance(0.3) ? 0 : 1);
            ee.w8(F + 0x193, r.chance(0.85) ? 0 : 1);
            ee.w8(F + 0x19D, r.chance(0.5) ? 0 : u8(r.range(1, 4)));
            ee.w32(F + 0x68, r.chance(0.7) ? kF[1 - (k & 1)] : kF[2]);
            for (u32 j = 0; j < 4; j++) {
                ee.w32(F + 0x650 + 4 * j, f(r.chance(0.3) ? 0.0f : r.uniform(-40, 40)));
                ee.w32(F + 0xE00 + 4 * j, j == 3 && r.chance(0.5) ? 0x80000000u : f(r.uniform(-500, 500)));
            }
            for (u32 j = 0; j < 3; j++)
                ee.w32(F + 4 * j, f(r.uniform(-500, 500)));
            if (r.chance(0.15)) { // a different push of the same length
                ee.w32(F + 0x650, ee.r32(kF[0] + 0x658) ^ 0x80000000u);
                ee.w32(F + 0x658, ee.r32(kF[0] + 0x650));
            }
            if (r.chance(0.1))
                ee.w32(F + 0xE04, 0x80000000u);
        }
        std::fill(ram.begin(), ram.end(), u8(0));
        const std::pair<u32, u32> regions[] = {{0, 0x1000}, {0x2A8BF8, 4}, {0x357D38, 4}, {0x2A95B0, 0x2900}};
        for (auto [at, len] : regions)
            ee.read_bytes(at, ram.data() + at, len);
        ee.call(0x1B8C88, {Arg::integer(kF[0]), Arg::integer(kF[1])});
        fight::body_apply_wall_push(ram, kF[0], kF[1]);
        for (auto [at, len] : {std::pair<u32, u32>{0, 0x1000}, {0x2A95B0, 0x2900}}) {
            for (u32 k = 0; k < len; k += 4) {
                const u32 o = ee.r32(at + k), m = rd32(ram, at + k);
                if (o != m) {
                    ctx.expect_eq(u64(o), u64(m), [&] {
                        char t[48];
                        snprintf(t, sizeof t, "word @0x%X", at + k);
                        return std::string(t);
                    });
                    break;
                }
            }
        }
        ctx.expect_eq(0, 0, [] { return std::string(); });
        linked += ee.r16(kF[0] + 0x14C) || ee.r8(kF[0] + 0x193) || ee.r8(kF[1] + 0x193);
        demo += fight::demo_active(ram);
    }
    ctx.note("linked-ish " + std::to_string(linked) + ", demo " + std::to_string(demo));
}

DIFF_TEST(fighter_clear_wall_hits, "fn_001B9478 vs t4r::fight::fighter_clear_wall_hits") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000;  // outside .text
        ee.w16(f + 0x292, u16(ctx.rng.range(0, 0xFFFF)));
        ee.w32(f + 0x208, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < 6; k++)
            ee.w8(f + 0x280 + k, u8(ctx.rng.range(0, 0xFF)));
        ee.w8(f + 0x277, u8(ctx.rng.range(0, 0xFF)));
        ee.call(0x001B9478, {Arg::ptr(f)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::fighter_clear_wall_hits(ram, f);
        ctx.sample();
        ctx.expect_eq(ee.r16(f + 0x292), rd16(ByteSpan(ram), f + 0x292), [&] { return "292"; });
        ctx.expect_eq(ee.r32(f + 0x208), rd32(ByteSpan(ram), f + 0x208), [&] { return "208"; });
        for (u32 k = 0; k < 6; k++)
            ctx.expect_eq(ee.r8(f + 0x280 + k), ram[f + 0x280 + k], [&] { return "byte"; });
        ctx.expect_eq(ee.r8(f + 0x277), ram[f + 0x277], [&] { return "277"; });
    }
}

DIFF_TEST(body_target_to_x_frame,
          "fn_00186CB8 vs t4r::fight::body_target_to_x_frame") {
    std::vector<u8> ram(0x359000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 out = 0x340000, x = 0x340100, tp = 0x340200;  // outside .text
        auto rnd = [&] { return u32(ctx.rng.range(0xc0000000u, 0x42000000)); };
        for (u32 a = x; a < x + 0x40; a += 4)  // the frame X and its row 3
            ee.w32(a, rnd());
        for (u32 a = tp; a < tp + 0x10; a += 4)
            ee.w32(a, rnd());
        for (u32 a = out; a < out + 0x10; a += 4)
            if (ctx.rng.chance(0.5)) ee.w32(a, rnd());
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(0, ram.data(), ram.size());  // snapshot before: the original writes
        ee.call(0x00186CB8, {Arg::ptr(out), Arg::ptr(x), Arg::ptr(tp)});
        fight::body_target_to_x_frame(ram, out, x, tp);
        ctx.sample();
        for (u32 a = out; a < out + 0x10; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a),
                          [&] { return "word @" + std::to_string(a); });
    }
}

DIFF_TEST(fighter_fill_29c_neg1, "fn_001C1150 vs t4r::fight::fighter_fill_29c_neg1") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000;  // outside .text
        for (u32 k = 0; k < 16; k += 4)
            ee.w32(f + 0x29C + k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x001C1150, {Arg::ptr(f)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::fighter_fill_29c_neg1(ram, f);
        ctx.sample();
        for (u32 i = 0; i < 8; i++)
            ctx.expect_eq(ee.r16(f + 0x29C + 2 * i), rd16(ByteSpan(ram), f + 0x29C + 2 * i),
                          [&] { return "half"; });
    }
}

DIFF_TEST(quad_inside, "fn_001B74F8 vs t4r::fight::quad_inside") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto f = [&] {  // mostly tame floats, some full random patterns
            if (r.chance(0.25)) return u32(r.range(0, 0xFFFFFFFF));
            return u32(r.range(0, 1) << 31) | u32(0x3C + r.range(0, 6)) << 23 |
                   u32(r.range(0, 0x7FFFFF));
        };
        const u32 E = 0x340000, n = 0x340040, x = 0x340050;
        for (u32 a = 0x340000; a < 0x340060; a += 4) ee.w32(a, f());
        if (r.chance(0.4)) {
            // a clockwise square in (x, y) with n = (0, 0, 1): the rotation is the identity and
            // the point below is inside; a quarter of the time push it out in x.
            const float a = float(r.uniform(0.5, 2.0)), b = float(r.uniform(0.5, 2.0));
            const auto w = [](float v) { return u32(t4r::ee::from_host(v)); };
            const float sx = r.chance(0.25) ? a * 1.5f : float(r.uniform(-0.9, 0.9)) * a,
                        sy = float(r.uniform(-0.9, 0.9)) * b;
            const u32 corner[4][3] = {
                {w(-a), w(-b), 0}, {w(-a), w(b), 0}, {w(a), w(b), 0}, {w(a), w(-b), 0}};
            for (u32 k = 0; k < 4; k++)
                for (u32 l = 0; l < 3; l++) ee.w32(E + 0x10 * k + 4 * l, corner[k][l]);
            ee.w32(n, 0), ee.w32(n + 4, 0), ee.w32(n + 8, 0x3F800000u);
            ee.w32(x, w(sx)), ee.w32(x + 4, w(sy)), ee.w32(x + 8, 0);
        }
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());  // BEFORE the call: everything is input
        const u32 orig_ret = u32(ee.call(0x001B74F8, {Arg::ptr(E), Arg::ptr(n), Arg::ptr(x)}).v0.lo);
        std::vector<u8> port = ram;
        const u32 ours = fight::quad_inside(ByteSpan(port), E, n, x);
        ctx.sample();
        ctx.expect_eq(orig_ret, ours, [&] { return "ret"; });
        for (u32 a = 0x340000; a < 0x340060; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word@" + hex32(a); });
    }
}

DIFF_TEST(body_plane_intersect, "fn_001B7678 vs t4r::fight::body_plane_intersect") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto f = [&] {  // mostly tame floats, some full random patterns
            if (r.chance(0.25)) return u32(r.range(0, 0xFFFFFFFF));
            return u32(r.range(0, 1) << 31) | u32(0x3C + r.range(0, 6)) << 23 |
                   u32(r.range(0, 0x7FFFFF));
        };
        const u32 out = 0x340000;
        const u32 n = 0x340010 + 4 * u32(r.range(0, 4)), k = 0x340040 + 4 * u32(r.range(0, 4));
        const u32 q = 0x340080 + 4 * u32(r.range(0, 4)), p = 0x3400C0 + 4 * u32(r.range(0, 4));
        for (u32 a = 0x340000; a < 0x340100; a += 4) ee.w32(a, f());
        if (r.chance(0.3)) {  // force n.D = 0: n along x, p under q in x and z
            ee.w32(n, 0x3F800000u), ee.w32(n + 4, 0), ee.w32(n + 8, 0);
            ee.w32(p, ee.r32(q)), ee.w32(p + 8, ee.r32(q + 8));
        }
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());  // BEFORE the call: everything is input
        ee.call(0x001B7678, {Arg::ptr(out), Arg::ptr(n), Arg::ptr(k), Arg::ptr(q), Arg::ptr(p)});
        fight::body_plane_intersect(ram, out, n, k, q, p);
        ctx.sample();
        for (u32 a = 0x340000; a < 0x340100; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a),
                          [&] { return "word@" + hex32(a); });
    }
}

} // namespace t4r::diff
