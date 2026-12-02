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

// One mesh batch: data region [target, next target) inside the container.
struct Chrtk4Batch {
    u32 target = 0; // container offset of the 0x24 header
    u32 next = 0;   // container offset one past the region
    u32 count = 0;  // vertex entries (0x2c each) and bone entries (8 B each)
};

class Chrtk4 {
public:
    // Accepts a container starting "CHRTK4 " (version "  0.003"). Returns false otherwise.
    bool parse(ByteSpan data);

    const std::vector<Chrtk4Batch>& batches() const { return batches_; }
    // Texture indices (f2=1 nodes) in node order.
    const std::vector<u32>& tex_indices() const { return tex_; }

    u32 vertex_offset(const Chrtk4Batch& b, u32 i) const { return b.target + 0x24 + i * 0x2c; }
    u32 bone_offset(const Chrtk4Batch& b, u32 i) const { return b.target + 0x24 + b.count * 0x2c + i * 8; }

private:
    std::vector<Chrtk4Batch> batches_;
    std::vector<u32> tex_;
};

} // namespace t4r
