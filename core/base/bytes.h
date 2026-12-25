#pragma once

// Little-endian helpers for parsing PS2 data. All on-disc data is little
// endian, matching the PS2.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

// The ports' own state is one a thread, for the tests that run many games at once. A program with a single game may define
// T4R_ONE_GAME: some machines look a thread's own variables up at each use.
#ifdef T4R_ONE_GAME
#define T4R_THREAD_LOCAL static
#else
#define T4R_THREAD_LOCAL thread_local
#endif

#if defined(T4R_TRUST_ADDRESSES)
#define T4R_BYTES [[gnu::always_inline]] inline
#else
#define T4R_BYTES inline
#endif

namespace t4r {

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using s8 = std::int8_t;
using s16 = std::int16_t;
using s32 = std::int32_t;
using s64 = std::int64_t;

using Bytes = std::vector<u8>;
using ByteSpan = std::span<const u8>;

struct FormatError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Apart, so that the thousands of reads and writes the ports are made of stay small.
[[noreturn, gnu::cold, gnu::noinline]] inline void past_end_read() { throw FormatError("read past end of buffer"); }
[[noreturn, gnu::cold, gnu::noinline]] inline void past_end_write(size_t offset) { throw FormatError("write past end of buffer @" + std::to_string(offset)); }

// T4R_TRUST_ADDRESSES (core/CMakeLists.txt): the fight's code on a 32-bit ARM, which reads and writes nothing but the game's own 32 MB, goes without
// the look at the end: it was a seventh of the game's step, more for the code to fetch than for the work. Every other build and library has it, so a
// wrong address shows on a PC. (Always inline: such a file must never hand its own to the linker for the others.)
#if defined(T4R_TRUST_ADDRESSES)
template <typename T>
[[gnu::always_inline]] inline T read_le(ByteSpan data, size_t offset) {
    T v;
    std::memcpy(&v, data.data() + offset, sizeof(T));
    return v;
}
#else
template <typename T>
inline T read_le(ByteSpan data, size_t offset) {
    if (offset > data.size() || data.size() - offset < sizeof(T))
        past_end_read();
    T v;
    std::memcpy(&v, data.data() + offset, sizeof(T));
    return v; // host is little endian on every supported platform
}
#endif

T4R_BYTES u8 rd8(ByteSpan d, size_t o) { return read_le<u8>(d, o); }
T4R_BYTES u16 rd16(ByteSpan d, size_t o) { return read_le<u16>(d, o); }
T4R_BYTES u32 rd32(ByteSpan d, size_t o) { return read_le<u32>(d, o); }
T4R_BYTES u64 rd64(ByteSpan d, size_t o) { return read_le<u64>(d, o); }
T4R_BYTES float rdf(ByteSpan d, size_t o) { return read_le<float>(d, o); }

// The writable counterparts: routines ported from the game read and write a byte image of EE RAM.
#if defined(T4R_TRUST_ADDRESSES)
template <typename T>
[[gnu::always_inline]] inline void write_le(std::span<u8> data, size_t offset, T v) {
    std::memcpy(data.data() + offset, &v, sizeof(T));
}
#else
template <typename T>
T4R_BYTES void write_le(std::span<u8> data, size_t offset, T v) {
    if (offset > data.size() || data.size() - offset < sizeof(T))
        past_end_write(offset);
    std::memcpy(data.data() + offset, &v, sizeof(T));
}
#endif
// EE segment aliasing: kseg0/kseg1 addresses (>= 0x80000000) and the uncached mirrors
// (0x20000000..0x31FFFFFF) reach the same RAM as their physical address. The interpreter applies
// this in host_ptr, so a port that dereferences a pointer it read from RAM must apply it too.
// Never use this on file offsets — only on EE addresses.
inline u32 phys(u32 a) {
    if (a >= 0x80000000u)
        return a & 0x1FFFFFFFu;
    if (a >= 0x20000000u && a < 0x32000000u)
        return a & 0xFFFFFFFu;
    return a;
}

T4R_BYTES void wr8(std::span<u8> d, size_t o, u8 v) { write_le<u8>(d, o, v); }
T4R_BYTES void wr16(std::span<u8> d, size_t o, u16 v) { write_le<u16>(d, o, v); }
T4R_BYTES void wr32(std::span<u8> d, size_t o, u32 v) { write_le<u32>(d, o, v); }
T4R_BYTES void wr64(std::span<u8> d, size_t o, u64 v) { write_le<u64>(d, o, v); }

inline bool has_magic(ByteSpan d, const char* magic) {
    size_t n = std::strlen(magic);
    return d.size() >= n && std::memcmp(d.data(), magic, n) == 0;
}

// The race records' data hash (race/exact_setup.h's fingerprint, sim::exact::RaceCourse::file_hash): FNV-1a's 64-bit step
// from an offset basis of 1469598103934665603 (the standard basis with its last digit missing). Saved replays keep its
// values: never change it.
inline u64 record_hash(ByteSpan b) {
    u64 h = 1469598103934665603ull;
    for (u8 c : b) h = (h ^ c) * 1099511628211ull;
    return h;
}

} // namespace t4r
