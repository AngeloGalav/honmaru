#pragma once

// The movie screen (J6.5): plays one of the game's FMVs (the mode-8 player, modes.md §3) from
// the disc via FFmpeg (decision D14). One frame is decoded per draw; Start skips, and the stream
// ending pops the screen — the original continues to the flow's next mode, which this standalone
// screen has none of. Frames dump to T4R_FRAME_DIR like the other verification screens.

#include <cstdint>
#include <string>

#include "app/screen.h"
#include "video/fmv.h"

namespace t4r {

class Engine;
class Framebuffer;

class MovieScreen : public Screen {
public:
    bool init(Engine& eng, int movie, std::string& err);
    void on_pad(Engine& eng, uint32_t pressed) override;
    void draw(Engine& eng, Framebuffer& fb) override;

private:
    video::FmvPlayer player_;
    video::FmvFrame frame_;
    bool ended_ = false;
    int dump_ = 0; // frame number for the T4R_FRAME_DIR dumps
};

} // namespace t4r
