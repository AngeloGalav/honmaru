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

// fn @ 0x1B23B0(id, rec, delta): the blend gate of frame_data.md — with the tbl15c entry
// (rec+0x15c, 4-byte {u16 start, u16 flag} entries) at `delta`, scan the tbl13c list
// (rec+0x13c, u16s terminated by 0) from the entry's start index: nonzero when the flag is
// set and the id is absent, or the flag is clear and the id appears.
u32 blend_check(ByteSpan ram, u32 id, u32 rec, s32 delta);

// The original's 0x1AAA60(fighter, pose): registers the pose in the 2×8 slot table at
// 0x2AE944 ({timer, pose pointer} slots, bank = (fighter+0x3e & 1)); every registered slot
// (timer ≥ 0x55) subtracts its elapsed time from the non-empty slots of the bank, floored at
// 0. Returns without writing when the mode is 7 and the 0x2AF20C flag is clear, or the mode is
// not 7 and the 0x2AE63C gate is closed (the mode-7 path skips that gate), or no slot is free.
void pose_slot_apply(std::span<u8> ram, u32 fighter, u32 pose);

// fn @ 0x1AA9F0(): clears the timer word of every slot of the 2×8 pose slot table at 0x2AE944
// (stride 8: {timer, pose pointer}, pose.md "Slot registration"; round_flow.md step 1).
void pose_slot_timers_clear(std::span<u8> ram);

// The original's 0x1AC448(): the mode-7 slot gate — game mode (u32@0x2A8BF8) is 7 and the flag
// u32@0x2AF20C is 1 (frame_data.md "Slot registration").
bool mode7_flag(ByteSpan ram);

// The original's 0x1AC3F8(): the f+0x1A1 gate of round_flow.md step 10 — game mode (u32@0x2A8BF8)
// is 7, u32@0x2AF1F8 is 0 and u32@0x2AF248 is 5 or 10.
bool mode7_state_flag(ByteSpan ram);

} // namespace t4r::fight
