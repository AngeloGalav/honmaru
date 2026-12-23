#pragma once

// Minimal PNG writer (8-bit RGBA, no interlace) for --shot and capture comparisons. Uses zlib.

#include "base/bytes.h"

namespace t4r {

bool write_png(const std::string& path, int width, int height, const u32* rgba_rows);

} // namespace t4r
