#pragma once

// Compact SHA-256 (FIPS 180-4), used by t4tool to report hashes of extracted files.

#include "base/bytes.h"

namespace t4r {

class Sha256 {
public:
    void update(const void* data, size_t n);
    Bytes finish(); // 32 bytes
    static Bytes hash(ByteSpan data);
    static std::string hex(ByteSpan digest);

private:
    void compress(const u8 block[64]);
    u32 h_[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    u8 buf_[64] = {};
    u64 len_ = 0;
    size_t buf_len_ = 0;
};

} // namespace t4r
