// The game twice, side by side: once with the picture's numbers bit for bit as the console has them, once in ordinary floats. After every
// frame all of the game's memory, its sound and its picture are compared (docs/dev/PICTURE_FLOATS.md).
//   t4r_picture_diff <disc image> --frames N [--pad "560:cross,700-720:down"] [--mode 2] [--stage 0] [--kind 1] [--files 9,65]
//                    [--bot] [--out DIR] [--same] [--areas]
// Stages 12 to 15 are Tekken Force's and are played as such: their crowd's moves have no room in another kind of fight's memory. --bot: its
// player walks through the stage by itself, and is never short of life or time.
// --same: both exact, to see that two runs are the same at all. --areas: where the memory differs, with what is known to be the picture's.
// Exit: 0 when nothing but the picture's own places differs.

#include <semaphore.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

#include "../fight_diff/script.h"
#include "common/png.h"
#include "fight/draw_list.h"
#include "fight/real.h"

using namespace t4r;

namespace {

constexpr size_t kRam = 32u << 20, kPixels = 640 * 448;

struct Shared { // one side's frame, for the other to see
    sem_t ready, seen;
    u8 ram[kRam];
    u32 px[kPixels];
    s16 pcm[2 * 801];
    bool failed;
};

// The places that only the drawing uses, as words of the memory with the name of each.
class Places {
  public:
    // The nodes stand in lists that each frame's drawing walks: the stage's three parts, the loose pieces, what is seen through, and the
    // drifting things, which are on theirs only while they are seen.
    void look(ByteSpan ram) {
        if (rd32(ram, 0x357D38) != 4)
            return;
        for (u32 k = 0; k < 3; k++)
            if (const u32 part = rd32(ram, 0x1B348D0 + 4 * k); part && part < kRam - 0x1000)
                for (u32 pass = 0; pass < 2; pass++)
                    list(ram, part + 0xD0 * pass + 0x90);
        list(ram, 0x1CDF5B0), list(ram, 0x1B34900);
        // The loose pieces' whole stock too: their list may be empty again by the end of the frame.
        if (const u32 stock = rd32(ram, 0x357330), n = rd32(ram, 0x357334); stock && stock < kRam - 0xC0 * 4096 && n < 4096)
            for (u32 k = 0; k < n; k++)
                node(stock + 0xC0 * k);
        for (u32 k = 0; k < 2; k++) // the fighters' rigs
            if (const u32 fighter = rd32(ram, 0x2A9420 + 4 * k); fighter && fighter < kRam - 0x1000)
                if (const u32 rig = rd32(ram, fighter + 0xF08); rig && rig < kRam - 0x1000)
                    if (const u32 at = rd32(ram, rig + 0x190), n = rd32(ram, rig + 0x178); n < 256 && at && at < kRam - 0x4000 && !name(at))
                        add(at, 16 * n, "the bones from their rest to the camera, for the skin (rig +0x190)");
        for (u32 k = 0, f = rd32(ram, 0x2A9428); k < rd32(ram, 0x3560E0) && k < 256 && f && f < kRam - 0x1000; k++, f += 0xF20) // everyone who is not one of the two
            if (const u32 pose = rd32(ram, f + 0xF0C); pose && pose < kRam - 0x1000)
                if (const u32 at = rd32(ram, pose + 0x28), n = rd16(ram, pose + 0x18); n <= 32 && at && at < kRam - 0x4000 && !name(at)) {
                    add(at, 28 * n, "the crowd's bones on the screen (pose +0x28)");
                    const u32 local = rd32(ram, pose + 0x20), parents = rd32(ram, pose + 0x1C);
                    if (n < 18 || !local || local > kRam - 0x4000 || !parents || parents > kRam - 0x100)
                        continue;
                    u32 exact = 1;
                    for (u32 b = 11, steps = 0; b && b < n && steps < n; b = rd16(ram, parents + 2 * b), steps++)
                        exact |= 1u << b;
                    for (u32 b = 0; b < 18; b++)
                        if ((exact >> b & 1) == 0)
                            for (u32 row = 0; row < 3; row++)
                                add(local + 0x40 * b + 0x10 * row, 3, "the crowd's bones: how those are turned that bone 11 does not hang on (pose +0x20)");
                    add(pose + 0x40, 2, "the crowd's heads: where they look (pose +0x40, +0x44)");
                }
        const u32 flocks = rd32(ram, 0x357990), n = rd32(ram, 0x357994);
        for (u32 k = 0; k < n && n < 64 && flocks && flocks < kRam - 0x10000; k++)
            if (const u32 at = flocks + 0x140 * k, first = rd32(ram, at + 0x10), count = rd32(ram, at + 0x130); s32(rd32(ram, at + 0x134)) > 9999 && count < 4096 && first < kRam - 0xC0 * 4096)
                for (u32 j = 0; j < count; j++)
                    node(first + 0xC0 * j);
    }
    const char* name(u32 at) const {
        if (at >= fight::kDrawList && at < fight::kDrawListEnd)
            return "the display list";
        if (at >= 0x1CE15B0 && at < 0x1CE15B0 + 75 * 0x60)
            return "the sword's trail on the screen (0x1CE15B0)";
        if (at >= 0x1FFF800 && at < 0x2000000)
            return "the stack: what the last routines left there";
        if (at >= 0x2D96A0 && at < 0x2DA2A0)
            return "the motions' decoder: the rows it worked on last (0x2D96A0)";
        if (at >= 0x1D436C0 && at < 0x1D436D0)
            return "the highest bone that casts the shadow (0x1D436C0)";
        if (at >= kSorted && at < kSorted + 0x180 * 0xC0 && (at - kSorted) % 0xC0 == 0x88)
            return "what is seen through, from far to near: the next one (0x1B21930, +0x88)";
        const auto it = known_.find(at);
        return it == known_.end() ? nullptr : it->second;
    }
    void add(u32 at, u32 words, const char* name) {
        for (u32 k = 0; k < words; k++)
            known_[at + 4 * k] = name;
    }

