#pragma once

// Many parts of a stage's models are drawn alike but for their texture: a wall's posters, a tree's leaves. A sheet is one texture with what such parts show of
// theirs, side by side, so they can be one draw (join_parts). Each piece has some texels round it, as they would come beside it on its own texture, for the
// filter; and the sheet has the 256 colours of all: where they are more, those that differ by next to nothing become one. Where that will not do either it is
// packed in full colour, for a painter that takes that (gs/pack.h).

#include <algorithm>
#include <map>
#include <memory>
#include <vector>

#include "gs/material.h"

namespace t4r::gs {

struct Reach { // what is used of a texture, in texels and past its edges too: from, and up to but without
    int u0 = 0, v0 = 0, u1 = 0, v1 = 0;
};

// The colours of a sheet so far, a channel at a time: all of them are compared with another at once.
struct SheetColours {
    alignas(16) u8 r[256], g[256], b[256], a[256];
    size_t n = 0;
    void add(u32 c) { r[n] = u8(c), g[n] = u8(c >> 8), b[n] = u8(c >> 16), a[n] = u8(c >> 24), n++; }
    // The first of those that differ least from `c`, by at most `near` in a channel and not in the alpha; n: there is none.
    size_t nearest(u32 c, int near) const {
        if (n == 0)
            return n;
        const u8 cr = u8(c), cg = u8(c >> 8), cb = u8(c >> 16), ca = u8(c >> 24), most = u8(near);
        alignas(16) u8 off[256];
        const size_t all = (n + 15) & ~size_t(15);
        for (size_t at = 0; at < all; at += 16)
            for (size_t k = at; k < at + 16; k++) {
                const u8 x = u8(std::max(r[k], cr) - std::min(r[k], cr)), y = u8(std::max(g[k], cg) - std::min(g[k], cg)), z = u8(std::max(b[k], cb) - std::min(b[k], cb));
                const u8 worst = std::max(std::max(x, y), std::max(z, u8(a[k] == ca ? 0 : 255)));
                off[k] = worst > most ? u8(255) : u8(x + y + z);
            }
        std::fill(off + n, off + all, u8(255));
        u8 least = 255;
        for (size_t at = 0; at < all; at += 16)
            for (size_t k = at; k < at + 16; k++)
                least = std::min(least, off[k]);
        return least == 255 ? n : size_t(std::find(off, off + n, least) - off);
    }
};

class Sheets;

class Sheet {
  public:
    explicit Sheet(Sheets* packs = nullptr) : packs_(packs) {} // null: with 256 colours only
    static constexpr int kRound = 4, kMost = 256; // the texels round a piece; the most a sheet is wide and high
    static bool may(const Material& look);                       // it can go on one
    static bool alike(const Material& a, const Material& b);     // but for the texture and its colours
    // False: there is no room, or there are too many colours; the sheet is as it was.
    bool add(const std::shared_ptr<const Material>& look, const Reach& reach);
    bool has(const std::shared_ptr<const Material>& look) const { return find(look) != nullptr; }
    const std::shared_ptr<const Material>& first() const { return pieces_[0].look; }
    size_t pieces() const { return pieces_.size(); }
    size_t texels() const { return size_t(w_) * size_t(h_); }
    std::vector<u64> what() const; // the same for sheets that are the same
    std::shared_ptr<const Material> make() const;
    std::vector<std::shared_ptr<const Material>> looks() const;
    // Where a place on the piece's own texture is on the sheet: s and t times the first two, and the last two more.
    void place(const std::shared_ptr<const Material>& look, float (&to)[4]) const;

  private:
    struct Piece {
        std::shared_ptr<const Material> look;
        Reach reach;
        int x = 0, y = 0, w = 0, h = 0; // on the sheet, with what is round it
        std::vector<bool> used;         // its colours
        std::vector<u8> to;             // each of its colours on the sheet
        s8 cut = -1;                    // Texture::cut, where that says how it is drawn
    };
    const Piece* find(const std::shared_ptr<const Material>& look) const;
    static bool lay(std::vector<Piece>& pieces, int& w, int& h);
    static constexpr int kNear = 3, kFull = kNear + 1; // how much a channel of a colour may be off, where there are more than 256
    static bool colour(Piece& piece, std::vector<u32>& colours, int near);
    std::vector<Piece> pieces_;
    std::vector<u32> colours_;
    int w_ = 0, h_ = 0, near_ = 0; // kFull: it is packed
    Sheets* packs_;
};

// The sheets there are: a stage has many a model more than once, and the same pieces are one texture.
class Sheets {
  public:
    std::shared_ptr<const Material> of(const Sheet& sheet);
    bool packs = false; // whether they may be
    bool well(const std::shared_ptr<const Material>& look); // packs_well
    void tidy() {
        std::erase_if(all_, [](const auto& e) { return e.second.made.expired(); });
        std::erase_if(well_, [](const auto& e) { return e.second.first.expired(); });
    }

  private:
    struct One {
        std::weak_ptr<const Material> made;
        std::vector<std::shared_ptr<const Material>> looks; // kept, for their addresses are what it is known by
    };
    std::map<std::vector<u64>, One> all_;
    std::map<const Material*, std::pair<std::weak_ptr<const Material>, bool>> well_;
};

} // namespace t4r::gs
