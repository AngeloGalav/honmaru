#pragma once

// The game's sound in the app: the driver (audio/sound_driver.h) behind a lock, its disc reads on a small thread, its PCM to
// the audio device. The game's thread brings the commands and the reads from the game's RAM. Without a clock to follow
// (--frames, T4R_UNPACED) nothing runs beside the game: `frame` renders exactly one field, and T4R_SOUND_WAV keeps it.

#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>

#include "audio/audio.h"
#include "audio/sound_driver.h"
#include "disc/disc.h"

namespace t4r {

class SoundSystem {
public:
    ~SoundSystem() { close(); }
    bool open(const std::string& iso, const Disc& disc, bool live, std::string& err);
    void close();
    bool ok() const { return ok_; }

    // The game's call to the I/O processor: `function` with its bytes, and the 0x20-byte reply.
    void call(u32 function, ByteSpan in, std::span<u8> reply);
    void load_bank(u32 at, ByteSpan data);             // into the sound RAM
    void serve_memory(std::span<const u8> ram);        // the voice streams' reads from the game's RAM
    void ensure_started(std::span<const u8> ram);      // a capture's RAM: the driver as at boot, with the music's files
    void film();                                       // a film takes the music's channel
    void frame();                                      // once a field
    bool started() const { return started_; }

private:
    void fill(s16* pcm, size_t frames);
    bool serve_disc();
    static void feed(void* self, s16* pcm, size_t frames);

    audio::SoundDriver driver_;
    std::mutex lock_;
    std::condition_variable wake_;
    std::thread reader_;
    AudioDevice out_;
    Iso9660 iso_; // its own handle: the reader's thread
    u32 data_bin_ = 0;
    bool ok_ = false, live_ = false, quit_ = false, started_ = false, debug_ = false;
    std::FILE* wav_ = nullptr;
    u32 wav_frames_ = 0, field_ = 0;
};

} // namespace t4r
