#pragma once

// The move-setup step (J4): the per-fighter dispatcher that takes a queued move, or else advances
// the move clock. The facts are in docs/specs/move_setup_step.md. Like the other ports it works
// on a byte image of EE RAM indexed by EE address.

#include "base/bytes.h"

namespace t4r::fight {

// The callees with their own worlds (camera, animation, keyframes, stage, opponents). The default
// hooks are the ports; the differential test swaps them for logging stand-ins to reach every path
// of the dispatcher itself.
struct MoveSetupHooks {
    u32 (*view_probe)(std::span<u8> ram, u32 fighter, u32 frame);          // 0x1B9E50
    void (*pending_swap)(std::span<u8> ram, u32 fighter);                  // 0x1B3D18
    void (*facing)(std::span<u8> ram, u32 fighter, u32 other);             // 0x1A54A0
    void (*pose)(std::span<u8> ram, u32 fighter, u32 record);              // 0x1B2438
    u32 (*yaw)(std::span<u8> ram, u32 fighter, u32 source, u32 t, u32 frame); // 0x1A0D40
    void (*follow)(std::span<u8> ram, u32 fighter, u32 source, u32 flag, u32 t,
                   u32 frame);                                             // 0x1A0DE0
    void (*snap)(std::span<u8> ram, u32 fighter, u32 other, u32 flag, u32 frame); // 0x1A1188
    void (*launch)(std::span<u8> ram, u32 fighter);                        // 0x1B1550
    void (*speed)(std::span<u8> ram, u32 fighter);                         // 0x1B1048
    u32 (*floor)(ByteSpan ram, u32 point);                                 // 0x189D18
};

// The ported callees.
const MoveSetupHooks& move_setup_default_hooks();

// The original's 0x1A25A8(fighter, other). frame is 0x60 bytes of scratch standing in for the
// original's stack (the callees' frames).
void move_setup(std::span<u8> ram, u32 fighter, u32 other, u32 frame,
                const MoveSetupHooks& hooks = move_setup_default_hooks());

// fn @ 0x1A14F8(v): the speed-scale setter — stores v at 0x35609C, or 1 when v is zero
// (move_setup_step.md §6 multiplies that word into the clock speed; the game passes the
// constants 0x1000 and 0x1333). The original leaves v0 undefined on the taken path; no caller
// reads it.
// fn @ 0x1A1558(): the same scale as an f32 — float(s32@0x35609C) · 2⁻¹², returned in f0.
u32 move_speed_scale_f(ByteSpan ram);
void move_speed_scale_set(std::span<u8> ram, u32 v);

// fn @ 0x1A1530(): the speed-scale reset — calls the setter with 0x1000, so 0x35609C = 0x1000.
void move_speed_scale_reset(std::span<u8> ram);

} // namespace t4r::fight
