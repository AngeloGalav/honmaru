#include "game/film.h"

#include <algorithm>

#include "scene/canvas.h"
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

bool Film::step() {
    const bool own = decoder_->at() >= 0, due_now = own || fields_ % 2 == 0;
    fields_++;
    if (!due_now || over_)
        return false;
    const int was = decoder_->at();
    over_ = !decoder_->next(picture_);
    if (!own) {
        const u64 due = u64((fields_ - 1) / 2 + 1) * video::kMovieSampleRate * 1001 / 30000 + kLead;
        pcm_.clear();
        decoder_->read_audio(size_t(due - pcm_sent_), pcm_);
        pcm_sent_ += pcm_.size() / 2;
        on_->film_sound(pcm_.data(), pcm_.size() / 2, video::kMovieSampleRate);
    }
    return !over_ && (!own || fields_ == 1 || decoder_->at() != was);
}

int Film::picture() const { return decoder_->at() >= 0 ? decoder_->at() : (fields_ - 1) / 2; }

std::shared_ptr<const gs::Texture> Film::take() {
    auto t = std::make_shared<gs::Texture>();
    t->w = 640, t->h = 448, t->opaque = true;
    if (picture_.width == t->w && picture_.height == t->h && picture_.rgba.size() == size_t(640 * 448))
        t->rgba = std::move(picture_.rgba), picture_ = {};
    else
        t->rgba.resize(640 * 448), draw(t->rgba.data());
    return t;
}

void Film::draw(u32* px) const {
    std::fill_n(px, 640 * 448, 0xFF000000);
    const int w = picture_.width, h = picture_.height, x0 = (640 - w) / 2, y0 = (448 - h) / 2;
    for (int y = std::max(0, -y0); y < std::min(h, 448 - y0); y++)
        for (int x = std::max(0, -x0); x < std::min(w, 640 - x0); x++)
            px[(y + y0) * 640 + x + x0] = picture_.rgba[size_t(y) * size_t(w) + size_t(x)];
}

} // namespace t4r
