#include "disc/gs_vram.h"

#include <algorithm>

#include "disc/texpkt.h"

// Generated from tools/pcsx2_state/vram.py (PCSX2 GSTables.cpp tables). Do not edit by hand.
static const int BLOCK4[8][4] = {
    {0,2,8,10},
    {1,3,9,11},
    {4,6,12,14},
    {5,7,13,15},
    {16,18,24,26},
    {17,19,25,27},
    {20,22,28,30},
    {21,23,29,31}
};
static const int COL4[16][32] = {
    {0,8,32,40,64,72,96,104,2,10,34,42,66,74,98,106,4,12,36,44,68,76,100,108,6,14,38,46,70,78,102,110},
    {16,24,48,56,80,88,112,120,18,26,50,58,82,90,114,122,20,28,52,60,84,92,116,124,22,30,54,62,86,94,118,126},
    {65,73,97,105,1,9,33,41,67,75,99,107,3,11,35,43,69,77,101,109,5,13,37,45,71,79,103,111,7,15,39,47},
    {81,89,113,121,17,25,49,57,83,91,115,123,19,27,51,59,85,93,117,125,21,29,53,61,87,95,119,127,23,31,55,63},
    {192,200,224,232,128,136,160,168,194,202,226,234,130,138,162,170,196,204,228,236,132,140,164,172,198,206,230,238,134,142,166,174},
    {208,216,240,248,144,152,176,184,210,218,242,250,146,154,178,186,212,220,244,252,148,156,180,188,214,222,246,254,150,158,182,190},
    {129,137,161,169,193,201,225,233,131,139,163,171,195,203,227,235,133,141,165,173,197,205,229,237,135,143,167,175,199,207,231,239},
    {145,153,177,185,209,217,241,249,147,155,179,187,211,219,243,251,149,157,181,189,213,221,245,253,151,159,183,191,215,223,247,255},
    {256,264,288,296,320,328,352,360,258,266,290,298,322,330,354,362,260,268,292,300,324,332,356,364,262,270,294,302,326,334,358,366},
    {272,280,304,312,336,344,368,376,274,282,306,314,338,346,370,378,276,284,308,316,340,348,372,380,278,286,310,318,342,350,374,382},
    {321,329,353,361,257,265,289,297,323,331,355,363,259,267,291,299,325,333,357,365,261,269,293,301,327,335,359,367,263,271,295,303},
    {337,345,369,377,273,281,305,313,339,347,371,379,275,283,307,315,341,349,373,381,277,285,309,317,343,351,375,383,279,287,311,319},
    {448,456,480,488,384,392,416,424,450,458,482,490,386,394,418,426,452,460,484,492,388,396,420,428,454,462,486,494,390,398,422,430},
    {464,472,496,504,400,408,432,440,466,474,498,506,402,410,434,442,468,476,500,508,404,412,436,444,470,478,502,510,406,414,438,446},
    {385,393,417,425,449,457,481,489,387,395,419,427,451,459,483,491,389,397,421,429,453,461,485,493,391,399,423,431,455,463,487,495},
    {401,409,433,441,465,473,497,505,403,411,435,443,467,475,499,507,405,413,437,445,469,477,501,509,407,415,439,447,471,479,503,511}
};
static const int BLOCK32[4][8] = {
    {0,1,4,5,16,17,20,21},
    {2,3,6,7,18,19,22,23},
    {8,9,12,13,24,25,28,29},
    {10,11,14,15,26,27,30,31}
};
static const int COL32[8][8] = {
    {0,1,4,5,8,9,12,13},
    {2,3,6,7,10,11,14,15},
    {16,17,20,21,24,25,28,29},
    {18,19,22,23,26,27,30,31},
    {32,33,36,37,40,41,44,45},
    {34,35,38,39,42,43,46,47},
    {48,49,52,53,56,57,60,61},
    {50,51,54,55,58,59,62,63}
};
static const int COL8[16][16] = {
    {0,4,16,20,32,36,48,52,2,6,18,22,34,38,50,54},
    {8,12,24,28,40,44,56,60,10,14,26,30,42,46,58,62},
    {33,37,49,53,1,5,17,21,35,39,51,55,3,7,19,23},
    {41,45,57,61,9,13,25,29,43,47,59,63,11,15,27,31},
    {96,100,112,116,64,68,80,84,98,102,114,118,66,70,82,86},
    {104,108,120,124,72,76,88,92,106,110,122,126,74,78,90,94},
    {65,69,81,85,97,101,113,117,67,71,83,87,99,103,115,119},
    {73,77,89,93,105,109,121,125,75,79,91,95,107,111,123,127},
    {128,132,144,148,160,164,176,180,130,134,146,150,162,166,178,182},
    {136,140,152,156,168,172,184,188,138,142,154,158,170,174,186,190},
    {161,165,177,181,129,133,145,149,163,167,179,183,131,135,147,151},
    {169,173,185,189,137,141,153,157,171,175,187,191,139,143,155,159},
    {224,228,240,244,192,196,208,212,226,230,242,246,194,198,210,214},
    {232,236,248,252,200,204,216,220,234,238,250,254,202,206,218,222},
    {193,197,209,213,225,229,241,245,195,199,211,215,227,231,243,247},
    {201,205,217,221,233,237,249,253,203,207,219,223,235,239,251,255}
};

