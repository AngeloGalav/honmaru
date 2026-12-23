#pragma once

// The front end's list pushes (J8.5): the routines that append records to the menu screens' lists,
// which the drawer 0x1F76D0 renders (docs/specs/menus.md §9, core/scene/hud_lists.cpp).

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// fn @ 0x1F2B60(tex, flags, corners*, grey; f12 u, f13 v, f14 alpha): one quad on list 0x86 (the
// select grid), textures from table 0x85.
void front_grid_quad_push(std::span<u8> ram, u32 tex, u32 flags, u32 corners, u32 grey, u32 u, u32 v,
                          u32 alpha, u32 sp, StepCall call);
// fn @ 0x1F2500(tex, flags, corners*, rgb*; f12 u, f13 v, f14 alpha): one quad on list 0x7D, textures
// from table 0x7A.
void front_quad_push(std::span<u8> ram, u32 tex, u32 flags, u32 corners, u32 rgb, u32 u, u32 v, u32 alpha,
                     u32 sp, StepCall call);
// fn @ 0x1F2430(pic, flags, x, y, z, sx, sy; f12 alpha): one sprite on list 0x7C.
void front_sprite_push(std::span<u8> ram, u32 pic, u32 flags, u32 x, u32 y, u32 z, u32 sx, u32 sy,
                       u32 alpha, StepCall call);
// fn @ 0x1F2830: 0x1F2500 for list 0x83 (at most 8 records), textures from table 0x82 (tex < 0x1C).
void front_quad83_push(std::span<u8> ram, u32 tex, u32 flags, u32 corners, u32 rgb, u32 u, u32 v, u32 alpha,
                       u32 sp, StepCall call);
// fn @ 0x1F2360: 0x1F2430 for list 0x7B (count 0x3568B8).
// fn @ 0x1F2E70(tex, flags, corners*; f12 u, f13 v, f14 alpha): the quad push for list 0x80 (at most 4
// records), textures from table 0x7F (tex < 0x18), grey 0x80.
void front_quad80_push(std::span<u8> ram, u32 tex, u32 flags, u32 corners, u32 u, u32 v, u32 alpha, u32 sp,
                       StepCall call);
// fn @ 0x1F3170(tex, flags, corners*; f12 u, f13 v, f14 alpha): the quad push for list 0x89 (at most 0x10
// records), textures from table 0x88 (tex < 0x28), grey 0x80.
void front_quad89_push(std::span<u8> ram, u32 tex, u32 flags, u32 corners, u32 u, u32 v, u32 alpha, u32 sp,
                       StepCall call);
// fn @ 0x1F3470(tex, flags, corners*; f12 a, f13 b, f14 c, f15 d, f16 alpha): list 0x89 with all four (u, v)
// numerators given (docs/specs/menus.md §9.9).
void front_quad89_uv_push(std::span<u8> ram, u32 tex, u32 flags, u32 corners, u32 a, u32 b, u32 cv, u32 d,
                          u32 alpha, u32 sp, StepCall call);
void front_sprite7b_push(std::span<u8> ram, u32 pic, u32 flags, u32 x, u32 y, u32 z, u32 sx, u32 sy,
                         u32 alpha, StepCall call);

} // namespace t4r::fight
