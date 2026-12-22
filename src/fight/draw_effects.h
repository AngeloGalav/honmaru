#pragma once

// The effects drawn over the scene (J8.6): the limbs' and the sword's trails, the hits' rings, the floor's grid and the
// screen's glow, ported from docs/specs/draw_pass.md §7.

#include "fight/draw_nodes.h"

namespace t4r::fight {

// fn @ 0x246DC8(fighter): the trails of its hands and feet; 0x245F30(trails, fighter): whether they show;
// 0x2465B8(trails, k): one of them.
void draw_trails(std::span<u8> ram, StepCall call, u32 fighter);
void trails_state(std::span<u8> ram, StepCall call, u32 trails, u32 fighter);
void draw_trail(std::span<u8> ram, StepCall call, u32 trails, u32 k);
// fn @ 0x247F80(fighter): the sword's.
void draw_sword_trail(std::span<u8> ram, StepCall call, u32 fighter);
// fn @ 0x248498, 0x2370F0(ring): the hits' rings, layouts in the scene.
void draw_rings(std::span<u8> ram, StepCall call, u32 sp);
void draw_ring(std::span<u8> ram, StepCall call, u32 ring, u32 sp);
// fn @ 0x20DB98: the floor's grid.
void draw_grid(std::span<u8> ram, StepCall call);
// fn @ 0x1FEFE0: the picture so far, over itself.
void draw_glow(std::span<u8> ram, StepCall call);

} // namespace t4r::fight
