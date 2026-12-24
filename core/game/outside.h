#pragma once

// What the ported code calls that isn't ported because the machine did it: the disc's reads, the sound processor, the memory
// card, the backdrop video's player. The dispatcher (fight/dispatch.h) hands those calls to one of these.

#include "disc/disc.h"
#include "fight/dispatch.h"
#include "game/disc_loads.h"
#include "game/sound.h"
#include "save/memory_card.h"
#include "scene/backdrop.h"

namespace t4r {

struct Reach { // what the calls work on
    const Disc* disc = nullptr;
    GameSound* sound = nullptr;
    MemoryCard* card = nullptr;
    BackdropVideo* backdrop = nullptr;
    DiscLoads* loads = nullptr;
};
extern Reach reach;

fight::Ret menu_outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp);      // no disc
fight::Ret main_menu_outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp); // the usual one
fight::Ret select_outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp);    // with the backdrop video
void loop_tail(std::span<u8> ram);

} // namespace t4r
