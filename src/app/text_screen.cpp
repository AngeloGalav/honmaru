#include "app/text_screen.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

#include "app/engine.h"
#include "app/mode_screen.h"
#include "app/options_screen.h"
#include "app/framebuffer.h"
#include "app/png.h"
#include "disc/disc.h"
#include "disc/elf.h"
#include "fight/boot.h"
#include "fight/dispatch.h"
#include "fight/input.h"
#include "input/pad.h"
#include "fight/layout2d.h"
#include "scene/gs_sprites.h"

namespace t4r {

namespace {

// Routines the ported select draw reaches without a port: none are expected; count them if any.
fight::Ret menu_outside(std::span<u8>, u32 addr, const u32*, u32, const u32*, u32, u32) {
    // 0x22B6A0 ends every printer call: it draws and rewinds the text queue. Here the queue keeps
    // growing over the frame and is drawn once at its end (hud.md §5.3).
    if (addr == 0x22B6A0)
        return fight::Ret{};
    // The sound requests (no sound here yet) and the memory card's start-up.
    if (addr == 0x224C60 || addr == 0x224B78 || addr == 0x231B00)
        return fight::Ret{1};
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

bool loader_outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, fight::Ret& ret) {
    ret = fight::Ret{};
    switch (addr) {
    case 0x223360: { // (sector in DATA.BIN, destination, bytes, mode); mode 0 reads to EE RAM
        if (n < 4 || a[3] != 0 || !g_disc)
            return true; // IOP memory (sound banks)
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
    case 0x228EA0:
    case 0x280620: // the cache flush
        return true;
    default:
        return false;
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

// The live main menu's outside: the launches become requests to the app (menus.md §2.1).
s32 g_launch = -1;   // 0x1DD7F8's game kind this frame, or -1
u32 g_launch_pads = 0; // and its pads: bit p for port p

fight::Ret main_menu_outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp) {
    if (addr == 0x1DD7F8) {
        g_launch = s32(a[0]);
        g_launch_pads = n > 1 ? a[1] : 1;
        return fight::Ret{};
    }
    if (fight::Ret r; loader_outside(ram, addr, a, n, r))
        return r;
    return menu_outside(ram, addr, a, n, f, nf, sp);
}

// The live select's outside (menus.md §8.4's list of what is not ported): the fighter files are
// always ready (the pictures are already in the capture), the ladder builders and the stage unlock
// checks do nothing, and the backdrop video ticks.
BackdropVideo* g_backdrop = nullptr;

fight::Ret select_outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp) {
    switch (addr) {
    case 0x2025C0: // the fighter file has arrived
    case 0x2025E0:
        return fight::Ret{1};
    case 0x1FE668: // 0x2272A0(0x80): the backdrop video's frame
        if (g_backdrop)
            g_backdrop->tick();
        return fight::Ret{};
    default:
        return menu_outside(ram, addr, a, n, f, nf, sp);
    }
}

// A capture next to the menu capture's folder: <menu>/../<name>/ee.bin, or the env override.
Bytes sibling_capture(const char* menu_path, const char* env, const char* name, u32 mode) {
    std::string sp;
    if (const char* s = std::getenv(env))
        sp = s;
    else {
        const std::string m = menu_path;
        const size_t k = m.find_last_of('/');
        const std::string dir = k == std::string::npos ? "." : m.substr(0, k);
        const size_t k2 = dir.find_last_of('/');
        sp = (k2 == std::string::npos ? std::string(".") : dir.substr(0, k2)) + "/" + name + "/ee.bin";
    }
    std::ifstream sf(sp, std::ios::binary);
    Bytes b(std::istreambuf_iterator<char>(sf), {});
    if (b.size() >= 0x2000000 && rd32(b, 0x357D38) == mode)
        return b;
    std::fprintf(stderr, "front: no %s capture at %s: its older screen stands in\n", name, sp.c_str());
    return {};
}

// The sub-state half of the loop tail 0x1978D0 alone, for the select: its mode changes still go to the app's
// screens, so the ported switch (fight/mode_switch.h) does not run there yet.
void swap_submode(std::span<u8> ram) {
    const u32 pending = rd32(ram, 0x357D48);
    if (pending == 0x1F)
        return;
    wr32(ram, 0x357D4C, rd32(ram, 0x357D44));
    wr32(ram, 0x357D44, pending);
    wr32(ram, 0x357D48, 0x1F);
}

// The loop tail (main_loop.md step 11) as far as the front end needs it: the mode and sub-state switch, then
// the read queue's pump.
void loop_tail(std::span<u8> ram) {
    fight::dispatch(ram, 0x1978D0, nullptr, 0);
    fight::dispatch(ram, 0x214CB8, nullptr, 0);
}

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

// The text queue (text.md §3.1): records from 0x1CD07A8 until a size of 0. The frame rewinds only the write
// pointer, so a capture still holds the last frame's records.
// The records from 0x1CD07A8 up to `end` (0x1CD07A0's pointer); with end = 0, up to a zero size (what a
// capture's drained queue still holds).
void draw_text_queue(std::span<const u8> ram, const TextPrinter& text, u32* px, int w, int h, u32 end = 0) {
    for (u32 r = 0x1CD07A8; r + 12 <= ram.size() && (end == 0 || r < end);) {
        const u32 size = rd16(ram, r);
        if (size == 0)
            break;
        std::string s;
        for (u32 i = r + 11; i < r + 2 * size && ram[i]; i++)
            s += char(ram[i]);
        text.draw(px, w, h, s16(rd16(ram, r + 2)), s16(rd16(ram, r + 4)), ram[r + 8], ram[r + 9], ram[r + 10], s);
        r += 2 * size;
    }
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
    text_.draw(fb.pixels(), fb.width(), fb.height(), 225, 44, 2, 6, 128, "STAGE 2");
    text_.draw(fb.pixels(), fb.width(), fb.height(), 133, 4, 1, 4, 128, "  00:27:38");
    text_.draw(fb.pixels(), fb.width(), fb.height(), 198, 209, 2, 16, 64, "GAME OVER");
    // One line per font family, plus the announcement style of hud.md §6.
    text_.draw(fb.pixels(), fb.width(), fb.height(), 8, 90, 1, 7, 128, "font1 abc XYZ 0123456789 %&!?");
    text_.draw(fb.pixels(), fb.width(), fb.height(), 8, 112, 3, 7, 128, "font3");
    text_.draw(fb.pixels(), fb.width(), fb.height(), 8, 160, 4, 7, 128, "font4");
    text_.draw(fb.pixels(), fb.width(), fb.height(), 8, 210, 5, 7, 128, "font5");
    text_.draw(fb.pixels(), fb.width(), fb.height(), 8, 240, 6, 7, 128, "font6 abc 0123456789");
    text_.draw(fb.pixels(), fb.width(), fb.height(), 8, 264, 7, 7, 128, "font7 abc 0123456789");
    text_.draw(fb.pixels(), fb.width(), fb.height(), 8, 292, 8, 7, 128, "font8 abc 0123456789");
    text_.draw_centred(fb.pixels(), fb.width(), fb.height(), 320, 344, 2, 10, 128, "ROUND 1", 1.0f);
    text_.draw_centred(fb.pixels(), fb.width(), fb.height(), 320, 392, 3, 7, 128, "FIGHT!", 1.5f);
    if (names_.size() == 25)
        text_.draw(fb.pixels(), fb.width(), fb.height(), 8, 424, 1, 7, 128,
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
        seed_.assign(0x2000000, 0);
        g_disc = &eng.vfs().disc();
        fight::dispatch_set_outside(main_menu_outside);
        fight::dispatch_set_sp(0x01FFFF00);
        if (!fight::boot_ram(seed_, eng.vfs().disc().boot_elf(), fight::hook_call_f, 2, err))
            return false;
        // The memory card's part (saves.md §5.2): an imported card's options, applied as after a load.
        if (eng.progress_imported()) {
            std::copy_n(eng.progress(), 0x88, seed_.begin() + 0x36C2B8);
            fight::dispatch(seed_, 0x1E1F98, nullptr, 0);
        }
        seed_[0x36C2EE] = 1; // the first-run difficulty choice counts as made: its screen isn't drawn yet
        loop_tail(seed_); // takes the pending mode
        live_menu_ = true;
        menu_seed_ = seed_;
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
    if ((seed_mode == 2 || seed_mode == 3 || seed_mode == 6) && !std::getenv("T4R_MENU_STATIC") && !std::getenv("T4R_MENU_RUN")) {
        live_menu_ = true;
        if (seed_mode == 2)
            menu_seed_ = seed_;
        else if (seed_mode == 6)
            select_seed_ = seed_;
        if (seed_mode == 2) { // the select's capture, for that entry; the options load from the disc
            select_seed_ = sibling_capture(path, "T4R_SELECT_SEED", "character_select", 6);
            if (std::getenv("T4R_MENU_RELOAD")) { // the menu too: back to its first sub-state, no layouts
                forget_layouts(seed_);
                wr32(seed_, 0x357D44, 0);
                menu_seed_ = seed_;
            }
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
            } else
                enter(select_seed_);
            away_ = false;
        }
        // One frame of the original's loop: the pads, the mode's handler, then the loop tail's swap.
        fight::input_frame(ram_, pad_game_raw(eng.pad_held(), eng.pad_state().lx, eng.pad_state().ly), 0);
        fight::dispatch_set_sp(0x01FFFF00);
        std::string err;
        g_disc = &eng.vfs().disc();
        const u32 mode = rd32(ram_, 0x357D38);
        if (mode == 2 || mode == 3) { // the resource servicer (main_loop.md step 9)
            if (!layouts_settled(ram_)) { // the pictures at those addresses are about to change
                lists_ = FrontLists{};
                layout_ = LayoutRaster{};
            }
            fight::dispatch_set_outside(main_menu_outside);
            fight::dispatch(ram_, 0x203E00, nullptr, 0);
        }
        if (mode == 3) {
            wr32(ram_, 0x1CD07A0, 0x1CD07A8); // the text queue: page 0's update prints the help into it
            fight::dispatch(ram_, 0x1E1A20, nullptr, 0);
            if (rd32(ram_, 0x357D3C) == 2 && menu_seed_.empty()) // an options capture alone: no menu data
                wr32(ram_, 0x357D3C, 0xE), wr32(ram_, 0x357D48, 2);
            loop_tail(ram_);
            const u32 sub = rd32(ram_, 0x357D44);
            if (rd32(ram_, 0x357D38) == 3 && sub >= 3 && sub <= 8) { // a sub-page: the older page stands in
                wr32(ram_, 0x357D44, 2);
                auto s = std::make_unique<OptionsScreen>();
                if (s->init(eng, err)) {
                    s->open_page(int(sub) - 2);
                    eng.push_screen(std::move(s)); // the options resume when it closes
                }
            }
        } else if (mode == 6) {
            g_backdrop = &backdrop_;
            wr32(ram_, kPacketPtr1, kPacketStart1); // packet buffer 1 starts empty each frame
            fight::dispatch_set_outside(select_outside);
            fight::dispatch(ram_, 0x1E4A68, nullptr, 0);
            g_backdrop = nullptr;
            swap_submode(ram_);
            if (rd32(ram_, 0x357D3C) == 4) { // 0x197888(4, 0): the fight, with the picks
                wr32(ram_, 0x357D3C, 0xE);
                auto s = std::make_unique<ModeScreen>();
                if (s->init_preselected(eng, int(rd32(ram_, 0x2A8BF8)), select_picks(ram_), err)) {
                    eng.push_screen(std::move(s));
                    away_ = true;
                } else {
                    std::fprintf(stderr, "front: fight: %s\n", err.c_str());
                }
            }
        } else {
            g_launch = -1;
            fight::dispatch(ram_, 0x1E0AA0, nullptr, 0);
            // Options is entered by the game's own switch. The title (the idle return to attract) and
            // THEATER are not live yet: stay on the menu.
            if (const u32 to = rd32(ram_, 0x357D3C); to != 0xE && to != 3) {
                wr32(ram_, 0x357D3C, 0xE);
                wr32(ram_, 0x357D48, 7);
                wr32(ram_, 0x356008, 0);
            }
            loop_tail(ram_);
            if (g_launch >= 0 && g_launch != 9 && !select_seed_.empty()) {
                // The ported select, entered as the game enters it: the kind, the playing ports, and
                // each player back to state 0 (§8.3), which sets the picks for the kind.
                // What 0x1DD7F8 sets for the select (modes.md): the kind, the team flag cleared, and per
                // port 0x357D7C = 1 and 0x357D84 = playing (its pads bit; VS plays both).
                Bytes sel = select_seed_;
                wr32(sel, 0x2A8BF8, u32(g_launch));
                sel[0x2A8C06] = 0;
                const u32 pads = g_launch == 3 ? 3u : g_launch_pads;
                for (u32 p = 0; p < 2; p++) {
                    wr32(sel, 0x357D7C + 4 * p, 1);
                    wr32(sel, 0x357D84 + 4 * p, (pads >> p) & 1);
                }
                for (u32 i = 0; i < 2; i++) {
                    sel[0x36C340 + 0x68 * i + 0x20] = 0;
                    sel[0x36C340 + 0x68 * i + 0x21] = 0;
                }
                enter(sel);
            } else if (g_launch >= 0 && g_launch != 9) { // no select capture: the older screens
                auto s = std::make_unique<ModeScreen>();
                if (s->init(eng, g_launch, err)) {
                    eng.push_screen(std::move(s));
                    away_ = true;
                } else {
                    std::fprintf(stderr, "front: mode %d: %s\n", g_launch, err.c_str());
                }
            }
            if (g_launch == 9)
                away_ = true; // TEKKEN FORCE is not wired: come back to the menu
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
    if (menu) {
        if (mode_now == 2) // the text queue starts empty: the main menu's help box prints into it
            wr32(ram, 0x1CD07A0, 0x1CD07A8);
        fight::dispatch_set_outside(menu_outside);
        fight::dispatch_set_sp(0x01FFFF00);
        fight::layout_set_sink(&gs);
        // 0x27FDE8's draw by mode: the main menu, or the options page (table 0x32DC80; page 0 only).
        if (mode_now == 2)
            fight::dispatch(ram, 0x27D310, nullptr, 0);
        else if (rd32(ram, 0x3576AC) == 2)
            fight::dispatch(ram, 0x273C98, nullptr, 0);
        fight::layout_set_sink(nullptr);
    }
    std::vector<u32> px(640 * 448, rgba(0, 0, 0));
    layout_.begin_frame(640, 448);
    layout_.draw(ram, gs, px.data(), 640, 448);
    // 0x250988 by mode: the title (1) draws the video then its overlay 0x1F03B8; the select screen (6)
    // the video then the lists.
    backdrop_.draw(ram, px.data(), 640, 448);
    if (rd32(ram, 0x357D38) == 1)
        lists_.draw_title_and_reset(ram, px.data(), 640, 448);
    else
        lists_.draw_and_reset(ram, px.data(), 640, 448);
    // The direct glyph packets (the timer digits) go over the lists. The static view draws the
    // capture's own buffer; the run, what the ported code wrote this frame.
    if (have_text_ && menu) // what the menu printed this frame
        draw_text_queue(ram, text_, px.data(), 640, 448, rd32(ram, 0x1CD07A0));
    else if (have_text_ && !run_ && !live_menu_) // the static view: the capture's queued text (the printer's draw, 0x22B6A0)
        draw_text_queue(ram, text_, px.data(), 640, 448);
    if (have_text_)
        draw_glyph_packets(ram, kPacketStart1, rd32(ram, kPacketPtr1), text_, px.data(), 640, 448);
    for (int y = 0; y < fb.height(); y++)
        for (int x = 0; x < fb.width(); x++)
            fb.pixels()[size_t(y) * fb.width() + x] = px[size_t(y * 448 / fb.height()) * 640 + x * 640 / fb.width()];
    if (const char* dir = std::getenv("T4R_FRAME_DIR")) {
        char name[32];
        std::snprintf(name, sizeof name, "/f%04d.png", frame_);
        write_png(std::string(dir) + name, fb.width(), fb.height(), fb.pixels());
    }
    ++frame_;
    if (const char* path = std::getenv("T4R_FRONT_DUMP"); path && live_menu_) // the RAM, for comparisons
        std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(ram_.data()), std::streamsize(ram_.size()));
}

} // namespace t4r
