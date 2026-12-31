// A round's start (J8.5): where the fighters stand, their skeletons' first values, the computer players'
// records and what the fight runs beside them. Ported from docs/specs/round_start.md.

#pragma once

#include <span>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

void round_places(std::span<u8> ram, StepCall call, u32 act, u32 sp);           // 0x1A74C0
void crowd_places(std::span<u8> ram, StepCall call);                            // 0x1A8320
void first_move_centre(std::span<u8> ram, StepCall call, u32 f, u32 sp);        // 0x1A7F58
void round_state_first(std::span<u8> ram, u32 act);                             // 0x1BB3A0
u32 demo_player_place(std::span<u8> ram, StepCall call, u32 to, u32 angle);     // 0x25C490
void push_boxes_update(std::span<u8> ram, StepCall call, u32 f);                // 0x1AE5F8
void fighter_skeleton_start(std::span<u8> ram, StepCall call, u32 f);           // 0x182430
// While it lives, the skeletons that start are started over or moved before anybody looks: of what is written over then, unread, nothing is worked out.
// Only for the game itself: where the calls are watched, and in the exact build, everything is.
class SkeletonStarts {
public:
    enum Then { kWhole, kAgain, kMoved }; // what follows: nothing known, another start (and what comes between), the motion's tick
    explicit SkeletonStarts(Then then);
    ~SkeletonStarts();
};
// Both starts that are followed by the motion's tick, each with its 0x1A7180, the second one's world matrices beside the first's. False: nobody helps, nothing was done.
bool skeletons_start_beside(std::span<u8> ram, u32 f0, u32 f1);
void fighter_parts_find(std::span<u8> ram, u32 f);                              // 0x258260
void feet_start(std::span<u8> ram, StepCall call, u32 f);                       // 0x186810
void head_aim_start(std::span<u8> ram, StepCall call, u32 f);                   // 0x18B410
void trail_set_start(std::span<u8> ram, StepCall call, u32 to, u32 f);          // 0x245CB0
void trail_start(std::span<u8> ram, StepCall call, u32 f);                      // 0x246D60
void trails_start(std::span<u8> ram, StepCall call, u32 f0, u32 f1);            // 0x246CD8
void first_poses_cache(std::span<u8> ram, StepCall call);                       // 0x2598F8
// Before pose i of a motion's is read, `first` being where its poses begin: samples it if it is still only marked.
void first_pose(std::span<u8> ram, StepCall call, u32 motion, u32 first, u32 i);
void first_poses_some(std::span<u8> ram, StepCall call, u32 most); // the next ones, so that a frame samples `most` with those it read first (0: none, a new frame)
void first_poses_finish(std::span<u8> ram, StepCall call); // all that are left, for the tests: then the RAM is the original's
u32 first_poses_add(std::span<u8> ram, StepCall call, u32 to, u32 end, u32 record, u32 f); // 0x259798
void motion_pose_world(std::span<u8> ram, StepCall call, u32 f, u32 t);         // 0x253E28
void scene_push(std::span<u8> ram, StepCall call, u32 body, u32 point, u32 sp); // 0x255B38
void camera_round_start(std::span<u8> ram, StepCall call, u32 f0, u32 f1, u32 sp);              // 0x216880
void camera_place_side(std::span<u8> ram, StepCall call, u32 f0, u32 f1, u32 behind, u32 sp);   // 0x217088
void computer_players_start(std::span<u8> ram, StepCall call);                  // 0x1C3478
void computer_level_start(std::span<u8> ram, StepCall call);                    // 0x1C2D60
void computer_level_set(std::span<u8> ram, StepCall call, u32 f, s32 level, s32 rank); // 0x1D36B8
void move_names_draw(std::span<u8> ram, StepCall call);                         // 0x1AABD8
void pause_menu_tick(std::span<u8> ram, StepCall call, u32 first, u32 paused);  // 0x1A9450
void pause_line_set(std::span<u8> ram, u8 line);                                 // 0x270270
void stage_sound_levels(std::span<u8> ram, StepCall call, u32 near_, u32 far_, u32 at, u32 left, u32 right, u32 sp); // 0x221778
void stage_sound_near(std::span<u8> ram, StepCall call, u32 at, u32 near_, u32 far_, u32 sp); // 0x221A08, 0x2225B0
void stage_sound_again(std::span<u8> ram, StepCall call, u32 at);               // 0x221A58
void stage_sounds_wait(std::span<u8> ram, StepCall call);                       // 0x221700

} // namespace t4r::fight
