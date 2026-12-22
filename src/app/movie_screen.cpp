#include "app/movie_screen.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "app/engine.h"
#include "app/framebuffer.h"
#include "app/png.h"
#include "input/pad.h"

namespace t4r {

namespace {
// The original takes a skip once 20 ticks have passed, on any face button or Start (mpeg2_fmv.md §4).
constexpr int kSkipDelay = 20;
constexpr uint32_t kSkipButtons = kPadStart | kPadTriangle | kPadCircle | kPadCross | kPadSquare;
constexpr uint64_t kAudioLead = video::kMovieSampleRate / 15; // queued ahead of the picture, against underruns
} // namespace

MovieScreen::~MovieScreen() {
    if (eng_)
        eng_->audio().clear();
}

bool MovieScreen::init(Engine& eng, int movie, std::string& err, std::function<bool(uint32_t)> skips) {
    skips_ = std::move(skips);
    if (!player_.open(eng.vfs().disc(), movie, err))
        return false;
    eng_ = &eng;
    eng.audio().clear();
    return true;
}

void MovieScreen::on_pad(Engine&, uint32_t pressed) {
    if (ticks_ < kSkipDelay || !(skips_ ? skips_(pressed) : (pressed & kSkipButtons) != 0))
        return;
    quit_requested = true;
}

void MovieScreen::draw(Engine& eng, Framebuffer& fb) {
    if (ticks_ % 2 == 0 && !quit_requested) {
        if (!player_.next(frame_))
            quit_requested = true;
        const uint64_t due = uint64_t(ticks_ / 2 + 1) * video::kMovieSampleRate * 1001 / 30000 + kAudioLead;
        pcm_.clear();
        player_.read_audio(size_t(due - pcm_sent_), pcm_);
        pcm_sent_ += pcm_.size() / 2;
        eng.audio().queue(pcm_.data(), pcm_.size() / 2, video::kMovieSampleRate);
    }
    fb.clear(rgba(0, 0, 0));
    if (frame_.width > 0)
        fb.blit((fb.width() - frame_.width) / 2, (fb.height() - frame_.height) / 2, frame_.width,
                frame_.height, frame_.rgba.data());
    const char* step = std::getenv("T4R_FRAME_STEP");
    if (const char* dir = std::getenv("T4R_FRAME_DIR"); dir && ticks_ % std::max(1, step ? std::atoi(step) : 1) == 0) {
        char name[32];
        std::snprintf(name, sizeof name, "/film%05d.png", ticks_);
        write_png(std::string(dir) + name, fb.width(), fb.height(), fb.pixels());
    }
    ticks_++;
}

} // namespace t4r
