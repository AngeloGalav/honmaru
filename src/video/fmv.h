#pragma once

// FMV playback (J6.5, decision D14): the game's movies are raw MPEG-2 video elementary streams
// in DATA.BIN records 47..74 (docs/formats/mpeg2_fmv.md, modes.md §3). Decoding is FFmpeg's
// mpegvideo parser + mpeg2video decoder — an LGPL build, dynamically linked.

#include <memory>
#include <string>
#include <vector>

#include "base/bytes.h"

namespace t4r {
class Disc;
}

namespace t4r::video {

// One decoded frame: RGBA8 in the framebuffer's memory order (0xAABBGGRR per u32).
struct FmvFrame {
    int width = 0;
    int height = 0;
    std::vector<u32> rgba;
};

// Streaming player for one movie record: movie m is record 47 + m (movie 12 = record 59 is
// empty). Frames come out in display order; the caller paces them. The stream is read from the
// disc in blocks, never slurped whole (records run 18–179 MB).
class FmvPlayer {
public:
    static constexpr int kFirstRecord = 47;
    static constexpr int kMovieCount = 28;
    static constexpr int kEmptyMovie = 12; // record 59 is empty
    static int record_for(int movie) { return kFirstRecord + movie; }

    FmvPlayer(); // out-of-line (with ~ and move): the pimpl idiom, Impl is incomplete here
    ~FmvPlayer();
    FmvPlayer(FmvPlayer&&) noexcept;
    FmvPlayer& operator=(FmvPlayer&&) noexcept;
    FmvPlayer(const FmvPlayer&) = delete;
    FmvPlayer& operator=(const FmvPlayer&) = delete;

    // Open movie `movie` (0..27) on `disc`. Returns false with `err` set when the record is
    // empty or FFmpeg refuses the stream.
    bool open(const Disc& disc, int movie, std::string& err);

    // Decode the next frame into `out`. Returns false at end of stream (or on decode failure).
    bool next(FmvFrame& out);

    int movie() const { return movie_; }
    int frames_done() const { return frames_done_; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    int movie_ = -1;
    int frames_done_ = 0;
};

} // namespace t4r::video
