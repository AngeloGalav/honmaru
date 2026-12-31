#pragma once

// The stage's and the props' models in the display list (J8.6), ported from docs/specs/draw_pass.md §5.

#include "fight/draw_list.h"
#include "fight/real.h"
#include "fight/skeleton_steps.h"
#include "gs/scene.h"

namespace t4r {
class Reader;
}

namespace t4r::fight {

// Where the models that can be drawn without packets go, on this thread; null: all of them as the original does.
void draw_models_to(gs::ModelSink* sink);
gs::ModelSink* draw_models();
// A frame nobody will see: the routines run for what they leave in the game's memory (docs/specs/native_scene.md), and what only makes the picture is
// left out. The sink says yes to all it is asked.
void draw_unseen(bool is);
bool draw_unseen();
// The sink for the stage's own objects when they are prepared beside this thread (platform/side.h); null: they are not. For a frame at a time.
void draw_beside(gs::ModelSink* const* stage, gs::ModelSink* flocks, gs::ModelSink* broken); // `stage`: one for each of ModelSink::kPieces, or null
void draw_beside_over(std::span<u8> ram, StepCall call); // waits for it: before the frame's list ends
// The same ahead of the drawing, from the camera's view on: a helper has the time while the game's thread sees to the hits. `stage`: as above, of the frame to
// come and nobody else's until then; null: not from now on. What is begun is taken by draw_stage if all it was made from still is the same, and else, or by
// stage_ahead_drop, undone: the memory is as if it had not been.
void stage_ahead_to(gs::ModelSink* const* stage);
void stage_ahead(std::span<u8> ram);
void stage_ahead_drop(bool useless = false); // useless: it would come to that in each frame of this stage
// What is seen through, if a helper made it with them: its objects in view, in the list's order; or null. Then one of them for the list, where it belongs.
const std::vector<u32>* stage_late(std::span<u8> ram, u32 root);
bool stage_late_draw(std::span<u8> ram, u32 node);
void stage_ahead_may(); // another stage: whatever kept the last one from it
// The images the data of the DMA tag at `tag` refers to, to the sink.
void list_textures(ByteSpan ram, u32 tag);
void list_textures_to(gs::ModelSink& to, ByteSpan ram, u32 tag);
// The mark of the sink's model `number`, for the list.
void draw_model_mark(std::span<u8> ram, u32 number);
// What the sink needs to know of a model's place: the matrices as draw_node sends them.
gs::ModelAt model_at(const vec::Mat& world, const vec::Mat& screen, const vec::Mat& lamps, const vec::Mat& lights, const vec::Mat& view);

struct NodeMatrices { // the original's 0x150-byte block
    vec::Mat world, screen, lamps, lights, view;
};

// fn @ 0x180EF0(node, fighter): the node's matrices; the lamps are left for draw_node.
NodeMatrices node_matrices(std::span<u8> ram, StepCall call, u32 node, u32 fighter, u32 sp);
// fn @ 0x209110: the lamp the shadows fall from, upwards.
vec::V4 shadow_lamp(ByteSpan ram);
// Whether its place in the stage tells it to fade with the distance (docs/specs/stage_fade.md §2, (e) and (f)). By where it faces or who stands behind it others
// do too, but few at a time: nothing is made ready for those.
inline bool node_fades(ByteSpan ram, u32 node) { return rd32(ram, rd32(ram, node + 0x84) + 0x50) & 0x208; }
// fn @ 0x1808E8(node, matrices): its meshes, the pieces across the view's edge clipped.
void draw_node(std::span<u8> ram, StepCall call, u32 node, NodeMatrices& m);
// The same without packets, in ordinary floats; false: it has to go by the two above, and nothing has been drawn.
struct PlainView { // what is the same for all nodes of a list
    bool made = false;
    Rows4 screen, view;
    Real4 lamps[3];
    float lights[4][4], eye[3], across, down, near;
};
bool draw_node_plain(std::span<u8> ram, u32 node, PlainView& view);
// fn @ 0x181E08(root, pass, fighter): what the pass shows of a list of nodes.
// `still`: they are the stage's own, which nearly all stay where they are (stage_walk.h).
void draw_nodes(std::span<u8> ram, StepCall call, u32 root, u32 pass, u32 fighter, u32 sp, bool still = false);
// fn @ 0x2344D8(k, all): the stage's moving textures.
void draw_moving_textures(std::span<u8> ram, StepCall call, u32 k, bool all);
// fn @ 0x233B60(texture) and 0x233AE8(texture): its pixels on their way to the GS's memory; the TEX0 to draw with.
u64 draw_texture(std::span<u8> ram, u32 texture);
u64 draw_texture_whole(std::span<u8> ram, u32 texture);
// fn @ 0x2096B0, 0x23E400(flock), 0x23D858(flock): the drifting things.
void draw_flocks(std::span<u8> ram, StepCall call, u32 sp);
void flock_ring(std::span<u8> ram, StepCall call, u32 flock);
void flock_field(std::span<u8> ram, StepCall call, u32 flock);
// fn @ 0x181EF0(pass, fighter): the stage.
void draw_stage(std::span<u8> ram, StepCall call, u32 pass, u32 fighter, u32 sp);
// The pieces of what broke, the list at `root`: begun on a helper once the stage is, when there is one, and put in their place. False: draw_nodes is to do it.
void broken_start(std::span<u8> ram, u32 root);
bool broken_draw(std::span<u8> ram);

} // namespace t4r::fight
