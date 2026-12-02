#include "disc/chrtk4.h"

#include <cstring>

#include "base/bytes.h"

namespace t4r {
namespace {
constexpr u32 kPtrTableOff = 0x88; // 2 groups x 2 rows x 5 entries, stride 0x14 (docs/formats/chrtk4.md)
}

bool Chrtk4::parse(ByteSpan d) {
    batches_.clear();
    tex_.clear();
    if (d.size() < 0x100 || std::memcmp(d.data(), "CHRTK4 ", 8) != 0 || std::memcmp(d.data() + 8, "  0.003", 7) != 0)
        return false;
    for (int g = 0; g < 2; g++)
        for (int row = 0; row < 2; row++)
            for (int col = 0; col < 5; col++) {
                size_t slot = kPtrTableOff + size_t(g) * 0x28 + row * 0x14 + col * 4;
                u32 entry = rd32(d, slot);
                if (!entry || entry + 8 > d.size())
                    continue;
                u32 count = rd32(d, entry), off = rd32(d, entry + 4);
                u32 nodes = entry + off;
                if (nodes + count * 16 > d.size())
                    continue;
                // Batch targets are relative to the group entry; collect them in node order, then tile.
                std::vector<std::pair<u32, u32>> targets; // (target, count)
                for (u32 i = 0; i < count; i++) {
                    size_t n = nodes + size_t(i) * 16;
                    Chrtk4Node node{rd32(d, n), rd32(d, n + 4), rd32(d, n + 8), rd32(d, n + 12)};
                    if (node.type() == 1)
                        tex_.push_back(node.f1);
                    else if (node.type() == 2)
                        targets.push_back({entry + node.f1, node.f3});
                }
                for (size_t i = 0; i < targets.size(); i++) {
                    auto [target, count2] = targets[i];
                    u32 next = i + 1 < targets.size() ? targets[i + 1].first : u32(d.size());
                    if (target + 0x24 + count2 * 0x34 > d.size())
                        continue;
                    batches_.push_back({target, next, count2});
                }
            }
    return !batches_.empty() || !tex_.empty();
}

} // namespace t4r
