#pragma once

// The SDL audio device (docs/ARCHITECTURE.md: SDL audio streams): one stream of queued PCM, which SDL
// resamples. An empty queue plays as silence. The films queue
// theirs; the game's own sound (audio/sound_system.h) has a device of its own.

#include <cstddef>
#include <cstdint>
#include <string>

namespace t4r {

class AudioDevice {
public:
    ~AudioDevice();
    // Opens the default playback device at 48 kHz stereo s16 (SDL_OpenAudioDeviceStream). Returns false
    // if none exists (headless CI with the dummy driver still "opens" one).
    bool open(std::string& err);
    // The same, fed by `source` on the device's own thread whenever it needs more.
    using Source = void (*)(void* user, int16_t* pcm, size_t frames);
    bool open_source(Source source, void* user, std::string& err);
    void close();
    bool ok() const { return stream_ != nullptr; }
    // Queues `frames` interleaved stereo s16 sample frames at `rate` Hz.
    void queue(const int16_t* pcm, size_t frames, int rate);
    void clear(); // drops what is queued

private:
    Source source_ = nullptr;
    void* user_ = nullptr;
    void* stream_ = nullptr; // SDL_AudioStream* (the device's default stream)
};

} // namespace t4r
