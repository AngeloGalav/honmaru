#include "disc/elf.h"

namespace t4r {

bool ElfImage::load(ByteSpan raw, std::string& err) {
    if (raw.size() < 52 || !has_magic(raw, "\x7f" "ELF") || raw[4] != 1 || raw[5] != 1) {
        err = "not a 32-bit little-endian ELF";
        return false;
    }
    raw_ = raw;
    entry_ = rd32(raw, 0x18);
    u32 phoff = rd32(raw, 0x1C);
    u16 phentsize = rd16(raw, 0x2A), phnum = rd16(raw, 0x2C);
    for (u16 i = 0; i < phnum; i++) {
        u32 p = phoff + u32(i) * phentsize;
        if (rd32(raw, p) == 1 /* PT_LOAD */ && rd32(raw, p + 16) /* p_filesz */ != 0)
            segs_.push_back({rd32(raw, p + 8), rd32(raw, p + 4), rd32(raw, p + 16)});
    }
    if (segs_.empty()) {
        err = "ELF has no file-backed segments";
        return false;
    }
    return true;
}

ByteSpan ElfImage::at(u32 vaddr, u32 size) const {
    for (const auto& s : segs_)
        if (vaddr >= s.vaddr && vaddr + size <= s.vaddr + s.size)
            return raw_.subspan(s.off + (vaddr - s.vaddr), size);
    throw FormatError("vaddr " + std::to_string(vaddr) + " not file-backed in ELF");
}

} // namespace t4r
