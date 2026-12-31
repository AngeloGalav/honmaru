#pragma once

// The game: its 32 MB of RAM, run frame by frame by the ported code from the disc's own program and files, and its picture. A
// port makes one, gives it the pad once a field, and shows what frame() leaves (docs/ARCHITECTURE.md).

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "game/save_words.h"
#include "game/disc_loads.h"
#include "game/film.h"
#include "game/picture.h"
#include "game/port_menu.h"
#include "game/sound.h"
#include "platform/platform.h"
#include "save/memory_card.h"
#include "scene/backdrop.h"
#include "scene/hud_lists.h"
#include "scene/layout_raster.h"
#include "scene/text.h"

namespace t4r {

class Game {
public:
    static constexpr int kWidth = 640, kHeight = 448;
    // The main modes a game can start in (docs/specs/modes.md §1): the console's start, or straight to the main menu.
    static constexpr u32 kStart = 0, kMainMenu = 2;

    // `disc` and `on` outlive the game.
    Game(Platform& on, const Disc& disc) : on_(on), disc_(disc), card_(on.saves()), menu_(on), loads_(on.reader()) {}
    ~Game();
    bool start(std::string& err, u32 mode = kStart);
    bool start_from(Bytes ram, ByteSpan gs, std::string& err); // developer aid: a capture's RAM and GS state

    // How to show a frame. The picture is in the platform's painter, or in `pixels` (0xAABBGGRR), and what follows goes over it.
    struct Shown {
        bool painted = false;    // the painter has it
        bool unseen = false;     // nothing was drawn, as asked: the picture before this one stays
        bool again = false;      // the picture before this one is shown instead; this one is dropped
        float fade[3] = {}, fade_amount = 0;
        const u32* pixels = nullptr; // with the fade in them already
    };
    // One field, with the pads' words as the game reads them (docs/specs/input.md). Without `second`, port 1 is empty. With `seen` false nothing is
    // drawn where that can be, in a fight and its entrances, and Shown::unseen says so; the RAM is what it would have been, the display list apart.
    Shown frame(u32 pad, std::optional<u32> second = {}, bool seen = true);

    GameSound& sound() { return sound_; }
    std::span<u8> ram() { return settle(), ram_; }
    void settle(); // the memory is as the step leaves it: waits for what a helper still has of it (the cloth)
    u32 mode() const { return rd32(ram_, 0x357D38); }
    int number() const { return frame_; }      // frames so far, films apart
    const Film* film() const { return film_.get(); }

    // Developer aids: called with the RAM as the mode's handler is about to get it, and after a fight's handler with the state it had.
    std::function<void(Game&)> before_handler;
    std::function<void(Game&, u32 state)> after_fight;
    bool time_picture = false;
    struct Spent {
        u32 step = 0, draw = 0, lists = 0, geometry = 0; // the last two are part of draw
        u32 held = 0; // in Platform::before_draw; in none of the others
    };
    Spent spent(); // microseconds since the last call: the game's own routines and its drawing

private:
    u32 quit_chord(u32 pad, bool& held);
    void load_font();
    void enter();
    void forget_pictures();
    void step(u32 pad, std::optional<u32> second);
    void start_film();
    Shown film_frame(); // a field of the film, and its captions
    void collect(std::vector<fight::LayoutGsCmd>& gs, std::initializer_list<u32> draws); // the 2D of a mode, by its draw routines
    void collect_fight(std::vector<fight::LayoutGsCmd>& gs, u32 kind); // a fight's: Tekken Force's panel, the pause menu, the questions
    std::vector<fight::LayoutGsCmd> layouts_; // a picture's; kept for its memory
    void draw(const Canvas& cv);
    bool pass(); // what draw() leaves in the RAM, without it; false: this frame has to be drawn
    void prepare_scene(const Canvas& cv); // the next fight's, during the VS screen
    void draw_scene(const Canvas& cv);
    bool story_scene() const;

    Platform& on_;
    const Disc& disc_;
    MemoryCard card_;
    PortMenu menu_; // the options' hub and the port's own pages
    GameSound sound_;
    DiscLoads loads_;
    SaveWords save_words_;
    Bytes ram_;
    Spent spent_;
    int frame_ = 0;
    u32 shown_mode_ = ~0u; // the last frame's, to drop its pictures on a change
    u32 last_pad_ = 0, last_second_ = 0;
    bool chord_[2] = {};
    int waited_ = 0;

    TextPrinter text_;
    bool have_text_ = false;
    FrontLists lists_;
    HudLists hud_;
    LayoutRaster layout_;
    BackdropVideo backdrop_;               // the looping video behind the lists (menus.md §9.15)
    u32 held_ = 0; // so many steps the fight's picture has been in the making (fight/fight_load.h, vs_held)
    std::unique_ptr<GamePicture> picture_; // the fights, their stages and the story's scenes
    std::unique_ptr<Film> film_;
    s32 film_first_ = 0; // its first picture that is shown
    std::shared_ptr<const gs::Texture> film_picture_; // for a painter
    u32 film_how_ = 0; // how the film ended (film_over)
    std::vector<u32> px_, last_px_;
    float narrow_ = 1; // Canvas::narrow
};

} // namespace t4r
