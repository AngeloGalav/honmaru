#pragma once

// Verification screen for the text printer (J6): draws the strings recorded from the captures
// (docs/specs/text.md §3.1) onto a black 640x448 frame, so a --shot can be compared against the
// capture screenshots: blue STAGE 2 at ~(228-410, 48-78), translucent silver GAME OVER at
// ~(200-440, 225), cyan HUD timer at the top.

#include <memory>
#include <string>
#include <vector>

#include "app/game_picture.h"
#include "app/screen.h"
#include "scene/backdrop.h"
#include "scene/hud_lists.h"
#include "scene/layout_raster.h"
#include "scene/text.h"

namespace t4r {

class TextScreen : public Screen {
public:
    bool init(Engine&, std::string& err);
    void draw(Engine&, Framebuffer&) override;

private:
    TextPrinter text_;
    std::vector<std::string> names_;
    bool ready_ = false;
};

// Verification screen for the front end's list renderer (menus.md §9): draws the lists of a capture's
// RAM (T4R_MENU_SEED=<ee.bin>, the user's own save state) onto a black 640x448 frame, for --shot
// comparison with the capture's screenshot. Each frame starts from the capture's RAM again.
// With T4R_MENU_RUN=1 the RAM persists instead: the screen is reset to its entrance and the ported
// select draw driver (0x1F7288, menus.md §9.13) runs every frame. T4R_FRAME_DIR=<dir> writes each
// frame as <dir>/fNNNN.png.
// On a main-menu capture (mode 2) or a select capture (mode 6) the screen runs live: each frame the pad
// goes through input_frame and the mode's ported handler (0x1E0AA0, menus.md §2.1; 0x1E4A68, §8.1).
// A fight mode confirmed on the main menu opens the ported select from the select capture
// (T4R_SELECT_SEED, by default character_select/ee.bin next to the menu capture's folder) set to that
// kind; without one, the older select-then-fight screens. When the select finishes, its picks go to
// the mode's ladder and fights (ModeScreen), and the menu comes back when they end. OPTIONS is
// entered by the game's own mode switch: the ported loader reads its layouts from the disc, and EXIT comes
// back the same way. T4R_MENU_STATIC=1 keeps the old one-frame view; T4R_MENU_RELOAD=1 empties the menu's and
// the options' layouts first, so that both come from the disc.
class FrontScreen : public Screen {
public:
    bool init(Engine&, std::string& err);
    void draw(Engine&, Framebuffer&) override;

private:
    Bytes seed_;
    Bytes ram_;          // T4R_MENU_RUN: the persistent RAM the ported driver runs on
    bool run_ = false;
    bool enter(const Bytes& seed); // makes `seed` the live RAM: the backdrop and the screen's entrance
    void draw_scene(Engine& eng, std::span<u8> ram, const Canvas& cv);
    bool boot(Engine& eng, std::string& err, u32 mode = 2); // into seed_
    Bytes menu_seed_, select_seed_; // the live captures: modes 2 and 6
    bool live_menu_ = false; // a mode's handler runs with input
    bool away_ = false;      // a mode's screens are on top; the menu resumes when they close
    int frame_ = 0;
    FrontLists lists_;
    TextPrinter text_; // the fonts 2-5 atlas, for the direct glyph packets (gs_sprites.h)
    u32 shown_mode_ = ~0u;   // the mode of the last frame, to drop its pictures on a change
    BackdropVideo backdrop_; // the looping video behind the lists (menus.md §9.15)
    LayoutRaster layout_;    // the menus' 2D layouts (layout2d.md)
    bool have_text_ = false;
    std::unique_ptr<GamePicture> picture_; // the fights, their stages and the story's scenes
    HudLists hud_;
    u32 film_how_ = 0; // how the film ended (film_over)
    std::vector<u32> last_; // the last picture before its fade
};

} // namespace t4r
