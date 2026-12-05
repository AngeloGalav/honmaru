#pragma once

// The requirement effects (J4): the original's 0x1C1240(req, fighter, phase), one {u16 id, u16
// param} pair with bit 15 set applied to a fighter. The facts are in docs/specs/requirements.md
// §5.1. Like the other ports it works on a byte image of EE RAM indexed by EE address.

#include "base/bytes.h"

namespace t4r::fight {

// The callees outside the fight core (sound, particles, pad rumble, on-screen text, camera, the
// scene graph) and the pose evaluator. Vectors are four PS2 floats {x, y, z, w}.
struct EffectHooks {
    void (*sound_a)(std::span<u8> ram, u32 arg);                                  // 0x216538
    void (*sound_b)(std::span<u8> ram, u32 arg);                                  // 0x216570
    void (*hit_spark)(std::span<u8> ram, s32 port, u32 pos);                      // 0x241AD8
    void (*hit_spark_b)(std::span<u8> ram, s32 port, u32 pos, s32 arg);           // 0x241CA8
    void (*rumble)(std::span<u8> ram, s32 port, u32 kind);                        // 0x220F38
    void (*spawn)(std::span<u8> ram, u32 kind, u32 staging);                      // 0x23C178
    void (*spawn_b)(std::span<u8> ram, u32 id, u32 staging);                      // 0x23BFF8
    void (*scene_point)(std::span<u8> ram, u32 id, u32 out[4]);                   // 0x1A89C8
    void (*limb_effect)(std::span<u8> ram, u32 fighter, u32 p, u32 kind);         // 0x1A8110
    void (*text)(std::span<u8> ram, u32 a, u32 b, u32 c);                         // 0x1FEE60
    void (*text_b)(std::span<u8> ram, u32 a, u32 b, u32 c, u32 d);                // 0x1FEED8
    void (*task)(std::span<u8> ram, u32 list, u32 kind, u32 f, u32 g, u32 p, s32 arg); // 0x21E890
    void (*camera)(std::span<u8> ram, u32 fighter, u32 kind, u32 p);              // 0x226BE8
    void (*hit_effect)(std::span<u8> ram, u32 fighter, u32 p, u32 a, u32 b);      // 0x224A48
    void (*model_reset)(std::span<u8> ram, u32 model, u32 arg);                   // 0x193A90
    void (*transform)(std::span<u8> ram, u32 matrix, u32 vec[4]);                 // 0x255B38
    void (*pose)(std::span<u8> ram, u32 fighter, u32 record);                     // 0x1B2438
};

// The pose evaluator and no-ops for the subsystems not ported yet.
const EffectHooks& effect_default_hooks();

// The original's 0x1C1240(req, fighter, phase).
void req_effect(std::span<u8> ram, u32 req, u32 fighter, u32 phase,
                const EffectHooks& hooks = effect_default_hooks());

// req_effect with the default hooks, as the transition chain's EffectFn.
void req_effect_default(std::span<u8> ram, u32 req, u32 fighter, u32 phase);

// The original's 0x1C1188(f, id): with f's mode not 0, 1. Otherwise look for id in the eight s16
// slots at f+0x29C: found, 0; not found, record it in the first free slot (-1) if any, and 1.
u32 effect_once(std::span<u8> ram, u32 fighter, s16 id);

} // namespace t4r::fight
