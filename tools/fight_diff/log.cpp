// What a fight does, a line a frame, to lay the game's floats beside the console's (docs/dev/GAME_FLOATS.md): t4r_fight_log has the first,
// t4r_fight_log_exact the second. tools/fight_diff/compare.py plays the same fights with both.
//   t4r_fight_log <disc image> --frames N [--pad ...] [--mode 2] [--stage 0] [--kind 1] [--files 9,65] [--bot]
// A line: the frame, the kind of game, the stage, the fight's state, the round's, the time left, both healths, both moves, both places (x, z). At the end, on the PC,
// whether any sum had no answer (a number that is none), which the console's floats don't know.

#include <xmmintrin.h>
#include <unistd.h>

#include <filesystem>
#include <vector>

#include "base/rounding.h"
#include "script.h"

using namespace t4r;

namespace {
class Nothing final : public gs::Painter { // the picture doesn't matter
    void paint(const gs::DrawState&, std::span<const gs::Prim>) override {}
};
} // namespace

int main(int argc, char** argv) {
    std::string from, pad;
    int frames = 1500, mode = 2;
    Setup setup;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        const auto next = [&] { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--frames") frames = std::atoi(next());
        else if (a == "--pad") pad = next();
        else if (a == "--mode") mode = std::atoi(next());
        else if (a == "--stage") setup.stage = std::atoi(next());
        else if (a == "--kind") setup.kind = std::atoi(next());
        else if (a == "--files") std::sscanf(next(), "%d,%d", &setup.files[0], &setup.files[1]);
        else if (a == "--bot") setup.bot = true;
        else from = a;
    }
    if (!setup.settle())
        return 2;
    char saves[] = "/tmp/fight-log-XXXXXX";
    if (!mkdtemp(saves))
        return std::perror("mkdtemp"), 1;
    std::string err;
    Disc disc;
    Nothing nothing;
    Head head(saves, &nothing);
    Game game(head, disc);
    if (!open_disc(disc, from, err) || !game.start(err, u32(mode)))
        return std::fprintf(stderr, "%s\n", err.c_str()), 1;
    std::vector<s16> pcm(2 * 801);
    int none = 0, first = -1;
    for (int f = 0; f < frames; f++) {
        setup.before(game.ram(), f);
        {
            const ee::Chopping chopping; // here already, so that what the processor notes in there is kept
            _mm_setcsr(_mm_getcsr() & ~0x3Fu);
            game.frame(buttons(pad, f));
            if (_mm_getcsr() & 1 && none++ == 0)
                first = f;
        }
        game.sound().end_field();
        while (game.sound().serve_disc()) {
        }
        game.sound().render(pcm.data(), f % 5 < 4 ? 801 : 800);
        const auto ram = game.ram();
        const u32 a = rd32(ram, 0x2A9420), b = rd32(ram, 0x2A9424);
        if (rd32(ram, 0x357D38) != 4 || !a || !b) {
            std::printf("%d mode %u\n", f, rd32(ram, 0x357D38));
            continue;
        }
        std::printf("%d kind %u stage %u st%u r%u t%d hp %d %d mv %x %x at %.3f %.3f %.3f %.3f\n", f, rd32(ram, 0x2A8BF8), rd32(ram, 0x357D5C), rd32(ram, 0x357D44), rd32(ram, 0x357830), s32(rd32(ram, 0x356064)), s32(rd32(ram, a + 0x6BC)) >> 16,
                    s32(rd32(ram, b + 0x6BC)) >> 16, rd32(ram, a + 0x15C), rd32(ram, b + 0x15C), rdf(ram, a + 0xE00), rdf(ram, a + 0xE08), rdf(ram, b + 0xE00), rdf(ram, b + 0xE08));
    }
    std::filesystem::remove_all(saves);
    std::fprintf(stderr, "frames with a sum that has no answer: %d, the first %d\n", none, first);
    return 0;
}
