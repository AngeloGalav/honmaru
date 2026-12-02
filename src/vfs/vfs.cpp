#include "vfs/vfs.h"

#include <cstdio>

namespace t4r {

bool Vfs::open(const std::string& iso_path, const std::string& mod_dir, std::string& err) {
    auto d = std::make_unique<Disc>();
    if (!d->open(iso_path, err))
        return false;
    disc_ = std::move(d);
    mod_dir_ = mod_dir;
    return true;
}

Bytes Vfs::read_record(int rec) const {
    if (record_is_modded(rec)) {
        std::string path = mod_dir_ + "/rec" + std::to_string(rec) + ".bin";
        std::FILE* f = std::fopen(path.c_str(), "rb");
        if (f) {
            std::fseek(f, 0, SEEK_END);
            long n = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            Bytes data(n);
            size_t got = std::fread(data.data(), 1, n, f);
            std::fclose(f);
            data.resize(got);
            return data;
        }
    }
    return disc_->read_record_decompressed(rec);
}

bool Vfs::record_is_modded(int rec) const {
    if (mod_dir_.empty())
        return false;
    std::string path = mod_dir_ + "/rec" + std::to_string(rec) + ".bin";
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    std::fclose(f);
    return true;
}

} // namespace t4r
