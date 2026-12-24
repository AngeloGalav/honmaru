#pragma once

#include <array>
#include <span>

#include "base/bytes.h"

namespace t4r {

// The game's texts name the console's memory card; here the saves are a folder. Reworded in the RAM, once a file of texts is in.
// `seen`: the files as they were looked through last; they are again when one has another state, place or size, or `reads`, the number of the
// disc's reads so far, is another.
struct SaveWords {
    static constexpr u32 kFiles = 10;
    std::array<std::array<u32, 3>, kFiles> files{};
    u32 reads = ~0u;
};
void reword_saves(std::span<u8> ram, SaveWords& seen, u32 reads);

} // namespace t4r
