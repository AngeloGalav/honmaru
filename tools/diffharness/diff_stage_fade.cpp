// Differential test for the stage-object cull and fade (core/fight/stage_fade.cpp) against the original at
// 0x181108. Synthetic view, projection, camera, fighter entries and objects; no game data. Facts only
// (docs/specs/stage_fade.md).

#include "harness.h"

#include <cmath>
#include <cstdio>
#include <vector>

#include "base/ee_float.h"
#include "fight/stage_fade.h"

namespace t4r::diff {

namespace {
constexpr u32 kFull = 0x358000;
constexpr u32 kView = 0x2C66A0, kTable = 0x2C6890;
constexpr u32 kObj = 0x20000, kInst = 0x21000;

u32 g_pass1 = 0; // the original's 0x257C20 result for this sample, replayed to the port
u32 pass1_replay(std::span<u8>, u32, u32) { return g_pass1; }

void wq(Ee& ee, u32 a, float x, float y, float z, float w) {
    ee.wf(a, x), ee.wf(a + 4, y), ee.wf(a + 8, z), ee.wf(a + 12, w);
}

// A camera at cam looking along +z after a yaw; V maps world to view (row-vector rows, translation in
// row 3) the way camera.md §1 lays it out.
float gen_camera(Ee& ee, Rng& r, float yaw, const float cam[3]) {
    const float c = std::cos(yaw), s = std::sin(yaw);
    const float rows[3][3] = {{c, 0, s}, {0, 1, 0}, {-s, 0, c}};
    for (int i = 0; i < 3; i++)
        wq(ee, kView + 16 * u32(i), rows[i][0] + r.uniform(-0.01f, 0.01f), rows[i][1], rows[i][2], 0);
    float t[3];
    for (int j = 0; j < 3; j++)
        t[j] = -(cam[0] * rows[0][j] + cam[1] * rows[1][j] + cam[2] * rows[2][j]);
    wq(ee, kView + 0x30, t[0], t[1], t[2], 1);
    // P: V scaled to screen units, with a perspective w = view z.
    const float fx = r.uniform(500, 900);
    for (int i = 0; i < 3; i++)
        wq(ee, kView + 0x40 + 16 * u32(i), rows[i][0] * fx + rows[i][2] * 2048, rows[i][1] * fx, rows[i][2] * 100,
           rows[i][2]);
    wq(ee, kView + 0x70, t[0] * fx + t[2] * 2048, t[1] * fx, t[2] * 100, t[2]);
    const float tx = r.uniform(0.35f, 0.6f), ty = r.uniform(0.25f, 0.45f);
    const float nx = 1 / std::sqrt(1 + tx * tx), ny = 1 / std::sqrt(1 + ty * ty);
    wq(ee, kView + 0x150, nx, 0, tx * nx, 0);
    wq(ee, kView + 0x160, -nx, 0, tx * nx, 0);
    wq(ee, kView + 0x170, 0, -ny, ty * ny, 0);
    wq(ee, kView + 0x180, 0, ny, ty * ny, 0);
    const float wx = r.uniform(2, 4), wy = r.uniform(1, 3);
    wq(ee, kView + 0x190, 1 / std::sqrt(1 + wx * wx), 0, wx / std::sqrt(1 + wx * wx), 0);
    wq(ee, kView + 0x1C0, 0, 1 / std::sqrt(1 + wy * wy), wy / std::sqrt(1 + wy * wy), 0);
    ee.wf(kView + 0x1D0, r.uniform(300, 900));
    ee.wf(kView + 0x1D4, r.uniform(2000, 8000));
    wq(ee, 0x1CC9780, cam[0], cam[1], cam[2], 1);
    wq(ee, 0x1CC9790, cam[0] + s * 1000 + r.uniform(-200, 200), cam[1], cam[2] + c * 1000, 1);
    return fx;
}
} // namespace

DIFF_TEST(stage_fade, "fn_00181108 vs t4r::fight::stage_object_update") {
    ctx.iterations = std::max(ctx.iterations, 6000);
    int res[3] = {0, 0, 0}, faded = 0, partial = 0, pass1 = 0;
    std::vector<u8> base(kFull), orig(kFull), port(0x2000000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const float cam[3] = {r.uniform(-3000, 3000), r.uniform(-500, 500), r.uniform(-3000, 3000)};
        const float yaw = r.uniform(-3.2f, 3.2f);
        const float fx = gen_camera(ee, r, yaw, cam);
        const float fwd[2] = {std::sin(yaw), std::cos(yaw)};
        ee.w32(0x2C6880, r.chance(0.5) ? 0u : 1u); // no easing in half: easing masks small differences in t
        ee.wf(0x2C6884, r.chance(0.8) ? 1.0f : r.uniform(-2, 2));
        ee.w32(0x357988, r.chance(0.9) ? 0u : 1u);
        ee.wf(0x355440, 0.00392f), ee.wf(0x355444, 0.1f), ee.wf(0x355448, -0.1f);

        // The object: a facing direction, a position somewhere around the view, the sphere near it.
        const float oy = r.uniform(-3.2f, 3.2f), oc = std::cos(oy), os = std::sin(oy);
        const bool close_long = r.chance(0.15); // an end of the object behind the camera (w <= 0)
        const float d = close_long ? r.uniform(100, 1500) : r.chance(0.1) ? r.uniform(-4000, 0) : r.uniform(0, 12000);
        const float lat = r.uniform(-1.2f, 1.2f) * d;
        const float px = cam[0] + fwd[0] * d + fwd[1] * lat, pz = cam[2] + fwd[1] * d - fwd[0] * lat;
        wq(ee, kObj + 0x00, oc, 0, -os, 0);
        wq(ee, kObj + 0x10, 0, 1, 0, 0);
        wq(ee, kObj + 0x20, os, 0, oc, 0);
        wq(ee, kObj + 0x30, px, r.uniform(-300, 300), pz, 1);
        wq(ee, kObj + 0x50, px + r.uniform(-500, 500), r.uniform(-500, 500), pz + r.uniform(-500, 500), 1);
        ee.wf(kObj + 0x70, r.chance(0.5) ? r.uniform(10, 800) : r.uniform(800, 6000));
        ee.wf(kObj + 0x74, r.chance(0.3) ? 1.0f : r.chance(0.3) ? 0.0f : r.uniform(0, 1));
        ee.wf(kObj + 0x78, r.uniform(-0.2f, 1.2f)), ee.wf(kObj + 0x7C, r.uniform(-0.2f, 1.2f));
        ee.w32(kObj + 0x84, kInst);
        ee.w32(kObj + 0x98, r.chance(0.95) ? 0x1000u : 0u);
        const s32 pass = r.chance(0.85) ? 0 : 1;
        ee.w8(kObj + 0xA5, u8(r.chance(0.95) ? pass : 1 - pass));
        ee.w8(kObj + 0xA6, r.chance(0.95) ? 1 : 0);
        ee.w8(kObj + 0xA4, 0x55);

        u32 flags = 0;
        for (u32 bit : {2u, 8u, 0x10u, 0x20u, 0x40u, 0x100u, 0x200u, 0x400u})
            if (r.chance(0.3))
                flags |= bit;
        ee.w32(kInst + 0x50, flags);
        const float c54 = r.uniform(-1, 1), c58 = r.uniform(-1, 1);
        ee.wf(kInst + 0x54, c54), ee.wf(kInst + 0x58, r.chance(0.1) ? c54 : c58);
        ee.wf(kInst + 0x5C, r.uniform(1000, 15000)), ee.wf(kInst + 0x60, r.uniform(1000, 15000));
        ee.wf(kInst + 0x64, r.uniform(-500, 3000)), ee.wf(kInst + 0x68, r.uniform(-1000, 1000));
        ee.wf(kInst + 0x6C, r.uniform(-0.5f, 2));
        ee.wf(kInst + 0x70, r.uniform(0, 600));
        ee.wf(kInst + 0x74, close_long ? r.uniform(3000, 9000) : r.chance(0.5) ? r.uniform(5, 200) : r.uniform(100, 5000));
        ee.wf(kInst + 0x78, r.chance(0.3) ? 0.0f : r.uniform(0, 0.5f));
        ee.wf(kInst + 0x7C, r.uniform(-2000, 8000)), ee.wf(kInst + 0x80, r.uniform(-2000, 8000));
        ee.wf(kInst + 0x84, r.uniform(0, 3000));
        ee.wf(kInst + 0x94, r.uniform(-0.3f, 0.3f)), ee.wf(kInst + 0x98, r.uniform(-0.3f, 0.3f));
        if (r.chance(0.15)) // a scroll landing exactly on 1.0
            ee.wf(kObj + 0x78, 1.0f), ee.wf(kObj + 0x7C, 1.0f), ee.wf(kInst + 0x94, 0.0f), ee.wf(kInst + 0x98, 0.0f);

        // Fighters: 0..2 entries in front of the camera. Biased so the occlusion band matters: often on the
        // far side of the object's plane, with a screen x near the object's screen span or near 4096.
        const float vxo = (px - cam[0]) * fwd[1] - (pz - cam[2]) * fwd[0], vzo = (px - cam[0]) * fwd[0] + (pz - cam[2]) * fwd[1];
        const float ocx = vzo > 1 ? 2048 + fx * vxo / vzo : 2048, span = vzo > 1 ? fx * ee::to_host(ee.r32(kInst + 0x74)) / vzo : 100;
        const float side = ((cam[0] - px) * os + (cam[2] - pz) * oc) < 0 ? -1.0f : 1.0f;
        const u32 nf = u32(r.range(0, 2));
        for (u32 e = 0; e < nf; e++) {
            const float d = r.uniform(1500, 6000), sx = r.uniform(-600, 600);
            const u32 a = kTable + 0x30 * e;
            if (r.chance(0.6)) {
                const float k = r.uniform(50, 3000);
                wq(ee, a, px - side * os * k, r.uniform(-200, 200), pz - side * oc * k, 1);
            } else {
                wq(ee, a, cam[0] + fwd[0] * d + fwd[1] * sx, r.uniform(-200, 200), cam[2] + fwd[1] * d - fwd[0] * sx, 1);
            }
            const float ez = close_long && r.chance(0.6) ? r.uniform(20, 150) // a wide band near the screen edge
                             : r.chance(0.05)                ? r.uniform(-100, 100)
                             : r.chance(0.4)                 ? r.uniform(60, 600)
                                                             : d;
            wq(ee, a + 0x10, sx, 0, ez, 1);
            s32 ex = s32(r.range(1500, 2600));
            if (close_long && r.chance(0.6))
                ex = r.chance(0.5) ? s32(r.range(3500, 4095)) : s32(r.range(0, 600));
            else if (r.chance(0.5))
                ex = s32(ocx + r.uniform(-1.3f, 1.3f) * span);
            else if (r.chance(0.2))
                ex = s32(r.range(3900, 4095));
            ee.w32(a + 0x20, u32(ex));
        }
        ee.w32(0x2C68F0, kTable + 0x30 * nf);

        g_pass1 = 0;
        if (pass == 1) {
            g_pass1 = u32(ee.call(0x00257C20, {Arg::integer(kObj + 0x50), Arg::fbits(ee.r32(kObj + 0x70))}).v0.lo);
            pass1++;
        }
        ee.read_bytes(0, base.data(), kFull);
        ee.call(0x00181108, {Arg::integer(kObj), Arg::integer(u32(pass))});
        ee.read_bytes(0, orig.data(), kFull);
        std::copy(base.begin(), base.end(), port.begin());
        ee.read_bytes(0x1CC9700, port.data() + 0x1CC9700, 0x100); // camera slot 1 (above kFull)
        fight::stage_object_update(port, kObj, pass, fight::StageFadeHooks{pass1_replay});
        const u8 res_o = orig[kObj + 0xA4];
        ctx.expect_eq(u64(res_o), u64(port[kObj + 0xA4]), [&] { return "result"; });
        res[std::min<int>(res_o, 2)]++;
        const u32 fade = u32(orig[kObj + 0x74]) | u32(orig[kObj + 0x75]) << 8 | u32(orig[kObj + 0x76]) << 16 |
                         u32(orig[kObj + 0x77]) << 24;
        faded += res_o == 0 && fade == 0;
        partial += fade != 0 && fade != 0x3F800000;
        for (u32 b = 0; b < kFull; b++)
            if (orig[b] != port[b]) {
                ctx.expect_eq(u64(orig[b]), u64(port[b]), [&] {
                    char m[160];
                    auto f = [&](const std::vector<u8>& v) {
                        u32 x = u32(v[kObj + 0x74]) | u32(v[kObj + 0x75]) << 8 | u32(v[kObj + 0x76]) << 16 |
                                u32(v[kObj + 0x77]) << 24;
                        return ee::to_host(x);
                    };
                    std::snprintf(m, sizeof m, "byte @0x%X flags 0x%X pass %d fade orig %.9g ours %.9g res %d/%d", b,
                                  flags, pass, f(orig), f(port), orig[kObj + 0xA4], port[kObj + 0xA4]);
                    return std::string(m);
                });
                break;
            }
    }
    ctx.note("result 0/1/2 " + std::to_string(res[0]) + "/" + std::to_string(res[1]) + "/" + std::to_string(res[2]) +
             ", fade 0 " + std::to_string(faded) + ", partial fade " + std::to_string(partial) + ", pass 1 " +
             std::to_string(pass1));
}

} // namespace t4r::diff
