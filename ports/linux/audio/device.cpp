#include "linux/audio/device.h"

#include <SDL3/SDL.h>

namespace t4r {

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

bool AudioDevice::open_source(Source source, void* user, std::string& err) {
    source_ = source;
    user_ = user;
    SDL_SetHintWithPriority(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "512", SDL_HINT_DEFAULT); // a sound starts within a frame of its hit
    const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, 48000};
    const auto feed = [](void* self, SDL_AudioStream* s, int more, int) {
        auto* d = static_cast<AudioDevice*>(self);
        int16_t pcm[2 * 256];
        for (int left = (more + 3) / 4; left > 0;) {
            const int n = left < 256 ? left : 256;
            d->source_(d->user_, pcm, size_t(n));
            SDL_PutAudioStreamData(s, pcm, n * 4);
            left -= n;
        }
    };
    SDL_AudioStream* stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed, this);
    if (!stream) {
        err = SDL_GetError();
        return false;
    }
    stream_ = stream;
    SDL_ResumeAudioDevice(SDL_GetAudioStreamDevice(stream));
    return true;
}

void AudioDevice::queue(const int16_t* pcm, size_t frames, int rate) {
    if (!stream_ || frames == 0)
        return;
    const SDL_AudioSpec src{SDL_AUDIO_S16, 2, rate};
    auto* s = static_cast<SDL_AudioStream*>(stream_);
    SDL_SetAudioStreamFormat(s, &src, nullptr); // data already queued keeps its own format
    SDL_PutAudioStreamData(s, pcm, int(frames * 4));
}

void AudioDevice::clear() {
    if (stream_)
        SDL_ClearAudioStream(static_cast<SDL_AudioStream*>(stream_));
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
