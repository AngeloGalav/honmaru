#pragma once

// A frame's drawing around the display list (J8.6), ported from docs/specs/draw_pass.md §2 and §8: what is made ready for the
// fighters, and the steps of the 3D in the main loop's order.

#include <functional>

#include "fight/draw_list.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// fn @ 0x1FFA70: the fighters' list, their lamps and their bones' matrices for this frame's camera.
void fighters_ready(std::span<u8> ram, StepCall call, u32 sp);
// The next fighters_ready may leave the bones' matrices for draw_frame, which has them made before it draws the fighters (draw_rigs_start).
void bones_may_wait(bool may);
const void* bones_waiting(u32 rig); // of this frame: what bones_work needs, on any thread; null: they are there
void bones_work(std::span<u8> ram, const void* waiting);
// fn @ 0x208458(set, to): the lamps of a light set (or of the winner's close-up), with kind 10's two that flicker.
void lamps_ready(std::span<u8> ram, StepCall call, u32 set, u32 to, u32 sp);

// The main loop from 0x2324C8 to 0x1FEFE0: the frame's two lists, the environment's at kDrawList and the pictures' at
// kDrawFrame, each closed by an END.
constexpr u32 kDrawFrame = 0x1000A0;
// `begun`: called once the helpers have what is done beside this thread, before anything is waited for.
void draw_frame(std::span<u8> ram, StepCall call, const std::function<void()>& begun = {});

} // namespace t4r::fight
