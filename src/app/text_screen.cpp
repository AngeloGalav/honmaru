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
#include "disc/elf.h"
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
    static std::vector<u32> seen;
    if (std::find(seen.begin(), seen.end(), addr) == seen.end()) {
        seen.push_back(addr);
        std::fprintf(stderr, "front: no port for 0x%06X (returns 0)\n", addr);
    }
    return fight::Ret{};
}

// The live main menu's outside: the launches become requests to the app (menus.md §2.1).
s32 g_launch = -1;   // 0x1DD7F8's game kind this frame, or -1
u32 g_launch_pads = 0; // and its pads: bit p for port p
bool g_attract = false; // 0x196F60: the idle return to attract

fight::Ret main_menu_outside(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp) {
    if (addr == 0x1DD7F8) {
        g_launch = s32(a[0]);
        g_launch_pads = n > 1 ? a[1] : 1;
        return fight::Ret{};
    }
    if (addr == 0x196F60) {
        g_attract = true;
        return fight::Ret{};
    }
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

// Stand-in for the sub-state half of the loop tail 0x1978D0 (main_loop.md: the pending sub at
// 0x357D48 becomes current, the old one previous, sentinel 0x1F). The routine itself is not ported.
void swap_submode(std::span<u8> ram) {
    const u32 pending = rd32(ram, 0x357D48);
    if (pending == 0x1F)
        return;
    wr32(ram, 0x357D4C, rd32(ram, 0x357D44));
    wr32(ram, 0x357D44, pending);
    wr32(ram, 0x357D48, 0x1F);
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
    if (!path) {
        err = "--screen front needs T4R_MENU_SEED=<ee.bin> (a capture's EE RAM)";
        return false;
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
    if ((seed_mode == 2 || seed_mode == 6) && !std::getenv("T4R_MENU_STATIC") && !std::getenv("T4R_MENU_RUN")) {
        live_menu_ = true;
        if (seed_mode == 2)
            menu_seed_ = seed_;
        else
            select_seed_ = seed_;
        if (seed_mode == 2) { // the select capture, for the fight modes
            std::string sp;
            if (const char* s = std::getenv("T4R_SELECT_SEED"))
                sp = s;
            else {
                std::string m = path;
                const size_t k = m.find_last_of('/');
                const std::string dir = k == std::string::npos ? "." : m.substr(0, k);
                const size_t k2 = dir.find_last_of('/');
                sp = (k2 == std::string::npos ? std::string(".") : dir.substr(0, k2)) + "/character_select/ee.bin";
            }
            std::ifstream sf(sp, std::ios::binary);
            Bytes sel(std::istreambuf_iterator<char>(sf), {});
            if (sel.size() >= 0x2000000 && rd32(sel, 0x357D38) == 6)
                select_seed_ = std::move(sel);
            else
                std::fprintf(stderr, "front: no select capture at %s: the fight modes use the older select\n", sp.c_str());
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
    lists_ = FrontLists{}; // its pictures are cached by RAM address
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
            enter(menu_seed_.empty() ? select_seed_ : menu_seed_);
            away_ = false;
        }
        // One frame of the original's loop: the pads, the mode's handler, then the loop tail's swap.
        fight::input_frame(ram_, pad_game_raw(eng.pad_held(), eng.pad_state().lx, eng.pad_state().ly), 0);
        fight::dispatch_set_sp(0x01FFFF00);
        std::string err;
        if (rd32(ram_, 0x357D38) == 6) {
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
            g_attract = false;
            fight::dispatch_set_outside(main_menu_outside);
            fight::dispatch(ram_, 0x1E0AA0, nullptr, 0);
            swap_submode(ram_);
            if (g_attract) { // no attract loop yet: stay on the menu
                wr32(ram_, 0x357D44, 7);
                wr32(ram_, 0x356008, 0);
            }
            const u32 pending_mode = rd32(ram_, 0x357D3C);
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
            } else if (pending_mode == 3) { // OPTIONS
                wr32(ram_, 0x357D3C, 0xE);
                auto s = std::make_unique<OptionsScreen>();
                if (s->init(eng, err)) {
                    eng.push_screen(std::move(s));
                    away_ = true;
                }
            } else if (pending_mode != 0xE) { // THEATER and the rest: not reachable yet
                wr32(ram_, 0x357D3C, 0xE);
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
    const bool menu = rd32(ram, 0x357D38) == 2;
    if (menu) {
        wr32(ram, 0x1CD07A0, 0x1CD07A8); // the text queue starts empty: the help box prints into it
        fight::dispatch_set_outside(menu_outside);
        fight::dispatch_set_sp(0x01FFFF00);
        fight::layout_set_sink(&gs);
        fight::dispatch(ram, 0x27D310, nullptr, 0);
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
}

} // namespace t4r
