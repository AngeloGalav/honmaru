#pragma once

// The stage and the props without the console's display lists: each frame the drawing code says which model stands where, and the models
// are plain corners, triangles and materials (gs/mesh.h), read once from the stage's file as the loader left it in the RAM.
// What has no such way yet still goes as packets; a mark in the list keeps the order between the two.

#include "base/bytes.h"

namespace t4r::gs {

struct ModelAt { // rows as in MeshPlace
    float clip[4][4];
    float scroll[2] = {};
    float fog = 0, fog_by_w = 0, alpha = 1;
    bool turned = false;
    // For models that are lit or mirror: the matrix to the world, the one to the view with the eye's place in its last row, the lamps'
    // directions in the model's own space by its x, y, z, and their colours with what is there without them.
    // What crosses the GS's edges or `near` is cut at `near` and so many pixels from the middle: the corners made there are lit.
    float across = 2040, down = 2040, near = 1;
    float world[4][4], view[4][4], lamps[3][4], lights[4][4];
};

// A fighter's batch in a frame: rows as the game has them.
struct MeshSkin {
    static constexpr u32 kBones = 20;
    float bone[kBones][4][4];
    float lights[3][4], colour[3][4], ambient[4], towards[4], offset[4];
};

// The bones of a thing of two: of each four rows to the GS's coordinates, then three of its lights.
struct MeshJoints {
    static constexpr u32 kBones = 18, kRows = 7;
    float row[kBones * kRows][4];
    float colour[3][4], ambient[4]; // of one; ambient's fourth is how much of it shows
};

class ModelSink {
  public:
    virtual ~ModelSink() = default;
    static constexpr u32 kPeople = 1;
    // Whose textures and models come next: 0 the stage's, the people's behind the fight, or an address of the owner's.
    virtual void owner(u32 of) = 0;
    // The owner's textures: all of them are to come anew; and so many bytes of images at `at`.
    virtual void textures_anew() = 0;
    virtual void textures(ByteSpan ram, u32 at, u32 bytes) = 0;
    // Whether the model at `model` can be drawn so. `moving`: its corners are other ones each frame.
    virtual bool has(ByteSpan ram, u32 model, bool moving = false) = 0;
    // The one `has` was asked about last: its number in the frame, for the mark.
    virtual u32 add(const ModelAt& at) = 0;
    // The same of a fighter's block of so many bytes, `base` and `offset` being its double buffer's.
    virtual bool has_posed(ByteSpan ram, u32 at, u32 bytes, u32 base, u32 offset) = 0;
    virtual u32 add_posed(const ModelAt& at, const MeshSkin& skin) = 0;
    // The shadow's mask starts, empty: the silhouettes after it go there. It ends: the floor takes so much (128 is one) of its light where the mask is.
    virtual u32 add_shadow_start() = 0;
    virtual u32 add_shadow_end(u32 strength) = 0;
    virtual u32 add_jointed(const ModelAt& at, const MeshJoints& joints) = 0; // when it is one of two bones a corner
};
constexpr u32 kModelMark = 0x0A000000; // a VIF code the console has not, with the number

} // namespace t4r::gs
