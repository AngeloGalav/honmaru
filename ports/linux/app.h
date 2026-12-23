#pragma once

// The game on a PC (Linux first): SDL's window and events, the picture on the graphics card or by the processor, the sound, the
// saves' folder. It implements what the core asks of a machine (core/platform/platform.h) and runs its frames at the console's rate.

#include <memory>
#include <string>

#include "common/files.h"
#include "common/threads.h"
#include "game/game.h"
#include "linux/audio/device.h"
#include "linux/audio/sound_out.h"
#include "linux/input/pad.h"
#include "linux/render/gpu_painter.h"

namespace t4r {

struct Options {
    std::string iso;
    int width = 1280, height = 720;
    bool fullscreen = false;
    bool software = false; // draw with the processor, at the console's own size
    int over = 0;          // GPU: pixels drawn for each one shown, each way; 0: two up to 1440 lines, then one
    std::string import_sys, export_sys; // the game's system data: a file or a card's image, into the saves and out of them
    // Developer aids.
    int frames = 0;         // > 0: that many, as fast as they come
    std::string pad_script; // "frame:button" or "from-to:button", comma-separated
};

class App final : public Platform {
public:
    ~App() override;
    bool open(const Options& options, std::string& err);
    int run();

    gs::Painter* painter() override { return gpu_.get(); }
    Workers& workers() override { return threads_; }
    SaveStore& saves() override { return *saves_; }
    std::unique_ptr<FilmDecoder> film() override;
    void film_sound(const s16* pcm, size_t frames, int rate) override { film_sound_.queue(pcm, frames, rate); }
    void film_sound_stop() override { film_sound_.clear(); }

    // The picture last shown, for the aids.
    bool shown_picture(std::vector<u32>& px, int& w, int& h);

private:
    void events();
    void show(const Game::Shown& shown);
    void show_pixels(const u32* px);
    bool import_system(const std::string& path);
    bool export_system(const std::string& path);

    Options options_;
    SDL_Window* window_ = nullptr;
    Disc disc_;
    Threads threads_;
    std::unique_ptr<FolderSaves> saves_;
    std::unique_ptr<GpuPainter> gpu_;
    AudioDevice film_sound_;
    Pad pad_;
    std::unique_ptr<Game> game_;
    SoundOut sound_out_; // before the game goes
    const u32* pixels_ = nullptr;
    bool quit_ = false;
};

} // namespace t4r