namespace t4r {

namespace {

constexpr int kMaxPages = 512; // 4 MB / 8 KB

// PCSX2 pxOffset(): page/block/column offset in units of 8/trbpp bytes. Tables are row-major.
size_t px_offset(const int* blockT, int bh, int bw, const int* colT, int ch, int cw, int x, int y) {
    int block_size = ch * cw;
    int page_width = bw * cw;
    int page_x = x / page_width;
    int sub_x = x % page_width;
    return size_t(page_x * block_size * bh * bw + blockT[(y / ch) * bw + sub_x / cw] * block_size +
                  colT[(y % ch) * cw + sub_x % cw]);
}

// One PSM's addressor tables (vram.py _Offset). psx/psy are log2 of the page size in pixels.
struct Offset {
    int psx, psy, page_h;
    bool two_rows;
    std::vector<size_t> col, row_a, row_b;

    void init(const int* blockT, int bh, int bw, const int* colT, int ch, int cw, int page_w, int page_h_, int px,
              int py) {
        psx = px;
        psy = py;
        page_h = page_h_;
        two_rows = page_w >= 128;
        col.resize(page_h);
        for (int y = 0; y < page_h; y++)
            col[y] = px_offset(blockT, bh, bw, colT, ch, cw, 0, y);
        row_a.resize(4096);
        row_b.resize(4096);
        for (int x = 0; x < 4096; x++) {
            row_a[x] = px_offset(blockT, bh, bw, colT, ch, cw, x, 0) - col[0];
            row_b[x] = px_offset(blockT, bh, bw, colT, ch, cw, x, 2) -
                       px_offset(blockT, bh, bw, colT, ch, cw, 0, 2);
        }
    }

