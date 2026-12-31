#include "game/game.h"

#include <utility>
#include <chrono>
#include <algorithm>
#include <cstdio>

#include "base/ee_float.h"
#include "base/rounding.h"
#include "disc/elf.h"
#include "fight/draw_nodes.h"
#include "fight/boot.h"
#include "fight/camera_view.h"
#include "fight/dispatch.h"
#include "fight/fight_load.h"
#include "fight/effect_nodes.h"
#include "fight/fight_end.h"
#include "fight/layout2d.h"
#include "fight/main_loop.h"
#include "fight/move_list.h"
#include "fight/rig_frame.h"
#include "fight/second_pose.h"
#include "fight/select_draw.h"
#include "game/outside.h"
#include "platform/side.h"
#include "game/save_words.h"
#include "game/texts.h"
#include "scene/gs_sprites.h"

namespace t4r {

namespace {

constexpr u32 kMode = 0x357D38, kNextMode = 0x357D3C, kState = 0x357D44, kKind = 0x2A8BF8;
constexpr u32 kTexts = 0x1CD07A8, kTextsEnd = 0x1CD07A0;
constexpr u32 kPanelsEnd = 0x1D40E88, kPanelsEmpty = 0x21D00E80;
constexpr u32 kStack = 0x01FFFF00;

// The front end's layout slots (99-0x6A) are all settled: loaded or empty.
bool layouts_settled(std::span<const u8> ram) {
    for (u32 slot = 99; slot <= 0x6A; slot++)
        if (const u32 st = rd32(ram, 0x2C1148 + 0x54 * slot + 0x1C); st != 3 && st != 4)
            return false;
    return true;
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

} // namespace

Game::~Game() { settle(), reach = {}; }

void Game::load_font() {
    const Bytes program = disc_.boot_elf(); // outlives the ElfImage, which borrows it
    ElfImage elf;
    std::string err;
    have_text_ = elf.load(program, err) && text_.load_program(elf, err) && text_.load_record1(disc_.read_record_decompressed(1), err);
    if (!have_text_)
        std::fprintf(stderr, "game: no fonts (%s)\n", err.c_str());
}

// The game's own start, from the disc.
bool Game::start(std::string& err, u32 mode) {
    const ee::Chopping chopping;
    load_font();
    if (std::string serr; !sound_.ok() && !sound_.load(disc_, serr))
        std::fprintf(stderr, "game: no sound (%s)\n", serr.c_str());
    loads_.forget(); // of the RAM before
    save_words_ = {};
    settle(); // no helper is in the old memory
    if (picture_)
        picture_->prepare_none();
    ram_.assign(0x2000000, 0);
    reach = {&disc_, &sound_, &card_, nullptr, &loads_};
    fight::dispatch_set_outside(main_menu_outside);
    fight::dispatch_set_sp(kStack);
    if (!fight::boot_ram(ram_, disc_.boot_elf(), fight::hook_call_f, mode, err))
        return false;
    if (mode != kStart)
        ram_[0x36C2EE] = 1; // without the first start's question
    loop_tail(ram_);        // takes the pending mode
    const auto starts = [&](u32 m) { return rd32(ram_, kMode) == m || rd32(ram_, kNextMode) == m; };
    if (!starts(0) && !starts(5))
        wr32(ram_, 0x357D94, 0); // the notice says the resident files are in: without it, here
    enter();
    return true;
}

bool Game::start_from(Bytes ram, ByteSpan gs, std::string& err) {
    if (ram.size() != 0x2000000) {
        err = "not an image of the 32 MB RAM";
        return false;
    }
    load_font();
    if (std::string serr; !sound_.ok() && !sound_.load(disc_, serr))
        std::fprintf(stderr, "game: no sound (%s)\n", serr.c_str());
    loads_.forget(); // of the RAM before
    save_words_ = {};
    settle();
    if (picture_)
        picture_->prepare_none();
    ram_ = std::move(ram);
    picture_ = std::make_unique<GamePicture>(on_.workers(), on_.painter());
    if (!picture_->restore(gs)) // its textures were sent long ago
        std::fprintf(stderr, "game: no GS state: the stage has no textures\n");
    enter();
    return true;
}

void Game::enter() {
    forget_pictures();
    backdrop_ = BackdropVideo{};
    if (mode() != 6)
        return;
    if (std::string err; backdrop_.load(ram_, 6, err))
        backdrop_.start();
    else
        std::fprintf(stderr, "game: no backdrop video (%s)\n", err.c_str());
    reset_select_entrance(ram_);
}

void Game::forget_pictures() { // they are kept by their RAM address
    lists_ = FrontLists{};
    layout_ = LayoutRaster{};
}

void Game::settle() { fight::first_chains_over(), fight::stage_ahead_drop(), fight::cloth_over(), fight::nodes_over(); }

// One frame of the original's loop: the pads, the mode's handler, then the loop's tail.
void Game::step(u32 pad, std::optional<u32> second) {
    const ee::Chopping chopping;
    fight::first_chains_over(), fight::stage_ahead_drop(), fight::nodes_over(); // of a frame that was not drawn at all
    // In a fight the cloth of a frame that was not drawn may still be at a helper; the frame's own steps wait where they need it.
    if (mode() != 4 || rd32(ram_, kState) != 13)
        settle();
    side().helpers(on_.helper(), on_.second_helper(), on_.second_takes(), on_.cloth_first()), side().hurry(Side::kCloth);
    if (picture_ && (mode() != 4 || rd32(ram_, kState) < 6)) // no fight comes of the VS screen: what it was to be made of may go
        picture_->prepare_none();
    constexpr u32 kHeldMost = 600; // pictures
    held_ = picture_ && picture_->preparing() ? held_ + 1 : 0;
    fight::vs_held = held_ > 0 && held_ < kHeldMost;
    fight::cloth_later([](gs::MovingModel& to, ByteSpan ram, u32 at) { to.read_twice(ram, at); });
    // The pad driver's records of the two ports (input.md): a DualShock 2, or zeros on an empty port.
    for (const u32 port : {0u, 1u}) {
        const u32 to = 0x1CC9C80 + 0x14 * port;
        const bool there = port == 0 || second;
        for (u32 k = 0; const u32 v : {0x30u, 0x73u, 6u, 2u})
            wr32(ram_, to + 4 * k++, there ? v : 0);
        wr16(ram_, to + 0x10, u16(port == 0 ? pad : second.value_or(0)));
    }
    reach = {&disc_, &sound_, &card_, nullptr, &loads_};
    wr32(ram_, kPanelsEnd, kPanelsEmpty); // packet list 2, the boxes' panels, starts empty each frame
    sound_.ensure_started(ram_);
    const u32 now = mode();
    if (now != shown_mode_) {
        shown_mode_ = now;
        forget_pictures();
        menu_.leave();
        if (now != 6)
            backdrop_ = BackdropVideo{};
    }
    if (!layouts_settled(ram_)) // the pictures at those addresses are about to change
        forget_pictures();
    // The loop's steps before the mode's handler, with the resource servicer (main_loop.md).
    fight::dispatch_set_sp(kStack);
    fight::dispatch_set_outside(main_menu_outside);
    fight::main_loop_head(ram_, fight::hook_call_f, pad, second.value_or(0));
    reword_saves(ram_, save_words_, loads_.reads());
    fight::endless_select = on_.endless_select();
    if (constexpr u32 kSelectTime = 0x36C410 + 8; fight::endless_select && (now == 6 || now == 7) && rd32(ram_, kSelectTime) != 0)
        wr32(ram_, kSelectTime, 0x708); // both selects count it down
    // A replay has the buttons alone, so it wants the sums it was played with: a byte of its header that the game never uses says which. It goes to
    // the card with the rest. While one plays the header is the replay's, and else the fight's own.
    constexpr u32 kSums = 0x357DC0 + 0x44; // between the date and the time
    constexpr u8 kFast = 0x46;
    const bool replay = rd32(ram_, 0x2AC868) != 0;
    if (const bool fast = replay ? ram_[kSums] == kFast : on_.fast_math(); fast != ee::loose()) {
        settle(); // no helper is in the middle of something
        if (picture_)
            picture_->prepare_pause();
        ee::set_loose(fast);
    }
    if (!replay && (ee::loose() || ram_[kSums] == kFast)) // (never written to but for this)
        ram_[kSums] = ee::loose() ? kFast : 0;
    if (before_handler)
        before_handler(*this);
    wr32(ram_, kTextsEnd, kTexts); // the text queue, empty each frame: the handler and the draws print into it
    switch (now) {
    case 0: case 1: case 5: case 7: case 9: case 11: case 12: case 13:
        // the start with the memory card, the logo, the notice, the quick select, the end of the game, the records, the results, the Theater
        reach.backdrop = &backdrop_;
        wr32(ram_, kPacketPtr1, kPacketStart1); // packet buffer 1 starts empty each frame
        fight::dispatch_set_outside(select_outside);
        fight::main_loop_mode(ram_, fight::hook_call_f);
        fight::dispatch_set_outside(main_menu_outside);
        break;
    case 3: // the options
        if (!menu_.frame(ram_, kStack))
            fight::dispatch(ram_, 0x1E1A20, nullptr, 0);
        break;
    case 4: {
        const u32 state = rd32(ram_, kState);
        // A story's scene waits for its files (state 27), on the console longer than the announcer takes for the fighter's name.
        // Here they are there at once: the name's end would count as the end of the first picture's voice, which then never starts.
        if (state == 27 && waited_ < 240 && sound_.speaking(1)) {
            waited_++;
            break;
        }
        waited_ = 0;
        if (state != 13)
            settle();
        fight::cloth_older();
        fight::main_loop_mode(ram_, fight::hook_call_f);
        fight::cloth_older_over();
        if (after_fight)
            after_fight(*this, state);
        break;
    }
    case 6: // the select
        reach.backdrop = &backdrop_;
        wr32(ram_, kPacketPtr1, kPacketStart1);
        fight::dispatch_set_outside(select_outside);
        fight::dispatch(ram_, 0x1E4A68, nullptr, 0);
        fight::dispatch_set_outside(main_menu_outside);
        break;
    case 8: // a film: ours plays it, then the game goes where it asked
        if (rd32(ram_, 0x1CCAB40) == 1) {
            start_film();
            return;
        }
        if (film_how_ == 2) // player 1's Start, for the loop's tail
            wr32(ram_, 0x357870, 1), wr32(ram_, 0x357868, 1);
        fight::film_over(ram_, fight::hook_call_f, film_how_);
        break;
    default: fight::dispatch(ram_, 0x1E0AA0, nullptr, 0); break; // the main menu
    }
    reach.backdrop = nullptr;
    loop_tail(ram_);
}

void Game::start_film() {
    wr32(ram_, 0x1CCAB40, 4);
    film_how_ = 0;
    sound_.film();
    const u32 which = rd32(ram_, 0x1CCABA8);
    film_first_ = s16(rd16(ram_, 0x31D690 + 16 * which + 4));
    auto film = std::make_unique<Film>();
    if (std::string err; film->open(on_, disc_, int(which), err))
        film_ = std::move(film);
    else
        std::fprintf(stderr, "game: film %u: %s\n", which, err.c_str());
}

// The film's picture, then its captions (0x229710, text.md §9), which the console lays over it at the display.
Game::Shown Game::film_frame() {
    const bool fresh = film_->step();
    if (!on_.painter())
        film_->draw(px_.data());
    wr32(ram_, kPanelsEnd, kPanelsEmpty);
    wr32(ram_, kTextsEnd, kTexts);
    const u32 picture = u32(film_first_ + film_->picture());
    fight::dispatch_set_sp(kStack);
    fight::dispatch_set_outside(main_menu_outside);
    fight::dispatch(ram_, 0x229710, &picture, 1);
    gs::Painter* const painter = on_.painter();
    Canvas cv = painter ? Canvas(*painter) : Canvas(px_.data(), kWidth, kHeight);
    if (painter) {
        cv.narrow = std::min(4.0f / 3 / on_.shape(), 1.0f);
        if (fresh || !film_picture_)
            film_picture_ = film_->take();
        const double cut = on_.cut_films() ? kHeight * 16 / 8.0 : 0;
        Canvas whole = cv;
        whole.whole = true;
        whole.sprite(cv.state(film_picture_, {.linear = true}), {.x = 0, .y = 0, .u = 0, .v = cut}, {.x = kWidth * 16, .y = kHeight * 16, .u = kWidth * 16.0, .v = kHeight * 16 - cut});
    }
    if (have_text_)
        draw_text_queue(ram_, text_, cv, rd32(ram_, kTextsEnd));
    return painter ? Shown{.painted = true} : Shown{.pixels = px_.data()};
}

// The way out of a mode is Select pressed while Start is held (0x1DDF80, input.md §1). The other way round did nothing, and on the
// select screen Start alone picks a fighter first. Whichever comes first here, the game sees both go down together.
u32 Game::quit_chord(u32 pad, bool& held) {
    constexpr u32 kSelect = 0x100, kStartButton = 0x800, kBoth = kSelect | kStartButton;
    const bool both = (pad & kBoth) == kBoth;
    const bool now = both && !held;
    held = both;
    return now ? pad & ~kBoth : pad; // a frame without either, then both
}

Game::Shown Game::frame(u32 pad, std::optional<u32> second, bool seen) {
    pad = quit_chord(pad, chord_[0]);
    if (second)
        second = quit_chord(*second, chord_[1]);
    const u32 pressed = pad & ~last_pad_, pressed2 = second.value_or(0) & ~last_second_;
    last_pad_ = pad, last_second_ = second.value_or(0);
    px_.resize(size_t(kWidth) * kHeight);
    if (film_) {
        constexpr int kSkipDelay = 20; // mpeg2_fmv.md §4
        if (film_->over() || (film_->fields() >= kSkipDelay && (film_how_ = fight::film_skips(ram_, pressed, pressed2)) != 0)) {
            film_.reset();
            film_picture_.reset();
        } else {
            return film_frame();
        }
    }
    // The stages' camera takes in more at the sides of a wide picture; the story's pictures were painted for the console's.
    const float shape = on_.painter() ? on_.shape() : 4.0f / 3;
    narrow_ = shape > 4.0f / 3 ? 4.0f / 3 / shape : 1;
    fight::wide_x = narrow_;
    using Clock = std::chrono::steady_clock;
    const auto us = [](Clock::time_point a, Clock::time_point b) { return u32(std::chrono::duration_cast<std::chrono::microseconds>(b - a).count()); };
    const auto t0 = Clock::now();
    step(pad, second);
    auto t1 = Clock::now();
    spent_.step += us(t0, t1);
    if (!on_.painter() || mode() == 8) // a painter has a picture of its own
        std::fill(px_.begin(), px_.end(), 0xFF000000);
    if (mode() == 8) { // the film's own picture comes next
        ++frame_;
        return {.pixels = px_.data()};
    }
    if (!seen && pass()) {
        spent_.draw += us(t1, Clock::now());
        ++frame_;
        wr32(ram_, 0x2D6C40, 0); // as below
        return {.unseen = true};
    }
    if (const u32 state = rd32(ram_, kState); mode() == 4 && state >= 10 && state != 0x17) { // with the scene: before all of the drawing
        on_.before_draw();
        const auto from = std::exchange(t1, Clock::now());
        spent_.held += us(from, t1);
    }
    gs::Painter* const painter = on_.painter();
    Canvas cv = painter ? Canvas(*painter) : Canvas(px_.data(), kWidth, kHeight);
    cv.narrow = narrow_;
    cv.bars = narrow_ != 1 && on_.wide_bars() && HudLists::has_bars(ram_);
    draw(cv);
    spent_.draw += us(t1, Clock::now());
    ++frame_;
    wr32(ram_, 0x2D6C40, 0); // the story scene's draw 0x249A68 clears its flag every frame, in the frames drawn without it too

    // The loop's tail may have switched the mode already: this frame is still the old one's.
    Shown shown{.again = mode() != shown_mode_};
    // The fade, over everything: the loop's next head draws it (0x250DA8, 0x250AC0) and steps it.
    const int fade = rd32(ram_, 0x1CE6610) == 1 ? std::clamp(ee::to_int(rd32(ram_, 0x1CE6614)), 0, 0x80) : 0;
    const u8* const tone = ram_.data() + 0x1CE6624;
    if (painter) {
        shown.painted = true;
        for (size_t k = 0; k < 3; k++)
            shown.fade[k] = float(tone[k]) / 255;
        shown.fade_amount = float(fade) / 128;
        return shown;
    }
    if (shown.again && last_px_.size() == px_.size())
        px_ = last_px_;
    else
        last_px_ = px_;
    if (fade > 0)
        for (u32& p : px_) {
            u32 v = 0xFF000000;
            for (int k = 0; k < 3; k++) {
                const int d = int(p >> (8 * k) & 0xFF);
                v |= u32(std::clamp(((int(tone[k]) - d) * fade >> 7) + d, 0, 255)) << (8 * k);
            }
            p = v;
        }
    shown.pixels = px_.data();
    return shown;
}

Game::Spent Game::spent() {
    Spent s = std::exchange(spent_, {});
    if (picture_)
        s.lists = std::exchange(picture_->spent.lists, 0), s.geometry = picture_->spent.geometry.exchange(0);
    return s;
}

// The 2D layouts of a mode, written by its draw routines (0x27FDE8 by mode, layout2d.md §3).
void Game::collect(std::vector<fight::LayoutGsCmd>& gs, std::initializer_list<u32> draws) {
    fight::dispatch_set_outside(menu_outside);
    fight::dispatch_set_sp(kStack);
    fight::layout_set_sink(&gs);
    for (const u32 draw : draws)
        fight::dispatch(ram_, draw, nullptr, 0);
    fight::layout_set_sink(nullptr);
}

void Game::collect_fight(std::vector<fight::LayoutGsCmd>& gs, u32 kind) {
    if (kind == 7)
        collect(gs, {0x262640, 0x24C6F0, 0x24DDD0, 0x26F310});
    else if (kind == 8)
        collect(gs, {0x262640, 0x24C6F0, 0x2723C8, 0x24EF20});
    else
        collect(gs, {0x262640, 0x24C6F0, 0x2723C8});
}

// A story's painting is up: in the story, or in the Theater (states 0x17 to 0x1A), where 0x249A68 goes by its own flag alone.
bool Game::story_scene() const {
    return mode() == 4 ? rd32(ram_, kState) == 28 : mode() == 13 && rd32(ram_, 0x2D6C1C) != 0 && rd32(ram_, 0x2D6C40) != 0;
}

void Game::prepare_scene(const Canvas& cv) {
    if (!picture_)
        picture_ = std::make_unique<GamePicture>(on_.workers(), cv.painter());
    picture_->prepare(ram_, cv);
}

void Game::draw_scene(const Canvas& cv) {
    if (!picture_)
        picture_ = std::make_unique<GamePicture>(on_.workers(), cv.painter());
    picture_->timed = time_picture;
    picture_->helped = on_.helper() || on_.second_helper();
    picture_->wide = on_.wide_stories() || !story_scene();
    fight::dispatch_set_outside(main_menu_outside);
    picture_->draw(ram_, cv);
}

bool Game::pass() {
    const u32 state = rd32(ram_, kState);
    // A fight as it is drawn below: no story scene, no heading, no change of mode.
    if (!on_.painter() || !picture_ || mode() != 4 || shown_mode_ != 4 || state < 10 || state == 0x17 || state == 28)
        return false;
    picture_->helped = on_.helper() || on_.second_helper();
    fight::dispatch_set_outside(main_menu_outside);
    if (!picture_->pass(ram_))
        return false;
    ++picture_frame;
    HudLists::reset(ram_);
    std::vector<fight::LayoutGsCmd>& gs = layouts_; // the pause menu's steps are in its drawing
    gs.clear();
    collect_fight(gs, rd32(ram_, kKind));
    fight::icons_empty(ram_);
    if (constexpr u32 kFontsSlot = 0x4B; fight::dispatch(ram_, 0x201A88, &kFontsSlot, 1).v0 != 0)
        fight::dispatch(ram_, 0x1EF390, nullptr, 0);
    return true;
}

void Game::draw(const Canvas& cv) {
    std::vector<fight::LayoutGsCmd>& gs = layouts_;
    gs.clear();
    bool saves = false; // the options' page of the saves
    const bool story = story_scene(); // drawing it takes its flag away
    const u32 now = mode(), state = rd32(ram_, kState), kind = rd32(ram_, kKind);
    if (picture_ && (now != 4 || state < 6)) // no fight came of a VS screen
        picture_->prepare_none();
    const auto texts = [&] {
        if (have_text_)
            draw_panels(ram_, cv), draw_text_queue(ram_, text_, cv, rd32(ram_, kTextsEnd), story && on_.wide_stories());
    };
    if (now == 7 || now == 12 || now == 13) {
        fight::dispatch_set_outside(menu_outside);
        fight::dispatch_set_sp(kStack);
        fight::layout_set_sink(&gs);
        const u32 layouts = 1, printed = 0;
        fight::dispatch(ram_, now == 7 ? 0x27F9A8 : now == 12 ? 0x26D430 : 0x213930, &layouts, 1);
        if (now == 13) // its texts, which the loop's tail prints
            fight::dispatch(ram_, 0x213930, &printed, 1);
        fight::layout_set_sink(nullptr);
    } else if (now == 2) {
        collect(gs, {0x27D8B0, 0x27D310, 0x27D000, 0x2723C8});
    } else if (now == 3) {
        static constexpr u32 kPages[7] = {0x273C98, 0x274A68, 0x275518, 0x2772C0, 0x278C20, 0x275D28, 0x277B80};
        if (menu_.up()) {
            fight::dispatch_set_outside(menu_outside);
            fight::dispatch_set_sp(kStack);
            fight::layout_set_sink(&gs);
            menu_.draw_objects(ram_);
            fight::layout_set_sink(nullptr);
        } else if (const u32 page = rd32(ram_, 0x3576AC); page >= 2 && page <= 8) {
            fight::dispatch_set_outside(menu_outside);
            saves = page == 8 && menu_.rename_saves(ram_);
            collect(gs, {kPages[page - 2]});
        }
    }
    ++picture_frame;
    if (!cv.painter())
        layout_.begin_frame(kWidth, kHeight);
    layout_.draw(ram_, gs, cv);
    menu_.draw(ram_, cv);
    if (saves)
        menu_.draw_saves(cv);
    // 0x250988 by mode: the video, then what is over it.
    Canvas behind = cv; // from side to side of a wide picture too: on the console it begins a pixel after the screen does
    if (narrow_ != 1)
        behind.way = {642 / 640.0f, -1.5f};
    backdrop_.draw(ram_, behind);
    switch (now) {
    case 4:
        if (state == 28) { // a story scene: its pictures and subtitles
            draw_scene(cv);
            texts();
        } else if ((state >= 6 && state <= 8) || state == 0x17) {
            texts(); // the heading, which 0x22B6A0 draws before the lists: the backdrop darkens it
            lists_.draw_vs_and_reset(ram_, cv);
            prepare_scene(cv);
        } else if (state >= 10) {
            draw_scene(cv);
            hud_.draw_and_reset(ram_, cv);
            gs.clear(); // Tekken Force's panel, the pause menu and the questions; practice has its own, training its table of times
            collect_fight(gs, kind);
            Canvas panel = cv;
            panel.bars = narrow_ != 1 && on_.wide_bars() && kind == 9 && state == 13;
            layout_.draw(ram_, gs, panel);
            // Under the names after Tekken Force's last stage: black that clears slowly (0x2515D8, tekken_force.md §6.4).
            const u32 names = rd32(ram_, 0x1D83E28);
            if (const int light = names >= 1 && names <= 5 ? 0 : rd32(ram_, 0x2D8790) == 1 ? 0x80 - ee::to_int(rd32(ram_, 0x2D8794)) : 0x80;
                kind == 9 && light < 0x80) {
                if (cv.painter())
                    cv.rect(0, 0, kWidth, kHeight, u32(std::max(light, 0)) << 24, Canvas::Rule::blended(0x89)); // the picture times the light
                else
                    for (u32& p : px_)
                        p = 0xFF000000 | u32(int(p & 0xFF) * light >> 7) | u32(int(p >> 8 & 0xFF) * light >> 7) << 8 | u32(int(p >> 16 & 0xFF) * light >> 7) << 16;
            }
            texts();
        }
        break;
    case 11: // the records over their stage
        if (state >= 2 && state < 5)
            draw_scene(cv);
        texts();
        lists_.draw_records_and_reset(ram_, cv);
        break;
    case 1: case 5: { // the logos are pictures as wide as the screen
        Canvas middle = cv;
        middle.middle = true;
        lists_.draw_title_and_reset(ram_, middle);
        break;
    }
    case 9: lists_.draw_ending_and_reset(ram_, cv); break;
    case 13:
        if (story)
            draw_scene(cv);
        lists_.draw_and_reset(ram_, cv);
        break;
    default: lists_.draw_and_reset(ram_, cv); break;
    }
    if (now != 4 && now != 6 && now != 11)
        texts();
    fight::icons_empty(ram_);
    if (have_text_) // the direct glyph packets (the timer's digits) go over the lists
        draw_glyph_packets(ram_, kPacketStart1, rd32(ram_, kPacketPtr1), text_, cv);
    if (constexpr u32 kFontsSlot = 0x4B; fight::dispatch(ram_, 0x201A88, &kFontsSlot, 1).v0 != 0)
        fight::dispatch(ram_, 0x1EF390, nullptr, 0); // where each palette is: the next mode's glyphs name theirs by it
}

} // namespace t4r
