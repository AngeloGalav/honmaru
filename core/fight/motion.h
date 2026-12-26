#pragma once

// The root-motion step's routines (J8.1, D18 / criterion 3): how a fighter's motion sample becomes
// its position and facing each frame. The facts are in docs/specs/juggle_walls.md §1 and
// docs/specs/root_motion.md. Callees the ports reach by address go through the hook (dispatch.h's
// hook_call_f: integer arguments a0.., float arguments f12..; the result is f0 for float callees).

#include "base/bytes.h"
#include "fight/motion_work.h"

namespace t4r::fight {

using MotionCall = u32 (*)(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf);

// fn @ 0x185168(obj, mode) -> 0/1: re-level the three rotations at obj+0x30 / +0x40 / +0x50
// (quaternions) around the yaw of obj+0x20 (root_motion.md §1). sp is the original's 0x150-byte
// frame (scratch matrices at sp+0, +0x40, +0x80, the axis at +0xC0).
u32 motion_relevel(std::span<u8> ram, u32 obj, u32 mode, u32 sp, MotionCall call);

// fn @ 0x185320(dst, motion, types, frame, n) -> 0 / -1: the n s16 values of one motion frame
// (root_motion.md §2, the RAM form of skeleton.md §5.7's codec).
u32 motion_frame_values(std::span<u8> ram, u32 dst, u32 motion, u32 types, s32 frame, s32 n, const MotionWork& work = kMotionWork);

// fn @ 0x184D30(bank, out, obj, t): the 23 channel records of a motion at time t (root_motion.md §3).
// sp is the original's 0x120-byte frame.
void motion_sample(std::span<u8> ram, u32 bank, u32 out, u32 obj, u32 t, u32 sp, MotionCall call, const MotionWork& work = kMotionWork);

// fn @ 0x1852E0(bank, out, obj, mode, t): sample, then re-level out (root_motion.md §4).
u32 motion_sample_relevel(std::span<u8> ram, u32 bank, u32 out, u32 obj, u32 mode, u32 t, MotionCall call);

// fn @ 0x1856B8(out, bank, entry, t) -> 0 / -1: decode a bank motion at time t into c channel
// records (root_motion.md §5). sp is the original's 0x130-byte frame.
u32 motion_decode(std::span<u8> ram, u32 out, u32 bank, s32 entry, u32 t, u32 sp, MotionCall call, const MotionWork& work = kMotionWork);

// fn @ 0x1833D0(f): the root-motion step, the frame's position update (root_motion.md §6).
// sp is the original's 0xC0-byte frame.
void root_motion_step(std::span<u8> ram, u32 f, u32 sp, MotionCall call);
// Its two parts: up to the state pump (0x253440), and from there to the skeleton (0x183170).
void root_motion_sample(std::span<u8> ram, u32 f, u32 sp, MotionCall call, const MotionWork& work = kMotionWork);
void root_motion_move(std::span<u8> ram, u32 f, u32 sp, MotionCall call);

// fn @ 0x197EE0(all): both fighters' root motion and the post-motion steps (root_motion.md §7).
void fighters_motion_tick(std::span<u8> ram, u32 all, MotionCall call);

} // namespace t4r::fight
