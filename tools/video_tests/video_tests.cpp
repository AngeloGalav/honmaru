// The movies (docs/formats/mpeg2_fmv.md), read from the user's disc. For each movie: the first pictures decode
// with no error, are 640x448 and change, and the sound is there and not clipped noise.
//   t4r_video_tests [movie] [frames] [out.wav]     (default: every movie, 120 frames)

#include <cstdio>
#include <cstdlib>
#include <fstream>

#include "common/files.h"
#include "disc/disc.h"
#include "linux/video/film_ffmpeg.h"

using namespace t4r;

int main(int argc, char** argv) {
    const char* path = std::getenv("T4R_DISC");
    if (!path) {
        std::puts("skipped: set T4R_DISC");
        return 0;
    }
    Disc disc;
    std::string err;
    if (!open_disc(disc, path, err)) {
        std::printf("FAIL open: %s\n", err.c_str());
        return 1;
    }
    const int only = argc > 1 ? std::atoi(argv[1]) : -1, frames = argc > 2 ? std::atoi(argv[2]) : 120;
    int fails = 0;
    for (int m = 0; m < video::kMovieCount; m++) {
        if (only >= 0 && m != only)
            continue;
        video::FfmpegFilm p;
        if (!p.open(disc, m, err)) {
            const bool ok = m == 12; // the disc has no movie 12
            std::printf("%s movie %d: %s\n", ok ? "PASS" : "FAIL", m, err.c_str());
            fails += !ok;
            continue;
        }
        FilmDecoder::Picture f;
        std::vector<u32> last;
        std::vector<s16> pcm;
        int n = 0, changed = 0;
        bool size_ok = true;
        while (n < frames && p.next(f)) {
            size_ok &= f.width == 640 && f.height == 448;
            changed += f.rgba != last;
            last = f.rgba;
            n++;
            p.read_audio(1u << 20, pcm);
        }
        size_t clipped = 0;
        for (s16 s : pcm)
            clipped += s == 32767 || s == -32768;
        // The sound read with n pictures covers them (blocks carry a little more than real time).
        const bool ok = n > 0 && size_ok && changed > 1 && p.errors() == 0 &&
                        double(pcm.size()) / 2 >= n * 44100.0 * 1001 / 30000 && clipped * 1000 < pcm.size();
        fails += !ok;
        std::printf("%s movie %d: record %d, shows [%d, %d), %d frames, %d changed, %d errors, %.2f s sound, %zu clipped\n",
                    ok ? "PASS" : "FAIL", m, p.info().record, p.info().first_frame, p.info().end_frame, n, changed,
                    p.errors(), double(pcm.size()) / 2 / 44100, clipped);
        if (argc > 3) {
            const u32 bytes = u32(pcm.size() * 2);
            const u32 h[11] = {0x46464952, bytes + 36, 0x45564157, 0x20746D66, 16, 0x00020001, 44100, 176400,
                               0x00100004, 0x61746164, bytes};
            std::ofstream w(argv[3], std::ios::binary);
            w.write(reinterpret_cast<const char*>(h), sizeof h);
            w.write(reinterpret_cast<const char*>(pcm.data()), std::streamsize(bytes));
        }
    }
    return fails ? 1 : 0;
}
