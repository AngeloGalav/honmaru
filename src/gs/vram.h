#pragma once

// The GS's 4 MB local memory with every pixel format's swizzle (docs/specs/gs_core.md §2).

#include <vector>

#include "base/bytes.h"

namespace t4r::gs {

enum Psm : u32 {
    kCT32 = 0x00, kCT24 = 0x01, kCT16 = 0x02, kCT16S = 0x0A, kT8 = 0x13, kT4 = 0x14, kT8H = 0x1B, kT4HL = 0x24,
    kT4HH = 0x2C, kZ32 = 0x30, kZ24 = 0x31, kZ16 = 0x32, kZ16S = 0x3A,
};

struct PsmInfo {
    u8 page_w, page_h; // log2 of the page size in pixels
    u8 unit;           // log2 of the bits per addressed unit (5: words, 4: halves, 3: bytes, 2: nibbles)
    u8 bits;           // bits a transfer carries per pixel
};
const PsmInfo& psm_info(u32 psm);

class Vram {
  public:
    Vram();
    std::vector<u8> mem;

    // Unit address (in the format's own unit: words, halves, bytes or nibbles) of pixel (x, y).
    // bp is in 256-byte blocks, bw in 64-pixel units.
    static u32 addr(u32 psm, u32 bp, u32 bw, u32 x, u32 y);
    // The column part of addr for one row: addr = row_base(y) + cols[x], wrapped to the memory's size.
    struct Row {
        u32 base;
        const u32* cols;
        u32 mask;
        u32 at(u32 x) const { return (base + cols[x]) & mask; }
    };
    static Row row(u32 psm, u32 bp, u32 bw, u32 y);

    u32 read(u32 psm, u32 bp, u32 bw, u32 x, u32 y) const;
    void write(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 v);
    // Raw reads and writes at a unit address, with the format's masking (24-bit and the T8H family).
    u32 read_at(u32 psm, u32 a) const;
    void write_at(u32 psm, u32 a, u32 v);
};

// 16-bit colour to 32-bit with TEXA's alpha rules, and 32-bit to 16-bit.
inline u32 ct16_to_32(u32 c, u32 ta0, u32 ta1, bool aem) {
    const u32 a = (c & 0x8000) ? ta1 : (aem && (c & 0x7FFF) == 0) ? 0 : ta0;
    return (c & 0x1F) << 3 | (c & 0x3E0) << 6 | (c & 0x7C00) << 9 | a << 24;
}
inline u32 ct32_to_16(u32 c) {
    return (c >> 3 & 0x1F) | (c >> 6 & 0x3E0) | (c >> 9 & 0x7C00) | (c >> 16 & 0x8000);
}

} // namespace t4r::gs
