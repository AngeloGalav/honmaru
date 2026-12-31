// A block's mesh is known by its headers too (core/gs/mesh.h, heads_sum): another stage's file may differ in nothing else.

#include "harness.h"

#include <bit>
#include <cstring>
#include <vector>

#include "gs/mesh.h"

namespace t4r::diff {

SELF_TEST(mesh_heads, "a block's mesh: every header is found, and one that is another shows") {
    constexpr u32 kStrips = 24, kCorners = 3, kRows = 6 + 4 * kCorners;
    std::vector<u32> words;
    std::vector<u32> heads; // where they are, in words
    for (u32 s = 0; s < kStrips; s++) {
        words.push_back(0x6C008000 | kRows << 16); // to the double buffer, four words a row
        const u32 at = u32(words.size());
        heads.push_back(at), words.resize(at + 4 * kRows);
        const auto row = [&](u32 k, u32 a, u32 b, u32 c, u32 d) { words[at + 4 * k] = a, words[at + 4 * k + 1] = b, words[at + 4 * k + 2] = c, words[at + 4 * k + 3] = d; };
        row(0, 1, 0x40000000, 0xE68E, 0), row(1, 0x44, 0, 0x42, 0), row(2, 0, 0, 0, 0), row(3, 0x1000 + s / 2, 0x20000406, 0, 0), row(4, 0x5180B, 0, 0x47, 0); // two and two alike
        row(5, 0x8000 | kCorners, 0x30000000 | 1 << 14 | 4 << 15, 0x412, 0);
        for (u32 c = 0; c < kCorners; c++) {
            const auto real = [&](float v) { return std::bit_cast<u32>(v); };
            row(6 + 4 * c, 128, 128, 128, 128), row(7 + 4 * c, real(float(c)), real(float(s)), real(1), 0), row(8 + 4 * c, 0, 0, 0, 0);
            row(9 + 4 * c, real(c == 1 ? 10.f : 0.f), real(c == 2 ? 10.f : 0.f), real(float(s)), real(1));
        }
        words.push_back(0x14000295); // the plain program
    }
    const auto block = [&] { return ByteSpan(reinterpret_cast<const u8*>(words.data()), 4 * words.size()); };
    const auto mesh = gs::bake(block(), 0x10, 0x1F8);
    if (!mesh || mesh->parts.empty())
        return ctx.check(false, "no mesh");
    if (mesh->heads.size() != kStrips)
        return ctx.check(false, "found " + std::to_string(mesh->heads.size()) + " headers of " + std::to_string(kStrips));
    const u32 all = gs::heads_sum(block(), *mesh, true), first = gs::heads_sum(block(), *mesh, false);
    for (u32 s = 0; s < kStrips; s++) {
        if (mesh->heads[s] != 4 * heads[s])
            return ctx.check(false, "a header is said to be elsewhere");
        for (const u32 k : {4u, 8u, 12u, 13u, 16u}) { // how it blends, its edges, its texture, its test
            words[heads[s] + k] ^= 0x40;
            if (gs::heads_sum(block(), *mesh, true) == all || (s == 0 && k / 4 == 3 && gs::heads_sum(block(), *mesh, false) == first))
                return ctx.check(false, "another header is not seen");
            words[heads[s] + k] ^= 0x40;
        }
        words[heads[s] + 4 * 9] ^= 0x40; // a corner: the headers alone are read
        if (gs::heads_sum(block(), *mesh, true) != all)
            return ctx.check(false, "more than the headers is read");
        words[heads[s] + 4 * 9] ^= 0x40;
    }
}

} // namespace t4r::diff
