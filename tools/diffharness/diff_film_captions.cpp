// Differential tests for the films' captions and the story's talks (docs/specs/text.md §9). Any capture with texts loaded
// for a film will do: story_battle, practice_mode.

#include <algorithm>

#include "state_run.h"

namespace t4r::diff {

namespace {

constexpr u32 kTables = 0x31D878, kNext = 0x1CCAF34, kFirstText = 0x1CCAF3C, kTextCount = 0x39B228;

// A film, one of its captions, and a file's worth of texts under its numbers.
u32 film(std::span<u8> ram, Rng& r) {
    const u32 table = rd32(ram, kTables + 8 * u32(r.range(0, 27)));
    u32 n = 0;
    while (s16(rd16(ram, table + 8 * n + 6)) >= 0)
        n++;
    const u32 at = table + 8 * u32(r.range(0, s64(n) - 1));
    const s32 texts = std::max(s32(rd32(ram, kTextCount)), 1);
    wr32(ram, kNext, r.chance(0.7) ? at : r.chance(0.8) ? table : 0);
    wr32(ram, kFirstText, u32(s16(rd16(ram, at + 6)) - s32(r.range(0, texts - 1))));
    wr32(ram, 0x1CCAF30, r.chance(0.8) ? 0 : 1);
    return at;
}

} // namespace

DIFF_TEST(film_captions, "0x229710, 0x2293B0, 0x2347A8, 0x22AAA8: the words over a film, at any of its pictures vs t4r::fight") {
    run_state(ctx, 0x229710, 400, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const u32 at = film(ram, r);
        const s32 from = s16(rd16(ram, at + 2)), to = s16(rd16(ram, at + 4));
        if (r.chance(0.3))
            wr16(ram, at, u16(r.range(0, 9) | (r.chance(0.3) ? 0x100 : r.chance(0.3) ? 0x200 : 0) | (r.chance(0.2) ? 0x400 : 0)));
        // Two or three lines have a height at some places only; at the others the original takes what the stack has. No such pair here.
        const s32 first = s32(rd32(ram, kFirstText)), texts = s32(rd32(ram, kTextCount));
        const auto lines = [&](s32 k) {
            int n = 1;
            for (u32 c = k >= 0 && k < texts ? rd32(ram, 0x39B128 + 4 * u32(k)) : 0; c != 0 && ram[c] != 0 && ram[c] != 5; c++)
                n += ram[c] == '\n';
            return n;
        };
        for (u32 e = rd32(ram, kNext); e != 0 && s16(rd16(ram, e + 6)) >= 0; e += 8) {
            const u32 kind = rd16(ram, e) & 0xF;
            const s32 n = s16(rd16(ram, e + 6)) - first;
            if (std::max(lines(n), lines(n - 1)) > 1 && kind != 0 && kind != 2 && kind != 3)
                wr16(ram, e, 0);
            if (lines(n) > 3)
                wr32(ram, kNext, 0);
        }
        return {u32(r.chance(0.8) ? r.range(from - 1, to + 1) : r.range(0, 5000))};
    });
}

DIFF_TEST(film_caption_light, "0x229330: how bright a caption is vs t4r::fight") {
    run_state(ctx, 0x229330, 400, [](std::span<u8>, Rng& r) -> std::vector<u32> {
        const s32 from = s32(r.range(0, 4000)), to = from + s32(r.range(1, 200));
        return {u32(from), u32(to), u32(r.range(0, 9) | r.range(0, 7) << 8), u32(r.range(from, to)), u32(r.range(0, 1))};
    });
}

DIFF_TEST(talk_lines, "0x1FEE60, 0x1FEED8: a line of the talks before a story's last fights vs t4r::fight") {
    run_state(ctx, 0x1FEE60, 40, [](std::span<u8>, Rng& r) -> std::vector<u32> { return {u32(r.range(6, 8)), u32(r.range(0, 7)), u32(r.range(0, 420))}; });
    run_state(ctx, 0x1FEED8, 200, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        u32 id = u32(r.chance(0.5) ? r.range(0xE6, 0xE8) : r.range(0, 0xF4));
        if (id < 0xF1 && rd32(ram, 0x1CE50E0 + 12 * id + 4) >= 0x100) // more than the original's room for it
            id = 0xE7;
        return {u32(r.range(6, 8)), u32(r.range(0, 7)), u32(r.range(0, 420)), id};
    });
}

} // namespace t4r::diff
