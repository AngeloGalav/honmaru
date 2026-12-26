#pragma once

// The game on a PC (Linux first): SDL's window and events, the picture on the graphics card or by the processor, the sound, the
// saves' folder. It implements what the core asks of a machine (core/platform/platform.h) and runs its frames at the console's rate.

#include <filesystem>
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
    int width = 0, height = 0; // 0: the display settings'
    bool fullscreen = false;
    bool software = false; // draw with the processor, at the console's own size
    int over = 0;          // GPU: pixels drawn for each one shown, each way; 0: the display settings'
    std::string import_sys, export_sys; // the game's system data: a file or a card's image, into the saves and out of them
    // Developer aids.
    int frames = 0;         // > 0: that many, as fast as they come
    bool keyboard_second = false; // the keyboard is player two's
    std::string pad2_script; // as pad_script, for player two
    std::string pad_script; // "frame:button" or "from-to:button", comma-separated
};

// What the display page sets, kept in a file of names and numbers.
struct DisplaySettings {
    int fullscreen = 0, width = 1280, height = 720;
    int shape = 1;   // 4:3, 16:9, 16:10
    int detail = 2;  // the console's, the window's, twice the window's, three times
    int filter = 0;  // GpuPainter::Look::Filter
    int vsync = 1;
    int bars = 0;    // the fight's life bars: 4:3, 16:9
    int stories = 0; // the story's paintings: 4:3, 16:9
    int endless = 0; // the select without its countdown
    int fast_math = 0; // the fight's accuracy: the PS2's, fast
    int films = 0;   // GpuPainter::Look::Film
    void load(const std::filesystem::path& from);
    void save(const std::filesystem::path& to) const;
};

class App final : public Platform {
public:
    ~App() override;
    bool open(const Options& options, std::string& err);
    int run();

    gs::Painter* painter() override { return gpu_.get(); }
    Workers& workers() override { return threads_; }
    Reader* helper() override { return &helper_; }
    Reader* second_helper() override { return &second_; }
    SaveStore& saves() override { return *saves_; }
    std::unique_ptr<FilmDecoder> film() override;
    void film_sound(const s16* pcm, size_t frames, int rate) override { film_sound_.queue(pcm, frames, rate); }
    void film_sound_stop() override { film_sound_.clear(); }

    std::vector<Setting> display() override;
    void set_display(size_t line, int value) override;
    float shape() const override;
    bool wide_bars() const override { return settings_.bars != 0; }
    bool cut_films() const override { return gpu_ && settings_.films == 2; }
    bool wide_stories() const override { return settings_.stories != 0; }
    bool endless_select() const override { return settings_.endless != 0; }
    void set_endless_select(bool on) override;
    bool fast_math() const override { return settings_.fast_math != 0; }
    void set_fast_math(bool on) override;
    bool can_quit() override { return true; }
    void quit() override { quit_ = true; }

    // The picture last shown, for the aids.
    bool shown_picture(std::vector<u32>& px, int& w, int& h);

private:
    void events();
    void show(const Game::Shown& shown);
    void show_pixels(const u32* px);
    bool import_system(const std::string& path);
    bool export_system(const std::string& path);

    void apply_look();
    std::vector<std::pair<int, int>> sizes() const; // for the window, up to the screen's

    Options options_;
    DisplaySettings settings_;
    std::filesystem::path settings_file_;
    SDL_Window* window_ = nullptr;
    Disc disc_;
    Threads threads_;
    OneThread helper_; // prepares the stage beside the game
    OneThread second_;
    std::unique_ptr<FolderSaves> saves_;
    std::unique_ptr<GpuPainter> gpu_;
    AudioDevice film_sound_;
    Pad pad_;
    std::unique_ptr<Game> game_;
    SoundOut sound_out_; // before the game goes
    const u32* pixels_ = nullptr;
    bool film_up_ = false; // the picture has a film's shape
    bool quit_ = false;
};

} // namespace t4r
