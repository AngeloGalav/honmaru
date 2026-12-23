#pragma once

// What the game's sound driver does on the PS2's I/O processor (docs/specs/sound.md §9): it takes the game's command
// bytes each frame, plays the music and four voice streams through rings in the sound RAM, fades them, and reports back.
// Written from the facts of the driver inside the player's own program, whose track tables and reverb presets it reads
// at run time. Platform-free (D21): the owner serves its reads and asks for PCM; it does no locking.

#include <optional>
#include <string>

#include "audio/spu2.h"

namespace t4r::audio {

class SoundDriver {
public:
    // Finds the driver's tables in the boot program (SLUS_203.28).
    bool load(ByteSpan boot_elf, std::string& err);
    void start(); // RPC 0x8000

    // RPC 0x100: one frame's commands; fills the 0x20-byte reply.
    void commands(ByteSpan bytes, std::span<u8> reply);
    void music_file(u32 which, u32 sector); // RPC 0x2100: where music banks 0x2F, 0x30 and 0x31 start in DATA.BIN
    u32 playing() const;                    // RPC 0x1100
    bool speaking(int n) const { return voices_[n].playing || voices_[n].phase != Phase::kIdle; } // voice stream n plays, or is about to
    void silence_music();                   // a film takes the music's channel (RPC 0x3000)

    // A read the streams wait for. `memory` >= 0: from the game's RAM, `sector` sectors past that kind's base; else from
    // DATA.BIN. Taken once; `read_done` brings the bytes (fewer than asked: read as silence).
    struct Read {
        int stream, memory;
        u32 sector, size;
    };
    std::optional<Read> take_read(bool memory);
    void read_done(const Read& r, ByteSpan data);

    void render(s16* pcm, size_t frames); // 48 kHz stereo
    Spu2& chip() { return spu_; }

    // For checks and the debug log.
    struct Playing {
        int bank, track;
        bool on;
        u32 position; // bytes of the track played so far
    };
    Playing music() const { return {music_.bank, music_.track, music_.playing, music_.played}; }
    Playing voice(int n) const { return {voices_[n].bank, voices_[n].track, voices_[n].playing, voices_[n].played}; }

private:
    static constexpr int kStreams = 4, kFrameTick = Spu2::kRate / 120;
    enum class Phase { kIdle, kNew, kFilling, kLoaded };
    enum class Request { kNone, kWanted, kTaken, kDone, kFailed };
    struct Play { // a queued play command
        int bank = 0, track = -1, kind = 4;
        bool hold = false;
    };
    struct Stream {
        int channels = 1;
        u32 half = 0x100, most = 0x8000, least = 0x4000; // a ring half per channel; one read's limits
        Bytes buffer;
        u32 read = 0, write = 0, fill = 0;
        int bank = 0, track = -1, kind = 4, next_track = 0, category = 0;
        s32 track_volume = 0;
        Play next;
        Phase phase = Phase::kIdle;
        bool hold = false, released = false, stop = false, ready = false, playing = false, cancel = false, ended = true;
        bool changed = false; // the volume must be sent again
        s32 fade_in = -1;     // frames, when it starts
        s32 fade = 0, fade_from = 0, fade_to = 0, fade_total = -1, fade_left = -1;
        s32 remaining = 0, buffered = 0;
        u32 sector = 0, played = 0;
        bool memory = false;
        Request request = Request::kNone;
        u32 request_size = 0;
    };
    struct Row {
        int channels;
        u32 sector, size;
        int next;
        s32 volume;
    };
    Row row(int bank, int track) const;
    u32 music_base(int bank) const;
    Stream& stream(int n) { return n < kStreams ? voices_[n] : music_; }
    void begin(Stream& s);
    void silence(Stream& s);
    void queue(Stream& s, const Play& p, s32 fade_in);
    void fade(Stream& s, s32 to, s32 frames);
    void transition(int bank, int track, int back);
    void volumes(int n);
    void ring_half();
    void feed(Stream& s, int n);
    void step(Stream& s);
    void tick();

    Bytes image_; // the driver's program image: its tables
    Spu2 spu_;
    Spu2::Reverb presets_[10];
    Stream voices_[kStreams], music_;
    s32 category_[4] = {};
    u32 files_[4] = {};
    int back_bank_ = -1, back_track_ = -1; // the music to go back to after an interlude
    u32 status_ = 0;
    int half_ = 0, until_tick_ = kFrameTick;
    bool stereo_ = true, all_changed_ = true, started_ = false;
};

} // namespace t4r::audio
