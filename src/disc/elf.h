#pragma once

// Minimal 32-bit little-endian MIPS ELF: maps file-backed PT_LOAD segments so a vaddr can be read back
// (used to reach the DATA.BIN index inside SLUS_203.28).

#include "base/bytes.h"

namespace t4r {

class ElfImage {
public:
    bool load(ByteSpan raw, std::string& err);

    // The bytes [vaddr, vaddr+size) if some file-backed segment covers them.
    ByteSpan at(u32 vaddr, u32 size) const;

    u32 entry() const { return entry_; }

private:
    struct Seg {
        u32 vaddr, off, size;
    };
    ByteSpan raw_;
    u32 entry_ = 0;
    std::vector<Seg> segs_;
};

} // namespace t4r
