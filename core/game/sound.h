#pragma once

// The game's sound: the driver (audio/sound_driver.h) behind a lock, for a port that plays it on a thread of its own. The game
// brings the commands and the reads from its RAM; the port calls render() for the sound and serve_disc() for the disc's reads.

#include <mutex>
#include <span>
#include <string>

#include "audio/sound_driver.h"
#include "disc/disc.h"

namespace t4r {

class GameSound {
public:
    bool load(const Disc& disc, std::string& err);
    bool ok() const { return disc_ != nullptr; }

    // The port's.
    void render(s16* pcm, size_t frames); // interleaved stereo, 48 kHz
    bool serve_disc();                    // one read the driver waits for; false when there was none
    bool clock = false;                   // the driver's replies carry the machine's time
    bool debug = false;                   // each field's command bytes, on stderr

    // The game's.
    // Its call to the I/O processor: `function` with its bytes, and the 0x20-byte reply.
    void call(u32 function, ByteSpan in, std::span<u8> reply);
    void load_bank(u32 at, ByteSpan data);        // into the sound RAM
    void serve_memory(std::span<const u8> ram);   // the voice streams' reads from the game's RAM
    void ensure_started(std::span<const u8> ram); // a capture's RAM: the driver as at boot, with the music's files
    bool speaking(int n); // voice stream n plays or is about to
    void film();                                  // a film takes the music's channel
    void end_field() { field_++; }

private:
    const Disc* disc_ = nullptr;
    audio::SoundDriver driver_;
    std::mutex lock_;
    bool started_ = false;
    u32 field_ = 0;
};

} // namespace t4r
