#pragma once

// The game's sound on the PC: an audio device fed by GameSound on its own thread, and a small thread for the disc's reads. Without
// a clock to follow (--frames, T4R_UNPACED) nothing runs beside the game: frame() makes exactly one field, and T4R_SOUND_WAV keeps it.

#include <atomic>
#include <cstdio>
#include <thread>

#include "game/sound.h"
#include "linux/audio/device.h"

namespace t4r {

class SoundOut {
public:
    ~SoundOut() { close(); }
    bool open(GameSound& sound, bool live, std::string& err);
    void close();
    void frame(); // once a field

private:
    static void feed(void* sound, s16* pcm, size_t frames);

    GameSound* sound_ = nullptr;
    AudioDevice out_;
    std::thread reader_;
    std::atomic<bool> quit_{false};
    bool live_ = false;
    std::FILE* wav_ = nullptr;
    u32 wav_frames_ = 0, field_ = 0;
};

} // namespace t4r
