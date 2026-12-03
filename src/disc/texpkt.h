#pragma once

// GIF texture packets (docs/formats/texture_packets.md, verified 2026-12-03). Character and stage
// textures are stored on the disc as complete GIF PATH2 packets: an A+D GIFtag with
// BITBLTBUF/TRXPOS/TRXREG/TRXDIR descriptors, an IMAGE GIFtag and the pixels, usually followed by
// the same pair again for the packet's own CT32 CLUT. The game sends them unchanged except for
// adding a VRAM base to both BITBLTBUF.DBP fields.

#include <vector>

#include "base/bytes.h"

namespace t4r {

struct Texpkt {
    u32 offset;   // packet start within the scanned buffer
    u32 dbp;      // BITBLTBUF.DBP (relative on the disc)
    u32 dbw;      // BITBLTBUF.DBW
    u32 psm;      // BITBLTBUF.DPSM (0x14 = PSMT4, 0x13 = PSMT8, 0 = CT32 CLUT)
    u32 width;    // TRXREG width
    u32 height;   // TRXREG height
    u32 payload;  // pixel/CLUT bytes after the 0x60-byte header
};

// True if a complete texture packet starts at o (header registers sane, payload inside hi).
bool texpkt_is(ByteSpan d, size_t o, size_t hi);

// Pixel/CLUT bytes after the 0x60-byte header (IMAGE GIFtag NLOOP x 16).
u32 texpkt_payload(ByteSpan d, size_t o);

// Every packet start in [lo, hi).
std::vector<Texpkt> texpkt_scan(ByteSpan d, size_t lo, size_t hi);

// Decode a PSMT4 (16-colour CLUT) or PSMT8 (256-colour CLUT) packet to RGBA8888
// (width*height*4 bytes). clut holds n_clut RGBA32 entries as stored on disc (R,G,B,0 little
// endian; alpha is forced to 0xff). The CLUT count must match the depth. False if malformed.
bool texpkt_decode(ByteSpan d, const Texpkt& pkt, const u32* clut, size_t n_clut, Bytes& rgba_out);

// If the packet at o is a CT32 CLUT half of 16 or 256 entries, copy the entries out.
bool texpkt_clut(ByteSpan d, const Texpkt& pkt, std::vector<u32>& clut_out);

// Textures in [0, size) whose matching CLUT follows them in the walk (PSMT4 + 16 or PSMT8 + 256
// colours). Large PSMT8 atlases keep their CLUT elsewhere and are not counted.
size_t texpkt_count(ByteSpan d);

// Decode the index-th such texture (same RGBA8888 output as texpkt_decode). False if index is
// past the end or the decode fails.
bool texpkt_decode_nth(ByteSpan d, size_t index, Bytes& rgba_out, u32& w, u32& h);

} // namespace t4r
