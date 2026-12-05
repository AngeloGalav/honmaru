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

} // namespace t4r::fight
