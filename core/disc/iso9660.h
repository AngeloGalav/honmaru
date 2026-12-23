#pragma once

// Minimal ISO9660 reader: enough to list and read the files of the user's Tekken 4 image (single session,
// the layout docs/FORMATS.md describes). Sector numbers are logical sectors of the opened region.

#include <memory>
#include <string>
#include <vector>

#include "base/bytes.h"
#include "platform/platform.h"

namespace t4r {

struct IsoEntry {
    std::string path; // "TEKKEN/DATA.BIN", no version, upper case
    u32 lba = 0;
    u64 size = 0;
    bool dir = false;
};

class Iso9660 {
public:
    static constexpr u32 kSector = 2048;

    bool open(std::shared_ptr<ByteSource> image, std::string& err);
    u64 image_size() const { return image_ ? image_->size() : 0; }

    // All files and directories, depth first, paths like "IRX/IOPRP243.IMG".
    const std::vector<IsoEntry>& entries() const { return entries_; }

    bool find(const std::string& path, IsoEntry& out) const;
    Bytes read_file(const IsoEntry& e) const;
    void read_at(u64 byte_offset, void* dst, size_t n) const;

private:
    void walk(u32 dir_lba, u64 dir_size, const std::string& prefix);

    std::shared_ptr<ByteSource> image_;
    std::vector<IsoEntry> entries_;
};

} // namespace t4r
