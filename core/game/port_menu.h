#pragma once

// The options' own hub and the pages the port adds to it (docs/PORT_MENUS.md): the display, the cheats, the extras, and the game's options
// with a row more. The console's other pages stay the game's; the hub leads to them and takes over when they are left. Everything is drawn with the options' own
// objects and lettering.

#include <span>
#include <string>
#include <vector>

#include "platform/platform.h"
#include "scene/menu_letters.h"

namespace t4r {

class PortMenu {
public:
    explicit PortMenu(Platform& on) : on_(on) {}

    // Mode 3: true when the hub or one of its pages is up, and has had its frame.
    bool frame(std::span<u8> ram, u32 stack);
    // Whether what draw_objects() and draw() draw is up, in place of the game's page.
    bool up() const { return up_; }
    void draw_objects(std::span<u8> ram); // into the layout's sink
    void draw(std::span<const u8> ram, const Canvas& cv);
    bool rename_saves(std::span<u8> ram); // before the saves' page is drawn; true: draw_saves() after it
    void draw_saves(const Canvas& cv);
    void leave(); // the mode changed

private:
    enum Page { kHub, kDisplay, kCheats, kExtras, kGame };
    struct Row {
        std::string name, value, help;
        bool usual = true; // the value as it was at first: green
        bool leaves = false; // EXIT
    };
    std::vector<Row> rows(std::span<const u8> ram) const;
    std::string title() const;
    void go(std::span<u8> ram, Page page);
    void change(std::span<u8> ram, size_t row, int by);
    void press(std::span<u8> ram, size_t row);
    void back_from_game_page(std::span<u8> ram); // triangle and square on the pages that are the game's

    Platform& on_;
    MenuLetters letters_;
    Page page_ = kHub;
    size_t row_ = 0, hub_row_ = 0;
    int asked_ = 0; // the question of DEFAULT and of LOCK EVERYTHING AGAIN: 0 not up, 1 on no, 2 on yes
    bool up_ = false;
    int since_ = 0; // frames on this page
    std::string help_;
    size_t told_ = 0; // of the help, so far
    std::vector<Row> shown_;
    int effect_ = 1, name_ = 0;
    bool theater_ = false; // open
    bool tapped_[2] = {}; // triangle or square went down on CONTROLLER SETUP's line of the buttons, and has set nothing yet
};

} // namespace t4r
