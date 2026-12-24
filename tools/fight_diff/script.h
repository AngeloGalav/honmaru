#pragma once

// A game without a window for the tools that play fights: its platform, buttons by a script, and a fight of one's choice.

#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "common/files.h"
#include "fight/dispatch.h"
#include "game/game.h"

namespace t4r {

class Head final : public Platform {
  public:
    explicit Head(const std::string& saves, gs::Painter* painter = nullptr) : saves_(saves), painter_(painter) {}
    gs::Painter* painter() override { return painter_; }
    Workers& workers() override { return alone_; }
    SaveStore& saves() override { return saves_; }
    std::unique_ptr<FilmDecoder> film() override { return nullptr; }
    void film_sound(const s16*, size_t, int) override {}
    void film_sound_stop() override {}
    float shape() const override { return 16.0f / 9; }

  private:
    FolderSaves saves_;
    gs::Painter* painter_;
    NoWorkers alone_;
};

inline u32 buttons(const std::string& script, int frame) { // "560:cross,700-720:down"
    static const char* const names[] = {"l1", "l2", "r1", "r2", "triangle", "circle", "cross", "square", "select", "l3", "r3", "start", "up", "right", "down", "left"};
    u32 bits = 0;
    for (size_t a = 0; a < script.size();) {
        const size_t end = std::min(script.find(',', a), script.size());
        const std::string item = script.substr(a, end - a), name = item.substr(item.find(':') + 1);
        a = end + 1;
        int from = 0, to = 0;
        if (std::sscanf(item.c_str(), "%d-%d", &from, &to) != 2)
            to = from;
        for (u32 k = 0; k < 16 && frame >= from && frame <= to; k++)
            if (name == names[k])
                bits |= 1u << k;
    }
    return bits;
}

// A fight on a stage of one's choice, the computer on both sides (docs/specs/modes.md), or one of Tekken Force's stages.
struct Setup {
    static constexpr int kForce = 9, kForceStage = 12;
    int stage = -1, kind = -1, files[2] = {-1, -1};
    bool bot = false, begun = false;
    bool settle() { // Tekken Force's stages are played as such; false: a stage and a kind of game that don't go together
        if (stage >= kForceStage && kind < 0)
            kind = kForce;
        if (stage <= 15 && (stage < 0 || (stage >= kForceStage) == (kind == kForce)))
            return true;
        std::fprintf(stderr, "stages 12 to 15 are Tekken Force's (--kind 9), and the others are not\n");
        return false;
    }
    void before(std::span<u8> ram, int frame) {
        constexpr int kAt = 230;
        begun |= rd32(ram, 0x357468) != 0;
        if (kind == kForce && stage >= 0 && !begun) // its place in the ladder, which has the stage and who waits at its end; the game goes on from there
            wr32(ram, 0x2A8C28, u32(stage - kForceStage));
        for (u32 k = 0; kind != kForce && stage >= 0 && k < 9; k++)
            wr32(ram, 0x36C578 + 4 * k, u32(stage));
        if (bot)
            walk(ram, frame);
        if (kind >= 0 && frame == kAt) {
            const u32 args[2] = {u32(kind), kind == 1 ? 0u : 1u};
            fight::dispatch_set_sp(0x01FFFF00);
            fight::dispatch(ram, 0x1DD7F8, args, 2);
        }
        if (kind != 1 || frame < kAt)
            return;
        for (u32 k = 0; files[0] >= 0 && k < 21; k++)
            wr32(ram, 0x36C520 + 4 * k, ~0u);
        for (const int file : files) {
            if (file < 0)
                continue;
            const u32 of = 0x30E100 + 0x1C * u32(file), slot = rd16(ram, of), costumes = 0x2BA620 + 12 * slot;
            wr32(ram, 0x36C520 + 4 * slot, slot);
            wr32(ram, 0x35789C, rd32(ram, 0x35789C) | 1u << slot);
            if (frame == kAt) {
                wr32(ram, costumes, rd32(ram, costumes) + 4 * rd16(ram, of + 2));
                wr16(ram, costumes + 6, 1);
                wr32(ram, of + 0x18, 0x1E2C88);
            }
        }
        for (u32 k = 0; stage >= 0 && k < 26; k++)
            wr32(ram, 0x36C4B8 + 4 * k, k == u32(stage) ? k : ~0u);
    }

  private:
    // A hit is enough for its enemies, which give up after two seconds anyway; with none of them out it slides towards the goal.
    static void walk(std::span<u8> ram, int frame) {
        if (rd32(ram, 0x2A8BF8) != u32(kForce) || rd32(ram, 0x357D44) != 13 || rd32(ram, 0x357468) == 0)
            return;
        const u32 block = rd32(ram, 0x357468), who = rd32(ram, block + 0x7A8);
        wr32(ram, who + 0x6BC, rd32(ram, who + 0x6C0));
        wr32(ram, 0x356064, std::max(rd32(ram, 0x356064), 1800u));
        bool out = false;
        for (u32 enemy = rd32(ram, block + 0x1B0); enemy != 0; enemy = rd32(ram, enemy + 12))
            if (const u32 it = rd32(ram, enemy + 4); s32(rd32(ram, it + 0x6BC)) > 0)
                wr32(ram, it + 0x6BC, frame % 120 == 0 ? 0 : 0x10000), out = true;
        const float dx = rdf(ram, block + 0x7B0) - rdf(ram, who + 0xE00), dz = rdf(ram, block + 0x7B8) - rdf(ram, who + 0xE08), far = std::hypot(dx, dz);
        if (out || !(far > 200))
            return;
        for (const u32 place : {who, who + 0xE00}) // where its root and its body are
            wr32(ram, place, std::bit_cast<u32>(rdf(ram, place) + dx / far * 160)), wr32(ram, place + 8, std::bit_cast<u32>(rdf(ram, place + 8) + dz / far * 160));
    }
};

} // namespace t4r
