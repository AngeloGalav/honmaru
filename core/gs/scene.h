#pragma once

#include <span>
#include <vector>

// The stage and the props without the console's display lists: each frame the drawing code says which model stands where, and the models
// are plain corners, triangles and materials (gs/mesh.h), read once from the stage's file as the loader left it in the RAM.
// What has no such way yet still goes as packets; a mark in the list keeps the order between the two.

#include "base/bytes.h"

namespace t4r::gs {

struct ModelAt { // rows as in MeshPlace
    ModelAt() {} // written out: the matrices stay as they are until somebody fills them
    float clip[4][4];
    float scroll[2] = {};
    float fog = 0, fog_by_w = 0, alpha = 1;
    bool turned = false;
    // The four last are only there for models that are lit or mirror (ModelSink::lit): the matrix to the world, the one to the view with the eye's place in its last row, the lamps'
    // directions in the model's own space by its x, y, z, and their colours with what is there without them.
    // `cut`: the game cuts this model's triangles at the picture; of any other, one with a corner off the GS's plane isn't drawn at all.
    bool cut = true;
    // What crosses the GS's edges or `near` is cut at `near` and so many pixels from the middle: the corners made there are lit.
    float across = 2040, down = 2040, near = 1;
    float world[4][4], view[4][4], lamps[3][4], lights[4][4];
};

// A fighter's batch in a frame: rows as the game has them.
struct MeshSkin {
    static constexpr u32 kBones = 20;
    MeshSkin() {} // written out: nothing is cleared
    float lights[3][4], colour[3][4], ambient[4], towards[4], offset[4];
    float bone[kBones][4][4]; // as many as the mesh has (Mesh::bones); there is nothing in those after them
};

// The bones of a thing of two: of each four rows to the GS's coordinates, then three of its lights.
struct MeshJoints {
    static constexpr u32 kBones = 18, kRows = 7;
    float row[kBones * kRows][4];
    float colour[3][4], ambient[4]; // of one; ambient's fourth is how much of it shows
};

// A corner of something flat, on the screen: 1/16 pixels as the GS has them, before its offset. s and t: texels with q = 1, or the texture's own.
struct FlatCorner {
    s32 x = 0, y = 0;
    u32 z = 0, rgba = 0;
    float s = 0, t = 0, q = 1;
};
// What it is drawn with, by the names the game's files have for it: the GS's registers' values.
struct FlatLook {
    u64 texture = 0, edges = 0, blend = 0, test = 0;
    u32 prim = 0;
    bool linear = false;
    bool operator==(const FlatLook&) const = default;
};

// A fighter's batches of a pass: each block, and where the matrices it wants are, by the bone's number in it.
struct RigBatch {
    u32 at = 0, bytes = 0, base = 0, offset = 0;
    u32 bone[MeshSkin::kBones]; // 0: none came since the pass began
};

// A stage's list as it will be drawn, and where the camera will most likely be: what stands beside each other can be made ready as one (gs/runs.h).
struct StillModel {
    u32 model = 0; // 0: what comes after is another list's
    bool turned = false, fades = false, faces = false; // faces: it turns to the camera
    float world[4][4];
};
struct StillModels {
    std::vector<StillModel> all;
    struct Eyes {
        float low[3], high[3];
    };
    std::vector<Eyes> eyes; // boxes it is in one of
    bool walks = false;     // or it goes along with the fighters through all of the stage: wherever it is near a thing
};

struct MovingModel; // gs/mesh.h
class ModelSink {
  public:
    virtual ~ModelSink() = default;
    static constexpr u32 kPeople = 1, kFlat = 2;
    // Whose textures and models come next: 0 the stage's, the people's behind the fight, the flat things', or an address of the owner's.
    virtual void owner(u32 of) = 0;
    // The owner's textures: all of them are to come anew; and so many bytes of images at `at`.
    virtual void textures_anew() = 0;
    virtual void textures(ByteSpan ram, u32 at, u32 bytes) = 0;
    // One image of the owner's: its data, and where it would go.
    virtual void image(ByteSpan ram, u32 data, u32 bytes, u32 place, u32 width, u32 format, u32 w, u32 h, u32 x, u32 y) = 0;
    // Triangles, three corners each, or sprites, two; the number for the list, or ~0: the texture is none of the owner's.
    virtual u32 add_flat(const FlatLook& look, std::span<const FlatCorner> corners) = 0;
    // More of the last ones, `number`, when nothing comes between: they become one. False: these look different.
    virtual bool more_flat(u32 number, const FlatLook& look, std::span<const FlatCorner> corners) = 0;
    // Whether the model at `model` can be drawn so; `fades`: it may come with an alpha of its own.
    virtual bool has(ByteSpan ram, u32 model, bool fades = false) = 0;
    // The same of one that moves; `which` of the times it is drawn in a frame, and whether that is the last. For the first, `from` is read if it is empty.
    virtual bool has_moving(ByteSpan ram, u32 model, MovingModel& from, u32 which, bool last) = 0;
    // Some of what can be made ready of a stage's list, whose models `has` was asked about; false: that is all.
    virtual bool still(ByteSpan ram, const StillModels& stage) { return (void)ram, (void)stage, false; }
    // Whether the one `has` was asked about last is lit or mirrors: else nobody reads ModelAt's world, view, lamps and lights.
    virtual bool lit() const = 0;
    // That one's number in the frame, for the mark.
    virtual u32 add(const ModelAt& at) = 0;
    // A number and a place for one whose corners are not there yet; and it is the one `has` was asked about last, or nothing at all.
    virtual u32 add_later(const ModelAt& at) = 0;
    virtual void came(u32 number, bool is) = 0;
    // The same of a fighter's block of so many bytes, `base` and `offset` being its double buffer's.
    virtual bool has_posed(ByteSpan ram, u32 at, u32 bytes, u32 base, u32 offset) = 0;
    virtual u32 add_posed(const ModelAt& at, const MeshSkin& skin) = 0;
    // All of them at once, in fewer meshes: how many models that made, numbered one after another from `first`; 0: it cannot be done, and nothing was added.
    // `lights` has all but the bones.
    virtual u32 add_rig(ByteSpan ram, const ModelAt& at, const MeshSkin& lights, std::span<const RigBatch> batches, u32& first) {
        return (void)ram, (void)at, (void)lights, (void)batches, (void)first, 0;
    }
    // The shadow's mask starts, empty: the silhouettes after it go there. It ends: the floor takes so much (128 is one) of its light where the mask is.
    virtual u32 add_shadow_start() = 0;
    // The picture so far is kept, 512 by 512, for the stage's screens in the next frame; `page` is what they call it.
    virtual u32 add_keep(u32 page) = 0;
    virtual bool keeps_unseen() { return true; } // whether it wants that also while none of those screens is near the view (Painter::leaves_out)
    virtual u32 add_shadow_end(u32 strength) = 0;
    virtual u32 add_jointed(const ModelAt& at, const MeshJoints& joints) = 0; // when it is one of two bones a corner
    // A group of models that another sink of the frame's fills, maybe on another thread and until the frame is over: one mark for all of them, in their order.
    static constexpr u32 kBroken = 2, kFlocks = 3, kRigs = 4, kStage = 8, kPieces = 13, kLate = kStage + kPieces - 1, kGroups = kStage + kPieces; // what flies about of the things that broke, what drifts in the stage, each fighter's two passes, and the stage itself, in pieces, the last what is seen through
    virtual u32 add_group(u32 k) = 0;
    // One of a group's alone, by its number there; ~0: it can't be.
    virtual u32 add_one_of(u32 k, u32 number) { return (void)k, (void)number, ~0u; }
    // For that other sink: what is added from now on goes into group k.
    virtual void group(u32 k) = 0;
    // That sink's models were asked for ahead of the frame: whatever images came since, they are to have what they would get now.
    virtual void look_again() {}
};
constexpr u32 kModelMark = 0x0A000000; // a VIF code the console has not, with the number

} // namespace t4r::gs
