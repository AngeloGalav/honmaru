#pragma once

// The replay's slow motion between two filmed frames, and what the film sets off again (J8.5). Facts in
// docs/specs/replay_motion.md.

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

// fn @ 0x198130(force): the two fighters' poses of the film's moment, blended between two frames.
void replay_frame(std::span<u8> ram, StepCall call, u32 force, u32 sp);
// fn @ 0x26A1F8(t, fighter, now, next): the 22 bones; 0x26A598(t, fighter, root, root next, now, next): the root.
void replay_bones(std::span<u8> ram, StepCall call, u32 t, u32 f, u32 now, u32 next, u32 sp);
void replay_root(std::span<u8> ram, StepCall call, u32 t, u32 f, u32 root0, u32 root1, u32 now, u32 next, u32 sp);
void replay_rig(std::span<u8> ram, StepCall call, u32 f);           // 0x1839E0
void replay_world(std::span<u8> ram, StepCall call, u32 f, u32 sp); // 0x1897D0
// fn @ 0x26AC20(fighter), 0x26AB18(fighter, frame), 0x193AB8(cloth): the cloth as filmed, and its normals.
void replay_cloth(std::span<u8> ram, StepCall call, u32 f);
void replay_cloth_points(std::span<u8> ram, u32 f, u32 frame);
void cloth_normals(std::span<u8> ram, u32 cloth);

// fn @ 0x2692E8(): the frame's filmed sounds, sparks and messages, again.
void replay_events(std::span<u8> ram, StepCall call, u32 sp);
void replay_sounds(std::span<u8> ram, StepCall call, u32 list); // 0x269A10
void replay_sparks(std::span<u8> ram, StepCall call, u32 list); // 0x269CE8
u32 film_next(std::span<u8> ram, StepCall call, u32 film, u32 sp); // 0x267770

// fn @ 0x23F100(kind, at): pieces of the stage thrown out; 0x23EA40(record, place, turn) the pieces.
void debris(std::span<u8> ram, StepCall call, u32 kind, u32 at, u32 sp);
void debris_pieces(std::span<u8> ram, StepCall call, u32 rec, u32 place, u32 turn, u32 sp);
// fn @ 0x23F4A8(kind, matrix): a whole model in its place, as Tekken Force's items; 0x23F1F8(record, matrix) its pieces.
void debris_whole(std::span<u8> ram, StepCall call, u32 kind, u32 matrix);
void debris_still(std::span<u8> ram, StepCall call, u32 rec, u32 matrix, u32 sp);
void debris_step(std::span<u8> ram, StepCall call, u32 node, u32 sp); // 0x239520, each frame of a piece that flies
void debris_still_step(std::span<u8> ram, StepCall call, u32 node); // 0x23A118, each frame
void debris_end(std::span<u8> ram, u32 node);                  // 0x23E9B8
u32 debris_model(std::span<u8> ram, u32 id);                   // 0x209750
void nodes_make_room(std::span<u8> ram, StepCall call, s32 n); // 0x2336E8

} // namespace t4r::fight
