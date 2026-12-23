#pragma once

// One of the game's films, as mode 8 shows it (docs/specs/modes.md §3): a picture every two fields, with its sound; or by the time, when
// the port's decoder does that (FilmDecoder::at).

#include <memory>
#include <string>
#include <vector>

#include "gs/draw.h"
#include "platform/platform.h"

namespace t4r {

class Film {
public:
    ~Film();
    bool open(Platform& on, const Disc& disc, int film, std::string& err);
    bool step(); // one field; true: there is another picture
    void draw(u32* px) const; // the picture, into 640 by 448 pixels
    // The same for a painter, without a copy of it when it has that size. Once a picture: draw() has nothing after it.
    std::shared_ptr<const gs::Texture> take();
    int picture() const; // its number
    bool over() const { return over_; }
    int fields() const { return fields_; } // shown so far

private:
    Platform* on_ = nullptr;
    std::unique_ptr<FilmDecoder> decoder_;
    FilmDecoder::Picture picture_;
    std::vector<s16> pcm_;
    bool over_ = false;
    int fields_ = 0;  // 59.94 a second
    u64 pcm_sent_ = 0; // stereo frames given to the port
};

} // namespace t4r
