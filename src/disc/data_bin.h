#pragma once

// TEKKEN/DATA.BIN: a plain sector archive whose index lives in the program (docs/formats/data_bin.md).
// Addresses are SLUS_203.28 vaddrs, verified 2026-12-02.

#include "base/bytes.h"

namespace t4r {

// One index record: the game reads disc sector (data_bin_lba + lba) for `size` bytes.
struct DataBinRecord {
    u32 lba = 0;   // first sector, counted from the start of DATA.BIN
    u32 size = 0;  // bytes; 0 = empty slot
    u32 check = 0; // 32-bit sum of the decoded whole words
    u16 id_lo = 0; // record number + 1
    u16 id_hi = 0; // record number + 1, or kRaw

    bool empty() const { return size == 0; }
    bool raw() const { return id_hi == kRaw; }
    static constexpr u16 kRaw = 0xFFFF;
};

// The flip of a file's first 4 KiB: stored word w' = (id_hi - 1) - w, so decoding is the same call
// (self-inverse). The game's loop is at 0x00215008: *p = ~*p + id_hi over min(size/4, 1024) words.
inline void data_bin_flip(u32* words, size_t n_words, u16 id_hi) {
    if (id_hi == DataBinRecord::kRaw)
        return;
    size_t n = n_words < 1024 ? n_words : 1024;
    for (size_t i = 0; i < n; i++)
        words[i] = ~words[i] + id_hi;
}

// The checksum the game compares against record.check: sum of the first size/4 whole words, decoded.
u32 data_bin_word_sum(ByteSpan decoded, u32 size_bytes);

// A display-only guess at what a decoded record starts with (mpeg2/tim2lz/stream/blocks/data/zero).
// Heuristic, not format truth: see docs/formats/data_bin.md for what is actually verified.
const char* data_bin_guess_type(ByteSpan head, u32 record_size);

// Block directory (verified 2026-12-02, the accessor is the game's fn @ 0x00257D48): a decoded record
// starts with u32 count (1..64), then count entries {u32 offset, u32 size} at byte 8i+4/8i+8, blocks
// from the record base. On the stock disc all 386 blockdir records are contiguous and in-file.
// Pass a truncated head plus the full record_size to test membership cheaply.
struct BlockDirEntry {
    u32 offset;
    u32 size;
};

// Parse the directory from a decoded record (or head + record_size); empty vector if it is not one.
std::vector<BlockDirEntry> block_dir_parse(ByteSpan decoded, u64 record_size = 0);

class DataBinIndex {
public:
    static constexpr int kCount = 1121;
    static constexpr u32 kTableVaddr = 0x00313390; // sentinel record at 0x00313380

    // Parse from the mapped program (the ELF's file-backed bytes at kTableVaddr).
    static DataBinIndex from_program(ByteSpan program);

    const DataBinRecord& operator[](int i) const { return recs_[i]; }
    int count() const { return kCount; }
    int nonempty() const { return nonempty_; }
    int raw() const { return raw_; }

    // True if the non-empty records are contiguous, gapless, and end at `total_sectors`.
    bool contiguous(u64& end_sector_out) const;

private:
    std::vector<DataBinRecord> recs_;
    int nonempty_ = 0, raw_ = 0;
};

} // namespace t4r
