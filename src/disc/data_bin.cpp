#include "disc/data_bin.h"

namespace t4r {

DataBinIndex DataBinIndex::from_program(ByteSpan program) {
    DataBinIndex idx;
    idx.recs_.resize(kCount);
    for (int i = 0; i < kCount; i++) {
        ByteSpan r = program.subspan(size_t(i) * 16, 16);
        DataBinRecord& rec = idx.recs_[i];
        rec.lba = rd32(r, 0x0);
        rec.size = rd32(r, 0x4);
        rec.check = rd32(r, 0x8);
        rec.id_lo = rd16(r, 0xC);
        rec.id_hi = rd16(r, 0xE);
        if (!rec.empty())
            idx.nonempty_++;
        if (rec.raw())
            idx.raw_++;
    }
    return idx;
}

bool DataBinIndex::contiguous(u64& end_sector_out) const {
    u64 cur = 0;
    for (const auto& r : recs_) {
        if (r.empty())
            continue;
        if (r.lba != cur)
            return false;
        cur = u64(r.lba) + (r.size + 2047) / 2048;
    }
    end_sector_out = cur;
    return true;
}

u32 data_bin_word_sum(ByteSpan decoded, u32 size_bytes) {
    u32 sum = 0;
    size_t n = size_bytes / 4;
    for (size_t i = 0; i < n; i++)
        sum += rd32(decoded, i * 4);
    return sum;
}

} // namespace t4r
