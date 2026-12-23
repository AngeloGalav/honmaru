#include "game/outside.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "audio/spu2.h"
#include "fight/main_loop.h"
#include "fight/sound_frame.h"

namespace t4r {

Reach reach;

// Routines the ported select draw reaches without a port: none are expected; count them if any.
fight::Ret menu_outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32*, u32, u32) {
    // 0x22B6A0 ends every printer call: it draws and rewinds the text queue. Here the queue keeps
    // growing over the frame and is drawn once at its end (hud.md §5.3).
    if (addr == 0x22B6A0)
        return fight::Ret{};
    // The console's question at the start about progressive scan (triangle and cross held): there is no use for it here.
    if (addr == 0x1EDB78) {
        ram[0x36EFA0] = 0;
        return fight::Ret{};
    }
    // The console's card library: the port's store (saves.md §7.3).
    u32 args[6] = {};
    std::copy_n(a, std::min(n, 6u), args);
    if (reach.card)
        if (const auto r = reach.card->call(ram, addr, args))
            return fight::Ret{*r};
    static std::vector<u32> seen;
    if (std::find(seen.begin(), seen.end(), addr) == seen.end()) {
        seen.push_back(addr);
        std::fprintf(stderr, "front: no port for 0x%06X (returns 0)\n", addr);
    }
    return fight::Ret{};
}

// What the ported loader leaves outside (loader.md §4.4): the IOP's sector read, answered at once from the
// user's disc, its done poll, and calls with nothing to do here.

// The game's calls to the I/O processor's sound driver (sound.md §6.1). True when it was one.
static bool sound_outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, fight::Ret& ret) {
    ret = fight::Ret{};
    const auto call = [&](u32 function, u32 in, u32 bytes, u32 out, u32 room) {
        if (reach.sound && u64(in) + bytes <= ram.size() && u64(out) + room <= ram.size())
            reach.sound->call(function, ByteSpan(ram).subspan(in, bytes), ram.subspan(out, room));
    };
    switch (addr) {
    case fight::kRpcCall:
        if (n >= 7)
            call(a[1], a[3], a[4], a[5], a[6]);
        return true;
    case 0x2227F8: { // where a music file starts
        u8 in[8];
        wr32(in, 0, a[0]), wr32(in, 4, a[1]);
        if (reach.sound)
            reach.sound->call(0x2100, in, {});
        return true;
    }
    case 0x222788: // the link is up
        wr32(ram, 0x356EF0, 1);
        return true;
    case 0x228D90: // the driver's reads from the game's RAM
        if (reach.sound)
            reach.sound->serve_memory(ram);
        return true;
    case fight::kRpcBusy:
    case 0x223400: // a read taken back: they are over at once here
        return true;
    default: return false;
    }
}

static bool loader_outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, fight::Ret& ret) {
    ret = fight::Ret{};
    switch (addr) {
    case 0x223360: { // (sector in DATA.BIN, destination, bytes, mode); mode 0 reads to EE RAM
        if (n < 4 || !reach.disc)
            return true;
        if (a[3] == 6 && reach.sound && a[1] < audio::Spu2::kRamSize && a[2] <= audio::Spu2::kRamSize - a[1]) { // a sound bank
            Bytes bank(a[2]);
            reach.disc->iso().read_at((u64(reach.disc->data_bin().lba) + a[0]) * Disc::kSector, bank.data(), bank.size());
            reach.sound->load_bank(a[1], bank);
        }
        if (a[3] != 0)
            return true;
        if (a[1] >= ram.size() || a[2] > ram.size() - a[1]) {
            std::fprintf(stderr, "front: read of %u bytes to 0x%X is out of RAM\n", a[2], a[1]);
            return true;
        }
        reach.disc->iso().read_at((u64(reach.disc->data_bin().lba) + a[0]) * Disc::kSector, ram.data() + a[1], a[2]);
        return true;
    }
    case 0x228E50: // the IOP has finished
        ret.v0 = 1;
        return true;
    case 0x228E60:
        return true;
    default:
        return sound_outside(ram, addr, a, n, ret);
    }
}

// The live menus' outside: the loader's disc side, then the common part.
fight::Ret main_menu_outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp) {
    if (fight::Ret r; loader_outside(ram, addr, a, n, r))
        return r;
    if (addr == 0x250AC0) // the fade: draw() puts it over the picture
        return fight::Ret{};
    return menu_outside(ram, addr, a, n, f, nf, sp);
}

// The live select's outside: the menus', plus the backdrop video's player.
fight::Ret select_outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp) {
    switch (addr) {
    case 0x226E88: // the player starts on the loaded stream
        if (std::string err; reach.backdrop && !reach.backdrop->load(ram, rd32(ram, 0x357D38), err))
            std::fprintf(stderr, "front: no backdrop video (%s)\n", err.c_str());
        return fight::Ret{};
    case 0x1FE668: // 0x2272A0(0x80): the backdrop video's frame
        if (reach.backdrop)
            reach.backdrop->tick();
        if (rd32(ram, 0x35697C) >= 3)
            wr32(ram, 0x35697C, 4); // there is a picture: 0x1FEA70 may draw
        return fight::Ret{};
    default:
        return main_menu_outside(ram, addr, a, n, f, nf, sp);
    }
}

// The loop tail (main_loop.md step 11) as far as the front end needs it: the mode and sub-state switch, then
// the read queue's pump.
void loop_tail(std::span<u8> ram) {
    fight::main_loop_tail(ram, fight::hook_call_f);
}

} // namespace t4r
