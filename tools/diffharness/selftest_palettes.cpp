// The simulated GS's palettes (core/gs/gs.cpp): read out of transfers that are still to be done, against all of them done at once.
#include "harness.h"

#include <cstring>
#include <string>
#include <vector>

#include "gs/gs.h"

namespace t4r::diff {

SELF_TEST(noted_palettes, "a palette taken from a transfer not yet done, against the memory's") {
    constexpr u32 kPicture = 0x2000, kPalettes = 0x3000; // blocks
    gs::Gs late, done;
    const auto both = [&](auto f) { f(late), f(done); };
    const auto image = [&](u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h, const std::vector<u8>& px) {
        std::vector<u8> packet(16 + (px.size() + 15) / 16 * 16);
        const u64 tag = (packet.size() / 16 - 1) | 1u << 15 | u64(2) << 58;
        std::memcpy(packet.data(), &tag, 8), std::memcpy(packet.data() + 16, px.data(), px.size());
        both([&](gs::Gs& g) {
            g.write(0x50, u64(bp) << 32 | u64(bw) << 48 | u64(psm) << 56), g.write(0x51, u64(x) << 32 | u64(y) << 48), g.write(0x52, w | u64(h) << 32), g.write(0x53, 0);
            g.gif(packet.data(), packet.size() / 16);
        });
        done.vram(); // it is in the memory
    };
    const auto noise = [&](size_t n) {
        std::vector<u8> px(n);
        for (u8& b : px)
            b = u8(ctx.rng.u32_());
        return px;
    };
    both([](gs::Gs& g) {
        g.write(0x4C, u64(1) << 16), g.write(0x40, u64(15) << 16 | u64(15) << 48), g.write(0x18, 0), g.write(0x47, 0x30000), g.write(0x4E, u64(1) << 32 | 0x100);
        g.write(0x1A, 1), g.write(0x3B, 0x80), g.write(0x08, 0), g.write(0x14, 0), g.write(0x42, 0);
    });
    u32 other = 0;
    std::vector<u32> last(256);
    for (int it = 0; it < 3000; it++) {
        const bool wide = ctx.rng.u32_() % 3 == 0;
        std::vector<u8> index(wide ? 256 : 128); // every number once, four rows of a T4
        for (size_t k = 0; k < index.size(); k++)
            index[k] = wide ? u8(k) : u8(k % 8 * 2 | (k % 8 * 2 + 1) << 4);
        image(wide ? 0x13 : 0x14, kPicture, 1, 0, 0, 16, 16, index);
        for (u32 n = 1 + ctx.rng.u32_() % 5; n > 0; n--) { // over each other, some half
            const u32 at = kPalettes + ctx.rng.u32_() % 6;
            switch (ctx.rng.u32_() % 5) {
            case 0: image(0, at, 1, 0, 0, 16, 16, noise(1024)); break;
            case 1: image(0, at, 1, 0, 0, 8, 2, noise(64)); break;
            case 2: image(0, at, 1, 0, 0, 8, 2, noise(64)); break;
            case 3: image(0, at, 1, 0, 2 * (ctx.rng.u32_() % 4), 8, 2, noise(64)); break;
            default: image(0x14, at, 1, 0, 0, 32, 16, noise(256)); break;
            }
        }
        const u64 tex0 = kPicture | u64(1) << 14 | u64(wide ? 0x13 : 0x14) << 20 | u64(4) << 26 | u64(4) << 30 | u64(1) << 34 | u64(1) << 35 | u64(kPalettes + ctx.rng.u32_() % 6) << 37 | u64(1) << 61;
        both([&](gs::Gs& g) {
            g.write(0x06, tex0), g.write(0x00, 6 | 1 << 4 | 1 << 8), g.write(0x01, 0x80808080);
            g.write(0x03, 0), g.write(0x05, 0), g.write(0x03, 16 << 4 | 16 << 20), g.write(0x05, 16 << 4 | 16 << 20);
        });
        std::vector<u32> a(256), b(256);
        late.read_frame(0, 1, 0, 16, 16, a.data()), done.read_frame(0, 1, 0, 16, 16, b.data());
        for (u32 k = 0; k < 256; k++)
            ctx.expect_eq(b[k], a[k], [&] { return "turn " + std::to_string(it) + ", pixel " + std::to_string(k) + (wide ? ", 256" : ", 16"); });
        other += a != last, last = a;
    }
    ctx.expect_eq(1, other > 2500, [&] { return "only " + std::to_string(other) + " different pictures"; });
}

} // namespace t4r::diff
