// What the loader does with a fighter's files (J8.5): the rig's model, bones, textures, cloth and chain blocks.
// Ported from docs/specs/loader.md §3.4 and §8.

#pragma once

#include <span>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// The fighter kinds of 0x202D78 (0x12-0x18, 0x1E, also 9, 0x19 and 0x20). `data` is the file. False: not one.
bool rig_file_loaded(std::span<u8> ram, StepCall call, u32 slot, u32 kind, u32 data);

void others_alloc(std::span<u8> ram, StepCall call, u32 count);                       // 0x251378
u32 rig_model_bind(std::span<u8> ram, StepCall call, u32 file, u32 rig);              // 0x200530
void rig_model_split(std::span<u8> ram, StepCall call, u32 rig, u32 file);            // 0x1FFEC8
void rig_buffers_alloc(std::span<u8> ram, StepCall call, u32 rig, u32 pool, u32 bones, u32 tag); // 0x1FFBC8
void rig_packets_relocate(std::span<u8> ram, u32 list, u32 texture, u32 matrices);    // 0x2006D8
u32 rig_bones_init(std::span<u8> ram, StepCall call, u32 rig, u32 file);              // 0x1FFD78
void bone_parent_set(std::span<u8> ram, s32 parent, s32 bone);                        // 0x253F50
void body_box_build(std::span<u8> ram, StepCall call, u32 to, u32 from, u32 rig);     // 0x2438A0
void body_boxes_build(std::span<u8> ram, StepCall call, u32 rig);                     // 0x243AA0
void chain_joint_build(std::span<u8> ram, u32 to, u32 record);                        // 0x243DB8
void chain_joints_build(std::span<u8> ram, StepCall call, u32 rig);                   // 0x244090
void rig_textures_load(std::span<u8> ram, StepCall call, u32 rig, u32 file);          // 0x244130
void cloth_load(std::span<u8> ram, StepCall call, u32 rig, u32 file);                 // 0x245080
void cloth_relocate(std::span<u8> ram, StepCall call, u32 cloth);                     // 0x244D40
void cloth_model_init(std::span<u8> ram, StepCall call, u32 rig);                     // 0x244508
void model_relocate(std::span<u8> ram, StepCall call, u32 model, u32 matrix, u32 blend, u32 sp); // 0x209868
void cloth_weights(std::span<u8> ram, StepCall call, u32 rig, u32 file);              // 0x245210
void chain_model_load(std::span<u8> ram, StepCall call, u32 file, u32 fighter, u32 sp); // 0x256CE0
void model_packets_prepare(std::span<u8> ram, StepCall call, u32 model, u32 texture, u32 last_at, u32 count_at,
                           u32 kind, u32 fighter);                                    // 0x2566E8

} // namespace t4r::fight
