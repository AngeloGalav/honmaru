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

std::vector<BlockDirEntry> block_dir_parse(ByteSpan decoded, u64 record_size) {
    std::vector<BlockDirEntry> out;
    if (decoded.size() < 12)
        return out;
    u32 count = rd32(decoded, 0);
    if (count == 0 || count > 64 || decoded.size() < 4 + size_t(count) * 8)
        return out;
    if (record_size == 0)
        record_size = decoded.size();
    std::vector<BlockDirEntry> ents(count);
    for (u32 i = 0; i < count; i++) {
        ents[i].offset = rd32(decoded, 4 + size_t(i) * 8);
        ents[i].size = rd32(decoded, 8 + size_t(i) * 8);
        if (u64(ents[i].offset) + ents[i].size > record_size)
            return {};
    }
    return ents;
}

const char* data_bin_guess_type(ByteSpan head, u32 record_size) {
    if (head.empty())
        return "empty";
    if (head.size() >= 4 && rd32(head, 0) == 0xB3010000u) // 00 00 01 B3: MPEG-2 pack start
        return "mpeg2";
    if (head.size() >= 4 && rd32(head, 0) == 0x00000200u)
        return "stream";
    if (head.size() >= 5 && head[0] == 0xFF && has_magic(head.subspan(1), "TIM2"))
        return "tim2lz"; // Namco LZ77 texture archive (core/disc/lz.h)
    if (head.size() >= 4 && has_magic(head, "\xd5\x00\x38\x01"))
        return "d5lz"; // LZ77 character stream (core/disc/lz.h)
    if (!block_dir_parse(head, record_size).empty())
        return "blocks";
    bool all_zero = true;
    for (size_t i = 0; i < head.size() && all_zero; i++)
        all_zero = head[i] == 0;
    if (all_zero)
        return "zero";
    return "data";
}

} // namespace t4r
