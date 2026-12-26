#pragma once

// The frame's start and the fighters in the display list (J8.6), ported from docs/specs/draw_pass.md §4.

#include "fight/draw_list.h"
#include "fight/skeleton_steps.h"

namespace t4r::gs {
class ModelSink;
}

namespace t4r::fight {

// fn @ 0x22A490 (0x22A578): the drawing environment, first in the list.
void draw_environment(std::span<u8> ram);
// fn @ 0x2325F8(1): the END of the first list; the frame's own starts here.
void draw_list_split(std::span<u8> ram);
// fn @ 0x256B40: what was queued at 0x1D42C70.
void draw_queued(std::span<u8> ram);
// fn @ 0x2041E8(which) and 0x2042E8: VU1's state for the models (1: without the fog).
void draw_model_state(std::span<u8> ram, u32 which);
// fn @ 0x200338(count, list): a mesh list; the lists of matrices in it are sent with the matrices.
void draw_mesh_list(std::span<u8> ram, u32 count, u32 list);
// fn @ 0x1FF4D8(rig, pass), 0x1FF7E0(rig, layer, pass), 0x1FF888(layer, pass).
void draw_rig(std::span<u8> ram, u32 rig, u32 pass);
// The rig with the textures of its costume, the way that can be (ours).
void draw_rig_whole(std::span<u8> ram, u32 rig, u32 pass);
// The frame's fighters on a helper, to a sink of their own (null: they are not): from the frame's start to its end.
void draw_rigs_beside(gs::ModelSink* const* sink); // two, or null
void draw_rigs_start(std::span<u8> ram);
void draw_rigs_over(std::span<u8> ram);
void draw_rig_layer(std::span<u8> ram, u32 rig, u32 layer, u32 pass);
void draw_fighters(std::span<u8> ram, u32 layer, u32 pass);
// fn @ 0x244648(rig): the fighter's cloth.
void draw_cloth(std::span<u8> ram, StepCall call, u32 rig);
// While a helper is still at the cloth, its place in the list is kept free; here, before the list ends, it is filled.
void draw_cloth_over(std::span<u8> ram, StepCall call);

} // namespace t4r::fight
