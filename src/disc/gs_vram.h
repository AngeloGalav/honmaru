#pragma once

// GS VRAM swizzle addressor + window memory (port of tools/pcsx2_state/vram.py, byte-exact against
// PCSX2 save states, 2026-12-03). Texture packet payloads are linear on the disc; the GS writes them
// to VRAM with the HOST→LOCAL swizzle modelled here. Character/stage textures are sampled through it
// (docs/formats/texture_packets.md, chrtk4.md §Texture binding).

#include <vector>

#include "base/bytes.h"

namespace t4r {

struct GsVram {
    std::vector<u8> mem; // 4 MB window

    GsVram();

    // Write a packet payload (linear raster, as stored on disc) at dbp/dbw with the given DPSM
    // (0x14 PSMT4, 0x13 PSMT8, 0 CT32). dbp is in 256-byte blocks, dbw in 64-pixel units.
    void upload(ByteSpan payload, u32 dbp, u32 dbw, u32 psm, u32 w, u32 h);

    // Sample texture pixel (x, y) of a PSMT4/PSMT8 texture at tbp0/tbw with CLUT at cbp.
    // Returns RGBA8888 as u32 little-endian (R,G,B,A); CLUT alpha (stored 0) is forced to 0xff.
    u32 sample(u32 tbp0, u32 tbw, u32 psm, u32 cbp, u32 x, u32 y) const;

    // Sample with normalised UV (as the strips store them): x = s·TW, y = t·TH wrapped by the
    // CLAMP_1 modes (wms/wmt: 0 repeat, 1 clamp to [0,N), 2 clamp to [min,max], 3 mask region).
    u32 sample_uv(u32 tbp0, u32 tbw, u32 psm, u32 cbp, u32 tw, u32 th, u32 wms, u32 wmt, u32 minu, u32 maxu,
                  u32 minv, u32 maxv, float s, float t) const;

    size_t pa4(u32 bp, u32 bw, u32 x, u32 y, int* nibble) const; // byte address + nibble
    size_t pa8(u32 bp, u32 bw, u32 x, u32 y) const;              // byte address
    size_t pa32(u32 bp, u32 bw, u32 x, u32 y) const;             // byte address
};

// Upload every texture packet in [lo, hi) of d (texpkt_scan) into the window at its disc DBP.
// This builds the per-record texture memory the segments' TEX0/CBP point into
// (docs/formats/chrtk4.md §Texture binding).
void gsvram_load_packets(GsVram& v, ByteSpan d, size_t lo, size_t hi);

} // namespace t4r
