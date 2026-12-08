#pragma once

// TIM2 texture container (docs/formats/tim2.md, verified 2026-12-02, header length fixed 2026-12-08).
// A container is a 16-byte header ("TIM2", version 4, section count) followed by size-prefixed
// sections; each section is one indexed texture: a header whose length is the u16 at +0x0C (0x30 on
// every disc container), linear pixel data, then an RGBA32 CLUT. The game reads them through
// fn @ 0x001EE2D0 (section walk) and fn @ 0x001DD110 (GS texture registers).

#include <vector>

#include "base/bytes.h"

namespace t4r {

struct Tim2Image {
    u32 offset;    // section start within the container
    u32 size;      // section size, header + pixels + clut
    u32 clut_size; // CLUT bytes (RGBA32 entries)
    u32 data_size; // pixel bytes
    u16 hdr;       // section header length (u16 at +0x0C; 0x30 on every disc container)
    u16 width, height;
    u8 psm;        // pixel format: 4 = 4bpp (high nibble first), 5 = 8bpp (verified by decoding)
};

// True if the buffer starts with a TIM2 container header (version 4, sections at +0x10).
bool tim2_is_container(ByteSpan data);

// Parse the section table; empty if the buffer is not a consistent container.
std::vector<Tim2Image> tim2_parse(ByteSpan container);

// Decode one image to RGBA8888 (width*height*4 bytes, alpha from the CLUT). False if malformed.
bool tim2_decode(ByteSpan container, const Tim2Image& img, Bytes& rgba_out);

} // namespace t4r
