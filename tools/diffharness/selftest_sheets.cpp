// What the preparation of a stage asks of its textures (core/gs/sheet.h, solid.h), the quick way against the plain one.

#include "harness.h"

#include <cstdlib>
#include <string>
#include <vector>

#include "gs/sheet.h"
#include "gs/solid.h"

namespace t4r::diff {

SELF_TEST(sheet_colours, "the nearest colour of a sheet, sixteen at a time against one by one") {
    u32 found = 0;
    for (int it = 0; it < 6000; it++) {
        const size_t n = ctx.rng.u32_() % 257;
        const int near = int(ctx.rng.u32_() % 4);
        const u32 spread = it % 3 ? 0x03070707 : 0xFFFFFFFF, base = it % 2 ? 0x80000000 : 0x7FFEFCF8;
        std::vector<u32> all;
        gs::SheetColours have;
        for (size_t k = 0; k < n; k++)
            all.push_back((ctx.rng.u32_() & spread) + (it % 3 ? base & 0xFCF8F8F8 : 0)), have.add(all.back());
        const u32 c = n && it % 5 == 0 ? all[ctx.rng.u32_() % n] : (ctx.rng.u32_() & spread) + (it % 3 ? base & 0xFCF8F8F8 : 0);
        size_t best = size_t(std::find(all.begin(), all.end(), c) - all.begin());
        if (best == n && near) {
            int least = 4 * near;
            for (size_t k = 0; k < n; k++) {
                const u32 d = all[k];
                const int a = std::abs(int(c & 255) - int(d & 255)), b = std::abs(int(c >> 8 & 255) - int(d >> 8 & 255)), e = std::abs(int(c >> 16 & 255) - int(d >> 16 & 255));
                if ((c ^ d) >> 24 == 0 && a <= near && b <= near && e <= near && a + b + e < least)
                    best = k, least = a + b + e;
            }
        }
        found += best != n;
        ctx.expect_eq(u32(best), u32(have.nearest(c, near)), [&] { return "of " + std::to_string(n) + " colours, near " + std::to_string(near); });
    }
    ctx.expect_eq(1, found > 1000 && found < 5000, [&] { return std::to_string(found) + " found"; });
}

SELF_TEST(cut_out, "whether a texture is a shape cut out: a disc, with and without a faint line round its square") {
    const auto disc = [](int r, bool line, u8 rim) { // 64 by 64
        std::vector<u8> k(64 * 64);
        for (int y = 0; y < 64; y++)
            for (int x = 0; x < 64; x++) {
                const int d = (2 * x - 63) * (2 * x - 63) + (2 * y - 63) * (2 * y - 63);
                k[size_t(y * 64 + x)] = d < 4 * (r - 1) * (r - 1) ? 2 : d < 4 * r * r ? rim : line && (x == 0 || y == 0 || x == 63 || y == 63) ? 1 : 0;
            }
        return k;
    };
    const auto is = [&](const std::vector<u8>& k, bool want, const char* what) { ctx.expect_eq(u32(want), u32(gs::Texture::cut_out(k, 64, 64)), [&] { return std::string(what); }); };
    is(disc(32, false, 1), true, "a disc with a soft edge");
    is(disc(32, false, 0), true, "a disc with a hard edge");
    is(disc(32, true, 1), false, "a disc in a faint line"); // the Mall's
    is(disc(24, true, 1), true, "a small disc in a faint line: a quarter is clear");
    is(std::vector<u8>(64 * 64, 2), false, "nothing clear");
    is(std::vector<u8>(64 * 64, 1), false, "all of it soft");
}

SELF_TEST(thin_edges, "whether a texture is soft only at its edges, thirty-two texels at a time against one by one") {
    u32 yes = 0, no = 0;
    std::array<u32, 256> colours;
    for (u32 i = 0; i < 256; i++)
        colours[i] = i % 3 == 0 ? 0 : i % 3 == 1 ? 0x80000000 : 0x40000000 + (i << 24 & 0x3F000000) + 1;
    for (int it = 0; it < 1500; it++) {
        gs::Texture t;
        t.w = 1 + int(ctx.rng.u32_() % 100), t.h = 1 + int(ctx.rng.u32_() % 40);
        if (it % 4 == 0)
            t.w = 32 << it / 4 % 3;
        const u32 soft = it % 7 * 12 + 8; // of 100
        for (int k = 0; k < t.w * t.h; k++)
            t.idx.push_back(u8(ctx.rng.u32_() % 100 < soft ? 2 + 3 * (ctx.rng.u32_() % 80) : ctx.rng.u32_() % 80 * 3 + ctx.rng.u32_() % 2));
        const auto alpha = [&](int x, int y) { return colours[t.idx[size_t(y) * size_t(t.w) + size_t(x)]] >> 24; };
        size_t inside = 0;
        for (int y = 0; y < t.h; y++)
            for (int x = 0; x < t.w; x++) {
                bool all = true;
                for (int v = std::max(0, y - 1); v <= std::min(int(t.h) - 1, y + 1); v++)
                    for (int u = std::max(0, x - 1); u <= std::min(int(t.w) - 1, x + 1); u++)
                        all = all && alpha(u, v) != 0 && alpha(u, v) != 0x80;
                inside += all;
            }
        const bool is = inside * 32 <= size_t(t.w) * size_t(t.h);
        (is ? yes : no)++;
        ctx.expect_eq(u32(is), u32(gs::thin_edges(t, colours)), [&] { return std::to_string(t.w) + " by " + std::to_string(t.h) + ", " + std::to_string(inside) + " inside"; });
    }
    ctx.expect_eq(1, yes > 200 && no > 100, [&] { return std::to_string(yes) + " and " + std::to_string(no); });
}

} // namespace t4r::diff
