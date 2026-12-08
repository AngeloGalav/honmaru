#pragma once

// Verification screen for the text printer (J6): draws the strings recorded from the captures
// (docs/specs/text.md §3.1) onto a black 640x448 frame, so a --shot can be compared against the
// capture screenshots: blue STAGE 2 at ~(228-410, 48-78), translucent silver GAME OVER at
// ~(200-440, 225), cyan HUD timer at the top.

#include <string>
#include <vector>

#include "app/screen.h"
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

} // namespace t4r
