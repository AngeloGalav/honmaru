#include "audio/audio.h"

#include <SDL3/SDL.h>

namespace t4r {

namespace {
constexpr int kBytesPerMs = 48000 * 2 /* channels */ * 2 /* s16 */ / 1000;
}

bool AudioDevice::open(std::string& err) {
    SDL_AudioSpec spec;
    spec.freq = 48000;
    spec.format = SDL_AUDIO_S16;
    spec.channels = 2;
    SDL_AudioStream* stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!stream) {
        err = SDL_GetError();
        return false;
    }
    stream_ = stream;
    SDL_ResumeAudioDevice(SDL_GetAudioStreamDevice(stream));
    return true;
}

void AudioDevice::feed_silence(int ms) {
    if (!stream_)
        return;
    uint8_t silence[kBytesPerMs * 100] = {}; // 100 ms of s16 stereo
    while (ms > 0) {
        int chunk = ms > 100 ? 100 : ms;
        SDL_PutAudioStreamData((SDL_AudioStream*)stream_, silence, kBytesPerMs * chunk);
        ms -= chunk;
    }
}

void AudioDevice::close() {
    if (stream_)
        SDL_DestroyAudioStream((SDL_AudioStream*)stream_); // also closes the logical device
    stream_ = nullptr;
}

AudioDevice::~AudioDevice() {
    close();
}

} // namespace t4r
