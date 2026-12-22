#include "app/movie_screen.h"

#include <cstdio>

#include "app/engine.h"
#include "app/framebuffer.h"
#include "app/png.h"
#include "input/pad.h"

namespace t4r {

bool MovieScreen::init(Engine& eng, int movie, std::string& err) {
    return player_.open(eng.vfs().disc(), movie, err);
}

void MovieScreen::on_pad(Engine&, uint32_t pressed) {
    if (pressed & kPadStart)
        quit_requested = true; // the original's player skips on input (modes.md §3)
}

void MovieScreen::draw(Engine&, Framebuffer& fb) {
    fb.clear(rgba(0, 0, 0));
    if (!ended_ && !player_.next(frame_))
        ended_ = true; // hold the last frame; the flow would move on here
    if (frame_.width > 0) {
        // The movie is 640x448, the framebuffer's own size; blit centred if the window differs.
        const int x = (fb.width() - frame_.width) / 2;
        const int y = (fb.height() - frame_.height) / 2;
        fb.blit(x, y, frame_.width, frame_.height, frame_.rgba.data());
    }
    if (const char* dir = std::getenv("T4R_FRAME_DIR")) {
        char name[32];
        std::snprintf(name, sizeof name, "/f%04d.png", dump_);
        write_png(std::string(dir) + name, fb.width(), fb.height(), fb.pixels());
    }
    ++dump_;
}

} // namespace t4r
