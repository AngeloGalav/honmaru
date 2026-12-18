#pragma once

// Options (kind 11 -> mode 3, menus.md §3): the 15 pages at 0x2B9DF0 with their items
// (label, option byte, shape: 3 choice / 4 slider / 6 display / 8 page link / 9 DEFAULT /
// 10 EXIT). The option bytes live in an engine-owned 0x100-byte block standing in for the game's
// options/progress block at 0x36C2B8; saves will read and write it (saves.md §5). The page-link
// target is positional (the SETTINGS items link two pages ahead, inferred); the layout is ours.

#include <string>
#include <vector>

#include "app/screen.h"
#include "scene/text.h"

namespace t4r {

class OptionsScreen : public Screen {
public:
    bool init(Engine&, std::string& err);
    void draw(Engine&, Framebuffer&) override;
    void on_pad(Engine&, uint32_t pressed) override;
    // Opens straight on page p (1-6, a sub-page of OPTIONS); EXIT then closes the screen.
    void open_page(int p) {
        page_ = p;
        cursor_ = 0;
    }

private:
    struct Item {
        int off = -1; // option byte (+0x100 block), -1 = no target
        int dflt = 0;
        int fn = 0; // the item's handler (0x1E2C60 LOAD / 0x1E2C40 SAVE on the memcard page)
        int type = 0; // shape low byte (menus.md §3)
        int nchoices = 0;
        std::string label;
        std::vector<std::string> choices;
    };

    const std::vector<Item>& page_items() const { return pages_[size_t(page_)]; }
    std::string value_text(const Item& it) const;

    TextPrinter text_;
    std::vector<std::vector<Item>> pages_;
    int saved_ = 0; // > 0: banner frames left after a memory-card read/write
    std::string saved_msg_ = "SAVED";
    std::vector<std::string> titles_;
    uint8_t* prog_ = nullptr; // the engine's options/progress block (0x88 bytes)
    int page_ = 0;
    int cursor_ = 0;
    bool ready_ = false;
};

} // namespace t4r
