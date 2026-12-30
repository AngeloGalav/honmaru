#pragma once

// A fighter comes as some thirty batches, each with the few bones the console's vector unit had room for, and so a texture is drawn anew in one batch after
// another. Here the parts of all of them that are drawn alike become one, as far as the bones go: the same triangles in far fewer draws.

#include <memory>
#include <span>
#include <vector>

#include "gs/material.h"
#include "gs/mesh.h"
#include "gs/sheet.h"
#include "gs/solid.h"

namespace t4r::gs {

struct SkinBatch {
    std::shared_ptr<const Mesh> mesh;
    std::span<const std::shared_ptr<const Material>> looks; // of its parts, none null
    const u32* bones = nullptr; // Mesh::bones names: the same name is the same matrix, in all the batches
};
struct Joined {
    std::shared_ptr<const Mesh> mesh;
    std::vector<u32> bones; // the names of its own
};
// Those batches, in their order, as meshes of at most MeshSkin::kBones each; none: they cannot be joined. What hides all behind it may come before the rest,
// where the rest lies on the very triangles of something of the kind, as a shine or a second solid layer does; all else keeps its place, and the rest its order.
std::vector<Joined> join_skins(std::span<const SkinBatch> batches, SolidTexels& texels);

// A stage's model with those of its parts joined that are drawn alike and may be drawn one after the other: where another part comes between them, no view may
// show which of the two was first. Null: there are none. For a model that is turned (ModelAt::turned), whose shown sides are the other ones, only where `turned` comes back true. It has the same corners; `looks` becomes that of its parts.
// With `sheets` (may be null) also parts that differ in nothing but the texture, theirs on one of its own (gs/sheet.h); their corners are new ones then.
// `faded`: for a model with an alpha of its own. Nothing of it hides what is behind, so all keeps its order and only neighbours are joined.
std::shared_ptr<const Mesh> join_parts(const Mesh& mesh, std::shared_ptr<const Looks>& looks, SolidTexels& texels, bool& turned, Sheets* sheets, bool faded = false);

} // namespace t4r::gs
