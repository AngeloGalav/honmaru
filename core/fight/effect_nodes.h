#pragma once

// What the pieces of an effect do each frame (J8.5): the routines the node list 0x1CD7B60 calls for sparks, dust and the
// sun's flare. Facts in docs/specs/hit_sparks.md section 6. `node` is the list's record; `sp` the original's frame.

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r {
class Side;
}

namespace t4r::fight {

void node_on_motion(std::span<u8> ram, StepCall call, u32 node, bool loop); // 0x2372A8, 0x2374D8: a joint of a .mot
void node_curl(std::span<u8> ram, StepCall call, u32 node);                 // 0x237708
void node_puff(std::span<u8> ram, StepCall call, u32 node);                 // 0x237A40
enum class Fall { flat, solid, tinted };                                    // 0x237D48, 0x2383A8, 0x238D10
void node_fall(std::span<u8> ram, StepCall call, u32 node, Fall kind);
void node_source(std::span<u8> ram, StepCall call, u32 node, u32 sp); // 0x238AA0: throws a spark now and then
void node_flare(std::span<u8> ram, StepCall call, u32 node, u32 sp);  // 0x2409F0
void node_flare_ring(std::span<u8> ram, StepCall call, u32 node);     // 0x240928
u32 stage_sun(std::span<u8> ram, StepCall call);                      // 0x2408D0
void face_matrix(std::span<u8> ram, StepCall call, u32 to, u32 way, u32 sp); // 0x251BC0
void node_show_flat(std::span<u8> ram, u32 node);                            // 0x23A6B8: on its picture's list
void node_show_solid(std::span<u8> ram, StepCall call, u32 node);            // 0x22CAB8: on the sorted list

// A splash is hundreds of flat falling pieces, a door that bursts as many curling ones. One that is under way changes nothing but itself and its picture's list, which only the sprites' drawing
// reads (draw_sprites_start), so a helper moves them and puts them on their lists while the game goes on (platform/side.h). nodes_tick holds them from
// nodes_hold to nodes_start, and with them whatever else goes on those lists meanwhile: the order on a list is the order of the drawing.
bool nodes_hold(std::span<u8> ram, StepCall call); // false when nobody helps, or this frame may not be drawn as a fight
void nodes_move(u32 node, bool curls);             // a flat falling one, or a curling one, that is under way, while the game runs
void nodes_born(std::span<u8> ram, u32 node);      // a flat falling one in its first frame, moving or not: its draws are taken here, where it stands in the order
void nodes_start();                                // all are held; a few are done at once
void nodes_over();                                 // before anyone else looks at them; next to nothing when none are held
// For the sprites' work, which comes after them, on whatever thread: null, or who has them. nodes_over() knows nothing of them from here on.
Side* nodes_hand_over();
void nodes_wait(Side* who);

// 0x1861B0: frame `f` of a motion file, a place (a place, or a turn as a quaternion) a track, 0x186138 the words of one.
u32 motion_frame(std::span<u8> ram, StepCall call, u32 to, u32 motion, u32 part, u32 f, u32 sp);
u32 motion_words(std::span<u8> ram, u32 to, u32 from, u32 head, s32 frame, s32 n);

} // namespace t4r::fight
