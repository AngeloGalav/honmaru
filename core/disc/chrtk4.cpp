#include "disc/chrtk4.h"

#include <algorithm>
#include <cstring>

#include "base/bytes.h"

namespace t4r {
namespace {
constexpr u32 kPtrTableOff = 0x88; // 2 groups x 2 rows x 5 entries, stride 0x14 (docs/formats/chrtk4.md)
}

bool Chrtk4::parse(ByteSpan d) {
    batches_.clear();
    bone_lists_.clear();
    if (d.size() < 0x100 || std::memcmp(d.data(), "CHRTK4 ", 8) != 0 || std::memcmp(d.data() + 8, "  0.003", 7) != 0)
        return false;
    struct Target {
        u32 target, count;
        int group;
    };
    std::vector<Target> targets; // batch nodes across all node lists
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
                // Node order: an f2=0 header starts a run of f2=1 bone nodes, then f2=2 batches
                // use that run's list (chrtk4.md §Node lists: rec 321 g0 = 9 runs, 27 batches).
                std::vector<u32> cur;
                int cur_idx = -1; // bone_lists_ index of the current run (shared by its batches)
                std::vector<std::pair<Target, int>> gb; // batch nodes with their run's list index
                for (u32 i = 0; i < count; i++) {
                    size_t n = nodes + size_t(i) * 16;
                    Chrtk4Node node{rd32(d, n), rd32(d, n + 4), rd32(d, n + 8), rd32(d, n + 12)};
                    if (node.type() == 0) {
                        cur.clear();
                        cur_idx = -1;
                    } else if (node.type() == 1) {
                        cur.push_back(node.f1);
                    } else if (node.type() == 2 && entry + node.f1 < d.size()) {
                        if (cur_idx < 0 && !cur.empty()) {
                            cur_idx = int(bone_lists_.size());
                            bone_lists_.push_back(cur);
                        }
                        gb.push_back({{entry + node.f1, node.f3, -1}, cur_idx});
                    }
                }
                for (auto& [t, gidx] : gb) {
                    t.group = gidx;
                    targets.push_back(t);
                }
            }
    // Batch regions tile globally: each stream runs to the next batch start (sorted, deduped).
    std::sort(targets.begin(), targets.end(),
              [](const Target& a, const Target& b) { return a.target < b.target; });
    for (size_t i = 0; i < targets.size(); i++) {
        if (i && targets[i].target == targets[i - 1].target)
            continue;
        u32 next = i + 1 < targets.size() ? targets[i + 1].target : u32(d.size());
        batches_.push_back({targets[i].target, next, targets[i].count, targets[i].group});
    }
    return !batches_.empty() || !bone_lists_.empty();
}

} // namespace t4r
