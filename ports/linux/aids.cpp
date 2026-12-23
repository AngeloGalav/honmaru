#include "linux/aids.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

#include "common/png.h"
#include "linux/app.h"

namespace t4r {

namespace {

uint32_t pad_bit(const std::string& s) {
    static const struct {
        const char* name;
        uint32_t bit;
    } kBits[] = {
        {"up", kPadUp},     {"down", kPadDown},   {"left", kPadLeft},   {"right", kPadRight},
        {"select", kPadSelect}, {"start", kPadStart}, {"l3", kPadL3},   {"r3", kPadR3},
        {"l1", kPadL1},     {"r1", kPadR1},       {"l2", kPadL2},       {"r2", kPadR2},
        {"triangle", kPadTriangle}, {"circle", kPadCircle}, {"cross", kPadCross},
        {"square", kPadSquare},
    };
    for (const auto& b : kBits)
        if (s == b.name)
            return b.bit;
    return 0;
}

Bytes file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

void keep(const std::string& path, std::span<const u8> bytes) {
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
}

bool on(const char* name) { return std::getenv(name) != nullptr; }

void before_handler(Game& game) {
    const std::span<u8> ram = game.ram();
    const int frame = game.number();
    static u32 last = ~0u;
    if (const u32 mode = game.mode(); mode != last && on("T4R_FIGHT_DEBUG"))
        std::fprintf(stderr, "f%d mode %u kind %u\n", frame, last = mode, rd32(ram, 0x2A8BF8));
    // T4R_FRONT_DUMP_AT=<frame>:<file>: the RAM as the mode's handler is about to get it.
    if (const char* at = std::getenv("T4R_FRONT_DUMP_AT"))
        if (const char* to = std::strchr(at, ':'); to && std::atoi(at) == frame)
            keep(to + 1, ram);
    // T4R_FRONT_POKE=<from>-<to>:<address>=<word>[,...], in hex but for the frames: to reach what takes long.
    if (const char* p = std::getenv("T4R_FRONT_POKE"))
        for (int from, to; *p;) {
            unsigned at, value;
            int used = 0;
            if (std::sscanf(p, "%d-%d:%x=%x%n", &from, &to, &at, &value, &used) != 4 || at >= ram.size() - 4)
                break;
            if (frame >= from && frame <= to)
                wr32(ram, at, value);
            p += used + (p[used] == ',');
        }
}

void after_fight(Game& game, u32 st) {
    const std::span<u8> ram = game.ram();
    const int frame = game.number();
    if (on("T4R_FIGHT_DEBUG") && st >= 9) {
        const u32 p1 = rd32(ram, 0x2A9420), p2 = rd32(ram, 0x2A9424);
        std::fprintf(stderr, "f%d state %u -> %u round %u timer %d health %d %d moves %X %X\n", frame, st, rd32(ram, 0x357D44), rd32(ram, 0x357830),
                     s32(rd32(ram, 0x356064)), s32(rd32(ram, p1 + 0x6BC)), s32(rd32(ram, p2 + 0x6BC)), rd32(ram, p1 + 0x15C), rd32(ram, p2 + 0x15C));
    }
    // T4R_FORCE_BOT (developer aid): Tekken Force's player is never short of life or time, a hit is enough for its enemies,
    // which give up after two seconds anyway, and with none of them out it slides towards the goal.
    if (st == 13 && rd32(ram, 0x2A8BF8) == 9 && rd32(ram, 0x357468) != 0 && std::getenv("T4R_FORCE_BOT")) {
        const u32 blk = rd32(ram, 0x357468), who = rd32(ram, blk + 0x7A8);
        wr32(ram, who + 0x6BC, rd32(ram, who + 0x6C0));
        wr32(ram, 0x356064, std::max(rd32(ram, 0x356064), 1800u));
        bool out = false;
        for (u32 enemy = rd32(ram, blk + 0x1B0); enemy != 0; enemy = rd32(ram, enemy + 12))
            if (const u32 it = rd32(ram, enemy + 4); s32(rd32(ram, it + 0x6BC)) > 0)
                wr32(ram, it + 0x6BC, frame % 120 == 0 ? 0 : 0x10000), out = true;
        const auto real = [&](u32 at) { return std::bit_cast<float>(rd32(ram, at)); };
        const float dx = real(blk + 0x7B0) - real(who + 0xE00), dz = real(blk + 0x7B8) - real(who + 0xE08), far = std::hypot(dx, dz);
        if (!out && far > 200) {
            wr32(ram, who + 0xE00, std::bit_cast<u32>(real(who + 0xE00) + dx / far * 160));
            wr32(ram, who + 0xE08, std::bit_cast<u32>(real(who + 0xE08) + dz / far * 160));
        }
        if (frame % 60 == 0)
            std::fprintf(stderr, "f%d force: at %.0f %.0f goal %.0f %.0f %s score %u\n", frame, real(who + 0xE00), real(who + 0xE08), real(blk + 0x7B0),
                         real(blk + 0x7B8), out ? "enemies" : "clear", rd32(ram, blk + 0x1780));
    }
    // T4R_QUICK_WINS (developer aid): player 1 wins each round on time after a few seconds.
    if (const s32 left = s32(rd32(ram, 0x356064)); st == 13 && left > 40 && left < 3500 && std::getenv("T4R_QUICK_WINS")) {
        wr32(ram, 0x356064, 30);
        wr32(ram, rd32(ram, 0x2A9424) + 0x6BC, 0x10000);
    }
}

} // namespace

bool start_game(Game& game, std::string& err) {
    game.before_handler = before_handler;
    game.after_fight = after_fight;
    game.time_picture = on("T4R_PICTURE_TIME");
    if (const char* seed = std::getenv("T4R_MENU_SEED")) { // a capture's RAM, with its GS state beside it
        const std::string at = seed;
        return game.start_from(file(at), file(at.substr(0, at.rfind('/') + 1) + "GS.bin"), err);
    }
    const char* mode = std::getenv("T4R_BOOT_MODE");
    return game.start(err, mode ? u32(std::atoi(mode)) : Game::kStart);
}

// "N:button" presses on frame N; "A-B:button" holds from frame A through frame B.
u32 scripted_buttons(const std::string& script, int frame) {
    u32 bits = 0;
    for (size_t a = 0; a < script.size();) {
        const size_t end = std::min(script.find(',', a), script.size());
        const std::string item = script.substr(a, end - a);
        a = end + 1;
        const size_t colon = item.find(':');
        if (colon == std::string::npos)
            continue;
        const std::string when = item.substr(0, colon);
        const size_t dash = when.find('-');
        const int from = std::atoi(when.c_str()), to = dash == std::string::npos ? from : std::atoi(when.c_str() + dash + 1);
        if (frame >= from && frame <= to)
            bits |= pad_bit(item.substr(colon + 1));
    }
    return bits;
}

void after_frame(App& app, Game& game) {
    static const char* const dir = std::getenv("T4R_FRAME_DIR");
    static const char* const dump = std::getenv("T4R_FRONT_DUMP");
    static const int step = std::max(1, std::atoi(on("T4R_FRAME_STEP") ? std::getenv("T4R_FRAME_STEP") : "1"));
    const bool film = game.film() != nullptr;
    const int n = film ? game.film()->fields() - 1 : game.number() - 1;
    if (n % step != 0)
        return;
    if (std::vector<u32> px; dir) {
        char name[32];
        std::snprintf(name, sizeof name, film ? "/film%05d.png" : "/f%04d.png", n);
        if (int w = 0, h = 0; app.shown_picture(px, w, h))
            write_png(std::string(dir) + name, w, h, px.data());
    }
    if (dump && !film) // the RAM, for comparisons
        keep(dump, game.ram());
}

} // namespace t4r
