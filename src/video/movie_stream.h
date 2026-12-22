#pragma once

// The movie records' interleave (docs/formats/mpeg2_fmv.md §2): blocks of 41 sectors, 39 of MPEG-2 video
// then 2 of stereo PS-ADPCM sound. Also the movie table and the ADPCM decode. No FFmpeg here.

#include <string>
#include <vector>

#include "base/bytes.h"

namespace t4r {
class Disc;
}

namespace t4r::video {

inline constexpr size_t kMovieSector = 2048;
inline constexpr size_t kMovieVideoBytes = 39 * kMovieSector;
inline constexpr size_t kMovieAudioBytes = 2 * kMovieSector;
inline constexpr size_t kMovieBlockBytes = kMovieVideoBytes + kMovieAudioBytes;
inline constexpr size_t kMovieChannelBytes = 0x200; // L and R alternate every 0x200 bytes, L first
inline constexpr int kMovieSampleRate = 44100;
inline constexpr int kMovieCount = 28;

// Row `movie` of the program's movie table at 0x31D690.
struct MovieInfo {
    int record = 0;      // DATA.BIN record (47 + row[0])
    int first_frame = 0; // pictures before this one are decoded but not shown
    int end_frame = 0;   // playback ends at this picture (<= 0: at the end of the stream)
};
bool movie_info(const Disc& disc, int movie, MovieInfo& out, std::string& err);

// Decodes one block's sound into interleaved stereo s16; keeps the ADPCM history between blocks.
class MovieAudioDecoder {
public:
    void decode(ByteSpan audio, std::vector<s16>& pcm);

private:
    s32 hist_[2][2] = {};
};

} // namespace t4r::video
