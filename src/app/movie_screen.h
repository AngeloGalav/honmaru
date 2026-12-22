#pragma once

// The movie screen (J6.5): plays one of the game's FMVs, as mode 8 does (docs/specs/modes.md §3). It closes
// when the movie ends or is skipped.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "app/screen.h"
#include "video/fmv.h"

namespace t4r {

class MovieScreen : public Screen {
public:
    ~MovieScreen() override;
    // `skips`: whether these new buttons end it (none: any face button or Start).
    bool init(Engine& eng, int movie, std::string& err, std::function<bool(uint32_t)> skips = {});
    void on_pad(Engine& eng, uint32_t pressed) override;
    void draw(Engine& eng, Framebuffer& fb) override;

private:
    std::function<bool(uint32_t)> skips_;
    video::FmvPlayer player_;
    video::FmvFrame frame_;
    std::vector<int16_t> pcm_;
    Engine* eng_ = nullptr;
    int ticks_ = 0;         // 59.94 Hz fields; a picture lasts two
    uint64_t pcm_sent_ = 0; // stereo sample frames handed to the audio device
};

} // namespace t4r
