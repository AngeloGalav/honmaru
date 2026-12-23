#include "disc/disc.h"
#include "disc/lz.h"

#include <algorithm>
#include <cctype>

namespace t4r {

bool Disc::open(std::shared_ptr<ByteSource> image, std::string& err) {
    if (!iso_.open(std::move(image), err))
        return false;
    // SYSTEM.CNF: `BOOT2 = cdrom0:\SLUS_203.28;1` (docs/FORMATS.md).
    IsoEntry cnf;
    if (!iso_.find("SYSTEM.CNF", cnf)) {
        err = "no SYSTEM.CNF";
        return false;
    }
    Bytes cnf_bytes = iso_.read_file(cnf);
    std::string text(cnf_bytes.begin(), cnf_bytes.end());
    auto boot_pos = text.find("BOOT2");
    if (boot_pos == std::string::npos) {
        err = "SYSTEM.CNF has no BOOT2";
        return false;
    }
    auto colon = text.find(':', boot_pos);
    auto semi = text.find(';', boot_pos);
    if (colon == std::string::npos || semi == std::string::npos) {
        err = "malformed BOOT2 line";
        return false;
    }
    boot_name_ = text.substr(colon + 1, semi - colon - 1);
    while (!boot_name_.empty() && (boot_name_.front() == '\\' || boot_name_.front() == '/'))
        boot_name_.erase(boot_name_.begin());

    if (!iso_.find("TEKKEN/DATA.BIN", data_bin_)) {
        err = "no TEKKEN/DATA.BIN";
        return false;
    }
    // The index lives in the program: map the boot ELF and parse it (0x00313390).
    ElfImage elf;
    IsoEntry boot;
    if (!iso_.find(boot_name_, boot)) {
        err = "boot ELF not on disc: " + boot_name_;
        return false;
    }
    Bytes elf_bytes = iso_.read_file(boot);
    if (!elf.load(elf_bytes, err))
        return false;
    index_ = DataBinIndex::from_program(elf.at(DataBinIndex::kTableVaddr, size_t(DataBinIndex::kCount) * 16));
    return true;
}

Bytes Disc::read_file(const std::string& path) const {
    IsoEntry e;
    if (!iso_.find(path, e))
        throw FormatError("no such file on disc: " + path);
    return iso_.read_file(e);
}

Bytes Disc::boot_elf() const {
    IsoEntry e;
    if (!iso_.find(boot_name_, e))
        throw FormatError("boot ELF not on disc: " + boot_name_);
    return iso_.read_file(e);
}

Bytes Disc::read_record_raw(int i) const {
    const DataBinRecord& r = index_[i];
    Bytes data(r.size);
    if (r.size)
        iso_.read_at((u64(data_bin_.lba) + r.lba) * kSector, data.data(), r.size);
    return data;
}

Bytes Disc::read_record_decoded(int i) const {
    Bytes data = read_record_raw(i);
    data_bin_flip(reinterpret_cast<u32*>(data.data()), data.size() / 4, index_[i].id_hi);
    return data;
}

Bytes Disc::read_record_head(int i, size_t n) const {
    const DataBinRecord& r = index_[i];
    size_t take = std::min<size_t>(n, r.size);
    Bytes data(take);
    if (take)
        iso_.read_at((u64(data_bin_.lba) + r.lba) * kSector, data.data(), take);
    data_bin_flip(reinterpret_cast<u32*>(data.data()), take / 4, r.id_hi);
    return data;
}

Bytes Disc::read_record_range(int i, u64 off, size_t n) const {
    const DataBinRecord& r = index_[i];
    if (off >= r.size)
        return {};
    size_t take = std::min<size_t>(n, size_t(r.size - off));
    Bytes data(take);
    iso_.read_at((u64(data_bin_.lba) + r.lba) * kSector + off, data.data(), take);
    // The flip covers the record's first min(size/4, 1024) words; apply it to the range's
    // overlap. `off` is word-aligned (callers stream in whole blocks).
    const u64 flip_end = std::min<u64>(r.size / 4, 1024) * 4;
    if (off < flip_end)
        data_bin_flip(reinterpret_cast<u32*>(data.data()),
                      std::min<size_t>(take / 4, size_t((flip_end - off) / 4)), r.id_hi);
    return data;
}

Bytes Disc::read_record_decompressed(int i) const {
    Bytes data = read_record_decoded(i);
    if (is_ff_tim2(data) || is_d5_stream(data)) {
        Bytes plain;
        namco_lz_decompress(data, 0, plain, size_t(64) << 20);
        return plain;
    }
    return data;
}

bool Disc::verify_record(int i, u32& sum_out) const {
    Bytes data = read_record_decoded(i);
    sum_out = data_bin_word_sum(data, index_[i].size);
    return sum_out == index_[i].check;
}

} // namespace t4r
