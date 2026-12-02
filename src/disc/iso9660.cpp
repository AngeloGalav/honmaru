#include "disc/iso9660.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <sys/types.h> // off_t for fseeko

namespace t4r {

bool Iso9660::open(const std::string& path, std::string& err) {
    f_ = std::fopen(path.c_str(), "rb");
    if (!f_) {
        err = "cannot open " + path;
        return false;
    }
    ::fseeko(f_, 0, SEEK_END);
    size_ = static_cast<u64>(::ftello(f_));    // Primary volume descriptor: logical sector 16, "CD001" at +1 (verified on the NTSC-U image).
    u8 pvd[kSector];
    read_at(16 * kSector, pvd, kSector);
    if (pvd[0] != 1 || std::memcmp(pvd + 1, "CD001", 5) != 0) {
        err = "no primary volume descriptor (not an ISO9660 image?)";
        close();
        return false;
    }
    const u8* root = pvd + 156; // root directory record, 34 bytes
    walk(rd32({root, 34}, 2), rd32({root, 34}, 10), "");
    return true;
}

void Iso9660::close() {
    if (f_)
        std::fclose(f_);
    f_ = nullptr;
}

void Iso9660::read_at(u64 byte_offset, void* dst, size_t n) const {
    if (::fseeko(f_, static_cast<off_t>(byte_offset), SEEK_SET) != 0 || std::fread(dst, 1, n, f_) != n)
        throw FormatError("read past end of image at " + std::to_string(byte_offset));
}

void Iso9660::walk(u32 dir_lba, u64 dir_size, const std::string& prefix) {
    Bytes data(dir_size);
    read_at(static_cast<u64>(dir_lba) * kSector, data.data(), dir_size);
    size_t pos = 0;
    while (pos < data.size()) {
        u8 len = data[pos];
        if (len == 0) { // records do not cross sector boundaries
            pos = (pos / kSector + 1) * kSector;
            continue;
        }
        if (pos + len > data.size())
            break;
        ByteSpan rec{data.data() + pos, len};
        u8 name_len = rec[32];
        ByteSpan name{rec.data() + 33, name_len};
        std::string raw;
        if (name_len == 1 && (name[0] == 0 || name[0] == 1))
            raw = "."; // "." and ".."
        else {
            raw.assign(reinterpret_cast<const char*>(name.data()), name.size());
            auto semi = raw.find(';');
            if (semi != std::string::npos)
                raw.erase(semi);
            std::transform(raw.begin(), raw.end(), raw.begin(), ::toupper);
        }
        if (raw != ".") {
            bool dir = (rec[25] & 2) != 0;
            std::string path = prefix.empty() ? raw : prefix + "/" + raw;
            entries_.push_back({path, rd32(rec, 2), rd32(rec, 10), dir});
            if (dir)
                walk(rd32(rec, 2), rd32(rec, 10), path);
        }
        pos += len;
    }
}

bool Iso9660::find(const std::string& path, IsoEntry& out) const {
    std::string want = path;
    std::transform(want.begin(), want.end(), want.begin(), ::toupper);
    for (const auto& e : entries_)
        if (e.path == want) {
            out = e;
            return true;
        }
    return false;
}

Bytes Iso9660::read_file(const IsoEntry& e) const {
    Bytes data(e.size);
    read_at(static_cast<u64>(e.lba) * kSector, data.data(), e.size);
    return data;
}

} // namespace t4r