    size_t pa(u32 bp, u32 bw, u32 x, u32 y) const {
        size_t base = size_t(bp) << (psx + psy - 5);
        base += ((y & ~u32(page_h - 1)) * (bw >> (psx - 6))) << psx;
        base &= (size_t(kMaxPages) << (psx + psy)) - 1;
        base += col[y & u32(page_h - 1)];
        if (two_rows && (y & 7) >= 2 && (y & 7) <= 5)
            return base + row_b[x];
        return base + row_a[x];
    }
};

const Offset& off4() {
    static Offset o = [] {
        Offset o;
        o.init(&BLOCK4[0][0], 8, 4, &COL4[0][0], 16, 32, 128, 128, 7, 7);
        return o;
    }();
    return o;
}
const Offset& off8() {
    static Offset o = [] {
        Offset o;
        o.init(&BLOCK32[0][0], 4, 8, &COL8[0][0], 16, 16, 128, 64, 7, 6);
        return o;
    }();
    return o;
}
const Offset& off32() {
    static Offset o = [] {
        Offset o;
        o.init(&BLOCK32[0][0], 4, 8, &COL32[0][0], 8, 8, 64, 32, 6, 5);
        return o;
    }();
    return o;
}

} // namespace

GsTex gs_tex_decode(u64 tex0, u64 clamp) {
    GsTex r;
    r.tbp0 = u32(tex0 & 0x3fff);
    r.tbw = u32((tex0 >> 14) & 63);
    r.psm = u32((tex0 >> 20) & 63);
    r.tw = 1u << ((tex0 >> 26) & 15);
    r.th = 1u << ((tex0 >> 30) & 15);
    r.cbp = u32((tex0 >> 37) & 0x3fff);
    r.tcc = u32((tex0 >> 34) & 1);
    r.tfx = u32((tex0 >> 35) & 3);
    r.cpsm = u32((tex0 >> 51) & 15);
    r.csm = u32((tex0 >> 55) & 1);
    r.csa = u32((tex0 >> 56) & 31);
    r.cld = u32((tex0 >> 61) & 7);
    r.wms = u32(clamp & 3);
    r.wmt = u32((clamp >> 2) & 3);
    r.minu = u32((clamp >> 4) & 0x3ff);
    r.maxu = u32((clamp >> 14) & 0x3ff);
    r.minv = u32((clamp >> 24) & 0x3ff);
    r.maxv = u32((clamp >> 34) & 0x3ff);
    return r;
}

GsVram::GsVram() : mem(4u << 20, 0) {}

size_t GsVram::pa4(u32 bp, u32 bw, u32 x, u32 y, int* nibble) const {
    size_t pa = off4().pa(bp, bw, x, y);
    *nibble = int(pa & 1);
    return pa >> 1;
}

size_t GsVram::pa8(u32 bp, u32 bw, u32 x, u32 y) const { return off8().pa(bp, bw, x, y); }

size_t GsVram::pa32(u32 bp, u32 bw, u32 x, u32 y) const { return off32().pa(bp, bw, x, y) * 4; }

void GsVram::upload(ByteSpan payload, u32 dbp, u32 dbw, u32 psm, u32 w, u32 h) {
    size_t px = size_t(w) * h;
    for (size_t i = 0; i < px; i++) {
        u32 x = u32(i % w), y = u32(i / w);
        if (psm == 0x14) {
            if ((i >> 1) >= payload.size())
                break;
            int nib;
            size_t a = pa4(dbp, dbw, x, y, &nib);
            u8 b = (payload[i >> 1] >> ((i & 1) ? 4 : 0)) & 0xF; // even pixel = low nibble
            mem[a] = nib ? (mem[a] & 0x0F) | (b << 4) : (mem[a] & 0xF0) | b;
        } else if (psm == 0x13) {
            if (i >= payload.size())
                break;
            mem[pa8(dbp, dbw, x, y)] = payload[i];
        } else if (psm == 0) {
            if (i * 4 + 4 > payload.size())
                break;
            size_t a = pa32(dbp, dbw, x, y);
            for (int k = 0; k < 4; k++)
                mem[a + k] = payload[i * 4 + k];
        }
    }
}

u32 GsVram::index(u32 tbp0, u32 tbw, u32 psm, u32 x, u32 y) const {
    if (psm == 0x14) {
        int nib;
        size_t a = pa4(tbp0, tbw, x, y, &nib);
        return (mem[a] >> (nib * 4)) & 0xF;
    }
    if (psm == 0x13)
        return mem[pa8(tbp0, tbw, x, y)];
    return 0;
}

u32 GsVram::clut_entry_raw(u32 cbp, u32 psm, u32 idx) const {
    int cx, cy;
    if (psm == 0x14) {
        cx = int(idx) % 8; // 16-colour CT32 CLUT: 8 across, 2 rows
        cy = int(idx) / 8;
    } else {
        // 256-colour CT32 CLUT: 8 across, colour pairs of 16 in x, 2-row bands (GS CLUT layout).
        cx = int((idx & 7) | ((idx & 0x10) >> 1));
        cy = int((idx >> 5) * 2 + ((idx & 8) >> 3));
    }
    size_t ca = pa32(cbp, 1, u32(cx), u32(cy));
    return u32(mem[ca]) | (u32(mem[ca + 1]) << 8) | (u32(mem[ca + 2]) << 16) | (u32(mem[ca + 3]) << 24);
}

u32 GsVram::clut_alpha(u32 cbp, u32 psm, u32 idx) const {
    return clut_entry_raw(cbp, psm, idx) >> 24;
}

u32 GsVram::clut_entry(u32 cbp, u32 psm, u32 idx) const { return clut_entry_raw(cbp, psm, idx) | 0xFF000000u; }

u32 GsVram::sample(u32 tbp0, u32 tbw, u32 psm, u32 cbp, u32 x, u32 y) const {
    if (psm != 0x14 && psm != 0x13)
        return 0xFF000000u;
    return clut_entry(cbp, psm, index(tbp0, tbw, psm, x, y));
}

u32 GsVram::sample_uv(u32 tbp0, u32 tbw, u32 psm, u32 cbp, u32 tw, u32 th, u32 wms, u32 wmt, u32 minu,
                      u32 maxu, u32 minv, u32 maxv, float s, float t) const {
    auto wrap = [](int v, u32 mode, u32 lo, u32 hi, u32 N) -> u32 {
        switch (mode) {
        case 0:
            return u32(((v % int(N)) + int(N)) % int(N)); // repeat (non-negative like the GS)
        case 1:
            return u32(std::min(std::max(v, 0), int(N) - 1)); // clamp to [0, N)
        case 2:
            return u32(std::min(std::max(v, int(lo)), int(hi))); // clamp to [min, max]
        default:
            return (u32(v) & lo) | hi; // mask region
        }
    };
    u32 x = wrap(int(s * float(tw)), wms, minu, maxu, tw);
    u32 y = wrap(int(t * float(th)), wmt, minv, maxv, th);
    return sample(tbp0, tbw, psm, cbp, x, y);
}

void gsvram_load_packets(GsVram& v, ByteSpan d, size_t lo, size_t hi) {
    for (const Texpkt& p : texpkt_scan(d, lo, hi)) {
        size_t off = p.offset + 0x60;
        if (off + p.payload > hi)
            continue;
        v.upload(d.subspan(off, p.payload), p.dbp, p.dbw, p.psm, p.width, p.height);
    }
}

} // namespace t4r
