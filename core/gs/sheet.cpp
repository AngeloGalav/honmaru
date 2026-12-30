#include "gs/sheet.h"

#include <algorithm>
#include <cstdlib>
#include <numeric>

#include "gs/pack.h"

namespace t4r::gs {

bool Sheet::may(const Material& m) {
    return m.tex && m.colours && !m.tex->drawn && !m.tex->idx.empty() && !m.shadow && !m.screen && !m.kept && m.u.mode < 3 && m.v.mode < 3;
}

bool Sheet::alike(const Material& a, const Material& b) {
    return a.how == b.how && a.own_alpha == b.own_alpha && a.fog == b.fog && a.blend == b.blend && a.layer == b.layer && a.a == b.a && a.b == b.b && a.c == b.c && a.d == b.d && a.fix == b.fix && a.tested == b.tested &&
           a.test == b.test && a.least == b.least && a.failed == b.failed && a.depth == b.depth;
}

const Sheet::Piece* Sheet::find(const std::shared_ptr<const Material>& look) const {
    const auto it = std::find_if(pieces_.begin(), pieces_.end(), [&](const Piece& p) { return p.look == look; });
    return it == pieces_.end() ? nullptr : &*it;
}

// In rows, the highest first, on the smallest sheet that has room for them.
bool Sheet::lay(std::vector<Piece>& pieces, int& w, int& h) {
    std::vector<size_t> by(pieces.size());
    std::iota(by.begin(), by.end(), size_t(0));
    std::stable_sort(by.begin(), by.end(), [&](size_t a, size_t b) { return pieces[a].h > pieces[b].h; });
    const auto put = [&](int wide, int high) {
        int x = 0, y = 0, row = 0;
        for (const size_t k : by) {
            Piece& p = pieces[k];
            if (x + p.w > wide)
                x = 0, y += row, row = 0;
            if (x + p.w > wide || y + p.h > high)
                return false;
            p.x = x, p.y = y, x += p.w, row = std::max(row, p.h);
        }
        return true;
    };
    for (int size = 64 * 2; size <= kMost * kMost; size *= 2)
        for (int wide = 8; wide <= kMost; wide *= 2)
            if (const int high = size / wide; high >= 8 && high <= kMost && wide <= 4 * high && high <= 4 * wide && put(wide, high))
                return w = wide, h = high, true;
    return false;
}

// The colours of one more piece, each as it is or as one that is there and next to the same. False: there are too many.
bool Sheet::colour(Piece& p, std::vector<u32>& colours, int near) {
    for (size_t i = 0; i < 256; i++) {
        if (!p.used[i])
            continue;
        const u32 c = (*p.look->colours)[i];
        size_t best = size_t(std::find(colours.begin(), colours.end(), c) - colours.begin());
        if (best == colours.size() && near) {
            int least = 4 * near;
            for (size_t k = 0; k < colours.size(); k++) {
                const u32 d = colours[k];
                const int a = std::abs(int(c & 255) - int(d & 255)), b = std::abs(int(c >> 8 & 255) - int(d >> 8 & 255)), e = std::abs(int(c >> 16 & 255) - int(d >> 16 & 255));
                if (((c ^ d) >> 24 == 0) & (a <= near) & (b <= near) & (e <= near) && a + b + e < least)
                    best = k, least = a + b + e;
            }
        }
        if (best == colours.size()) {
            if (best == 256)
                return false;
            colours.push_back(c);
        }
        p.to[i] = u8(best);
    }
    return true;
}

bool Sheet::add(const std::shared_ptr<const Material>& look, const Reach& reach) {
    if (has(look))
        return true;
    const auto up = [](int n) { return (n + 2 * kRound + 7) & ~7; };
    Piece p{look, reach, 0, 0, up(reach.u1 - reach.u0), up(reach.v1 - reach.v0), std::vector<bool>(256), std::vector<u8>(256)};
    if (p.w > kMost || p.h > kMost)
        return false;
    std::array<u32, 256> times{};
    for (const u8 i : look->tex->idx)
        times[i]++;
    size_t clear = 0, solid = 0;
    for (size_t i = 0; i < 256; i++)
        if (times[i]) {
            const u32 alpha = (*look->colours)[i] >> 24;
            p.used[i] = true, clear += alpha <= 2 ? times[i] : 0, solid += alpha >= 128 ? times[i] : 0;
        }
    if (look->blend)
        p.cut = Texture::cut_out(clear, solid, look->tex->idx.size());
    std::vector<Piece> all = pieces_;
    all.push_back(p);
    int w = 0, h = 0;
    if (!lay(all, w, h))
        return false;
    // As it is so far, if that will do; else all of them anew, a little less exact. Most that fail do so at the least exact, so that is asked first.
    std::vector<u32> colours = colours_;
    int near = near_;
    // Packed, all of them are drawn the one way or the other.
    const auto packs = [&](const Piece& a) { return a.cut == all[0].cut && packs_->well(a.look); };
    if (near == kFull) {
        if (!packs(all.back()))
            return false;
    } else if (!colour(all.back(), colours, near)) {
        const auto anew = [&](int by) {
            colours.clear();
            return std::all_of(all.begin(), all.end(), [&](Piece& a) { return colour(a, colours, by); });
        };
        if (near == kNear || !anew(kNear)) {
            if (!packs_ || !std::all_of(all.begin(), all.end(), packs))
                return false;
            near = kFull;
        } else {
            while (++near < kNear && !anew(near))
                ;
            if (near == kNear)
                anew(near);
        }
    }
    pieces_ = std::move(all), colours_ = std::move(colours), near_ = near, w_ = w, h_ = h;
    return true;
}

std::vector<u64> Sheet::what() const {
    std::vector<u64> all;
    for (const Piece& p : pieces_)
        all.push_back(reinterpret_cast<uintptr_t>(p.look.get())), all.push_back(u64(u32(p.reach.u0)) << 32 | u32(p.reach.v0)), all.push_back(u64(u32(p.reach.u1)) << 32 | u32(p.reach.v1));
    return all;
}

std::vector<std::shared_ptr<const Material>> Sheet::looks() const {
    std::vector<std::shared_ptr<const Material>> all;
    for (const Piece& p : pieces_)
        all.push_back(p.look);
    return all;
}

bool Sheets::well(const std::shared_ptr<const Material>& look) {
    auto& [of, is] = well_[look.get()];
    if (of.lock() != look)
        of = look, is = packs_well(*look->tex, *look->colours);
    return is;
}

std::shared_ptr<const Material> Sheets::of(const Sheet& sheet) {
    One& one = all_[sheet.what()];
    std::shared_ptr<const Material> is = one.made.lock();
    if (!is)
        is = sheet.make(), one = {is, sheet.looks()};
    return is;
}

std::shared_ptr<const Material> Sheet::make() const {
    const auto tex = std::make_shared<Texture>();
    const bool full = near_ == kFull;
    std::vector<u32> rgba(full ? texels() : 0);
    tex->cut = std::all_of(pieces_.begin(), pieces_.end(), [&](const Piece& p) { return p.cut == pieces_[0].cut; }) ? pieces_[0].cut : s8(-1);
    tex->w = w_, tex->h = h_, tex->idx.resize(full ? 0 : texels());
    for (const Piece& p : pieces_) {
        const Material& m = *p.look;
        const Texture& t = *m.tex;
        for (int y = 0; y < p.h; y++) {
            const int v = std::clamp(m.v(p.reach.v0 - kRound + y) - t.y0, 0, t.h - 1);
            for (int x = 0; x < p.w; x++) {
                const int u = std::clamp(m.u(p.reach.u0 - kRound + x) - t.x0, 0, t.w - 1);
                const size_t to = size_t(p.y + y) * size_t(w_) + size_t(p.x + x);
                const u8 is = t.idx[size_t(v) * size_t(t.w) + size_t(u)];
                if (full)
                    rgba[to] = (*m.colours)[is];
                else
                    tex->idx[to] = p.to[is];
            }
        }
    }
    std::shared_ptr<std::array<u32, 256>> colours;
    if (full)
        tex->packed = pack(rgba, w_, h_);
    else
        colours = std::make_shared<std::array<u32, 256>>(), std::copy(colours_.begin(), colours_.end(), colours->begin());
    const auto made = std::make_shared<Material>(*pieces_[0].look);
    made->tex = tex, made->colours = colours, made->u = {1, w_, 0, 0}, made->v = {1, h_, 0, 0}, made->plain.reset(), made->slot = {};
    return made;
}

void Sheet::place(const std::shared_ptr<const Material>& look, float (&to)[4]) const {
    const Piece& p = *find(look);
    to[0] = float(look->u.size) / float(w_), to[1] = float(look->v.size) / float(h_);
    to[2] = float(p.x + kRound - p.reach.u0) / float(w_), to[3] = float(p.y + kRound - p.reach.v0) / float(h_);
}

} // namespace t4r::gs
