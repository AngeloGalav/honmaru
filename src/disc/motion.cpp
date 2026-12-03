#include "disc/motion.h"

#include <algorithm>

namespace t4r {

bool MotionBank::parse(ByteSpan b) {
    if (b.size() < 16 || rd16(b, 0) != 1)
        return false;
    u32 n = rd16(b, 2);
    if (!n || rd16(b, 4) != kMotionChannels || rd16(b, 6) != kMotionChannels)
        return false;
    size_t table = 8 + size_t(n) * 4;
    if (b.size() < table + 2 * size_t(kMotionChannels) * 2)
        return false;
    std::vector<u32> offs;
    offs.reserve(n);
    for (u32 i = 0; i < n; i++) {
        u32 off = rd32(b, 8 + size_t(i) * 4);
        if (off + 4 > b.size())
            return false;
        offs.push_back(off);
    }
    std::array<u16, kMotionChannels> ty{}, bo{};
    for (int c = 0; c < kMotionChannels; c++) {
        ty[c] = rd16(b, table + size_t(c) * 2);
        bo[c] = rd16(b, table + 2 * size_t(kMotionChannels) + size_t(c) * 2);
    }
    bank = b;
    offsets = std::move(offs);
    types = ty;
    bones = bo;
    return true;
}

// Distinct motion offsets, ascending — the layout order (§5.2: entries may alias).
static std::vector<u32> sorted_distinct(const std::vector<u32>& offs) {
    std::vector<u32> v = offs;
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    return v;
}

u32 MotionBank::distinct() const { return u32(sorted_distinct(offsets).size()); }

u32 MotionBank::frame_count(u32 entry) const { return rd16(bank, offsets[entry]); }

s16 MotionBank::second_field(u32 entry) const { return s16(rd16(bank, offsets[entry] + 2)); }

ByteSpan MotionBank::payload(u32 entry) const {
    u32 off = offsets[entry];
    std::vector<u32> v = sorted_distinct(offsets);
    auto it = std::upper_bound(v.begin(), v.end(), off);
    size_t end = it == v.end() ? bank.size() : size_t(*it);
    return bank.subspan(off + 4, end - off - 4);
}

bool MotionBank::is_body_bank() const {
    for (int c = 0; c < kMotionChannels; c++)
        if ((types[c] != 8 && types[c] != 12) || bones[c] != c)
            return false;
    return true;
}

} // namespace t4r
