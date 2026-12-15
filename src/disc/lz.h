#pragma once

// Namco LZ77 (the game's routine at 0x00197CC8, verified 2026-12-02): used for the 33 FF 'TIM2' texture
// archives in DATA.BIN and for the IOP driver image embedded in the ELF. See docs/formats/data_bin.md.
//
// Stream: flag bytes, LSB first. flag 0 = end; flag 1 = empty (next flag); otherwise the bits below the
// highest set bit are chunk kinds (that highest bit is the stop sentinel): 1 = literal byte; 0 = match
// token, 2 bytes big-endian: distance = low 11 bits (0 means 2048), count = high 5 bits (0 means 32),
// copying count bytes from out[len - distance].
//
// Open question: a few matches near a stream's start reach before the output start (the game reads
// adjacent memory; on the zero-initialized PS2 heap this reads zeros, and the affected bytes are < 100
// per stream, all in the header area). We model that as zeros. See docs/formats/data_bin.md.

#include "base/bytes.h"

namespace t4r {

// Decompress src[start..] into out (cleared). Returns the number of input bytes consumed (the stream
// ends at its 0 flag; if it would run past src or grow past max_output, throws FormatError).
size_t namco_lz_decompress(ByteSpan src, size_t start, Bytes& out, size_t max_output = size_t(64) << 20);

// The original routine at 0x197CC8 in its own interface: decompress the stream at ram[src..] into
// ram[dst..] byte by byte (matches may overlap the output written so far) until the terminating 0
// flag. Returns the number of output bytes written (the original's v0).
u32 namco_lz_decompress_ram(std::span<u8> ram, u32 src, u32 dst);

// True if the decoded record is an FF 'TIM2' archive: a TIM2 container compressed with the LZ77 above,
// stream starting at offset 0 — the first flag byte 0xFF simply emits the 7 header bytes "TIM2 04 00 01"
// as literals, so decompressing from 0 yields the whole container (verified: output starts "TIM2").
inline bool is_ff_tim2(ByteSpan decoded) {
    return decoded.size() > 8 && decoded[0] == 0xFF && has_magic(decoded.subspan(1), "TIM2");
}

// True if the decoded record is a d5 stream (the 75 character-model records): the LZ stream starts at
// offset 0 and ends 0..3 bytes before the record end (sector padding).
inline bool is_d5_stream(ByteSpan decoded) {
    return decoded.size() > 4 && has_magic(decoded, "\xd5\x00\x38\x01");
}

} // namespace t4r
