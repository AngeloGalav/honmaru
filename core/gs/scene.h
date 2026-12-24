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

class ModelSink {
  public:
    virtual ~ModelSink() = default;
    // The stage's textures: all of them are to come anew; and so many bytes of images at `at`.
    virtual void textures_anew() = 0;
    virtual void textures(ByteSpan ram, u32 at, u32 bytes) = 0;
    // Whether the model at `model` can be drawn so.
    virtual bool has(ByteSpan ram, u32 model) = 0;
    // The one `has` was asked about last: its number in the frame, for the mark.
    virtual u32 add(const ModelAt& at) = 0;
};
constexpr u32 kModelMark = 0x0A000000; // a VIF code the console has not, with the number

} // namespace t4r::gs
