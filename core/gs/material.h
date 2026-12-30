#pragma once

// Textures and materials without the GS's memory (docs/specs/native_scene.md). The game's files hold plain images with their colours
// (docs/formats/texture_packets.md) and say where in that memory each would go; a model names its texture by that place. Here the place is
// only a name: an image stays as it is in the file, and what a model draws with is made once.

#include <array>
#include <memory>
#include <unordered_map>
#include <vector>

#include "gs/draw.h"

namespace t4r::gs {

struct Material {
    std::shared_ptr<const Texture> tex; // null: none
    std::shared_ptr<const std::array<u32, 256>> colours;
    Axis u, v;
    u32 how = 0; // of the texture and the colour: times, the texture's alone, times and more light, the same with its own alpha
    bool shadow = false; // in place of a texture: the shadow's mask
    bool screen = false; // or the picture as it is so far
    bool kept = false; // or the one kept at the last frame's end
    bool own_alpha = false, fog = false, blend = false;
    bool layer = false; // it was blended (gs/solid.h)
    u32 a = 0, b = 0, c = 0, d = 0, fix = 0; // (a - b) * c + d
    bool tested = false; // the alpha
    u32 test = 1, least = 0, failed = 0, depth = 1;
    mutable std::weak_ptr<const Material> plain; // the same without the blend and the test, for its solid triangles (gs/solid.h)
    mutable std::array<u16, 4> slot{}; // the GS's own: where each of its sets of looks may have this one
};

// What is made of the game's data (meshes, images, materials) goes when it was not drawn for so many frames, half a minute: the game loads
// other data in its place at each fight, and what comes back is made again.
constexpr u32 kKeptFrames = 1800;

class Images {
  public:
    // What some materials were made of: the tiles, 32 to a page, and what lay in them. Other pictures come and go beside them in the same page in
    // each frame (the small ones of the hits, in stages 9 and 15), and some take turns in one place.
    struct Under {
        struct Used {
            u32 tiles; // a bit each
            u64 lay;
        };
        std::vector<u16> pages; // read each time, the rest only when something came to one of them
        std::vector<Used> used; // of each page
        u32 when = 0; // now(), when they were made or last found to be the same
        void clear() { pages.clear(), used.clear(); }
    };
    // The same places are to be filled again, a stage's at each round's start, most often with the same images: nothing lies there any more, but what was
    // made stays, and an image is the one it was if every byte is.
    void again();
    // From again() to here the images that come are a stage's own, which tidy() leaves alone until another stage's come. True: they did, more
    // new ones than known ones (a moving texture may be at a step not seen yet); then what did not come again goes.
    bool settled();
    // What lies where, kept aside while something else is made of other images, and put back: what was made stays, the places are as they were.
    void keep_places();
    void put_back();
    void tidy(u32 frame); // lets go of what was not used for long; now and then, with the number of frames so far
    // The images at `at` of the RAM, one after another in at most so many bytes. False: something else is there too.
    bool put(ByteSpan ram, u32 at, u32 bytes);
    // One of them: rows of so many pixels; the place, the buffer's width and the format are the GS's names for where it would go.
    bool put_one(ByteSpan ram, u32 data, u32 bytes, u32 place, u32 width, u32 psm, u32 w, u32 h, u32 x, u32 y);
    // What a part is drawn with, or null: its texture is none of these images. `under`: its tiles, added to those there.
    // `used`: the least and the greatest s and t of the part's corners, where a header may name more than the images there are.
    std::shared_ptr<const Material> material(const MeshPart& part, Under& under, const float (*used)[2] = nullptr, bool* cut = nullptr);
    u32 now() const { return now_; }
    void made(Under& under) const; // of these tiles as they lie now
    bool still(Under& under) const; // whether the same lies there

  private:
    bool changed(const std::vector<u16>& pages, u32 since) const; // whether another image came to one of them
    u64 lay(u32 page, u32 tiles) const;
    struct Image {
        u32 id = 0, psm = 0;
        int w = 0, h = 0;
        std::vector<u8> px; // rows from the top: 4 or 8 bits, or the colours
    };
    using Ref = std::shared_ptr<const Image>;
    // An image is so many tiles of 32 by 16, 16 by 16 or 8 by 8 (4 bits, 8 bits, colours), each with a number of its own: a model may
    // name its texture by any of them.
    struct Tile {
        Ref image;
        u16 x = 0, y = 0;
    };
    struct Rect {
        int x, y, w, h;
    };
    u64 lies(u32 place, u32 width, u32 psm, const Rect& r, Under& under) const; // a sum of the tiles there, or 0: not all of them are
    template <class F> void read(u32 place, u32 width, u32 psm, const Rect& r, F to) const; // to(n, image, pixel)
    struct Known {
        Ref image;
        // Where its tiles lie, since it comes there again every frame.
        u32 x = 0, y = 0;
        std::vector<u16> tiles, pages;
        u32 there = 0; // now(), when all of them were found as they should be
        u32 seen = 0; // frame_
        u32 stage = 0; // stages_, when it came as a stage's own
        bool sure = true; // all its bytes are those in the RAM, but for changes put_one's look at some of them would show
    };
    std::unordered_map<u64, Known> known_; // by where in the RAM and what
    // What lay there last. A picture's words are looked at a quarter at a time: another one differs in some of any quarter, and what
    // shows in none of them this time shows the next.
    struct There {
        Known* known = nullptr;
        u64 sums[4] = {};
        u32 turn = 0;
    };
    std::unordered_map<u64, There> there_; // by where; goes whenever something of known_ does
    std::vector<Tile> tiles_{std::vector<Tile>(16384)}, aside_; // aside_: empty, or keep_places()'s
    std::array<u32, 512> page_changed_{}; // 32 tiles each
    std::unordered_map<u64, std::shared_ptr<const Texture>> textures_;
    std::unordered_map<u64, std::shared_ptr<const std::array<u32, 256>>> colours_;
    struct Made {
        std::shared_ptr<const Material> it;
        u32 seen = 0; // frame_, when it was asked for or somebody else still had it
    };
    std::unordered_map<u64, Made> materials_;
    u32 ids_ = 0, now_ = 1, frame_ = 0, stages_ = 1;
    bool fresh_ = false;
    u32 others_ = 0, same_ = 0; // images that came while it was
};

} // namespace t4r::gs
