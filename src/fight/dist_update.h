#pragma once

// The per-frame fighter distance pass (J8.1): fn @ 0x1A4DE0. It publishes the tracked pair's
// ground distance (f32@0x356060), keeps the arena midpoint (0x358090), snaps fighters that
// strayed more than 3712 from that midpoint back onto its ring, and fills every fighter's
// distance fields +0x1C4..+0x210. Facts: docs/specs/dist_update.md.

#include "base/bytes.h"

namespace t4r::fight {

// Runs the pass on RAM. Returns false — the dispatch entry declines — when a fighter or
// opponent pointer resolves outside main RAM, where the original would trap instead.
bool dist_update(std::span<u8> ram);

} // namespace t4r::fight
