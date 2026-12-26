#pragma once

// The models' blocks as meshes: what a static block of a display list (docs/specs/stage_vertex_pipeline.md) has for VU1, made once into
// corners and triangles, so that a painter with a graphics chip can place and colour them itself. A block never changes while its
// model is loaded.

#include <array>
#include <functional>
#include <memory>
#include <span>
#include <vector>

#include "base/bytes.h"
#include "gs/scene.h"

namespace t4r::gs {

struct MeshCorner {
    float x, y, z;
    u32 rgba;
    float s, t, bias; // added to the depth after the divide; of a fighter: what w is less, for the depth and the texture
    u32 spare;
};
static_assert(sizeof(MeshCorner) == 32);
// After each corner of a fighter's mesh: how it hangs on the bones.
struct MeshHold {
    float normal[3];
    u8 bone[4]; // of the batch's own
    float weight[4]; // none: 0
};
static_assert(sizeof(MeshHold) == 32);
// A corner of a thing of two bones (programs 0x318 and 0x3B9), in the room of the two above: a place and a normal in each bone's own space.
struct MeshPair {
    float a[4], b[4]; // the fourth: the bone's share
    s16 na[4], nb[4]; // 32767 is one
    float s, t;
    u8 bone[4]; // two
    u32 spare;
};
static_assert(sizeof(MeshPair) == 64);

// Triangles of one state, all with the same side to the front.
struct MeshPart {
    alignas(16) u32 head[5][4] = {}; // the header's tag and its four registers, as the GIF gets them
    u32 prim = 0;
    u32 first = 0, count = 0; // in Mesh::order
    u8 low = 255, high = 0;   // the corners' alphas
    bool both_sides = false, backdrop = false, scrolls = false;
    s32 shade = -1; // in Mesh::shades: its corners are lit or mirror
    // Of a fighter's (docs/specs/character_render.md §4).
    u8 shine = 0, shine_doubled = 0; // 1 a shine is added, 2 there is nothing else; the doublings of its power
    bool mirror = false;             // the texture's place is by the normal
    float shine_by = 0;
};

// How corners get their colours or their texture's place anew each frame.
struct MeshShade {
    s32 look = 0, light = 0; // how the texture's place and the colour are made (docs/specs/stage_vertex_pipeline.md)
    bool lit = false, mirror = false; // mirror: the program that only mirrors
    float shine = 0;
    u32 doublings = 0;
    u8 thrown = 0; // the fighters' shadows, by the matrix in place of the view's: 1, or 2 without the hidden sides and for the depth alone
    bool operator==(const MeshShade&) const = default;
};

struct Mesh {
    u64 id = 0; // never used twice
    std::vector<MeshCorner> corners;
    u32 bones = 0; // of a fighter: a MeshHold follows each corner, and `order` counts the pairs
    u8 pairs = 0; // of a thing of two bones: the corners are MeshPairs, and `order` counts them; 1 lit, 2 its silhouette
    std::vector<u16> order; // three a triangle
    std::vector<MeshPart> parts;
    u32 calls = 0; // of programs: each turns VIF1's double buffer over
    u32 last_pc = 0;
    u32 base = 0x10, offset = 0x1F8; // the double buffer's
    bool moving = false; // of one frame only
    std::vector<MeshShade> shades;
    std::vector<std::array<float, 3>> normals; // of every corner, when there are shades
};

// Where a model is and how it is lit: an instance's constants.
struct MeshPlace {
    u32 id = 0; // another for every instance
    float clip[4][4] = {}; // the GS's coordinates, times w; rows by the place's x, y, z and one
    float scroll[2] = {};
    float fog = 0, fog_by_w = 0; // 0 to 255
    float alpha = 1;
    bool turned = false; // the front is the back
    const MeshSkin* skin = nullptr; // of a fighter
    const MeshJoints* joints = nullptr; // of a thing of two bones
    const ModelAt* lit = nullptr;       // of a part with a shade the painter makes itself (Painter::shades)
};

u64 next_mesh_id();
// The mesh of a block, or null: it has something that is not made into one.
std::shared_ptr<const Mesh> bake(ByteSpan block, u32 base, u32 offset); // VIF1's double buffer as it is
// A model of a stage's file (docs/formats/stage_geometry.md §1.4) at `at` of the RAM, or null: it is lit, mirrors or is not such a model.
std::shared_ptr<const Mesh> stage_model(ByteSpan ram, u32 at);
// One whose corners are other ones each frame, drawn more than once in it with other headers (the cloth's two sides): the corners are read once,
// maybe on another thread, the headers when it is drawn.
struct MovingModel {
    struct Piece {
        u32 head = 0;  // its header's place
        s32 part = -1; // in the mesh; none: it has no triangle
    };
    std::shared_ptr<Mesh> mesh; // none: it can't be read
    std::vector<Piece> pieces;
    void read(ByteSpan ram, u32 at);
    // With the headers as they are now. `last`: nobody asks again, the corners go with it.
    std::shared_ptr<const Mesh> drawn(ByteSpan ram, u32 at, bool last);
};
// Whether what lies at `at` is still what a mesh was made of: a sum of some of its words, 0 for no model.
u32 stage_model_sum(ByteSpan ram, u32 at);

// A part's triangles on the screen, for a painter that places nothing itself: what is in front of the eye, the hidden sides left out.
struct Placed {
    float x, y, z, rgba[4], fog, s, t, q; // x, y in the GS's pixels, s and t times q
};
// Whether a lit or mirroring part has a triangle that is cut near the eye. The game lights and mirrors the corners the cut leaves, so a painter
// that does it at the mesh's own would show another reflection there.
bool cut_before_shade(const Mesh& mesh, const MeshPart& part, const MeshPlace& at, const ModelAt& lit);
// `lit`: for parts that are lit or mirror; their corners are so after the cut, as the game's are.
void place_part(const Mesh& mesh, const MeshPart& part, const MeshPlace& at, const ModelAt& lit, const std::function<void(const Placed (&)[3])>& to);

} // namespace t4r::gs
