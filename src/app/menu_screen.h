#pragma once

// The main menu (mode 2, menus.md §2): the 11-entry mode list read from the program table at
// 0x0030D4C8, drawn over the record-118 background with the text printer. Up/down move the cursor,
// Start confirms; ARCADE pushes the fight screen. This is the front-end screen-flow seed for J6 -
// the mode list and its actions are the game's, the pixel layout is ours (the 2DL layout block is
// not yet decoded).

#include <string>
#include <vector>

#include "app/screen.h"
#include "scene/text.h"

namespace t4r {

class MenuScreen : public Screen {
public:
    bool init(Engine&, std::string& err);
    void draw(Engine&, Framebuffer&) override;
    void on_pad(Engine&, uint32_t pressed) override;

private:
    struct Entry {
        std::string name;
        int kind;
    };
    TextPrinter text_;
    std::vector<u32> bg_; // the 640x448 background (record 118 block 0), RGBA8
    std::vector<Entry> entries_;
    int cursor_ = 1; // ARCADE
    bool ready_ = false;
};

} // namespace t4r
