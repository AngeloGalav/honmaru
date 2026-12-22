// Tekken Force's camera (J8.5). docs/specs/tekken_force.md §4.
#pragma once

#include <span>

#include "base/bytes.h"
#include "base/ee_float.h"
#include "fight/round_start.h"

namespace t4r::fight {

void force_camera(std::span<u8> ram, StepCall call, u32 shot, u32 one, u32 two, u32 sp); // 0x21BFF8
// Eye `out` and target `aim`, part of the way from the last frame's: turns the short way round. Gives `lens` back.
ee::F camera_blend_round(std::span<u8> ram, StepCall call, u32 out, u32 aim, u32 eye, u32 at, u32 last_eye, u32 last_at, u32 sp, ee::F lens,
                         ee::F part, ee::F turn);                                                          // 0x21DBA8
ee::F camera_angles(std::span<u8> ram, StepCall call, u32 eye, u32 at, u32 pitch, u32 yaw);                // 0x215F60

} // namespace t4r::fight
