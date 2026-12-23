#pragma once

// The options' lettering as a font: on the disc each row's name is one picture (docs/specs/menus.md §3.5), so their letters are
// cut out of the pictures in the game's RAM, once the options' files are there, for the rows the port adds.

#include <array>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "scene/canvas.h"
#include "scene/hud_lists.h"

namespace t4r {

class MenuLetters {
public:
    enum Style { kName, kValue, kTitle }; // the rows' names (24 lines high), their values (24, plain white), the titles (32)

    bool learn(std::span<const u8> ram); // true once it has them; false while the options' files are out
    bool ready() const { return ready_; }
    int width(const std::string& text, Style style);
    // `text` with its picture's top left corner at (x, y); the colour as the GS's vertex has it, 0x80 for one.
    void draw(const Canvas& cv, int x, int y, const std::string& text, Style style, const std::array<int, 4>& rgba);

private:
    struct Letter {
        int w = 0, h = 0, left = 0; // its pixels; where they start from the pen, on the picture's top line
        int step = 0;               // how far the pen goes
        std::vector<u8> rgba;
    };
    struct Line {
        RamPicture picture;
        int left = 0, step = 0;
    };
    void cut(const RamPicture& from, const std::string& text, Style style);
    void make(Style style); // the signs and letters no picture has
    const Letter* letter(char c, Style style) const;
    std::pair<int, int> capitals(Style style) const;
    const Line& line(const std::string& text, Style style);

    std::map<char, Letter> letters_[3];
    std::map<std::pair<int, std::string>, Line> lines_;
    bool ready_ = false;
};

} // namespace t4r
