#include "app/text_screen.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

#include "app/engine.h"
#include "app/mode_screen.h"
#include "app/movie_screen.h"
#include "app/framebuffer.h"
#include "app/png.h"
#include "disc/disc.h"
#include "disc/elf.h"
#include "base/ee_float.h"
#include "fight/move_list.h"
#include "fight/boot.h"
#include "fight/dispatch.h"
#include "fight/fight_end.h"
#include "fight/input.h"
#include "fight/main_loop.h"
#include "fight/sound_frame.h"
#include "input/pad.h"
#include "fight/layout2d.h"
#include "scene/gs_sprites.h"

namespace t4r {

namespace {

MemoryCard* g_card = nullptr;

// Routines the ported select draw reaches without a port: none are expected; count them if any.
fight::Ret menu_outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32*, u32, u32) {
    // 0x22B6A0 ends every printer call: it draws and rewinds the text queue. Here the queue keeps
    // growing over the frame and is drawn once at its end (hud.md §5.3).
    if (addr == 0x22B6A0)
        return fight::Ret{};
    // The console's question at the start about progressive scan (triangle and cross held): a PC has no use for it.
    if (addr == 0x1EDB78) {
        ram[0x36EFA0] = 0;
        return fight::Ret{};
    }
    // The console's card library: the saves' folder on the PC (saves.md §7.3).
    u32 args[6] = {};
    std::copy_n(a, std::min(n, 6u), args);
    if (g_card)
        if (const auto r = g_card->call(ram, addr, args))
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
const Disc* g_disc = nullptr;
SoundSystem* g_sound = nullptr;

// The game's calls to the I/O processor's sound driver (sound.md §6.1). True when it was one.
bool sound_outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, fight::Ret& ret) {
    ret = fight::Ret{};
    const auto call = [&](u32 function, u32 in, u32 bytes, u32 out, u32 room) {
        if (g_sound && u64(in) + bytes <= ram.size() && u64(out) + room <= ram.size())
            g_sound->call(function, ByteSpan(ram).subspan(in, bytes), ram.subspan(out, room));
    };
    switch (addr) {
    case fight::kRpcCall:
        if (n >= 7)
            call(a[1], a[3], a[4], a[5], a[6]);
        return true;
    case 0x2227F8: { // where a music file starts
        u8 in[8];
        wr32(in, 0, a[0]), wr32(in, 4, a[1]);
        if (g_sound)
            g_sound->call(0x2100, in, {});
        return true;
    }
    case 0x222788: // the link is up
        wr32(ram, 0x356EF0, 1);
        return true;
    case 0x228D90: // the driver's reads from the game's RAM
        if (g_sound)
            g_sound->serve_memory(ram);
        return true;
    case fight::kRpcBusy:
    case 0x223400: // a read taken back: they are over at once here
        return true;
    default: return false;
    }
}

bool loader_outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, fight::Ret& ret) {
    ret = fight::Ret{};
    switch (addr) {
    case 0x223360: { // (sector in DATA.BIN, destination, bytes, mode); mode 0 reads to EE RAM
        if (n < 4 || !g_disc)
            return true;
        if (a[3] == 6 && g_sound && a[1] < audio::Spu2::kRamSize && a[2] <= audio::Spu2::kRamSize - a[1]) { // a sound bank
            Bytes bank(a[2]);
            g_disc->iso().read_at((u64(g_disc->data_bin().lba) + a[0]) * Disc::kSector, bank.data(), bank.size());
            g_sound->load_bank(a[1], bank);
        }
        if (a[3] != 0)
            return true;
        if (a[1] >= ram.size() || a[2] > ram.size() - a[1]) {
            std::fprintf(stderr, "front: read of %u bytes to 0x%X is out of RAM\n", a[2], a[1]);
            return true;
        }
        g_disc->iso().read_at((u64(g_disc->data_bin().lba) + a[0]) * Disc::kSector, ram.data() + a[1], a[2]);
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

// The front end's layout slots (99-0x6A) are all settled: loaded or empty.
bool layouts_settled(std::span<const u8> ram) {
    for (u32 slot = 99; slot <= 0x6A; slot++)
        if (const u32 st = rd32(ram, 0x2C1148 + 0x54 * slot + 0x1C); st != 3 && st != 4)
            return false;
    return true;
}

// T4R_MENU_RELOAD: empties the layout slots and fills their buffers with junk, so that the menu and the
// options can only come from the disc.
void forget_layouts(std::span<u8> ram) {
    for (u32 slot = 99; slot <= 0x6A; slot++) {
        const u32 S = 0x2C1148 + 0x54 * slot;
        for (u32 o : {0x10u, 0x18u, 0x30u, 0x34u, 0x3Cu})
            wr32(ram, S + o, o == 0x10 ? 0xFFFFFFFF : 0);
        wr32(ram, S + 0x1C, 4);
        wr32(ram, S + 0x20, 4);
    }
    const u32 lo = rd32(ram, 0x1B213C0 + 4 * 0x4C), hi = rd32(ram, 0x1B213C0 + 4 * 0x54);
    if (lo < hi && hi < ram.size())
        std::fill(ram.begin() + lo, ram.begin() + hi, u8(0xCD));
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
BackdropVideo* g_backdrop = nullptr;

fight::Ret select_outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp) {
    switch (addr) {
    case 0x226E88: // the player starts on the loaded stream
        if (std::string err; g_backdrop && !g_backdrop->load(ram, rd32(ram, 0x357D38), err))
            std::fprintf(stderr, "front: no backdrop video (%s)\n", err.c_str());
        return fight::Ret{};
    case 0x1FE668: // 0x2272A0(0x80): the backdrop video's frame
        if (g_backdrop)
            g_backdrop->tick();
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

// Mode 4 (fight_states.md).
constexpr auto fight_outside = main_menu_outside;

// Puts the select screen back to its entrance: the flags, the frame counter and each part's state.
void reset_select_entrance(std::span<u8> ram) {
    wr32(ram, 0x3578F4, 0); // flags
    wr32(ram, 0x3578F8, 0); // the driver's frame counter
    for (u32 k = 0; k < 20; k++)
        wr32(ram, 0x397850 + 0x190 * k + 0xF0, 0); // grid cells
    for (u32 i = 0; i < 2; i++) {
        wr32(ram, 0x397530 + 0x190 * i + 0xF0, 0); // portrait panels
        wr32(ram, 0x399790 + 0x190 * i + 0xF0, 0); // cursors
        wr32(ram, 0x399AB0 + 0x190 * i + 0xF0, 0); // name plates
    }
    for (u32 k = 0; k < 3; k++)
        wr32(ram, 0x397020 + 0x34 * k + 0x28, 0); // header sprites
    for (u32 at : {0x39A8C0u, 0x397120u, 0x397158u, 0x3970E8u}) // stage panel, timer, level fade, bar
        wr32(ram, at, 0);
}

// The message boxes' panels, in packet list 2 (saves.md §7.2): plain rectangles, under the texts.
void draw_panels(std::span<const u8> ram, const Canvas& cv) {
    u32* const px = cv.px;
    const int w = cv.w, h = cv.h;
    constexpr u32 kStart = 0x1D00E80, kPointer = 0x1D40E88;
    const u32 end = rd32(ram, kPointer) & 0x1FFFFFF;
    for (u32 p = kStart; p + 0x60 <= end; p += 0x10) {
        if (rd64(ram, p) != 0x51A3400000008001 || rd64(ram, p + 8) != 0xEEEEE)
            continue;
        const auto at = [&](u32 k, int origin) { return int(rd16(ram, p + k)) / 16 - origin; };
        const u32 colour = rd32(ram, p + 0x30);
        const int a = int(colour >> 24);
        if (cv.painter()) {
            cv.rect(at(0x40, 0x6C0), at(0x42, 0x720), at(0x50, 0x6C0), at(0x52, 0x720), colour, Canvas::Rule::blended(0x44));
            continue;
        }
        for (int y = std::max(at(0x42, 0x720), 0); y < std::min(at(0x52, 0x720), h); y++)
            for (int x = std::max(at(0x40, 0x6C0), 0); x < std::min(at(0x50, 0x6C0), w); x++) {
                u32& d = px[y * w + x];
                u32 v = 0xFF000000;
                for (int k = 0; k < 24; k += 8) {
                    const int to = int(d >> k & 0xFF);
                    v |= u32(std::clamp(((int(colour >> k & 0xFF) - to) * a >> 7) + to, 0, 255)) << k;
                }
                d = v;
            }
    }
}

// The text queue (text.md §3.1): records from 0x1CD07A8 until a size of 0. The frame rewinds only the write
// pointer, so a capture still holds the last frame's records.
// The records from 0x1CD07A8 up to `end` (0x1CD07A0's pointer); with end = 0, up to a zero size (what a
// capture's drained queue still holds).
// One pad-button icon (0x1DC7E8, text.md §6): cells of the five pictures the kind-0x26 file brings. Returns its
// advance.
int draw_icon(std::span<const u8> ram, const Canvas& cv, int x, int y, u32 code, int alpha) {
    u32* const px = cv.px;
    const int w = cv.w, h = cv.h;
    const u32 group = code - 0x54 < 16 ? 0 : code - 0x40 < 16 || code - 0x74 < 2 ? 1 : code - 0x64 < 4 ? 2
                    : code == 0x76 ? 3 : code == 0x77 ? 4 : 5;
    const auto size = [&](u32 k) { return int(s16(rd16(ram, 0x30CEB0 + 16 * group + 2 * k))); };
    const int adv = size(0), cw = size(2), ch = size(3);
    const int x0 = x + 1 - ((cw - adv) >> 1), y0 = y - 2 + ((ch - size(1)) >> 1);
    const auto cell = [&](u32 set, u32 i, u32 tint) {
        const u32 pic = rd32(ram, 0x36B75C + 0x230 * set), style = rd32(ram, 0x356260) + 0x10 * tint;
        if (pic == 0 || pic >= ram.size() || style >= ram.size() - 16)
            return;
        static PictureCache pictures;
        const RamPicture& p = pictures.get(ram, pic);
        if (p.w == 0)
            return;
        const int u0 = size(4) ? size(4) >> 4 : int(i & 3) * cw, v0 = size(5) ? size(5) >> 4 : int(i >> 2 & 3) * ch;
        if (cv.painter()) {
            const auto tone = [&](u32 k) { return int(std::min(rd32(ram, style + 4 * k), 255u)); };
            cv.sprite(cv.state(p.texture(), Canvas::Rule::blended(0x44)), {.x = x0 * 16, .y = y0 * 16, .u = u0 * 16.0, .v = v0 * 16.0},
                      {.x = (x0 + cw) * 16, .y = (y0 + ch) * 16, .u = (u0 + cw) * 16.0, .v = (v0 + ch) * 16.0, .rgba = {tone(0), tone(1), tone(2), alpha}});
            return;
        }
        for (int r = 0; r < ch; r++)
            for (int c = 0; c < cw; c++) {
                const int dx = x0 + c, dy = y0 + r, u = u0 + c, v = v0 + r;
                if (dx < 0 || dy < cv.top || dx >= w || dy >= h || u >= p.w || v >= p.h)
                    continue;
                const u8* t = p.rgba.data() + 4 * (size_t(v) * p.w + u);
                const int as = t[3] * alpha >> 7;
                u32& d = px[size_t(dy) * w + dx];
                u32 o = 0xFF000000;
                for (int k = 0; k < 3; k++) {
                    const int s = std::min(int(t[k]) * int(rd32(ram, style + 4 * u32(k))) >> 7, 255);
                    const int dc = int(d >> (8 * k) & 0xFF);
                    o |= u32(std::clamp(((s - dc) * as >> 7) + dc, 0, 255)) << (8 * k);
                }
                d = o;
            }
    };
    if (group == 0) { // a base, then the button on it
        cell(1, 0, 1);
        if (code != 0x54)
            cell(2, code - 0x55, 2);
    } else if (code - 0x40 < 16)
        cell(0, code - 0x40, 0);
    else if (group == 2)
        cell(3, code - 0x64, 3);
    else if (code - 0x74 < 4)
        cell(4, code - 0x74, 4);
    return adv;
}

void draw_text_queue(std::span<const u8> ram, const TextPrinter& text, const Canvas& cv, u32 end = 0) {
    for (u32 r = 0x1CD07A8; r + 12 <= ram.size() && (end == 0 || r < end);) {
        const u32 size = rd16(ram, r);
        if (size == 0)
            break;
        std::string s;
        for (u32 i = r + 11; i < r + 2 * size && ram[i]; i++)
            s += char(ram[i]);
        // The list of moves scrolls inside a window: a clip holds for what was queued after it.
        Canvas inside = cv;
        for (const fight::TextClip& c : fight::text_clips)
            if (end != 0 && c.from <= r)
                inside.top = std::clamp(c.y0, 0, cv.h), inside.h = std::clamp(c.y1, inside.top, cv.h);
        text.draw(inside, s16(rd16(ram, r + 2)), s16(rd16(ram, r + 4)), ram[r + 8], ram[r + 9], ram[r + 10], s,
                  [&](int x, int y, int code, int alpha) { return draw_icon(ram, inside, x, y, u32(code), alpha); });
        r += 2 * size;
    }
    if (end != 0)
        fight::text_clips.clear();
}

} // namespace

bool TextScreen::init(Engine& eng, std::string& err) {
    Bytes raw = eng.vfs().disc().boot_elf(); // must outlive the ElfImage (it borrows these bytes)
    ElfImage elf;
    if (!elf.load(raw, err))
        return false;
    if (!text_.load_program(elf, err))
        return false;
    if (!text_.load_record1(eng.vfs().read_record(1), err))
        return false;
    names_ = text_.short_names(elf);
    if (getenv("T4R_TEXT_DUMP")) { // debug: dump the decoded atlases for comparison
        int w25, h25, w1, h1;
        Bytes pal6, font1;
        text_.debug_dump_atlases(w25, h25, pal6, w1, h1, font1);
        write_png("build/my_fonts25.png", w25, h25, reinterpret_cast<const u32*>(pal6.data()));
        write_png("build/my_font1.png", w1, h1, reinterpret_cast<const u32*>(font1.data()));
    }
    ready_ = true;
    return true;
}

void TextScreen::draw(Engine&, Framebuffer& fb) {
    fb.clear(rgba(0, 0, 0));
    if (!ready_)
        return;
    // The three capture records of text.md §3.1, at their queued positions.
    text_.draw({fb.pixels(), fb.width(), fb.height()}, 225, 44, 2, 6, 128, "STAGE 2");
    text_.draw({fb.pixels(), fb.width(), fb.height()}, 133, 4, 1, 4, 128, "  00:27:38");
    text_.draw({fb.pixels(), fb.width(), fb.height()}, 198, 209, 2, 16, 64, "GAME OVER");
    // One line per font family, plus the announcement style of hud.md §6.
    text_.draw({fb.pixels(), fb.width(), fb.height()}, 8, 90, 1, 7, 128, "font1 abc XYZ 0123456789 %&!?");
    text_.draw({fb.pixels(), fb.width(), fb.height()}, 8, 112, 3, 7, 128, "font3");
    text_.draw({fb.pixels(), fb.width(), fb.height()}, 8, 160, 4, 7, 128, "font4");
    text_.draw({fb.pixels(), fb.width(), fb.height()}, 8, 210, 5, 7, 128, "font5");
    text_.draw({fb.pixels(), fb.width(), fb.height()}, 8, 240, 6, 7, 128, "font6 abc 0123456789");
    text_.draw({fb.pixels(), fb.width(), fb.height()}, 8, 264, 7, 7, 128, "font7 abc 0123456789");
    text_.draw({fb.pixels(), fb.width(), fb.height()}, 8, 292, 8, 7, 128, "font8 abc 0123456789");
    text_.draw_centred(fb.pixels(), fb.width(), fb.height(), 320, 344, 2, 10, 128, "ROUND 1", 1.0f);
    text_.draw_centred(fb.pixels(), fb.width(), fb.height(), 320, 392, 3, 7, 128, "FIGHT!", 1.5f);
    if (names_.size() == 25)
        text_.draw({fb.pixels(), fb.width(), fb.height()}, 8, 424, 1, 7, 128,
                   names_[8] + " vs " + names_[9]);
}

bool FrontScreen::init(Engine& eng, std::string& err) {
    {
        Bytes raw = eng.vfs().disc().boot_elf(); // outlives the ElfImage, which borrows it
        ElfImage elf;
        std::string terr;
        have_text_ = elf.load(raw, terr) && text_.load_program(elf, terr) &&
                     text_.load_record1(eng.vfs().read_record(1), terr);
        if (!have_text_)
            std::fprintf(stderr, "front: no font atlas (%s): glyph packets are not drawn\n", terr.c_str());
    }
    const char* path = std::getenv("T4R_MENU_SEED");
    if (!path) { // no capture: the game's own start, then the main menu, all from the disc
        if (!boot(eng, err))
            return false;
        live_menu_ = true;
        menu_seed_ = seed_;
        // The console starts with the memory card (main mode 0), then the notice, the opening film and the title.
        if (const char* at = std::getenv("T4R_BOOT_MODE"); !boot(eng, err, at ? u32(std::atoi(at)) : eng.progress_imported() ? 5 : 0)) // an imported card is loaded already
            return false;
        const auto starts = [&](u32 m) { return rd32(seed_, 0x357D38) == m || rd32(seed_, 0x357D3C) == m; };
        if (!starts(0) && !starts(5))
            wr32(seed_, 0x357D94, 0); // the notice says the resident files are in: without it, here
        return enter(seed_);
    }
    std::ifstream f(path, std::ios::binary);
    seed_.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    if (seed_.size() < 0x2000000) {
        err = std::string("T4R_MENU_SEED: ") + path + " is not a 32 MiB EE RAM image";
        return false;
    }
    std::string berr;
    if (backdrop_.load(seed_, rd32(seed_, 0x357D38), berr))
        backdrop_.set_position(rd32(seed_, 0x1CCAA80 + 0x40)); // the capture's own frame (stream 0)
    else
        std::fprintf(stderr, "front: no backdrop video (%s)\n", berr.c_str());
    const u32 seed_mode = rd32(seed_, 0x357D38);
    if ((seed_mode == 2 || seed_mode == 3 || seed_mode == 4 || seed_mode == 6) && !std::getenv("T4R_MENU_STATIC") && !std::getenv("T4R_MENU_RUN")) {
        live_menu_ = true;
        if (seed_mode == 2)
            menu_seed_ = seed_;
        else if (seed_mode == 6)
            select_seed_ = seed_;
        if (seed_mode == 2 && std::getenv("T4R_MENU_RELOAD")) { // back to its first sub-state, no layouts
            forget_layouts(seed_);
            wr32(seed_, 0x357D44, 0);
            menu_seed_ = seed_;
        }
        enter(seed_);
    }
    if (std::getenv("T4R_MENU_RUN")) {
        run_ = true;
        ram_ = seed_;
        reset_select_entrance(ram_);
        backdrop_.start(); // the player starts over with the screen
    }
    return true;
}

// The game's own start, then the main menu, all from the disc.
bool FrontScreen::boot(Engine& eng, std::string& err, u32 mode) {
    seed_.assign(0x2000000, 0);
    g_disc = &eng.vfs().disc();
    g_sound = &eng.sound();
    fight::dispatch_set_outside(main_menu_outside);
    fight::dispatch_set_sp(0x01FFFF00);
    if (!fight::boot_ram(seed_, eng.vfs().disc().boot_elf(), fight::hook_call_f, mode, err))
        return false;
    // The memory card's part (saves.md §5.2): an imported card's options, applied as after a load.
    if (eng.progress_imported()) {
        std::copy_n(eng.progress(), 0x88, seed_.begin() + 0x36C2B8);
        fight::dispatch(seed_, 0x1E1F98, nullptr, 0);
    }
    if (mode != 0)
        seed_[0x36C2EE] = 1; // straight to a mode: without the question of the first time
    loop_tail(seed_); // takes the pending mode
    return true;
}

bool FrontScreen::enter(const Bytes& seed) {
    ram_ = seed;
    lists_ = FrontLists{}; // their pictures are cached by RAM address
    layout_ = LayoutRaster{};
    std::string berr;
    const u32 mode = rd32(ram_, 0x357D38);
    if (mode == 6) {
        if (backdrop_.load(ram_, mode, berr))
            backdrop_.start();
        else
            std::fprintf(stderr, "front: no backdrop video (%s)\n", berr.c_str());
        reset_select_entrance(ram_);
    } else {
        backdrop_ = BackdropVideo{};
    }
    return true;
}

// The picks the select's finish (0x1E48A0) leaves, for the mode's ladder: each player's slot (Q+8),
// first file (Q+0x40) and all files (Q+0x40.., Q+0x38 of them).
ModeScreen::Picks select_picks(std::span<const u8> ram) {
    ModeScreen::Picks pk;
    for (u32 i = 0; i < 2; i++) {
        const u32 Q = 0x36C340 + 0x68 * i;
        if (rd32(ram, Q + 0x38) == 0)
            continue; // no picks (a CPU side the ladder chooses); PRACTICE's partner is picked here
        const int slot = int(rd32(ram, Q + 8));
        const u32 n = std::min<u32>(rd32(ram, Q + 0x38), 8);
        std::vector<int> files;
        for (u32 k = 0; k < n; k++)
            files.push_back(int(rd32(ram, Q + 0x40 + 4 * k)));
        if (files.empty())
            files.push_back(int(rd32(ram, Q + 0x10)));
        (i == 0 ? pk.slot0 : pk.slot1) = slot;
        (i == 0 ? pk.file0 : pk.file1) = files[0];
        (i == 0 ? pk.team0 : pk.team1) = files;
    }
    if (rd32(ram, 0x36C410 + 0x94) == 2) // the stage pick finished (§8.4): 0x197A88's stage
        pk.stage = int(rd32(ram, 0x357D5C));
    return pk;
}

// The same with what mode 4 has set up: the ladder's opponents and stages, or this fight's.
ModeScreen::Picks fight_picks(std::span<u8> ram) {
    ModeScreen::Picks pk = select_picks(ram);
    constexpr u32 G = 0x2A8BF8;
    const u32 kind = rd32(ram, G), human = ram[G + 0x29];
    const auto call = [&](u32 addr, std::initializer_list<u32> a) { return u32(fight::hook_call(ram, addr, a)); };
    const auto file_of = [&](u32 p) { return int(rd16(ram, rd32(ram, 0x2A9420 + 4 * p) + 0x48)); };
    if (ram[G + 0x27] == 1 && (kind == 0 || kind == 2 || kind == 5)) {
        const u32 own = call(0x1E5070, {human});
        for (u32 i = 0; i < ram[G + 0x24]; i++)
            pk.fights.push_back({int(call(0x1E7AF8, {own, i})), int(call(0x1E7B78, {i}))});
    } else if (kind != 4) {
        pk.fights.push_back({file_of(human ^ 1), int(rd32(ram, 0x357D5C))});
    }
    return pk;
}

// The 3D picture, and in a story scene its slides.
void FrontScreen::draw_scene(Engine&, std::span<u8> ram, const Canvas& cv) {
    if (!picture_) {
        picture_ = std::make_unique<GamePicture>(cv.painter());
        if (const char* seed = std::getenv("T4R_MENU_SEED")) // a capture's textures were sent long ago
            picture_->restore(std::string(seed).substr(0, std::string(seed).rfind('/') + 1) + "GS.bin");
    }
    fight::dispatch_set_outside(fight_outside);
    picture_->draw(ram, cv);
}

void FrontScreen::draw(Engine& eng, Framebuffer& fb) {
    fb.clear(rgba(0, 0, 0));
    Bytes once;
    std::span<u8> ram;
    if (live_menu_) {
        if (away_) { // back from a mode's screens: the main menu as its capture left it, idle
            if (!menu_seed_.empty()) {
                const Bytes options(ram_.begin() + 0x36C2B8, ram_.begin() + 0x36C340);
                const bool menu = rd32(ram_, 0x357D38) == 2; // not the select's capture, whose options are its own
                enter(menu_seed_);
                if (menu)
                    std::copy(options.begin(), options.end(), ram_.begin() + 0x36C2B8); // changed ones stay
            } else if (!select_seed_.empty()) {
                enter(select_seed_);
            } else { // a fight's capture alone
                std::string err;
                g_disc = &eng.vfs().disc();
                if (boot(eng, err))
                    menu_seed_ = seed_;
                else
                    std::fprintf(stderr, "front: no main menu to go back to (%s)\n", err.c_str());
                enter(seed_);
            }
            away_ = false;
        }
        // One frame of the original's loop: the pads, the mode's handler, then the loop tail's swap.
        const u32 pad = pad_game_raw(eng.pad_held(), eng.pad_state().lx, eng.pad_state().ly);
        // The pad driver's record of port 0 (input.md): a DualShock 2 is there. Port 1 stays empty.
        for (u32 k = 0; const u32 v : {0x30u, 0x73u, 6u, 2u})
            wr32(ram_, 0x1CC9C80 + 4 * k++, v);
        wr16(ram_, 0x1CC9C90, u16(pad));
        fight::dispatch_set_sp(0x01FFFF00);
        std::string err;
        g_disc = &eng.vfs().disc();
        const u32 mode = rd32(ram_, 0x357D38);
        g_sound = &eng.sound();
        g_card = &eng.card();
        wr32(ram_, 0x1D40E88, 0x21D00E80); // packet list 2, the boxes' panels, starts empty each frame
        g_sound->ensure_started(ram_);
        if (std::getenv("T4R_FIGHT_DEBUG") && mode != shown_mode_)
            std::fprintf(stderr, "f%d mode %u kind %u\n", frame_, mode, rd32(ram_, 0x2A8BF8));
        if (mode != shown_mode_) {
            shown_mode_ = mode;
            lists_ = FrontLists{};
            layout_ = LayoutRaster{};
            if (mode != 6)
                backdrop_ = BackdropVideo{};
        }
        { // the loop's steps before the mode's handler, with the resource servicer (main_loop.md)
            if (!layouts_settled(ram_)) { // the pictures at those addresses are about to change
                lists_ = FrontLists{};
                layout_ = LayoutRaster{};
            }
            fight::dispatch_set_outside(main_menu_outside);
            fight::main_loop_head(ram_, fight::hook_call_f, pad, 0);
        }
        // T4R_FRONT_DUMP_AT=<frame>:<file> (developer aid): the RAM as the mode's handler is about to get it.
        if (const char* at = std::getenv("T4R_FRONT_DUMP_AT"))
            if (const char* to = std::strchr(at, ':'); to && std::atoi(at) == frame_)
                std::ofstream(to + 1, std::ios::binary).write(reinterpret_cast<const char*>(ram_.data()), std::streamsize(ram_.size()));
        // T4R_FRONT_POKE=<from>-<to>:<address>=<word>[,...], in hex but for the frames (developer aid): to reach what takes long.
        if (const char* p = std::getenv("T4R_FRONT_POKE"))
            for (int from, to; *p;) {
                unsigned at, value;
                int used = 0;
                if (std::sscanf(p, "%d-%d:%x=%x%n", &from, &to, &at, &value, &used) != 4 || at >= ram_.size() - 4)
                    break;
                if (frame_ >= from && frame_ <= to)
                    wr32(ram_, at, value);
                p += used + (p[used] == ',');
            }
        if (mode == 3) {
            wr32(ram_, 0x1CD07A0, 0x1CD07A8); // the text queue: page 0's update prints the help into it
            fight::dispatch(ram_, 0x1E1A20, nullptr, 0);
            if (rd32(ram_, 0x357D3C) == 2 && menu_seed_.empty()) // an options capture alone: no menu data
                wr32(ram_, 0x357D3C, 0xE), wr32(ram_, 0x357D48, 2);
            loop_tail(ram_);
        } else if (mode == 6) {
            g_backdrop = &backdrop_;
            wr32(ram_, kPacketPtr1, kPacketStart1); // packet buffer 1 starts empty each frame
            fight::dispatch_set_outside(select_outside);
            fight::dispatch(ram_, 0x1E4A68, nullptr, 0);
            g_backdrop = nullptr;
            fight::dispatch_set_outside(main_menu_outside);
            loop_tail(ram_); // 0x197888(4, 0) goes on to the fight mode
        } else if (mode == 4) {
            wr32(ram_, 0x1CD07A0, 0x1CD07A8); // the text queue
            fight::dispatch_set_outside(fight_outside);
            const u32 st = rd32(ram_, 0x357D44);
            fight::main_loop_mode(ram_, fight::hook_call_f);
            if (std::getenv("T4R_FIGHT_DEBUG") && st >= 9) {
                const u32 p1 = rd32(ram_, 0x2A9420), p2 = rd32(ram_, 0x2A9424);
                std::fprintf(stderr, "f%d state %u -> %u round %u timer %d health %d %d moves %X %X\n", frame_, st, rd32(ram_, 0x357D44),
                             rd32(ram_, 0x357830), s32(rd32(ram_, 0x356064)), s32(rd32(ram_, p1 + 0x6BC)), s32(rd32(ram_, p2 + 0x6BC)),
                             rd32(ram_, p1 + 0x15C), rd32(ram_, p2 + 0x15C));
            }
            // T4R_FORCE_BOT (developer aid): Tekken Force's player is never short of life or time, a hit is enough for its enemies,
            // which give up after two seconds anyway, and with none of them out it slides towards the goal.
            if (st == 13 && rd32(ram_, 0x2A8BF8) == 9 && rd32(ram_, 0x357468) != 0 && std::getenv("T4R_FORCE_BOT")) {
                const u32 blk = rd32(ram_, 0x357468), who = rd32(ram_, blk + 0x7A8);
                wr32(ram_, who + 0x6BC, rd32(ram_, who + 0x6C0));
                wr32(ram_, 0x356064, std::max(rd32(ram_, 0x356064), 1800u));
                bool out = false;
                for (u32 enemy = rd32(ram_, blk + 0x1B0); enemy != 0; enemy = rd32(ram_, enemy + 12))
                    if (const u32 it = rd32(ram_, enemy + 4); s32(rd32(ram_, it + 0x6BC)) > 0)
                        wr32(ram_, it + 0x6BC, frame_ % 120 == 0 ? 0 : 0x10000), out = true;
                const auto real = [&](u32 at) { return std::bit_cast<float>(rd32(ram_, at)); };
                const float dx = real(blk + 0x7B0) - real(who + 0xE00), dz = real(blk + 0x7B8) - real(who + 0xE08), far = std::hypot(dx, dz);
                if (!out && far > 200) {
                    wr32(ram_, who + 0xE00, std::bit_cast<u32>(real(who + 0xE00) + dx / far * 160));
                    wr32(ram_, who + 0xE08, std::bit_cast<u32>(real(who + 0xE08) + dz / far * 160));
                }
                if (frame_ % 60 == 0)
                    std::fprintf(stderr, "f%d force: at %.0f %.0f goal %.0f %.0f %s score %u\n", frame_, real(who + 0xE00), real(who + 0xE08), real(blk + 0x7B0),
                                 real(blk + 0x7B8), out ? "enemies" : "clear", rd32(ram_, blk + 0x1780));
            }
            // T4R_QUICK_WINS (developer aid): player 1 wins each round on time after a few seconds.
            if (const s32 left = s32(rd32(ram_, 0x356064)); st == 13 && left > 40 && left < 3500 && std::getenv("T4R_QUICK_WINS")) {
                wr32(ram_, 0x356064, 30);
                wr32(ram_, rd32(ram_, 0x2A9424) + 0x6BC, 0x10000);
            }
            loop_tail(ram_);
        } else if (mode == 0 || mode == 1 || mode == 5 || mode == 9 || mode == 7 || mode == 11 || mode == 12 || mode == 13) { // the start (with the memory card), the logo, the notice, the end of the game, the quick select, the records, the results, the Theater
            g_backdrop = &backdrop_;
            wr32(ram_, 0x1CD07A0, 0x1CD07A8); // the text queue
            wr32(ram_, kPacketPtr1, kPacketStart1);
            fight::dispatch_set_outside(select_outside);
            fight::main_loop_mode(ram_, fight::hook_call_f);
            g_backdrop = nullptr;
            fight::dispatch_set_outside(main_menu_outside);
            loop_tail(ram_);
        } else if (mode == 8) { // a film: its own screen plays it, then the game goes where it asked
            if (const u32 step = rd32(ram_, 0x1CCAB40); step == 1) {
                wr32(ram_, 0x1CCAB40, 4);
                film_how_ = 0;
                eng.sound().film();
                auto s = std::make_unique<MovieScreen>();
                const auto skips = [this](u32 pressed) { return (film_how_ = fight::film_skips(ram_, pad_game_raw(pressed, 0, 0), 0)) != 0; };
                if (s->init(eng, int(rd32(ram_, 0x1CCABA8)), err, skips))
                    eng.push_screen(std::move(s));
                else
                    std::fprintf(stderr, "front: film %u: %s\n", rd32(ram_, 0x1CCABA8), err.c_str());
            } else {
                fight::dispatch_set_outside(main_menu_outside);
                if (film_how_ == 2) // player 1's Start, for the loop's tail
                    wr32(ram_, 0x357870, 1), wr32(ram_, 0x357868, 1);
                fight::film_over(ram_, fight::hook_call_f, film_how_);
                loop_tail(ram_);
            }
        } else {
            wr32(ram_, 0x1CD07A0, 0x1CD07A8); // the text queue: Tekken Force's page prints into it
            fight::dispatch(ram_, 0x1E0AA0, nullptr, 0);
            // The game's own switch enters the options (3), the select (6) and the Theater (13). The fights that skip the select
            // (4) and practice's quick select (7) go to the older screens.
            const u32 to = rd32(ram_, 0x357D3C);
            const u32 kind = rd32(ram_, 0x2A8BF8);
            if (to == 4 || (to == 7 && (kind == 7 || kind == 8))) {
                away_ = true;
                auto s = std::make_unique<ModeScreen>();
                if (s->init(eng, int(kind), err))
                    eng.push_screen(std::move(s));
                else
                    std::fprintf(stderr, "front: mode %u: %s\n", kind, err.c_str());
            } else {
                if (to != 0xE && to != 1 && to != 3 && to != 6 && to != 7 && to != 13) {
                    wr32(ram_, 0x357D3C, 0xE);
                    wr32(ram_, 0x357D48, 7);
                    wr32(ram_, 0x356008, 0);
                }
                loop_tail(ram_);
            }
        }
        ram = ram_;
    } else if (run_) {
        fight::dispatch_set_outside(menu_outside);
        fight::dispatch_set_sp(0x01FFFF00);
        const u32 frames = u32(std::max(0, 60 * 45 - frame_)); // a 45 s select countdown
        const u32 a[3] = {0x36C340, 0x36C3A8, frames};      // the two player records
        wr32(ram_, kPacketPtr1, kPacketStart1);              // packet buffer 1 starts empty each frame
        fight::dispatch(ram_, 0x1F7288, a, 3);
        backdrop_.tick(); // 0x1FE668 -> 0x2272A0(0x80)
        ram = ram_;
    } else {
        once = seed_;
        ram = once;
    }
    // The menus (mode 2): their layouts, drawn by 0x27FDE8's mode-2 routines into the sink (layout2d.md §3).
    // Only the main menu's 0x27D310 is ported; the static view runs it once on a copy of the capture.
    std::vector<fight::LayoutGsCmd> gs;
    const u32 mode_now = rd32(ram, 0x357D38);
    const bool menu = mode_now == 2 || (mode_now == 3 && live_menu_);
    const bool scene = mode_now == 4 && rd32(ram, 0x357D44) == 28; // a story scene: its pictures and subtitles
    if ((mode_now == 7 || mode_now == 12 || mode_now == 13) && live_menu_) { // the quick select, the results and the Theater: 0x27FDE8's draw for them
        fight::dispatch_set_outside(menu_outside);
        fight::dispatch_set_sp(0x01FFFF00);
        fight::layout_set_sink(&gs);
        const u32 layouts = 1;
        fight::dispatch(ram, mode_now == 7 ? 0x27F9A8 : mode_now == 12 ? 0x26D430 : 0x213930, &layouts, 1);
        if (mode_now == 13) { // its texts, which the loop's tail prints
            const u32 texts = 0;
            fight::dispatch(ram, 0x213930, &texts, 1);
        }
        fight::layout_set_sink(nullptr);
    }
    if (menu) {
        if (mode_now == 2 && !live_menu_) // the text queue starts empty: the main menu's help box prints into it
            wr32(ram, 0x1CD07A0, 0x1CD07A8);
        fight::dispatch_set_outside(menu_outside);
        fight::dispatch_set_sp(0x01FFFF00);
        fight::layout_set_sink(&gs);
        // 0x27FDE8's draw by mode: the main menu, or the options' page.
        static constexpr u32 kOptionsDraws[7] = {0x273C98, 0x274A68, 0x275518, 0x2772C0, 0x278C20, 0x275D28, 0x277B80};
        if (mode_now == 2)
            for (u32 draw : {0x27D8B0u, 0x27D310u, 0x27D000u, 0x2723C8u})
                fight::dispatch(ram, draw, nullptr, 0);
        else if (const u32 page = rd32(ram, 0x3576AC); page >= 2 && page <= 8)
            fight::dispatch(ram, kOptionsDraws[page - 2], nullptr, 0);
        fight::layout_set_sink(nullptr);
    }
    if (mode_now == 8 && live_menu_) { // the film's screen draws
        fb.clear(rgba(0, 0, 0));
        ++frame_;
        return;
    }
    // On the GPU the engine has begun a frame; else the pixels are ours.
    GpuPainter* const gpu = eng.gpu();
    std::vector<u32> px(gpu ? 0 : 640 * 448, rgba(0, 0, 0));
    const Canvas cv = gpu ? Canvas(*gpu) : Canvas(px.data(), 640, 448);
    ++picture_frame;
    layout_.begin_frame(640, 448);
    layout_.draw(ram, gs, cv);
    // 0x250988 by mode: the title (1) draws the video then its overlay 0x1F03B8; the select screen (6)
    // the video then the lists.
    backdrop_.draw(ram, cv);
    const u32 state = rd32(ram, 0x357D44);
    if (rd32(ram, 0x357D38) == 4) {
        if (scene) {
            draw_scene(eng, ram, cv);
            if (have_text_)
                draw_panels(ram, cv), draw_text_queue(ram, text_, cv, rd32(ram, 0x1CD07A0));
        } else if ((state >= 6 && state <= 8) || state == 0x17) {
            if (have_text_) // its heading, which 0x22B6A0 draws before the lists: the backdrop darkens it
                draw_panels(ram, cv), draw_text_queue(ram, text_, cv, rd32(ram, 0x1CD07A0));
            lists_.draw_vs_and_reset(ram, cv);
        } else if (live_menu_ && state >= 10) {
            draw_scene(eng, ram, cv);
            hud_.draw_and_reset(ram, cv);
            gs.clear(); // the pause menu and the questions (0x27FDE8's draw for this mode)
            fight::dispatch_set_outside(menu_outside);
            fight::dispatch_set_sp(0x01FFFF00);
            fight::layout_set_sink(&gs);
            fight::dispatch(ram, 0x262640, nullptr, 0); // Tekken Force's panel
            fight::dispatch(ram, 0x24C6F0, nullptr, 0);
            if (rd32(ram, 0x2A8BF8) == 7) { // practice has its own
                fight::dispatch(ram, 0x24DDD0, nullptr, 0);
                fight::dispatch(ram, 0x26F310, nullptr, 0);
            } else {
                fight::dispatch(ram, 0x2723C8, nullptr, 0);
            }
            if (rd32(ram, 0x2A8BF8) == 8) // the table of times
                fight::dispatch(ram, 0x24EF20, nullptr, 0);
            fight::layout_set_sink(nullptr);
            layout_.draw(ram, gs, cv);
            // Under the names after Tekken Force's last stage: black that clears slowly (0x2515D8, tekken_force.md §6.4).
            const u32 names = rd32(ram, 0x1D83E28);
            if (const int light = names >= 1 && names <= 5 ? 0 : rd32(ram, 0x2D8790) == 1 ? 0x80 - ee::to_int(rd32(ram, 0x2D8794)) : 0x80;
                rd32(ram, 0x2A8BF8) == 9 && light < 0x80) {
                if (gpu)
                    cv.rect(0, 0, 640, 448, u32(std::max(light, 0)) << 24, Canvas::Rule::blended(0x89)); // the picture times the light
                for (u32& p : px)
                    p = 0xFF000000 | u32(int(p & 0xFF) * light >> 7) | u32(int(p >> 8 & 0xFF) * light >> 7) << 8 | u32(int(p >> 16 & 0xFF) * light >> 7) << 16;
            }
            if (have_text_)
                draw_panels(ram, cv), draw_text_queue(ram, text_, cv, rd32(ram, 0x1CD07A0));
        }
    } else if (mode_now == 11) { // the records over their stage
        if (state >= 2 && state < 5 && live_menu_)
            draw_scene(eng, ram, cv);
        if (have_text_)
            draw_panels(ram, cv), draw_text_queue(ram, text_, cv, rd32(ram, 0x1CD07A0));
        lists_.draw_records_and_reset(ram, cv);
    } else if (mode_now == 1 || mode_now == 5)
        lists_.draw_title_and_reset(ram, cv);
    else if (mode_now == 9)
        lists_.draw_ending_and_reset(ram, cv);
    else
        lists_.draw_and_reset(ram, cv);
    // The direct glyph packets (the timer digits) go over the lists. The static view draws the
    // capture's own buffer; the run, what the ported code wrote this frame.
    if (have_text_ && (menu || (live_menu_ && (mode_now == 0 || mode_now == 1 || mode_now == 5 || mode_now == 7 || mode_now == 9 || mode_now == 12 || mode_now == 13)))) // what the menu printed this frame
        draw_panels(ram, cv), draw_text_queue(ram, text_, cv, rd32(ram, 0x1CD07A0));
    else if (have_text_ && !run_ && !live_menu_) // the static view: the capture's queued text (the printer's draw, 0x22B6A0)
        draw_text_queue(ram, text_, cv);
    if (have_text_)
        draw_glyph_packets(ram, kPacketStart1, rd32(ram, kPacketPtr1), text_, cv);
    if (gpu) {
        const int a = live_menu_ && rd32(ram_, 0x1CE6610) == 1 ? std::clamp(ee::to_int(rd32(ram_, 0x1CE6614)), 0, 0x80) : 0;
        const auto tone = [&](size_t k) { return float(ram_[0x1CE6624 + k]) / 255; };
        gpu->end(a > 0 ? GpuPainter::Fade{{tone(0), tone(1), tone(2)}, float(a) / 128} : GpuPainter::Fade{}, live_menu_ && mode_now != shown_mode_);
        eng.gpu_drew();
    } else if (live_menu_) { // the fade, over everything
        // The tail has switched the mode already: this frame is still the old one's.
        if (mode_now != shown_mode_ && last_.size() == px.size())
            px = last_;
        else
            last_ = px;
        // The loop's next head draws it (0x250DA8, 0x250AC0) and steps it.
        if (const int a = rd32(ram_, 0x1CE6610) == 1 ? ee::to_int(rd32(ram_, 0x1CE6614)) : 0; a > 0)
            for (u32& p : px) {
                u32 v = 0xFF000000;
                for (int k = 0; k < 3; k++) {
                    const int d = int(p >> (8 * k) & 0xFF);
                    v |= u32(std::clamp(((int(ram_[0x1CE6624 + size_t(k)]) - d) * a >> 7) + d, 0, 255)) << (8 * k);
                }
                p = v;
            }
    }
    if (live_menu_) // the story scene's draw 0x249A68 clears its flag every frame, in the frames drawn without it too
        wr32(ram_, 0x2D6C40, 0);
    std::vector<int> column(size_t(gpu ? 0 : fb.width()));
    for (int x = 0; x < int(column.size()); x++)
        column[size_t(x)] = x * 640 / fb.width();
    for (int y = 0; y < fb.height() && !gpu; y++) {
        const u32* from = px.data() + size_t(y * 448 / fb.height()) * 640;
        u32* to = fb.pixels() + size_t(y) * size_t(fb.width());
        for (size_t x = 0; x < column.size(); x++)
            to[x] = from[column[x]];
    }
    static const int step = std::max(1, std::atoi(std::getenv("T4R_FRAME_STEP") ? std::getenv("T4R_FRAME_STEP") : "1"));
    if (const char* dir = std::getenv("T4R_FRAME_DIR"); dir && frame_ % step == 0) {
        char name[32];
        std::snprintf(name, sizeof name, "/f%04d.png", frame_);
        int w = fb.width(), h = fb.height();
        std::vector<u32> shown(fb.pixels(), fb.pixels() + size_t(w) * size_t(h));
        if (gpu)
            gpu->read(shown, w, h);
        write_png(std::string(dir) + name, w, h, shown.data());
    }
    ++frame_;
    if (const char* path = std::getenv("T4R_FRONT_DUMP"); path && live_menu_ && frame_ % step == 0) // the RAM, for comparisons
        std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(ram_.data()), std::streamsize(ram_.size()));
}

} // namespace t4r
