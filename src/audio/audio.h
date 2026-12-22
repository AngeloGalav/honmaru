#pragma once

// The SDL audio device (docs/ARCHITECTURE.md: SDL audio streams): one stream of queued PCM, which SDL
// resamples. An empty queue plays as silence. The SPU2-style mixer will feed the same queue (J8.7).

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
    void close();
    bool ok() const { return stream_ != nullptr; }
    // Queues `frames` interleaved stereo s16 sample frames at `rate` Hz.
    void queue(const int16_t* pcm, size_t frames, int rate);
    void clear(); // drops what is queued

private:
    void* stream_ = nullptr; // SDL_AudioStream* (the device's default stream)
};

} // namespace t4r
