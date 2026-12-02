#pragma once

// The SDL audio device (docs/ARCHITECTURE.md: SDL audio streams). J2 opens the device and feeds silence;
// the SPU2-style mixer lands at J5 and pushes real samples through the same stream.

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
    // Keep the device fed; J5 replaces this with the SPU2-style mixer.
    void feed_silence(int ms);

private:
    void* stream_ = nullptr; // SDL_AudioStream* (the device's default stream)
};

} // namespace t4r
