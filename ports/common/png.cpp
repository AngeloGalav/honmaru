#include "common/png.h"

#include <cstdio>
#include <zlib.h>

namespace t4r {

namespace {

void put_be32(Bytes& out, u32 v) {
    out.insert(out.end(), {u8(v >> 24), u8(v >> 16), u8(v >> 8), u8(v)});
}

void put_chunk(std::FILE* f, const char* type, const Bytes& data) {
    u32 len = u32(data.size());
    u8 head[4] = {u8(len >> 24), u8(len >> 16), u8(len >> 8), u8(len)};
    std::fwrite(head, 1, 4, f);
    std::fwrite(type, 1, 4, f);
    if (!data.empty())
        std::fwrite(data.data(), 1, data.size(), f);
    u32 crc = crc32(0, reinterpret_cast<const Bytef*>(type), 4);
    if (!data.empty())
        crc = crc32(crc, data.data(), uInt(data.size()));
    u8 tail[4] = {u8(crc >> 24), u8(crc >> 16), u8(crc >> 8), u8(crc)};
    std::fwrite(tail, 1, 4, f);
}

} // namespace

bool write_png(const std::string& path, int width, int height, const u32* px) {
    // Raw scanlines: filter byte 0, then RGBA bytes as stored (R,G,B,A memory order).
    Bytes raw;
    raw.reserve(size_t(height) * (1 + width * 4));
    for (int y = 0; y < height; y++) {
        raw.push_back(0);
        for (int x = 0; x < width; x++) {
            u32 p = px[size_t(y) * width + x];
            raw.insert(raw.end(), {u8(p), u8(p >> 8), u8(p >> 16), u8(p >> 24)});
        }
    }
    uLongf comp_len = compressBound(uLong(raw.size()));
    Bytes comp(comp_len);
    if (compress2(comp.data(), &comp_len, raw.data(), uLong(raw.size()), 6) != Z_OK)
        return false;
    comp.resize(comp_len);

    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f)
        return false;
    std::fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    Bytes ihdr;
    put_be32(ihdr, u32(width));
    put_be32(ihdr, u32(height));
    ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0}); // bit depth, RGBA, deflate, adaptive, no interlace
    put_chunk(f, "IHDR", ihdr);
    put_chunk(f, "IDAT", comp);
    put_chunk(f, "IEND", {});
    std::fclose(f);
    return true;
}

} // namespace t4r
