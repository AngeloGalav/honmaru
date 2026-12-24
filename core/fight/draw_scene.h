#pragma once

// The frame's main pass in the display list (J8.6): the stage, the shadows, the fighters and the hits' sprites from far
// to near, ported from docs/specs/draw_pass.md §6.

#include "fight/draw_nodes.h"

namespace t4r::fight {

// fn @ 0x196940: the pass.
void draw_main(std::span<u8> ram, StepCall call, u32 sp);
// fn @ 0x2529E0(stage): the fog.
void draw_fog(std::span<u8> ram, StepCall call, u32 stage);
// fn @ 0x20CEA8: what the stage's things do in time (sparks, debris, shown and hidden parts).
void stage_scripts(std::span<u8> ram, StepCall call, u32 sp);
// fn @ 0x2064D8, 0x209EE0(thing), 0x209E88(thing): the stage's things that moved.
void stage_things(std::span<u8> ram, StepCall call);
void stage_thing_place(std::span<u8> ram, StepCall call, u32 thing);
void stage_thing_show(std::span<u8> ram, u32 thing);
// fn @ 0x20E218(block): the bystanders' props.
void prop_places(std::span<u8> ram, StepCall call, u32 block);
// fn @ 0x1FF030: the light on the ground, 0x20EA38(shown) its model.
void draw_ground_light(std::span<u8> ram, StepCall call);
void show_ground_light(std::span<u8> ram, StepCall call, u32 shown);
// fn @ 0x182040, 0x257A60(fighter): the fighters' shadows.
void draw_shadows(std::span<u8> ram, StepCall call, u32 sp);
void draw_shadow(std::span<u8> ram, StepCall call, u32 fighter, u32 sp);
// fn @ 0x257C20(centre, radius): the sphere takes no part in the last shadow drawn.
bool out_of_shadow(ByteSpan ram, u32 centre, u32 radius);
// fn @ 0x256EC0(mesh).
void draw_shadow_mesh(std::span<u8> ram, u32 mesh);
// fn @ 0x182128(root, fighter), 0x182370(root, fighter): what is seen through, sorted and drawn.
void sort_seen_through(std::span<u8> ram, StepCall call, u32 root, u32 fighter);
void draw_seen_through(std::span<u8> ram, StepCall call, u32 root, u32 fighter, u32 sp);
// fn @ 0x1FF738(item), 0x25BD38(item), 0x23C328(item): one of them.
void draw_fighter_item(std::span<u8> ram, StepCall call, u32 item);
void draw_bystander_item(std::span<u8> ram, StepCall call, u32 item, u32 sp);
void draw_sprite_item(std::span<u8> ram, StepCall call, u32 item);
// fn @ 0x23A778: the sprites in front of everything.
void draw_sprites(std::span<u8> ram, StepCall call);
void draw_sprites_start(std::span<u8> ram, StepCall call); // the frame's start: a helper, if there is one, works them out until then
// fn @ 0x240350(when): the blur of a hit.
void draw_blur(std::span<u8> ram, StepCall call, s32 when);

} // namespace t4r::fight
