#include "game/film.h"

#include <algorithm>

#include "video/movie_stream.h"

namespace t4r {

namespace {
constexpr u64 kLead = video::kMovieSampleRate / 15; // the sound ahead of the picture, against gaps
}

Film::~Film() {
    if (on_)
        on_->film_sound_stop();
}

bool Film::open(Platform& on, const Disc& disc, int film, std::string& err) {
    decoder_ = on.film();
    if (!decoder_) {
        err = "this build can't play films";
        return false;
    }
    if (!decoder_->open(disc, film, err))
        return false;
    on_ = &on;
    on.film_sound_stop();
    return true;
}

void Film::draw(u32* px) {
    if (fields_ % 2 == 0 && !over_) {
        over_ = !decoder_->next(picture_);
        const u64 due = u64(fields_ / 2 + 1) * video::kMovieSampleRate * 1001 / 30000 + kLead;
        pcm_.clear();
        decoder_->read_audio(size_t(due - pcm_sent_), pcm_);
        pcm_sent_ += pcm_.size() / 2;
        on_->film_sound(pcm_.data(), pcm_.size() / 2, video::kMovieSampleRate);
    }
    std::fill_n(px, 640 * 448, 0xFF000000);
    const int w = picture_.width, h = picture_.height, x0 = (640 - w) / 2, y0 = (448 - h) / 2;
    for (int y = std::max(0, -y0); y < std::min(h, 448 - y0); y++)
        for (int x = std::max(0, -x0); x < std::min(w, 640 - x0); x++)
            px[(y + y0) * 640 + x + x0] = picture_.rgba[size_t(y) * size_t(w) + size_t(x)];
    fields_++;
}

} // namespace t4r
