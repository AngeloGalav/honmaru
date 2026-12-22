#include "gs/vram.h"

#include <array>
#include <cstring>

namespace t4r::gs {

namespace {

// Block order inside a page (public GS documentation; the Z formats are the colour ones with 0x18 flipped).
constexpr u8 kBlock32[4][8] = {
    {0, 1, 4, 5, 16, 17, 20, 21}, {2, 3, 6, 7, 18, 19, 22, 23}, {8, 9, 12, 13, 24, 25, 28, 29}, {10, 11, 14, 15, 26, 27, 30, 31}};
constexpr u8 kBlock16[8][4] = {{0, 2, 8, 10},    {1, 3, 9, 11},    {4, 6, 12, 14},   {5, 7, 13, 15},
                               {16, 18, 24, 26}, {17, 19, 25, 27}, {20, 22, 28, 30}, {21, 23, 29, 31}};
constexpr u8 kBlock16S[8][4] = {{0, 2, 16, 18}, {1, 3, 17, 19}, {8, 10, 24, 26},  {9, 11, 25, 27},
                                {4, 6, 20, 22}, {5, 7, 21, 23}, {12, 14, 28, 30}, {13, 15, 29, 31}};

// Pixel order inside a 256-byte block, in units of the format.
u32 pix32(u32 x, u32 y) { return (y >> 1) * 16 + ((x >> 1) * 4 + (y & 1) * 2 + (x & 1)); }
u32 pix16(u32 x, u32 y) { // 16 x 8: halves
    const u32 w = pix32(x & 7, y); // the word the pixel's pair sits in follows CT32's order
    return ((y >> 1) * 32) + ((w & 15) * 2 % 32) + (x >> 3); // low half: x < 8, high half: x >= 8
}
// The 8- and 4-bit orders interleave the column's bytes; odd column pairs swap the row halves.
u32 pix8(u32 x, u32 y) {
    static constexpr u8 k[4][16] = {{0, 4, 16, 20, 32, 36, 48, 52, 2, 6, 18, 22, 34, 38, 50, 54},
                                    {8, 12, 24, 28, 40, 44, 56, 60, 10, 14, 26, 30, 42, 46, 58, 62},
                                    {33, 37, 49, 53, 1, 5, 17, 21, 35, 39, 51, 55, 3, 7, 19, 23},
                                    {41, 45, 57, 61, 9, 13, 25, 29, 43, 47, 59, 63, 11, 15, 27, 31}};
    const u32 col = y >> 2;
    return col * 64 + (k[y & 3][(col & 1) ? (x ^ 4) & 15 : x]);
}
u32 pix4(u32 x, u32 y) {
    static constexpr u8 k[4][8] = {
        {0, 8, 32, 40, 64, 72, 96, 104}, {16, 24, 48, 56, 80, 88, 112, 120}, {65, 73, 97, 105, 1, 9, 33, 41}, {81, 89, 113, 121, 17, 25, 49, 57}};
    const u32 col = y >> 2;
    return col * 128 + k[y & 3][(col & 1) ? (x & 7) ^ 4 : x & 7] + (x >> 3) * 2;
}

struct Fmt {
    PsmInfo info;
    u32 shift;               // log2 of the units per 256-byte block
    std::array<u32, 128> col; // per row of the page: the address of x = 0
    std::array<u32, 4096> ofs[2];
    u8 alt[128];              // which offset table the row uses
};

Fmt make(u32 psm) {
    Fmt f{};
    u32 bw, bh, xorb = 0;
    u32 (*pix)(u32, u32) = nullptr;
    int kind = 0;
    switch (psm) {
    case kT8: f.info = {7, 6, 3, 8}, bw = 4, bh = 4, pix = pix8; break;
    case kT4: f.info = {7, 7, 2, 4}, bw = 5, bh = 4, pix = pix4, kind = 1; break;
    case kCT16: f.info = {6, 6, 4, 16}, bw = 4, bh = 3, pix = pix16, kind = 1; break;
    case kZ16: f.info = {6, 6, 4, 16}, bw = 4, bh = 3, pix = pix16, kind = 1, xorb = 0x18; break;
    case kCT16S: f.info = {6, 6, 4, 16}, bw = 4, bh = 3, pix = pix16, kind = 2; break;
    case kZ16S: f.info = {6, 6, 4, 16}, bw = 4, bh = 3, pix = pix16, kind = 2, xorb = 0x18; break;
    default:
        f.info = {6, 5, 5, 32}, bw = 3, bh = 3, pix = pix32;
        if (psm == kZ32 || psm == kZ24)
            xorb = 0x18;
        if (psm == kCT24 || psm == kZ24)
            f.info.bits = 24;
        if (psm == kT8H)
            f.info.bits = 8;
        if (psm == kT4HL || psm == kT4HH)
            f.info.bits = 4;
        break;
    }
    f.shift = 11 - f.info.unit;
    const u32 pw = 1u << f.info.page_w, ph = 1u << f.info.page_h;
    auto at = [&](u32 x, u32 y) {
        const u32 px = x / pw, sx = x % pw;
        const u32 bx = sx >> bw, by = y >> bh;
        const u32 b = (kind == 0 ? kBlock32[by][bx] : kind == 1 ? kBlock16[by][bx] : kBlock16S[by][bx]) ^ xorb;
        return ((px * 32 + b) << f.shift) + pix(sx & ((1u << bw) - 1), y & ((1u << bh) - 1));
    };
    // The page's x and y contributions separate, except for the swapped halves of the 8- and 4-bit columns.
    for (u32 y = 0; y < ph; y++) {
        f.col[y] = at(0, y);
        f.alt[y] = (psm == kT8 || psm == kT4) && (y & 7) >= 2 && (y & 7) <= 5;
    }
    for (u32 x = 0; x < 4096; x++) {
        f.ofs[0][x] = at(x, 0) - at(0, 0);
        f.ofs[1][x] = at(x, 2) - at(0, 2);
    }
    return f;
}

const Fmt& fmt(u32 psm) {
    static const std::array<Fmt, 13> all = [] {
        std::array<Fmt, 13> a;
        const u32 ids[13] = {kCT32, kCT24, kCT16, kCT16S, kT8, kT4, kT8H, kT4HL, kT4HH, kZ32, kZ24, kZ16, kZ16S};
        for (int i = 0; i < 13; i++)
            a[size_t(i)] = make(ids[i]);
        return a;
    }();
    switch (psm) {
    case kCT24: return all[1];
    case kCT16: return all[2];
    case kCT16S: return all[3];
    case kT8: return all[4];
    case kT4: return all[5];
    case kT8H: return all[6];
    case kT4HL: return all[7];
    case kT4HH: return all[8];
    case kZ32: return all[9];
    case kZ24: return all[10];
    case kZ16: return all[11];
    case kZ16S: return all[12];
    default: return all[0];
    }
}

} // namespace

const PsmInfo& psm_info(u32 psm) { return fmt(psm).info; }

Vram::Vram() : mem(4u << 20) {}

Vram::Row Vram::row(u32 psm, u32 bp, u32 bw, u32 y) {
    const Fmt& f = fmt(psm);
    const u32 ph = 1u << f.info.page_h;
    const u32 pages = (y >> f.info.page_h) * (bw >> (f.info.page_w - 6));
    Row r;
    r.base = ((bp + pages * 32) << f.shift) + f.col[y & (ph - 1)];
    r.cols = f.ofs[f.alt[y & (ph - 1)]].data();
    r.mask = (16384u << f.shift) - 1;
    return r;
}

u32 Vram::addr(u32 psm, u32 bp, u32 bw, u32 x, u32 y) { return row(psm, bp, bw, y).at(x & 4095); }

u32 Vram::read_at(u32 psm, u32 a) const {
    u32 w;
    switch (psm) {
    case kT8: return mem[a];
    case kT4: return (mem[a >> 1] >> ((a & 1) * 4)) & 15;
    case kCT16: case kCT16S: case kZ16: case kZ16S: {
        u16 h;
        std::memcpy(&h, mem.data() + a * 2, 2);
        return h;
    }
    default: break;
    }
    std::memcpy(&w, mem.data() + a * 4, 4);
    switch (psm) {
    case kCT24: case kZ24: return w & 0xFFFFFF;
    case kT8H: return w >> 24;
    case kT4HL: return (w >> 24) & 15;
    case kT4HH: return w >> 28;
    default: return w;
    }
}

void Vram::write_at(u32 psm, u32 a, u32 v) {
    u32 w;
    switch (psm) {
    case kT8: mem[a] = u8(v); return;
    case kT4: {
        u8& b = mem[a >> 1];
        b = (a & 1) ? u8((b & 0x0F) | (v & 15) << 4) : u8((b & 0xF0) | (v & 15));
        return;
    }
    case kCT16: case kCT16S: case kZ16: case kZ16S: {
        const u16 h = u16(v);
        std::memcpy(mem.data() + a * 2, &h, 2);
        return;
    }
    default: break;
    }
    std::memcpy(&w, mem.data() + a * 4, 4);
    switch (psm) {
    case kCT24: case kZ24: w = (w & 0xFF000000) | (v & 0xFFFFFF); break;
    case kT8H: w = (w & 0x00FFFFFF) | v << 24; break;
    case kT4HL: w = (w & 0xF0FFFFFF) | (v & 15) << 24; break;
    case kT4HH: w = (w & 0x0FFFFFFF) | v << 28; break;
    default: w = v; break;
    }
    std::memcpy(mem.data() + a * 4, &w, 4);
}

u32 Vram::read(u32 psm, u32 bp, u32 bw, u32 x, u32 y) const { return read_at(psm, addr(psm, bp, bw, x, y)); }
void Vram::write(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 v) { write_at(psm, addr(psm, bp, bw, x, y), v); }

} // namespace t4r::gs
