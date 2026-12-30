// The packed textures the port makes itself (core/gs/pack.h): what comes back out of a block.

#include "harness.h"

#include <algorithm>
#include <cstdlib>
#include <string>

#include "gs/pack.h"

namespace t4r::diff {
namespace {

int off(u32 a, u32 b) {
    int most = 0;
    for (u32 k = 0; k < 24; k += 8)
        most = std::max(most, std::abs(int(a >> k & 255) - int(b >> k & 255)));
    return most;
}

} // namespace

SELF_TEST(pack_block, "BC3 blocks of random texels against what a chip makes of them") {
    const auto test = [&](bool good, const char* what, int it) { ctx.expect_eq(1, good, [&] { return std::string(what) + " " + std::to_string(it); }); };
    for (int it = 0; it < 4000; it++) {
        u32 t[16], back[16];
        u64 to[2];
        const int kind = it % 4;
        const u32 one = ctx.rng.u32_(), two = ctx.rng.u32_();
        static constexpr u32 kAlphas[] = {0, 1, 2, 64, 127, 128, 255};
        for (u32& c : t) { // one colour, two, steps between two, or any at all
            c = kind == 0 ? one : ctx.rng.chance(0.5) ? one : two;
            if (kind == 2) {
                const int by = int(ctx.rng.range(0, 3));
                c = 0;
                for (u32 k = 0; k < 24; k += 8)
                    c |= u32((int(one >> k & 255) * by + int(two >> k & 255) * (3 - by)) / 3) << k;
            } else if (kind == 3) {
                c = ctx.rng.u32_();
            }
            c = (c & 0xFFFFFF) | (kind == 3 ? u32(ctx.rng.range(0, 255)) : kAlphas[ctx.rng.range(0, 6)]) << 24;
        }
        gs::pack_block(t, to), gs::unpack_block(to, back);
        u32 low = 255, high = 0;
        for (const u32 c : t)
            low = std::min(low, c >> 24), high = std::max(high, c >> 24);
        bool alphas = true, ends = true, colours = true;
        for (u32 k = 0; k < 16; k++) {
            const u32 is = t[k] >> 24, now = back[k] >> 24;
            alphas &= u32(std::abs(int(is) - int(now))) * 14 <= high - low + 14;
            ends &= (is != low && is != high) || is == now;
// Four colours in even steps: three in even steps leave the middle one a sixth of the way off. What is not seen counts little.
            colours &= kind == 3 || is == 0 || off(t[k], back[k]) <= (kind == 0 ? 2 : 5 + off(one, two) / 6);
        }
        test(alphas, "an alpha is off by more than half a step", it), test(ends, "a block's least or most alpha is not exact", it), test(colours, "a colour", it);
    }
    // The levels: halved down to a short side of 8, and what a painter looks for.
    std::vector<u32> all(64 * 32, 0x80102030);
    std::fill_n(all.begin(), 64, 0x01000000);
    const auto made = gs::pack(all, 64, 32);
    test(made->levels == 3 && made->blocks.size() == (64 * 32 + 32 * 16 + 16 * 8) / 8, "levels", 0);
    test(made->low == 1 && made->high == 128, "the alphas", 0);
}

} // namespace t4r::diff
