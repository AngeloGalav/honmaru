#include "gs/material.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <utility>

#include "gs/vram.h"

namespace t4r::gs {

namespace {
constexpr u32 kColours = 0x00, kEight = 0x13, kFour = 0x14;
constexpr u32 bits(u64 v, u32 at, u32 n) { return u32(v >> at) & ((1u << n) - 1); }
u64 mix(u64 h, u64 v) {
    h = (h ^ v) * 0x9E3779B97F4A7C15ull;
    return h ^ h >> 32;
}
constexpr int tile_w(u32 psm) { return psm == kFour ? 32 : psm == kEight ? 16 : 8; }
constexpr int tile_h(u32 psm) { return psm == kColours ? 8 : 16; }
u32 tile_at(u32 psm, u32 place, u32 width, u32 x, u32 y) { return u32(Vram::row(psm, place, std::max(1u, width), y).at(x)) >> (11 - psm_info(psm).unit) & 16383; }
size_t bytes_of(u32 psm, size_t pixels) { return psm == kColours ? 4 * pixels : psm == kEight ? pixels : (pixels + 1) / 2; }
} // namespace

void Images::again() {
    there_.clear();
    std::fill(tiles_.begin(), tiles_.end(), Tile{}), aside_.clear();
    for (auto& [sum, k] : known_)
        k.there = 0, k.sure = false;
    page_changed_.fill(++now_);
    fresh_ = true, others_ = same_ = 0;
}
bool Images::settled() {
    if (!std::exchange(fresh_, false) || others_ <= same_)
        return false;
    std::erase_if(known_, [](const auto& e) { return !e.second.sure; }); // there_ has none of them: again() emptied it
    stages_++;
    for (auto& [sum, k] : known_)
        k.stage = stages_;
    return true;
}

void Images::keep_places() {
    if (aside_.empty())
        aside_ = tiles_;
}
void Images::put_back() {
    if (aside_.empty())
        return;
    tiles_ = std::exchange(aside_, {});
    page_changed_.fill(++now_);
}
void Images::tidy(u32 frame) {
    frame_ = frame;
    if (std::erase_if(known_, [&](const auto& e) { return frame - e.second.seen > kKeptFrames && e.second.stage != stages_; })) // the tiles keep theirs
        there_.clear();
    std::erase_if(materials_, [&](auto& e) {
        if (e.second.it.use_count() > 1)
            e.second.seen = frame;
        return !e.second.it || frame - e.second.seen > kKeptFrames;
    });
    // These are their materials'.
    std::erase_if(textures_, [](const auto& e) { return e.second.use_count() <= 1; });
    std::erase_if(colours_, [](const auto& e) { return e.second.use_count() <= 1; });
}

bool Images::changed(const std::vector<u16>& pages, u32 since) const {
    return std::any_of(pages.begin(), pages.end(), [&](u16 p) { return page_changed_[p] > since; });
}

u64 Images::lay(u32 page, u32 tiles) const {
    u64 sum = 0;
    for (u32 left = tiles; left; left &= left - 1) {
        const Tile& t = tiles_[page * 32 + u32(std::countr_zero(left))];
        sum = mix(sum, t.image ? u64(t.image->id) << 32 | u64(t.x) << 16 | t.y : 0);
    }
    return sum;
}
void Images::made(Under& under) const {
    for (size_t k = 0; k < under.pages.size(); k++)
        under.used[k].lay = lay(under.pages[k], under.used[k].tiles);
    under.when = now_;
}
bool Images::still(Under& under) const {
    if (under.when == now_)
        return true;
    if (!changed(under.pages, under.when))
        return under.when = now_, true;
    for (size_t k = 0; k < under.pages.size(); k++)
        if (page_changed_[under.pages[k]] > under.when && lay(under.pages[k], under.used[k].tiles) != under.used[k].lay)
            return false;
    under.when = now_;
    return true;
}

bool Images::put_one(ByteSpan ram, u32 data, u32 n, u32 place, u32 width, u32 psm, u32 w, u32 h, u32 x_at, u32 y_at) {
    data &= 0x1FFFFFFF;
    if (data > ram.size() || n > ram.size() - data)
        return false;
    if ((psm != kColours && psm != kEight && psm != kFour) || w == 0 || h == 0 || bytes_of(psm, size_t(w) * h) > n)
        return false;
    // The same as before? A palette is read whole, of a picture some words.
    const u64 where = mix(mix(data | u64(place & 0x3FFF) << 32 | u64(width & 63) << 46 | u64(psm) << 52, u64(w) | u64(h) << 32), 0); // each with bits of its own
    const u32 words = n / 4, step = n <= 1024 ? 1 : words / 61, turns = n <= 1024 ? 1 : 4;
    const auto sum_of = [&](u32 turn) {
        if (turns == 1) { // four words at a time, each in a lane of its own; the rest of them one by one
            typedef u32 U4 __attribute__((vector_size(16)));
            U4 all = {1, 2, 3, 4};
            u32 i = 0;
            for (; i + 4 <= words; i += 4) {
                U4 v;
                std::memcpy(&v, ram.data() + data + 4 * i, sizeof v);
                all = (all ^ v) * 0x9E3779B1u, all ^= all >> 15;
            }
            u64 sum = mix(mix(0, u64(all[0]) << 32 | all[1]), u64(all[2]) << 32 | all[3]);
            for (; i < words; i++)
                sum = mix(sum, rd32(ram, data + 4 * i));
            return sum;
        }
        // (In two halves of 32 bits, for a 32-bit processor. Each step can be undone, so one word that changed always shows.)
        u32 one = 0, two = 0;
        for (u32 i = turn * step; i < words; i += turns * step) {
            const u32 v = rd32(ram, data + 4 * i);
            one = (one ^ v) * 0x9E3779B1u, one ^= one >> 15;
            two = std::rotl(two + v, 11) * 0x85EBCA77u;
        }
        return u64(one) << 32 | two;
    };
    if (known_.size() > 4096) // the tiles keep theirs
        there_.clear(), known_.clear(), textures_.clear(), colours_.clear(), materials_.clear();
    if (materials_.size() > 4096)
        materials_.clear();
    There& last = there_[where];
    const u32 turn = last.turn++ % turns;
    if (!last.known || sum_of(turn) != last.sums[turn]) {
        u64 sum = where;
        for (u32 t = 0; t < turns; t++)
            last.sums[t] = sum_of(t), sum = mix(sum, last.sums[t]);
        last.known = &known_[sum];
    }
    Known& k = *last.known;
    k.seen = frame_;
    if (fresh_)
        k.stage = stages_;
    if (!std::exchange(k.sure, true) && k.image && std::memcmp(k.image->px.data(), ram.data() + data, k.image->px.size()) != 0)
        k.image = nullptr;
    if (fresh_)
        (k.image ? same_ : others_)++;
    if (!k.image) {
        auto image = std::make_shared<Image>();
        image->id = ++ids_, image->psm = psm, image->w = int(w), image->h = int(h);
        image->px.assign(ram.begin() + data, ram.begin() + data + long(bytes_of(psm, size_t(w) * h)));
        k.image = std::move(image);
    }
    const int x0 = int(x_at), y0 = int(y_at), tw = tile_w(psm), th = tile_h(psm);
    if (x0 % tw || y0 % th)
        return false;
    if (k.tiles.empty() || k.x != x_at || k.y != y_at) {
        k.x = x_at, k.y = y_at, k.there = 0;
        k.tiles.clear(), k.pages.clear();
        for (int y = 0; y < int(h); y += th)
            for (int x = 0; x < int(w); x += tw) {
                const u32 t = tile_at(psm, place, width, u32(x0 + x), u32(y0 + y));
                k.tiles.push_back(u16(t));
                if (std::find(k.pages.begin(), k.pages.end(), u16(t >> 5)) == k.pages.end())
                    k.pages.push_back(u16(t >> 5));
            }
    }
    if (k.there && !changed(k.pages, k.there)) // nothing came to its pages since
        return true;
    bool came = false;
    const u16* t = k.tiles.data();
    for (int y = 0; y < int(h); y += th)
        for (int x = 0; x < int(w); x += tw, t++)
            if (Tile& tile = tiles_[*t]; tile.image != k.image || tile.x != x || tile.y != y)
                tile = {k.image, u16(x), u16(y)}, page_changed_[*t >> 5] = ++now_, came = true;
    k.there = came ? 0 : now_;
    return true;
}

bool Images::put(ByteSpan ram, u32 at, u32 bytes) {
    at &= 0x1FFFFFFF;
    if (at > ram.size() || bytes > ram.size() - at)
        return false;
    const u32 end = at + bytes;
    while (at + 0x60 <= end) {
        const u64 to = rd64(ram, at + 0x10), where = rd64(ram, at + 0x20), size = rd64(ram, at + 0x30);
        const u32 data = at + 0x60, n = 16 * (rd32(ram, at + 0x50) & 0x7FFF);
        const u32 psm = bits(to, 56, 6), w = bits(size, 0, 12), h = bits(size, 32, 12);
        if ((rd32(ram, at) & 0x7FFF) != 1 || (rd32(ram, at + 0x18) & 0x7F) != 0x50 || (rd32(ram, at + 0x38) & 0x7F) != 0x52 || rd32(ram, at + 0x54) >> 26 != 2 || n > end - data)
            return false;
        if (!put_one(ram, data, n, bits(to, 32, 14), bits(to, 48, 6), psm, w, h, bits(where, 32, 11), bits(where, 48, 11)))
            return false;
        at = data + n;
    }
    return true;
}

u64 Images::lies(u32 place, u32 width, u32 psm, const Rect& r, Under& under) const {
    const int tw = tile_w(psm), th = tile_h(psm);
    u64 sum = mix(mix(psm, u64(r.x) << 32 | u64(r.y)), u64(r.w) << 32 | u64(r.h));
    bool all = true;
    for (int y = r.y / th * th; y < r.y + r.h; y += th)
        for (int x = r.x / tw * tw; x < r.x + r.w; x += tw) {
            const u32 n = tile_at(psm, place, width, u32(x), u32(y));
            const size_t k = size_t(std::find(under.pages.begin(), under.pages.end(), u16(n >> 5)) - under.pages.begin());
            if (k == under.pages.size())
                under.pages.push_back(u16(n >> 5)), under.used.push_back({0, 0});
            under.used[k].tiles |= 1u << (n & 31);
            const Tile& t = tiles_[n];
            if (!t.image || t.image->psm != psm || t.x + std::min(tw, r.x + r.w - x) > t.image->w || t.y + std::min(th, r.y + r.h - y) > t.image->h)
                all = false;
            else
                sum = mix(sum, u64(t.image->id) << 32 | u64(t.x) << 16 | t.y);
        }
    return all ? sum | 1 : 0;
}

// to(n, image, p, count): the rectangle's texels from n on are the image's from p on. Tile by tile.
template <class F> void Images::read(u32 place, u32 width, u32 psm, const Rect& r, F to) const {
    const int tw = tile_w(psm), th = tile_h(psm);
    for (int ty = r.y / th * th; ty < r.y + r.h; ty += th)
        for (int tx = r.x / tw * tw; tx < r.x + r.w; tx += tw) {
            const Tile& t = tiles_[tile_at(psm, place, width, u32(tx), u32(ty))];
            const int from = std::max(tx, r.x), n = std::min(tx + tw, r.x + r.w) - from;
            for (int y = std::max(ty, r.y); y < std::min(ty + th, r.y + r.h); y++)
                to(size_t(y - r.y) * size_t(r.w) + size_t(from - r.x), *t.image, size_t(t.y + y - ty) * size_t(t.image->w) + size_t(t.x + from - tx), size_t(n));
        }
}

std::shared_ptr<const Material> Images::material(const MeshPart& part, Under& under, const float (*used)[2], bool* cut_to) {
    const auto reg = [&](u32 k) { return part.head[k][0] | u64(part.head[k][1]) << 32; };
    // The usual header: the blend, the texture's edges, the texture and the test, in this order.
    if ((part.head[0][2] & 0xFFFF) != 0xE68E || (part.head[1][2] & 0x7F) != 0x42 || (part.head[4][2] & 0x7F) != 0x47 || part.prim >> 9 & 1)
        return nullptr;
    const u64 mix_of = reg(1), clamp = reg(2), tex = reg(3), test = reg(4);
    const bool textured = part.prim & 0x10;
    const u32 psm = bits(tex, 20, 6), place = bits(tex, 0, 14), width = bits(tex, 14, 6), table = bits(tex, 37, 14);
    Axis u{bits(clamp, 0, 2), 1 << std::min(10u, bits(tex, 26, 4)), int(bits(clamp, 4, 10)), int(bits(clamp, 14, 10))};
    Axis v{bits(clamp, 2, 2), 1 << std::min(10u, bits(tex, 30, 4)), int(bits(clamp, 24, 10)), int(bits(clamp, 34, 10))};
    const auto reach = [](const Axis& a, int& from, int& n) {
        int to = a.size - 1;
        from = 0;
        if (a.mode == 2)
            from = std::min(a.lo, a.hi), to = std::max(a.lo, a.hi);
        else if (a.mode == 3)
            from = a.hi, to = a.hi | a.lo;
        n = to - from + 1;
    };
    Rect r{};
    reach(u, r.x, r.w), reach(v, r.y, r.h);
    const Rect palette = psm == kEight ? Rect{0, 0, 16, 16} : Rect{0, 0, 8, 2};
    u64 texels = 0, colours = 0;
    const bool shadow = textured && psm == 0x02 && place == 0x3B60; // the only picture the game draws for its models
    const bool screen = textured && psm == 0x01 && place == 0 && width == 10 && u.mode == 2 && v.mode == 2 && !bits(tex, 34, 1);
    const bool kept = textured && (psm == kColours || (psm == 0x01 && !bits(tex, 34, 1))) && place == 0x15B * 32 && width == 8; // where `Gs::keep` puts it
    if (textured && !shadow && !screen && !kept) {
        if ((psm != kFour && psm != kEight) || bits(tex, 51, 4) || bits(tex, 55, 1) || bits(tex, 56, 5) || bits(tex, 61, 3) != 1)
            return nullptr;
        texels = lies(place, width, psm, r, under);
        if (!texels && used && u.mode < 3 && v.mode < 3) { // then only what the corners use has to be there
            if (cut_to)
                *cut_to = true;
            const auto cut = [](Axis& a, int& from, int& n, const float (&of)[2]) {
                if (a.mode != 2 && (of[0] < -0.001f || of[1] > 1.001f)) // it repeats
                    return false;
                // A hair over is not a texel more: the ribbon behind a limb goes to 0.87500006 of 64, and its picture has 56.
                constexpr float kHair = 1.0f / 64;
                const int lo = std::max(from, int(std::floor(of[0] * float(a.size) + kHair))), hi = std::min(from + n, int(std::ceil(of[1] * float(a.size) - kHair))) - 1;
                if (hi < lo)
                    return false;
                from = lo, n = hi - lo + 1, a.lo = lo, a.hi = hi, a.mode = 2;
                return true;
            };
            if (cut(u, r.x, r.w, used[0]) && cut(v, r.y, r.h, used[1]))
                texels = lies(place, width, psm, r, under);
        }
        colours = lies(table, 1, kColours, palette, under);
        if (!texels || !colours)
            return nullptr;
    }
    const u64 key = mix(mix(mix(mix(mix(mix(u64(part.prim & 0x7FF) << 40, mix_of & 0xFFFFFFFFFF), test), texels), colours), clamp), tex);
    Made& entry = materials_[key];
    entry.seen = frame_;
    auto& made = entry.it;
    if (made)
        return made;
    auto m = std::make_shared<Material>();
    m->fog = part.prim & 0x20, m->blend = part.prim & 0x40;
    m->a = bits(mix_of, 0, 2), m->b = bits(mix_of, 2, 2), m->c = bits(mix_of, 4, 2), m->d = bits(mix_of, 6, 2), m->fix = bits(mix_of, 32, 8);
    m->tested = bits(test, 0, 1), m->test = bits(test, 1, 3), m->least = bits(test, 4, 8), m->failed = bits(test, 12, 2);
    m->depth = bits(test, 16, 1) ? bits(test, 17, 2) : 1;
    if (bits(test, 14, 1)) // by the picture's own alpha: not here
        return nullptr;
    if (!textured)
        return made = m;
    m->how = bits(tex, 35, 2), m->own_alpha = bits(tex, 34, 1);
    m->u = u, m->v = v;
    if (shadow || screen || kept) {
        m->shadow = shadow, m->screen = screen, m->kept = kept;
        return made = m;
    }
    auto& t = textures_[texels];
    if (!t) {
        auto cut = std::make_shared<Texture>();
        cut->x0 = r.x, cut->y0 = r.y, cut->w = r.w, cut->h = r.h;
        cut->idx.resize(size_t(r.w) * size_t(r.h));
        read(place, width, psm, r, [&](size_t n, const Image& image, size_t p, size_t count) {
            u8* const to = cut->idx.data() + n;
            const u8* const px = image.px.data();
            if (psm == kEight)
                std::memcpy(to, px + p, count);
            else
                for (size_t k = 0; k < count; k++)
                    to[k] = u8(px[(p + k) / 2] >> ((p + k) & 1 ? 4 : 0) & 15);
        });
        t = std::move(cut);
    }
    m->tex = t;
    auto& c = colours_[colours];
    if (!c) {
        u32 raw[256]{};
        read(table, 1, kColours, palette, [&](size_t n, const Image& image, size_t p, size_t count) { std::memcpy(&raw[n], &image.px[4 * p], 4 * count); });
        auto all = std::make_shared<std::array<u32, 256>>();
        all->fill(0);
        for (u32 i = 0; i < (psm == kEight ? 256u : 16u); i++) // of 256 the second and third eight of every 32 change places
            (*all)[i] = raw[psm == kEight ? (i & 0xE7) | (i & 8) << 1 | (i & 16) >> 1 : i];
        c = std::move(all);
    }
    m->colours = c;
    return made = m;
}

} // namespace t4r::gs
