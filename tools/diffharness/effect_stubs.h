#pragma once

// The logging stand-ins for the callees of the requirement effects (0x1C1240) outside the fight
// core: sound, particles, rumble, text, camera, scene graph, model reset, transform and the pose
// evaluator. Shared by diff_effects.cpp and the transition end-to-end test. The log is at
// 0x10400: a count, then up to 16 records of five words.

#include "harness.h"

#include "base/ee_float.h"
#include "fight/effects.h"

namespace t4r::diff::fx {

inline constexpr u32 kFxLog = 0x10400, kFxImage = 0x2000000;

inline std::span<u8> fx_span(Ee& e) { return std::span<u8>(e.host_ptr(0, kFxImage), kFxImage); }

inline void log(std::span<u8> ram, u32 tag, u32 a = 0, u32 b = 0, u32 c = 0, u32 d = 0) {
    const u32 n = rd32(ram, kFxLog);
    if (n < 16) {
        const u32 e = kFxLog + 4 + 0x14 * n;
        wr32(ram, e, tag);
        wr32(ram, e + 4, a);
        wr32(ram, e + 8, b);
        wr32(ram, e + 12, c);
        wr32(ram, e + 16, d);
    }
    wr32(ram, kFxLog, n + 1);
}

// The port-side stand-ins.
inline void s_sound_a(std::span<u8> r, u32 a) { log(r, 1, a); }
inline void s_sound_b(std::span<u8> r, u32 a) { log(r, 2, a); }
inline void s_spark(std::span<u8> r, s32 port, u32 pos) { log(r, 3, u32(port), pos); }
inline void s_spark_b(std::span<u8> r, s32 port, u32 pos, s32 x) { log(r, 4, u32(port), pos, u32(x)); }
inline void s_rumble(std::span<u8> r, s32 port, u32 k) { log(r, 5, u32(port), k); }
inline void s_spawn(std::span<u8> r, u32 k, u32 st) {
    log(r, 6, k, st, rd32(r, st), rd32(r, st + 0x10));
    log(r, 0x16, rd32(r, st + 4), rd32(r, st + 8), rd32(r, st + 0x14));
}
inline void s_spawn_b(std::span<u8> r, u32 k, u32 st) { log(r, 7, k, st, rd32(r, st), rd32(r, st + 0x10)); }
inline void s_point(std::span<u8> r, u32 id, u32 out[4]) {
    log(r, 8, id);
    for (u32 i = 0; i < 4; i++)
        out[i] = ee::from_int(s32(id * 37 + i * 1000) - 5000);
}
inline void s_limb(std::span<u8> r, u32 f, u32 p, u32 k) { log(r, 9, f, p, k); }
inline void s_text(std::span<u8> r, u32 a, u32 b, u32 c) { log(r, 10, a, b, c); }
inline void s_text_b(std::span<u8> r, u32 a, u32 b, u32 c, u32 d) { log(r, 11, a, b, c, d); }
inline void s_task(std::span<u8> r, u32 l, u32 k, u32 f, u32 g, u32 p, s32 x) {
    log(r, 12, l, k, f ^ (g << 4), p);
    log(r, 0x1C, u32(x));
}
inline void s_camera(std::span<u8> r, u32 f, u32 k, u32 p) { log(r, 13, f, k, p); }
inline void s_hit(std::span<u8> r, u32 f, u32 p, u32 a, u32 b) { log(r, 14, f, p, a, b); }
inline void s_model(std::span<u8> r, u32 m, u32 a) { log(r, 15, m, a); }
inline void s_transform(std::span<u8> r, u32 m, u32 v[4]) {
    log(r, 16, m, v[0], v[2], v[3]);
    v[0] = ee::add(v[0], ee::from_int(s32(m & 0xFF)));
    v[2] = ee::sub(v[2], ee::from_int(s32(m & 0x7F)));
}
inline void s_pose(std::span<u8> r, u32 f, u32 rec) { log(r, 17, f, rec); }

inline const fight::EffectHooks kEffectStubs{s_sound_a, s_sound_b, s_spark,  s_spark_b, s_rumble, s_spawn,
                                s_spawn_b, s_point,   s_limb,   s_text,    s_text_b, s_task,
                                s_camera,  s_hit,     s_model,  s_transform, s_pose};

inline void install_effect_stubs(Ee& ee) {
    ee.hle(0x00216538, [](Ee& e) { s_sound_a(fx_span(e), e.g32(4)); }, "sound_a");
    ee.hle(0x00216570, [](Ee& e) { s_sound_b(fx_span(e), e.g32(4)); }, "sound_b");
    ee.hle(0x00241AD8, [](Ee& e) { s_spark(fx_span(e), s32(e.g32(4)), e.g32(5)); }, "spark");
    ee.hle(0x00241CA8, [](Ee& e) { s_spark_b(fx_span(e), s32(e.g32(4)), e.g32(5), s32(e.g32(6))); }, "spark_b");
    ee.hle(0x00220F38, [](Ee& e) { s_rumble(fx_span(e), s32(e.g32(4)), e.g32(5)); }, "rumble");
    ee.hle(0x0023C178, [](Ee& e) { s_spawn(fx_span(e), e.g32(4), e.g32(5)); }, "spawn");
    ee.hle(0x0023BFF8, [](Ee& e) { s_spawn_b(fx_span(e), e.g32(4), e.g32(5)); }, "spawn_b");
    ee.hle(0x001A89C8,
           [](Ee& e) {
               u32 v[4];
               s_point(fx_span(e), e.g32(5), v);
               for (u32 i = 0; i < 4; i++)
                   e.w32(e.g32(4) + 4 * i, v[i]);
               e.set_v0(1);
           },
           "scene_point");
    ee.hle(0x001A8110, [](Ee& e) { s_limb(fx_span(e), e.g32(4), e.g32(5), e.g32(6)); }, "limb");
    ee.hle(0x001FEE60, [](Ee& e) { s_text(fx_span(e), e.g32(4), e.g32(5), e.g32(6)); }, "text");
    ee.hle(0x001FEED8, [](Ee& e) { s_text_b(fx_span(e), e.g32(4), e.g32(5), e.g32(6), e.g32(7)); }, "text_b");
    ee.hle(0x0021E890,
           [](Ee& e) { s_task(fx_span(e), e.g32(4), e.g32(5), e.g32(6), e.g32(7), e.g32(8), s32(e.g32(9))); },
           "task");
    ee.hle(0x00226BE8, [](Ee& e) { s_camera(fx_span(e), e.g32(4), e.g32(5), e.g32(6)); }, "camera");
    ee.hle(0x00224A48, [](Ee& e) { s_hit(fx_span(e), e.g32(4), e.g32(5), e.g32(6), e.g32(7)); }, "hit");
    ee.hle(0x00193A90, [](Ee& e) { s_model(fx_span(e), e.g32(4), e.g32(5)); }, "model");
    ee.hle(0x00255B38,
           [](Ee& e) {
               u32 v[4];
               for (u32 i = 0; i < 4; i++)
                   v[i] = e.r32(e.g32(5) + 4 * i);
               s_transform(fx_span(e), e.g32(4), v);
               for (u32 i = 0; i < 4; i++)
                   e.w32(e.g32(5) + 4 * i, v[i]);
           },
           "transform");
    ee.hle(0x001B2438, [](Ee& e) { s_pose(fx_span(e), e.g32(4), e.g32(5)); }, "pose");
}

inline constexpr u32 kEffectStubbed[] = {0x00216538, 0x00216570, 0x00241AD8, 0x00241CA8, 0x00220F38, 0x0023C178,
                            0x0023BFF8, 0x001A89C8, 0x001A8110, 0x001FEE60, 0x001FEED8, 0x0021E890,
                            0x00226BE8, 0x00224A48, 0x00193A90, 0x00255B38, 0x001B2438};


} // namespace t4r::diff::fx
