#pragma once

// The user's disc image: ISO9660 access, the boot ELF, and the DATA.BIN archive (docs/formats/data_bin.md).

#include "disc/data_bin.h"
#include "disc/elf.h"
#include "disc/iso9660.h"

namespace t4r {

class Disc {
public:
    static constexpr u32 kSector = Iso9660::kSector;

    bool open(std::shared_ptr<ByteSource> image, std::string& err);

    const Iso9660& iso() const { return iso_; }
    const std::string& boot_elf_name() const { return boot_name_; }
    const IsoEntry& data_bin() const { return data_bin_; }

    Bytes read_file(const std::string& path) const; // by ISO9660 path
    Bytes boot_elf() const;

    const DataBinIndex& index() const { return index_; }

    // The raw on-disc bytes of record i (sector data_bin().lba + lba).
    Bytes read_record_raw(int i) const;
    // The bytes as the game sees them after its flip of the first 4 KiB (raw records unchanged).
    Bytes read_record_decoded(int i) const;
    // At most the first `n` decoded bytes (cheap for the huge video records).
    Bytes read_record_head(int i, size_t n) const;
    // Decoded bytes [off, off+n) of record i — streaming access for the huge video records (J6.5).
    Bytes read_record_range(int i, u64 off, size_t n) const;
    // FF 'TIM2' archives decompressed with the game's Namco LZ77; other records as read_record_decoded.
    Bytes read_record_decompressed(int i) const;
    // Decode and compare against the record's checksum, as the game does (status -4 on mismatch).
    bool verify_record(int i, u32& sum_out) const;

private:
    Iso9660 iso_;
    std::string boot_name_;
    IsoEntry data_bin_;
    DataBinIndex index_;
};

} // namespace t4r