  private:
    void list(ByteSpan ram, u32 root) {
        u32 left = 4096;
        for (u32 node = rd32(ram, root + 0x8C); node && node < kRam - 0x100 && left; node = rd32(ram, node + 0x8C), left--) {
            this->node(node);
        }
    }
    void node(u32 at) {
        if (name(at + 0x40))
            return;
        add(at + 0x40, 4, "stage node: its places before the camera (+0x40, +0x60)"), add(at + 0x60, 4, "stage node: its places before the camera (+0x40, +0x60)");
        add(at + 0x88, 1, "stage node: the next one drawn (+0x88)"), add(at + 0xA4, 1, kSeen);
        add(at + 0x74, 1, "stage node: how much of it shows (+0x74)"), add(at + 0x78, 2, "stage node: its texture's shift (+0x78)");
    }
    std::map<u32, const char*> known_;

  public:
    static constexpr u32 kSorted = 0x1B21930; // 0x180 entries, made and used up by each frame's drawing
    static constexpr const char* kSeen = "stage node: whether it is seen (the byte +0xA4)";
};

// A bystander's pose that one of the two games has sampled and the other has not needed yet (docs/specs/round_start.md): the first word tells.
bool pose_waits(ByteSpan a, ByteSpan b, u32 at) {
    const u32 table = rd32(a, 0x357BF8), n = rd32(a, 0x357464);
    if (table == 0 || table > kRam - 0x200 || at < table || n > 0x40)
        return false;
    for (u32 k = 0; k < n; k++) {
        const u32 first = rd32(a, table + 8 * k + 4) + 4;
        if (first < 4 || first > kRam - 0x100000 || at < first || at >= first + 0x170 * rd32(a, first - 4))
            continue;
        const u32 pose = first + (at - first) / 0x170 * 0x170;
        const auto waits = [&](ByteSpan ram) { return (rd32(ram, pose) & ~1u) == 0x7FC0DEA0; };
        return waits(a) != waits(b);
    }
    return false;
}

} // namespace

