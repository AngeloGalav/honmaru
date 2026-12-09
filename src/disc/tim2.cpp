#include "disc/tim2.h"

#include "base/bytes.h"

namespace t4r {

namespace {
constexpr size_t kHeaderSize = 16;
} // namespace

bool tim2_is_container(ByteSpan d) {
    if (d.size() < kHeaderSize || !has_magic(d, "TIM2") || d[4] != 4)
        return false;
    // flag byte +5 selects the section start (the game's fn @ 0x001EE2D0); only flag 0 is seen on disc.
    return d[5] == 0 && rd16(d, 6) >= 1;
}

std::vector<Tim2Image> tim2_parse(ByteSpan c) {
    std::vector<Tim2Image> out;
    if (!tim2_is_container(c))
        return out;
    u32 count = rd16(c, 6);
    size_t p = kHeaderSize;
    for (u32 i = 0; i < count; i++) {
        if (p + kHeaderSize > c.size())
            return {};
        Tim2Image img;
        img.offset = u32(p);
        img.size = rd32(c, p + 0x0);
        img.clut_size = rd32(c, p + 0x4);
        img.data_size = rd32(c, p + 0x8);
        img.hdr = rd16(c, p + 0xC);
        img.width = rd16(c, p + 0x14);
        img.height = rd16(c, p + 0x16);
        img.psm = c[p + 0x13];
        if (img.hdr < kHeaderSize || p + img.size > c.size())
            return {};
        if (img.data_size + img.clut_size + img.hdr != img.size)
            return {}; // on-disc containers pack exactly: header + pixels + clut
        if (img.psm != 4 && img.psm != 5)
            return {}; // only the two indexed formats are seen on disc
        u64 px = u64(img.width) * img.height * (img.psm == 4 ? 1 : 2) / 2; // bytes at 4/8 bpp
        if (img.data_size != ((px + 15) & ~u64(15)))
            return {}; // pixel data is the true size rounded up to 16
        out.push_back(img);
        p += img.size;
    }
    return out;
}

bool tim2_decode(ByteSpan c, const Tim2Image& img, Bytes& rgba_out) {
    if (img.psm != 4 && img.psm != 5)
        return false;
    size_t p = img.offset;
    if (p + img.hdr + img.data_size + img.clut_size > c.size() || img.clut_size % 4)
        return false;
    size_t clut = p + img.hdr + img.data_size;
    size_t n_clut = img.clut_size / 4;
    size_t npix = size_t(img.width) * img.height;
    rgba_out.assign(npix * 4, 0);
    const u8* px = c.data() + p + img.hdr;
    for (size_t i = 0; i < npix; i++) {
        size_t idx;
        if (img.psm == 5) {
            idx = px[i];
        } else {
            u8 byte = px[i / 2];
            idx = (i & 1) ? (byte & 0x0F) : (byte >> 4); // high nibble first (verified on the font atlas)
        }
        if (idx >= n_clut)
            continue; // out-of-range indices stay transparent black
        // 256-colour CLUTs are stored in the GS CSM1 order (the CLUT format byte +0x12 has no 0x80
        // "CSM2" bit): within every 32 entries the second and third groups of 8 are swapped.
        if (img.psm == 5 && !(c[p + 0x12] & 0x80))
            idx = (idx & ~size_t(0x18)) | ((idx & 0x08) << 1) | ((idx & 0x10) >> 1);
        const u8* e = c.data() + clut + idx * 4;
        u8* o = rgba_out.data() + i * 4;
        o[0] = e[0];
        o[1] = e[1];
        o[2] = e[2];
        o[3] = e[3];
    }
    return true;
}

} // namespace t4r
