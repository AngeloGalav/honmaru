// What the loader does with a stage's files (J8.5): objects, colliders, lights, animated textures and the 2D.
// Ported from docs/specs/loader.md §9.

#pragma once

#include <span>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

void stage_models_load(std::span<u8> ram, StepCall call, u32 file);                         // 0x20F6B8
void stage_rig_build(std::span<u8> ram, StepCall call, u32 rig, u32 file, u32 grouped, u32 index, u32 sp); // 0x20EA88
void stage_boxes_load(std::span<u8> ram, StepCall call, u32 file, s32 which, u32 kind);     // 0x20A228
void stage_lights_load(std::span<u8> ram, StepCall call, u32 file);                         // 0x206B50
void stage_chains_load(std::span<u8> ram, StepCall call, u32 file, u32 sp);                 // 0x256BE0
void stage_links_load(std::span<u8> ram, StepCall call, u32 file, u32 which, u32 kind);     // 0x20CB18
void stage_links_relocate(std::span<u8> ram, StepCall call, u32 file, u32 kind, u32 which, u32 out); // 0x20CA58
void stage_links_resolve(std::span<u8> ram, StepCall call, u32 file, u32 which, u32 out);   // 0x20C730
void stage_repeats_build(std::span<u8> ram, StepCall call);                                 // 0x209348
s32 model_id_difference(std::span<const u8> ram, u32 a, u32 b);                             // 0x209330
void repeat_grid(std::span<u8> ram, u32 set);                                               // 0x23D458
void repeat_ring(std::span<u8> ram, StepCall call, u32 set);                                // 0x23E0C0
void stage_textures_load(std::span<u8> ram, StepCall call, u32 file, u32 sp);               // 0x2341A8
void stage_models_again(std::span<u8> ram, StepCall call);                                  // 0x20F7F0
void stage_model_again(std::span<u8> ram, StepCall call, u32 model, u32 first);             // 0x20F788
void stage_things_again(std::span<u8> ram, StepCall call, u32 which);                       // 0x20AB20
void stage_links_again(std::span<u8> ram, StepCall call, u32 which);                        // 0x20CAD0
void stage_links_restore(std::span<u8> ram, u32 set, u32 values);                           // 0x20C9D0
void stage_actors_again(std::span<u8> ram, StepCall call);                                  // 0x20CD78
void stage_textures_start(std::span<u8> ram, StepCall call, u32 to, u32 tables, s32 count, u32 lists); // 0x233E38
void fighter_textures_load(std::span<u8> ram, StepCall call, u32 fighter, u32 file);        // 0x23A500
void stage_places_load(std::span<u8> ram, StepCall call, u32 file);                         // 0x214240
void stage_places_sort(std::span<u8> ram, StepCall call, u32 file);                         // 0x213FB0
void hud_layout_load(std::span<u8> ram, StepCall call, u32 file);                           // 0x213890
void hud_layout_index(std::span<u8> ram, StepCall call, u32 layout);                        // 0x2125A8

} // namespace t4r::fight