int main(int argc, char** argv) {
    std::string from, pad, out;
    int frames = 1500, mode = 2;
    bool same = false, areas = false;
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
        else if (a == "--out") out = next();
        else if (a == "--same") same = true;
        else if (a == "--areas") areas = true;
        else from = a;
    }
    if (!setup.settle())
        return 2;
    auto* other = static_cast<Shared*>(mmap(nullptr, sizeof(Shared), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0));
    if (other == MAP_FAILED)
        return std::perror("mmap"), 1;
    sem_init(&other->ready, 1, 0), sem_init(&other->seen, 1, 0);
    const pid_t child = fork();
    fight::exact_picture = child == 0 || same;

    char saves[] = "/tmp/picture-diff-XXXXXX";
    if (!mkdtemp(saves))
        return std::perror("mkdtemp"), 1;
    const auto stop = [&](const std::string& why) {
        std::fprintf(stderr, "%s\n", why.c_str());
        if (child == 0)
            other->failed = true, sem_post(&other->ready);
        std::filesystem::remove_all(saves);
        _exit(1);
    };
    std::string err;
    Disc disc;
    if (!open_disc(disc, from, err))
        stop(err);
    Head head(saves);
    Game game(head, disc);
    if (!game.start(err, u32(mode)))
        stop(err);
    std::vector<s16> pcm(2 * 801);
    static u32 px[kPixels];
    Places places;
    struct Differs {
        int first = 0, frames = 0;
    };
    std::map<u32, Differs> memory;
    long different = 0, worst_count = 0, sound = 0, pictures = 0, large = 0, worst_large = 0;
    int worst = 0, worst_frame = -1;
    size_t game_bytes = 0;
    for (int f = 0; f < frames; f++) {
        setup.before(game.ram(), f);
        const Game::Shown shown = game.frame(buttons(pad, f));
        if (shown.pixels && !shown.again)
            std::memcpy(px, shown.pixels, sizeof px);
        game.sound().end_field();
        while (game.sound().serve_disc()) {
        }
        std::fill(pcm.begin(), pcm.end(), s16(0));
        game.sound().render(pcm.data(), f % 5 < 4 ? 801 : 800);
        if (child == 0) {
            std::memcpy(other->ram, game.ram().data(), kRam), std::memcpy(other->px, px, sizeof px), std::memcpy(other->pcm, pcm.data(), sizeof other->pcm);
            sem_post(&other->ready), sem_wait(&other->seen);
            continue;
        }
        sem_wait(&other->ready);
        if (other->failed)
            stop("the exact side stopped");
        const u8* ram = game.ram().data();
        places.look(game.ram());
        for (u32 page = 0; page < kRam; page += 4096)
            if (std::memcmp(ram + page, other->ram + page, 4096) != 0)
                for (u32 at = page; at < page + 4096; at += 4)
                    if (std::memcmp(ram + at, other->ram + at, 4) != 0 && !pose_waits(game.ram(), {other->ram, kRam}, at)) {
                        // The word of whether a node is seen has other bytes, which are the game's.
                        if (places.name(at) == Places::kSeen && std::memcmp(ram + at + 1, other->ram + at + 1, 3) != 0)
                            game_bytes++;
                        Differs& d = memory[at];
                        if (d.frames++ == 0)
                            d.first = f;
                    }
        sound += std::memcmp(pcm.data(), other->pcm, sizeof other->pcm) != 0;
        long here = 0, far = 0;
        int most = 0;
        for (size_t k = 0; k < kPixels; k++)
            if (px[k] != other->px[k]) {
                int by = 0;
                for (int c = 0; c < 24; c += 8)
                    by = std::max(by, std::abs(int(px[k] >> c & 255) - int(other->px[k] >> c & 255)));
                here += by > 0, far += by > 16, most = std::max(most, by);
            }
        different += here, pictures += here > 0, large += far, worst = std::max(worst, most), worst_count = std::max(worst_count, here);
        if (far > worst_large) {
            worst_large = far, worst_frame = f;
            if (!out.empty()) {
                std::filesystem::create_directories(out);
                write_png(out + "/floats.png", 640, 448, px), write_png(out + "/exact.png", 640, 448, other->px);
            }
        }
        sem_post(&other->seen);
    }
    std::filesystem::remove_all(saves);
    if (child == 0)
        _exit(0);
    waitpid(child, nullptr, 0);

    std::map<std::string, std::pair<size_t, int>> named;
    size_t strange = game_bytes;
    for (const auto& [at, d] : memory) {
        const char* name = places.name(at);
        if (name) {
            auto& n = named.try_emplace(name, 0, d.first).first->second;
            n.first++, n.second = std::min(n.second, d.first);
            continue;
        }
        if (strange++ < 40 || areas)
            std::printf("  OTHER %07X: from frame %d, %d frames\n", at, d.first, d.frames);
    }
    for (const auto& [name, n] : named)
        std::printf("  the picture's: %zu words of %s, from frame %d\n", n.first, name.c_str(), n.second);
    std::printf("%d frames, mode %u, stage %u: %zu other words of memory differ; sound differs in %ld frames\n", frames, game.mode(), rd32(game.ram(), 0x357D5C), strange, sound);
    std::printf("  picture: %ld of %d frames differ, %.1f pixels a frame, at most %ld in one; by at most %d of 255; %.2f pixels a frame by more than 16, at most %ld (frame %d)\n", pictures, frames,
                double(different) / frames, worst_count, worst, double(large) / frames, worst_large, worst_frame);
    return strange || sound ? 3 : 0;
}
