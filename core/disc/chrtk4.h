// CHRTK4 character container: node lists and mesh batches (docs/formats/chrtk4.md).
// Parsing is on the raw (pre-fixup) container: offsets are relative to the group entry.
#pragma once

#include <vector>

#include "base/bytes.h"

namespace t4r {

struct Chrtk4Node {
    u32 f0, f1, f2, f3;
    u32 type() const { return f2 & 0xffffff; }
};

// One mesh batch: its VIF1 stream spans [target, next) inside the container.
struct Chrtk4Batch {
    u32 target = 0; // container offset of the stream start
    u32 next = 0;   // container offset one past the region
    u32 count = 0;  // vertex entries (f3 from the node list)
    int bone_list = -1; // index into Chrtk4::bone_lists(): the group's f2=1 bone list
};

class Chrtk4 {
public:
    // Accepts a container starting "CHRTK4 " (version "  0.003"). Returns false otherwise.
    bool parse(ByteSpan data);

    const std::vector<Chrtk4Batch>& batches() const { return batches_; }
    // Bone lists: the f2=1 nodes' bone ids (f1) in node order, one list per node group that has
    // them. A batch's local bone s (s >= 1) is skeleton bone list[s - 1] (skeleton.md §3).
    const std::vector<std::vector<u32>>& bone_lists() const { return bone_lists_; }

private:
    std::vector<Chrtk4Batch> batches_;
    std::vector<std::vector<u32>> bone_lists_;
};

} // namespace t4r
