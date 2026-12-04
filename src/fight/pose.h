#pragma once

// Pose evaluation (J4): the per-frame blend-pose walk over the animation record and the pose
// slot registration it ends in. The facts are in docs/specs/frame_data.md "Poses".

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x1B2438(fighter, src): walks the pose list of the animation record at
// fighter+0x54. src is the current move record (or 0); its u16 at +0x14 is the pose id pushed
// into the fighter's 16-entry ring at fighter+0xd88. For each pose whose frame window covers
// the current frame it walks the blend-condition list; when a pose applies it bumps the
// per-pose counter, stores the pose at fighter+0x140 / its index at fighter+0x2d4 and
// registers it with pose_slot_apply (skipped for type 7).
void pose_eval(std::span<u8> ram, u32 fighter, u32 src);

// The original's 0x1AAA60(fighter, pose): registers the pose in the 2×8 slot table at
// 0x2AE944 ({timer, pose pointer} slots, bank = (fighter+0x3e & 1)); every registered slot
// (timer ≥ 0x55) subtracts its elapsed time from the non-empty slots of the bank, floored at
// 0. Returns without writing when the mode is 7 and the 0x2AF20C flag is clear, or the mode is
// not 7 and the 0x2AE63C gate is closed (the mode-7 path skips that gate), or no slot is free.
void pose_slot_apply(std::span<u8> ram, u32 fighter, u32 pose);

} // namespace t4r::fight
