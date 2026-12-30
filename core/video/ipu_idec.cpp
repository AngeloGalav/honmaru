#include "video/ipu_idec.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace t4r::video {

namespace {

// ---- Bit reader: MSB first, in memory byte order ----------------------------------------------------------

class Bits {
public:
    explicit Bits(ByteSpan d) : d_(d) {}
    u32 peek(int n) const { // n <= 24
        u32 v = 0;
        for (int i = 0; i < 4; i++) {
            const size_t at = (pos_ >> 3) + size_t(i);
            v = (v << 8) | (at < d_.size() ? d_[at] : 0);
        }
        return (v << (pos_ & 7)) >> (32 - n);
    }
    u32 get(int n) {
        const u32 v = peek(n);
        pos_ += size_t(n);
        return v;
    }
    void skip(int n) { pos_ += size_t(n); }
    bool past_end() const { return (pos_ >> 3) > d_.size(); }
    size_t pos() const { return pos_; }

private:
    ByteSpan d_;
    size_t pos_ = 0;
};

// ---- VLC tables (ISO/IEC 13818-2 annex B) ------------------------------------------------------------------

struct Vlc {
    u16 code;
    u8 len;
};

// DCT coefficient codes (without the sign bit) in run/level order: run 0 levels 1-40, run 1 levels 1-18,
// run 2 1-5, run 3 1-4, runs 4-6 1-3, runs 7-16 1-2, runs 17-31 level 1. Then escape and end of block.
constexpr Vlc kB14[] = { // table B-14 (the first coefficient's short "1s" form is non-intra only)
    {0x3, 2}, {0x4, 4}, {0x5, 5}, {0x6, 7}, {0x26, 8}, {0x21, 8}, {0xA, 10}, {0x1D, 12}, {0x18, 12}, {0x13, 12},
    {0x10, 12}, {0x1A, 13}, {0x19, 13}, {0x18, 13}, {0x17, 13}, {0x1F, 14}, {0x1E, 14}, {0x1D, 14}, {0x1C, 14},
    {0x1B, 14}, {0x1A, 14}, {0x19, 14}, {0x18, 14}, {0x17, 14}, {0x16, 14}, {0x15, 14}, {0x14, 14}, {0x13, 14},
    {0x12, 14}, {0x11, 14}, {0x10, 14}, {0x18, 15}, {0x17, 15}, {0x16, 15}, {0x15, 15}, {0x14, 15}, {0x13, 15},
    {0x12, 15}, {0x11, 15}, {0x10, 15},
    {0x3, 3}, {0x6, 6}, {0x25, 8}, {0xC, 10}, {0x1B, 12}, {0x16, 13}, {0x15, 13}, {0x1F, 15}, {0x1E, 15},
    {0x1D, 15}, {0x1C, 15}, {0x1B, 15}, {0x1A, 15}, {0x19, 15}, {0x13, 16}, {0x12, 16}, {0x11, 16}, {0x10, 16},
    {0x5, 4}, {0x4, 7}, {0xB, 10}, {0x14, 12}, {0x14, 13},
    {0x7, 5}, {0x24, 8}, {0x1C, 12}, {0x13, 13},
    {0x6, 5}, {0xF, 10}, {0x12, 12},
    {0x7, 6}, {0x9, 10}, {0x12, 13},
    {0x5, 6}, {0x1E, 12}, {0x14, 16},
    {0x4, 6}, {0x15, 12}, {0x7, 7}, {0x11, 12}, {0x5, 7}, {0x11, 13}, {0x27, 8}, {0x10, 13}, {0x23, 8}, {0x1A, 16},
    {0x22, 8}, {0x19, 16}, {0x20, 8}, {0x18, 16}, {0xE, 10}, {0x17, 16}, {0xD, 10}, {0x16, 16}, {0x8, 10}, {0x15, 16},
    {0x1F, 12}, {0x1A, 12}, {0x19, 12}, {0x17, 12}, {0x16, 12}, {0x1F, 13}, {0x1E, 13}, {0x1D, 13}, {0x1C, 13},
    {0x1B, 13}, {0x1F, 16}, {0x1E, 16}, {0x1D, 16}, {0x1C, 16}, {0x1B, 16},
    {0x1, 6}, {0x2, 2}, // escape, end of block
};
constexpr Vlc kB15[] = { // table B-15
    {0x2, 2}, {0x6, 3}, {0x7, 4}, {0x1C, 5}, {0x1D, 5}, {0x5, 6}, {0x4, 6}, {0x7B, 7}, {0x7C, 7}, {0x23, 8},
    {0x22, 8}, {0xFA, 8}, {0xFB, 8}, {0xFE, 8}, {0xFF, 8}, {0x1F, 14}, {0x1E, 14}, {0x1D, 14}, {0x1C, 14},
    {0x1B, 14}, {0x1A, 14}, {0x19, 14}, {0x18, 14}, {0x17, 14}, {0x16, 14}, {0x15, 14}, {0x14, 14}, {0x13, 14},
    {0x12, 14}, {0x11, 14}, {0x10, 14}, {0x18, 15}, {0x17, 15}, {0x16, 15}, {0x15, 15}, {0x14, 15}, {0x13, 15},
    {0x12, 15}, {0x11, 15}, {0x10, 15},
    {0x2, 3}, {0x6, 5}, {0x79, 7}, {0x27, 8}, {0x20, 8}, {0x16, 13}, {0x15, 13}, {0x1F, 15}, {0x1E, 15},
    {0x1D, 15}, {0x1C, 15}, {0x1B, 15}, {0x1A, 15}, {0x19, 15}, {0x13, 16}, {0x12, 16}, {0x11, 16}, {0x10, 16},
    {0x5, 5}, {0x7, 7}, {0xFC, 8}, {0xC, 10}, {0x14, 13},
    {0x7, 5}, {0x26, 8}, {0x1C, 12}, {0x13, 13},
    {0x6, 6}, {0xFD, 8}, {0x12, 12},
    {0x7, 6}, {0x4, 9}, {0x12, 13},
    {0x6, 7}, {0x1E, 12}, {0x14, 16},
    {0x4, 7}, {0x15, 12}, {0x5, 7}, {0x11, 12}, {0x78, 7}, {0x11, 13}, {0x7A, 7}, {0x10, 13}, {0x21, 8}, {0x1A, 16},
    {0x25, 8}, {0x19, 16}, {0x24, 8}, {0x18, 16}, {0x5, 9}, {0x17, 16}, {0x7, 9}, {0x16, 16}, {0xD, 10}, {0x15, 16},
    {0x1F, 12}, {0x1A, 12}, {0x19, 12}, {0x17, 12}, {0x16, 12}, {0x1F, 13}, {0x1E, 13}, {0x1D, 13}, {0x1C, 13},
    {0x1B, 13}, {0x1F, 16}, {0x1E, 16}, {0x1D, 16}, {0x1C, 16}, {0x1B, 16},
    {0x1, 6}, {0x6, 4}, // escape, end of block
};
static_assert(sizeof(kB14) / sizeof(Vlc) == 113 && sizeof(kB15) / sizeof(Vlc) == 113);

constexpr Vlc kDcLuma[12] = {{0x4, 3}, {0x0, 2}, {0x1, 2}, {0x5, 3}, {0x6, 3}, {0xE, 4},
                             {0x1E, 5}, {0x3E, 6}, {0x7E, 7}, {0xFE, 8}, {0x1FE, 9}, {0x1FF, 9}}; // B-12
constexpr Vlc kDcChroma[12] = {{0x0, 2}, {0x1, 2}, {0x2, 2}, {0x6, 3}, {0xE, 4}, {0x1E, 5},
                               {0x3E, 6}, {0x7E, 7}, {0xFE, 8}, {0x1FE, 9}, {0x3FE, 10}, {0x3FF, 10}}; // B-13

// B-1 macroblock_address_increment 1..33.
constexpr Vlc kMba[33] = {{0x1, 1}, {0x3, 3}, {0x2, 3}, {0x3, 4}, {0x2, 4}, {0x3, 5}, {0x2, 5}, {0x7, 7}, {0x6, 7},
                          {0xB, 8}, {0xA, 8}, {0x9, 8}, {0x8, 8}, {0x7, 8}, {0x6, 8}, {0x17, 10}, {0x16, 10},
                          {0x15, 10}, {0x14, 10}, {0x13, 10}, {0x12, 10}, {0x23, 11}, {0x22, 11}, {0x21, 11},
                          {0x20, 11}, {0x1F, 11}, {0x1E, 11}, {0x1D, 11}, {0x1C, 11}, {0x1B, 11}, {0x1A, 11},
                          {0x19, 11}, {0x18, 11}};

constexpr u8 kZigzag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                            41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                            30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
constexpr u8 kAlternate[64] = {0,  8,  16, 24, 1,  9,  2,  10, 17, 25, 32, 40, 48, 56, 57, 49, 41, 33, 26, 18, 3,  11,
                               4,  12, 19, 27, 34, 42, 50, 58, 35, 43, 51, 59, 20, 28, 5,  13, 6,  14, 21, 29, 36, 44,
                               52, 60, 37, 45, 53, 61, 22, 30, 7,  15, 23, 31, 38, 46, 54, 62, 39, 47, 55, 63};
constexpr u8 kNonLinearQ[32] = {0,  1,  2,  3,  4,  5,  6,  7,  8,  10, 12, 14, 16, 18,  20,  22,
                                24, 28, 32, 36, 40, 44, 48, 52, 56, 64, 72, 80, 88, 96, 104, 112}; // table 7-6

constexpr u8 kDefaultIntra[64] = { // raster order (7.3.11)
    8,  16, 19, 22, 26, 27, 29, 34, 16, 16, 22, 24, 27, 29, 34, 37, 19, 22, 26, 27, 29, 34, 34, 38,
    22, 22, 26, 27, 29, 34, 37, 40, 22, 26, 27, 29, 32, 35, 40, 48, 26, 27, 29, 32, 35, 40, 48, 58,
    26, 27, 29, 34, 38, 46, 56, 69, 27, 29, 35, 38, 46, 56, 69, 83};

// A 16-bit lookup: entry = {len, run, level, kind}; kind 0 = coefficient, 1 = escape, 2 = end of block.
struct Coef {
    u8 len = 0, run = 0, level = 0, kind = 0xFF;
};
struct CoefTable {
    std::array<Coef, 1 << 16> e;
    explicit CoefTable(const Vlc* t) {
        int k = 0;
        auto put = [&](const Vlc& v, u8 run, u8 level, u8 kind) {
            const int shift = 16 - v.len;
            for (u32 x = 0; x < (1u << shift); x++)
                e[(u32(v.code) << shift) | x] = Coef{v.len, run, level, kind};
        };
        // Levels per run: 40, 18, 5, 4, 3, 3, 3, then 2 for runs 7-16 and 1 for runs 17-31 (111 codes).
        const int levels[32] = {40, 18, 5, 4, 3, 3, 3, 2, 2, 2, 2, 2, 2, 2, 2, 2,
                                2,  1,  1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
        for (int run = 0; run < 32; run++)
            for (int l = 1; l <= levels[run]; l++)
                put(t[k++], u8(run), u8(l), 0);
        put(t[k++], 0, 0, 1);
        put(t[k++], 0, 0, 2);
    }
};

int read_vlc(Bits& b, const Vlc* t, int n) { // a short table: linear match, -1 when none
    for (int i = 0; i < n; i++)
        if (b.peek(t[i].len) == t[i].code) {
            b.skip(t[i].len);
            return i;
        }
    return -1;
}

// ---- Inverse DCT (annex A: the separable 8x8 form, computed exactly and rounded) ----------------------------

struct IdctBasis {
    double c[8][8]; // c[x][u] = C(u)/2 · cos((2x+1)uπ/16)
    IdctBasis() {
        for (int x = 0; x < 8; x++)
            for (int u = 0; u < 8; u++)
                c[x][u] = (u == 0 ? std::sqrt(0.5) : 1.0) / 2.0 * std::cos((2 * x + 1) * u * std::numbers::pi / 16.0);
    }
};

// Most coefficients are zero: they are left out, which changes no sum (the others are added in the same order).
void idct(const int in[64], int out[64]) {
    static const IdctBasis B;
    double tmp[8][8];
    int rows[8], n = 0;       // the rows that hold something
    for (int v = 0; v < 8; v++) { // over u
        int at[8], m = 0;
        for (int u = 0; u < 8; u++)
            if (in[v * 8 + u])
                at[m++] = u;
        if (!m)
            continue;
        for (int x = 0; x < 8; x++) {
            double s = 0;
            for (int k = 0; k < m; k++)
                s += B.c[x][at[k]] * in[v * 8 + at[k]];
            tmp[v][x] = s;
        }
        rows[n++] = v;
    }
    for (int y = 0; y < 8; y++) // columns: over v
        for (int x = 0; x < 8; x++) {
            double s = 0;
            for (int k = 0; k < n; k++)
                s += B.c[y][rows[k]] * tmp[rows[k]][x];
            out[y * 8 + x] = std::clamp(int(std::floor(s + 0.5)), -256, 255);
        }
}

} // namespace

void idec_default_intra_matrix(u8 out[64]) {
    for (int i = 0; i < 64; i++)
        out[i] = kDefaultIntra[kZigzag[i]];
}

void idec_apply_header(IdecParams& p, u8 b) {
    p.dc_precision = b & 3;
    p.dct_type_bit = (b >> 2) & 1;
    p.alternate_scan = (b >> 4) & 1;
    p.intra_vlc_one = (b >> 5) & 1;
    p.q_scale_type = (b >> 6) & 1;
    p.mpeg1 = (b >> 7) & 1;
}

bool idec_decode(ByteSpan data, const IdecParams& p, int mbs, std::vector<u32>& out, std::string& err) {
    static const CoefTable t14(kB14), t15(kB15);
    const CoefTable& coefs = p.intra_vlc_one ? t15 : t14;
    const u8* scan = p.alternate_scan ? kAlternate : kZigzag;
    int w[64]; // the intra matrix by raster position
    for (int i = 0; i < 64; i++)
        w[kZigzag[i]] = p.intra_matrix[i];
    auto qscale_of = [&](int code) { return p.q_scale_type ? int(kNonLinearQ[code]) : code * 2; };

    Bits b(data);
    out.assign(size_t(mbs) * 256, 0);
    const int dc_reset = 1 << (7 + p.dc_precision), dc_mult = 8 >> p.dc_precision;
    int pred[3] = {dc_reset, dc_reset, dc_reset};
    int qscale = qscale_of(p.qsc);

    for (int mb = 0; mb < mbs; mb++) {
        if (mb > 0) { // macroblock_address_increment
            int inc = 0;
            for (;;) {
                const u32 v = b.peek(11);
                if (v == 0x8) { // escape: +33
                    inc += 33;
                    b.skip(11);
                } else if (v == 0xF) { // stuffing (MPEG-1)
                    b.skip(11);
                } else {
                    break;
                }
            }
            const int k = read_vlc(b, kMba, 33);
            if (k < 0) {
                err = "bad macroblock_address_increment at macroblock " + std::to_string(mb);
                return false;
            }
            inc += k + 1;
            if (inc > 1)
                pred[0] = pred[1] = pred[2] = dc_reset;
        }
        // macroblock_type (B-2, I pictures): 1 = intra, 01 = intra with quantiser_scale_code.
        bool quant = false;
        if (b.get(1) == 0) {
            if (b.get(1) == 0) {
                err = "bad macroblock_type at macroblock " + std::to_string(mb);
                return false;
            }
            quant = true;
        }
        const bool field_dct = p.dct_type_bit && b.get(1);
        if (quant)
            qscale = qscale_of(int(b.get(5)));

        int pix[6][64];
        for (int blk = 0; blk < 6; blk++) {
            const int c = blk < 4 ? 0 : blk - 3;
            int f[64] = {};
            const int size = read_vlc(b, c == 0 ? kDcLuma : kDcChroma, 12);
            if (size < 0) {
                err = "bad dct_dc_size at macroblock " + std::to_string(mb);
                return false;
            }
            int diff = 0;
            if (size > 0) {
                const int v = int(b.get(size));
                diff = v < (1 << (size - 1)) ? v - (1 << size) + 1 : v;
            }
            pred[c] += diff;
            f[0] = pred[c] * dc_mult;
            int sum = f[0];
            for (int i = 0;;) {
                const Coef& e = coefs.e[b.peek(16)];
                if (e.kind == 0xFF) {
                    err = "bad DCT coefficient code at macroblock " + std::to_string(mb) + " block " +
                          std::to_string(blk) + " index " + std::to_string(i) + " bit " + std::to_string(b.pos()) +
                          " next16 " + std::to_string(b.peek(16));
                    return false;
                }
                b.skip(e.len);
                if (e.kind == 2)
                    break;
                int run, level;
                if (e.kind == 1) { // escape
                    run = int(b.get(6));
                    if (p.mpeg1) {
                        level = int(b.get(8));
                        if (level == 0)
                            level = int(b.get(8));
                        else if (level == 0x80)
                            level = int(b.get(8)) - 256;
                        else if (level > 0x80)
                            level -= 256;
                    } else {
                        level = int(b.get(12));
                        if (level >= 2048)
                            level -= 4096;
                    }
                } else {
                    run = e.run;
                    level = b.get(1) ? -int(e.level) : int(e.level);
                }
                i += run + 1;
                if (i > 63) {
                    err = "coefficient past the block at macroblock " + std::to_string(mb);
                    return false;
                }
                const int pos = scan[i];
                int val = (2 * level * w[pos] * qscale) / 32; // 7.4.2.3, intra (k = 0), toward zero
                if (p.mpeg1) {
                    val = (level * w[pos] * qscale) / 8;
                    if (val && !(val & 1))
                        val -= val > 0 ? 1 : -1;
                }
                val = std::clamp(val, -2048, 2047);
                f[pos] = val;
                sum += val;
            }
            if (!p.mpeg1 && !(sum & 1)) // mismatch control (7.4.4)
                f[63] ^= 1;
            idct(f, pix[blk]);
        }

        // Colour conversion, 4:2:0 (each chroma sample covers 2x2 pixels).
        u32* o = out.data() + size_t(mb) * 256;
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 16; x++) {
                const int bk = (x >> 3) + (field_dct ? (y & 1) * 2 : (y >> 3) * 2);
                const int ry = field_dct ? (y >> 1) : (y & 7);
                const int Y = std::clamp(pix[bk][ry * 8 + (x & 7)], 0, 255);
                const int ci = (y >> 1) * 8 + (x >> 1);
                const int Cb = std::clamp(pix[4][ci], 0, 255) - 128, Cr = std::clamp(pix[5][ci], 0, 255) - 128;
                // BT.601 in /128 fixed point (1.164, 1.596, -0.392, -0.813, 2.016), the luma term saturated at 0,
                // +0.25 rounding: chosen against the IPU's output in two captures (inferred, menus.md §9.15).
                // Worst channel difference 4 in both; the rest is the IPU's own integer IDCT.
                const int l = std::max(0, 149 * (Y - 16)) + 32;
                const int r = std::clamp((l + 204 * Cr) >> 7, 0, 255);
                const int g = std::clamp((l - 50 * Cb - 104 * Cr) >> 7, 0, 255);
                const int bl = std::clamp((l + 258 * Cb) >> 7, 0, 255);
                int a = 0x80;
                if (r < p.th0 && g < p.th0 && bl < p.th0)
                    a = 0;
                else if (r < p.th1 && g < p.th1 && bl < p.th1)
                    a = 0x40;
                o[y * 16 + x] = u32(r) | u32(g) << 8 | u32(bl) << 16 | u32(a) << 24;
            }
        if (b.past_end()) {
            err = "data ended at macroblock " + std::to_string(mb);
            return false;
        }
    }
    return true;
}

} // namespace t4r::video
