#include "video/movie_stream.h"

#include <algorithm>

#include "disc/disc.h"
#include "disc/elf.h"

namespace t4r::video {

bool movie_info(const Disc& disc, int movie, MovieInfo& out, std::string& err) {
    if (movie < 0 || movie >= kMovieCount) {
        err = "movie id out of range";
        return false;
    }
    const Bytes raw = disc.boot_elf(); // ElfImage keeps a span into it
    ElfImage elf;
    if (!elf.load(raw, err))
        return false;
    const ByteSpan row = elf.at(0x0031D690u + u32(movie) * 16, 16);
    if (row.size() < 16) {
        err = "movie table not mapped";
        return false;
    }
    out.record = 47 + int(rd32(row, 0));
    out.first_frame = s16(rd16(row, 4));
    out.end_frame = s16(rd16(row, 6));
    if (out.record >= disc.index().count() || disc.index()[out.record].size < kMovieBlockBytes) {
        err = "movie " + std::to_string(movie) + " (record " + std::to_string(out.record) + ") is empty";
        return false;
    }
    return true;
}

void MovieAudioDecoder::decode(ByteSpan audio, std::vector<s16>& pcm) {
    // The SPU2's predictor filters (docs/specs/sound.md §3.1).
    static constexpr s32 kFilter[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};
    const size_t pairs = audio.size() / (2 * kMovieChannelBytes);
    const size_t base = pcm.size();
    pcm.resize(base + pairs * 2 * (kMovieChannelBytes / 16) * 28);
    for (int ch = 0; ch < 2; ch++) {
        size_t w = base + size_t(ch);
        s32 h1 = hist_[ch][0], h2 = hist_[ch][1];
        for (size_t p = 0; p < pairs; p++)
            for (size_t f = 0; f < kMovieChannelBytes; f += 16) {
                const u8* b = audio.data() + (p * 2 + size_t(ch)) * kMovieChannelBytes + f;
                const int shift = b[0] & 15;
                const s32* k = kFilter[std::min(b[0] >> 4, 4)];
                for (int n = 0; n < 28; n++) {
                    const int nib = (b[2 + n / 2] >> ((n & 1) * 4)) & 15;
                    const s32 d = s32(s16(u16(nib << 12))) >> shift;
                    const s32 v = std::clamp(d + ((h1 * k[0] + h2 * k[1] + 32) >> 6), -32768, 32767);
                    h2 = h1;
                    h1 = v;
                    pcm[w] = s16(v);
                    w += 2;
                }
            }
        hist_[ch][0] = h1;
        hist_[ch][1] = h2;
    }
}

} // namespace t4r::video
