#pragma once

// What a model paints through its texture's soft edges is drawn twice, blended and tested; but most of its triangles touch only texels that hide all that is
// behind them. Those are taken out, and drawn once as they are: the same picture, and a graphics chip need not look behind them.

#include <array>
#include <map>
#include <memory>
#include <vector>

#include "gs/material.h"
#include "gs/mesh.h"

namespace t4r::gs {

using Looks = std::vector<std::shared_ptr<const Material>>;
struct Solid {
    std::shared_ptr<const Mesh> mesh; // null: nothing to take out
    std::shared_ptr<const Looks> looks;
    bool turned = false; // of joined parts: also good where the model is turned
    u64 row = 0;         // Runs::kind()
};
// Which texels of the last few textures can be seen through, a bit each.
class SolidTexels {
  public:
    struct Mask {
        std::shared_ptr<const Texture> tex;
        std::shared_ptr<const std::array<u32, 256>> colours;
        std::vector<u32> bits;
        size_t stride = 0; // words in a row
        bool none = false, all = false; // all of them can; none can
    };
    const Mask& of(const Material& m); // it has a texture of indices; good until the next call
    bool thin(const Material& m);      // the same; whether what is neither there nor not is next to one of those, but for a few texels
    void clear() { masks_ = {}, thin_.clear(); }

  private:
    struct Thin {
        std::shared_ptr<const Texture> tex; // kept, for its address is what it is known by
        std::shared_ptr<const std::array<u32, 256>> colours;
        bool is;
    };
    std::array<Mask, 24> masks_;
    u32 next_ = 0;
    std::map<std::pair<const void*, const void*>, Thin> thin_;
};
// Of a stage's model with all its materials, none null. It holds where the model shows whole: with an alpha of its own (ModelAt::alpha) nothing is solid.
// The look of what is `opaque` only because its blend puts it there, without blend and test; the same one for all meshes: what is drawn alike is told by it (gs/runs.h).
std::shared_ptr<const Material> unblended(const std::shared_ptr<const Material>& of);
Solid split_solid(const Mesh& mesh, const Looks& looks, SolidTexels& texels);

// A part that hides all that is behind it, and leaves its depth, at every texel it can touch; `blended`: also one the game blends, where the blend only puts it there.
bool opaque(const Mesh& mesh, const MeshPart& part, const Material& look, SolidTexels& texels, bool blended = false);
// A part that is there or not: its texture hides all behind it or nothing, but for a soft edge one texel wide, which leaves no depth.
bool cut_out(const Mesh& mesh, const MeshPart& part, const Material& look, SolidTexels& texels);
// Whether at most one texel in 32 is neither 0 nor one and has none of those round it.
bool thin_edges(const Texture& tex, const std::array<u32, 256>& colours);
// The same of its depth only, however it is blended: at every texel its alpha is one and passes the test.
bool leaves_all(const Mesh& mesh, const MeshPart& part, const Material& look, SolidTexels& texels);

} // namespace t4r::gs
