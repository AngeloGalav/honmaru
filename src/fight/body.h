#pragma once

// The fighter body against the stage (J4, job 8): the per-bone floor and ceiling step of the
// body collision. Facts in docs/specs/juggle_walls.md. Like the other ports these work on a byte
// image of EE RAM indexed by EE address; float values are PS2 float bits.

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x1873B8(P, A, B, side, bone, flag, r): one bone's floor/ceiling step. P, A and
// B are 16-byte vectors (B may be 0); r is a height offset (float bits). Keeps its state in the
// per-side, per-bone tables at 0x1CE6630 (0x70 bytes) and 0x1CE6DA0 (0xC bytes) and sets the bone's
// bit in the near-floor (0x1CE6D60) and near-ceiling (0x1CE6D80) masks. Returns 1 when P moved
// (and P = the corrected point), else 0.
u32 body_bone_step(std::span<u8> ram, u32 P, u32 A, u32 B, u32 side, u32 bone, u32 flag, u32 r);

} // namespace t4r::fight
