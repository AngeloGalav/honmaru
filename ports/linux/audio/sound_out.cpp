#include "linux/audio/sound_out.h"

#include <chrono>
#include <cstdlib>
#include <cstring>

namespace t4r {

bool SoundOut::open(GameSound& sound, bool live, std::string& err) {
    sound_ = &sound;
    sound.debug = std::getenv("T4R_SOUND_DEBUG") != nullptr;
    live_ = live && out_.open_source(feed, sound_, err);
    sound.clock = live_;
    if (live_)
        reader_ = std::thread([this] {
            while (!quit_) {
                while (sound_->serve_disc()) {
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(4));
            }
        });
    if (const char* to = std::getenv("T4R_SOUND_WAV"); to && !live_ && (wav_ = std::fopen(to, "wb")))
        std::fwrite(Bytes(44).data(), 1, 44, wav_);
    return !live || live_;
}

void SoundOut::close() {
    out_.close(); // no more calls to `feed`
    quit_ = true;
    if (reader_.joinable())
        reader_.join();
    if (wav_) {
        Bytes h(44);
        const u32 bytes = 4 * wav_frames_;
        std::memcpy(h.data(), "RIFF", 4), std::memcpy(h.data() + 8, "WAVEfmt ", 8), std::memcpy(h.data() + 36, "data", 4);
        wr32(h, 4, 36 + bytes), wr32(h, 16, 16), wr16(h, 20, 1), wr16(h, 22, 2), wr32(h, 24, 48000), wr32(h, 28, 192000), wr16(h, 32, 4), wr16(h, 34, 16);
        wr32(h, 40, bytes);
        std::fseek(wav_, 0, SEEK_SET);
        std::fwrite(h.data(), 1, 44, wav_);
        std::fclose(wav_);
        wav_ = nullptr;
    }
}

void SoundOut::feed(void* sound, s16* pcm, size_t frames) { static_cast<GameSound*>(sound)->render(pcm, frames); }

void SoundOut::frame() {
    if (!sound_ || !sound_->ok())
        return;
    sound_->end_field();
    if (live_)
        return;
    while (sound_->serve_disc()) {
    }
    s16 pcm[2 * 801];
    const size_t n = field_++ % 5 < 4 ? 801 : 800; // 59.94 fields a second
    sound_->render(pcm, n);
    if (wav_)
        wav_frames_ += u32(std::fwrite(pcm, 4, n, wav_));
}

} // namespace t4r
