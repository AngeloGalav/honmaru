#pragma once

// Questions about the console's numbers that ordinary floats can answer when it is not close. An answer is given only where neither side's
// rounding could change it; the caller works out the rest exactly. A sum or a product of the console's (ee_float.h) is within 2^-21 of the
// true one, by its size, wherever nothing is near the smallest or the largest number.

#include <bit>
#include <cmath>

#include "base/bytes.h"

namespace t4r::ee {

enum class Side { unknown, within, beyond };

// (ax - bx)^2 + (az - bz)^2, worked out in the console's way, against a limit: `within` is less, `beyond` more.
inline Side square_distance(u32 ax, u32 az, u32 bx, u32 bz, u32 limit) {
    const auto real = [](u32 bits) { return std::bit_cast<float>(bits); }; // (a number too large for a float makes `d` fail the first test)
    const float x = real(ax) - real(bx), z = real(az) - real(bz), d = x * x + z * z, far = real(limit);
    if (!(d > 1e-30f && d < 1e30f))
        return Side::unknown;
    return d > far * 1.0001f ? Side::beyond : d < far * 0.9999f ? Side::within : Side::unknown;
}

} // namespace t4r::ee
