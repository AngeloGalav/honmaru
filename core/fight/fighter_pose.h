#pragma once

// A fighter's pose for the frame (J8.5): the motion sample with its blend from the previous move,
// the matrices of the 18 bones, the head's turn, the light set, and the walls against an extra
// fighter. Facts in docs/specs/fighter_pose.md. RAM is a byte image of EE RAM; floats are bits.

#include <functional>

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

// fn @ 0x25ABA0(f, still): the whole pose. Members of a Tekken Force row (kind 5) repeat their
// leader's. `still` keeps the head and the ground height as they were.
void fighter_pose_frame(std::span<u8> ram, StepCall call, u32 f, u32 still, u32 sp);
// The same in three parts, for a fighter of whom pose_goes_apart: the middle, most of it, touches only the fighter's own memory and reads the place of the
// player's (demo_pad_fighters). Its calls have to work beside the game (second_motion.h); `sample_sp` is 0x25A5D0's frame.
bool pose_goes_apart(ByteSpan ram, u32 f);
void pose_begin(std::span<u8> ram, StepCall call, u32 f);
void pose_middle(std::span<u8> ram, StepCall call, u32 f, u32 still, u32 sample_sp);
void pose_end(std::span<u8> ram, StepCall call, u32 f, u32 still, u32 sp);
// What is only drawn of the people behind the fight may be done beside the game: after people_may(true) the poses leave it, people_start begins it,
// and nothing reads the people's bones or pose +0x10 before people_over. person_hidden: +0x10 is to be 0 in the end; false if the pose is done.
void people_may(bool may);
bool people_may(); // and there is a helper
void people_start(std::span<u8> ram);
bool person_hidden(u32 pose);
void people_after(std::function<void()> work); // on this thread, once their bones are there: in people_over, or now if nobody is being posed
void people_over(std::span<u8> ram);
// fn @ 0x25A5D0(f, still): the motion sample, the blend and the bones' local matrices.
void fighter_pose_sample(std::span<u8> ram, StepCall call, u32 f, u32 still, u32 sp);
// fn @ 0x255E78(f): the step of the blend between two moves (f+0xE74: 0 none, 1..3 its kinds).
void pose_blend_step(std::span<u8> ram, StepCall call, u32 f);
// fn @ 0x256318(f): the start of a blend: which frames it goes between, and the root's offset.
void pose_blend_start(std::span<u8> ram, StepCall call, u32 f, u32 sp);
// fn @ 0x259AA0(id, out, f, mode, f12 = frame): the 23 quads of a motion's frame, from the cached
// first poses when the motion is among them.
void motion_pose_sample(std::span<u8> ram, StepCall call, u32 id, u32 out, u32 f, u32 mode, u32 frame);
// fn @ 0x25A158(f): the root matrix (f+0xDD0) and the ground position (f+0x14).
void fighter_root_place(std::span<u8> ram, u32 f, u32 sp);
// fn @ 0x25A498(f, still): the floor's height under the fighter, followed when it drops.
void fighter_floor_follow(std::span<u8> ram, StepCall call, u32 f, u32 still);
// fn @ 0x257D88(g, f, still): the head's turn towards the opponent.
void fighter_head_turn(std::span<u8> ram, StepCall call, u32 g, u32 f, u32 still, u32 sp);
// fn @ 0x208D38(out, pose, pos): the light directions (out) and colours (out + 0x40) at pos.
void fighter_lights(std::span<u8> ram, StepCall call, u32 out, u32 pose, u32 pos, u32 sp);
// fn @ 0x1B89C8(f): the wall push of an extra fighter (the hips and the last body point only).
void extra_wall_push(std::span<u8> ram, StepCall call, u32 f, u32 sp);

// fn @ 0x226BE8(f, how, id): a sound effect: how 0 is nobody's, 1 and 2 the fighter's own.
void effect_sound(std::span<u8> ram, StepCall call, u32 f, s32 how, u32 id);
// fn @ 0x2256B0(f, id): one of the character's own sounds (bits 12..15: the bank).
void character_sound(std::span<u8> ram, StepCall call, u32 f, u32 id);
// fn @ 0x2254F8(i): 1 when the counter i of 0x2CCE70 ran out, which starts it again.
u32 sound_gate(std::span<u8> ram, u32 i);
// fn @ 0x19AFA8(hook, v): the replay's total for a stage object.
void replay_damage_add(std::span<u8> ram, StepCall call, u32 hook, u32 v);

} // namespace t4r::fight
