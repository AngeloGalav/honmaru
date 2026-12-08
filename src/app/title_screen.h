#pragma once

// The title screen (modes.md §3 mode 5, fn 0x001E1208): the sky background, the TEKKEN 4 logo
// centred at (336, 224) (menus.md §5: the sprite queued by fn 0x001F0198(0, 0, 0x1500, 0xE00)),
// and blinking PRESS P1 START. Start opens the main menu; after 180 frames without input the game
// leaves for the attract loop — here the title simply loops (the attract demo is not wired yet).

#include <cstdint>
#include <string>
#include <vector>

#include "app/screen.h"
#include "scene/text.h"

namespace t4r {

class Engine;
class Framebuffer;

class TitleScreen : public Screen {
public:
    bool init(Engine& eng, std::string& err);
    void on_pad(Engine& eng, uint32_t pressed) override;
    void draw(Engine& eng, Framebuffer& fb) override;

private:
    TextPrinter text_;
    std::vector<u32> sky_, logo_; // 640x448 background, logo RGBA (alpha-blended)
    int logo_w_ = 0, logo_h_ = 0;
    int sky_w_ = 0, sky_h_ = 0; // the sky TIM2 is 640x160, stretched to the screen
    int frames_ = 0;   // the handler's counter (fn 0x1E1208's iGpffff9498)
    int fade_ = -1;    // >= 0: fading out to the menu, counting down from 60
    bool start_seen_ = false;
    bool ready_ = false;
};

} // namespace t4r
