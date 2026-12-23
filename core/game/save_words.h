#pragma once

#include <span>

#include "base/bytes.h"

namespace t4r {

// The game's texts name the console's memory card; here the saves are a folder. Reworded in the RAM, once a file of texts is in.
void reword_saves(std::span<u8> ram);

} // namespace t4r
