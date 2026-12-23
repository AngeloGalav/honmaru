#include "disc/lz.h"

namespace t4r {

size_t namco_lz_decompress(ByteSpan src, size_t start, Bytes& out, size_t max_output) {
    out.clear();
    size_t i = start;
    auto need = [&](size_t n) {
        if (i + n > src.size())
            throw FormatError("namco lz: stream runs past input");
    };
    need(1);
    u8 flag = src[i++];
    while (flag != 0) {
        if (flag > 1) {
            int chunks = 0;
            for (u8 f = flag; f > 1; f >>= 1)
                chunks++;
            for (int b = 0; b < chunks; b++) {
                if ((flag >> b) & 1) {
                    need(1);
                    out.push_back(src[i++]);
                } else {
                    need(2);
                    u16 tok = u16((u16(src[i]) << 8) | src[i + 1]); // big-endian token
                    i += 2;
                    size_t dist = tok & 0x7FF;
                    if (!dist)
                        dist = 0x800;
                    size_t count = tok >> 11;
                    if (!count)
                        count = 32;
                    if (out.size() + count > max_output)
                        throw FormatError("namco lz: output exceeds limit");
                    ptrdiff_t s = ptrdiff_t(out.size()) - ptrdiff_t(dist); // may be < 0: reads before the start are 0
                    for (size_t k = 0; k < count; k++) {
                        ptrdiff_t idx = s + ptrdiff_t(k);
                        u8 b = idx >= 0 ? out[size_t(idx)] : 0; // copy byte by byte: overlaps like the game
                        out.push_back(b);
                    }
                }
            }
        }
        need(1);
        flag = src[i++];
    }
    return i;
}

u32 namco_lz_decompress_ram(std::span<u8> ram, u32 src, u32 dst) {
    const u32 out0 = dst;
    u32 p = src;
    u8 flag = rd8(ram, p++);
    while (flag != 0) {
        for (u8 f = flag; f > 1; f >>= 1) {  // the bits below the highest set bit
            if (f & 1) {
                wr8(ram, dst++, rd8(ram, p++));
            } else {
                const u32 tok = u32(rd8(ram, p)) << 8 | rd8(ram, p + 1);  // big-endian token
                p += 2;
                u32 dist = tok & 0x7FF;
                if (!dist)
                    dist = 0x800;
                u32 count = tok >> 11;
                if (!count)
                    count = 32;
                for (u32 k = 0; k < count; k++)
                    wr8(ram, dst + k, rd8(ram, dst - dist + k));  // byte by byte: overlaps
                dst += count;
            }
        }
        flag = rd8(ram, p++);
    }
    return dst - out0;
}

} // namespace t4r
