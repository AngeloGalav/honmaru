#pragma once

// FMV playback (J6.5, decision D14): the picture is MPEG-2, decoded by FFmpeg (an optional, LGPL,
// dynamically linked dependency: T4R_FFMPEG); the sound is PS-ADPCM, decoded here. Both come out of one
// interleaved DATA.BIN record (movie_stream.h, docs/formats/mpeg2_fmv.md).

#include <memory>
#include <string>
#include <vector>

#include "video/movie_stream.h"

namespace t4r::video {

// One decoded frame: RGBA8 in the framebuffer's memory order (0xAABBGGRR per u32).
struct FmvFrame {
    int width = 0;
    int height = 0;
    std::vector<u32> rgba;
};

// Streams one movie from the disc, block by block. Frames come out in display order; the caller paces them
// (30000/1001 per second).
class FmvPlayer {
public:
    FmvPlayer();
    ~FmvPlayer();
    FmvPlayer(const FmvPlayer&) = delete;
    FmvPlayer& operator=(const FmvPlayer&) = delete;

    // `disc` must outlive the player. False with `err` set if the movie is empty or can't be decoded.
    bool open(const Disc& disc, int movie, std::string& err);
    // The next shown frame. False at the end of the movie.
    bool next(FmvFrame& out);
    // Moves up to `frames` stereo sample frames of the sound read so far to the end of `out`.
    void read_audio(size_t frames, std::vector<s16>& out);

    const MovieInfo& info() const { return info_; }
    int errors() const; // access units rejected or decoded with errors (0 on a good disc)

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    MovieInfo info_;
};

} // namespace t4r::video
