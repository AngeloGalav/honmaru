#include "gs/solid.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <map>

namespace t4r::gs {

namespace {
constexpr u32 kWhole = 0x80; // the alpha that is one
constexpr float kReach = 1.01f; // from a texel's middle, how far a filtered place still sees it

// What becomes of a pixel whose alpha is one.
enum class Fate { as_it_was, drawn, nothing };
bool passes(const Material& m); // an alpha of one, its test
Fate fate(const Material& m) {
    if (!m.tex || !m.colours || m.tex->drawn || m.tex->idx.empty() || m.shadow || m.screen || m.kept || m.how != 0)
        return Fate::as_it_was;
    if (!passes(m))
        return m.failed == 0 ? Fate::nothing : Fate::as_it_was;
    const bool over = m.a == 0 && m.b == 1 && m.c == 0 && m.d == 1; // (its colour - what is there) * alpha + what is there
    return m.blend && over ? Fate::drawn : Fate::as_it_was;
}

bool passes(const Material& m) {
    if (!m.tested)
        return true;
    switch (m.test) {
    case 0: return false;
    case 1: return true;
    case 2: return kWhole < m.least;
    case 3: return kWhole <= m.least;
    case 4: return kWhole == m.least;
    case 5: return kWhole >= m.least;
    case 6: return kWhole > m.least;
    default: return kWhole != m.least;
    }
}

// The next whole numbers, as floor and ceil have them; of numbers that fit.
int down(float v) {
    const int is = int(v);
    return is - (float(is) > v);
}
int up(float v) {
    const int is = int(v);
    return is + (float(is) < v);
}

// Whether every texel the triangle can touch has the whole alpha.
bool solid(const Material& m, const SolidTexels::Mask& mask, const MeshCorner* const (&c)[3]) {
    float x[3], y[3];
    for (int k = 0; k < 3; k++) {
        if (c[k]->rgba >> 24 != kWhole)
            return false;
        x[k] = c[k]->s * float(m.u.size), y[k] = c[k]->t * float(m.v.size);
        if (!(std::fabs(x[k]) < 16384 && std::fabs(y[k]) < 16384))
            return false;
    }
    if (!m.own_alpha)
        return true;
    // A row that repeats does so after so many texels, from `base` on: all of the texture, or a piece of it.
    const bool piece = m.u.mode == 3;
    const int turn = piece ? m.u.lo + 1 : m.u.size, base = piece ? m.u.hi : 0;
    if (mask.none || (piece && ((turn & m.u.lo) != 0 || (base & m.u.lo) != 0)))
        return false;
    const Texture& t = *m.tex;
    if (mask.all && m.u.mode < 2 && m.v.mode < 2 && t.x0 == 0 && t.y0 == 0 && t.w >= m.u.size && t.h >= m.v.size)
        return true; // there is no other wherever it is
    // Some texels from one to another of a row of the texture.
    const auto clear = [&](int row, int from, int to) {
        from -= t.x0, to -= t.x0;
        if (from < 0 || to >= t.w)
            return false;
        const u32* const bits = &mask.bits[size_t(row) * mask.stride];
        const u32 first = ~0u << (from & 31), last = ~0u >> (31 - (to & 31));
        const int a = from >> 5, b = to >> 5;
        if (a == b)
            return (bits[a] & first & last) == 0;
        bool good = (bits[a] & first) == 0 && (bits[b] & last) == 0;
        for (int k = a + 1; k < b && good; k++)
            good = bits[k] == 0;
        return good;
    };
    const int y0 = down(std::min({y[0], y[1], y[2]}) - 0.5f - kReach), y1 = up(std::max({y[0], y[1], y[2]}) - 0.5f + kReach);
    for (int v = y0; v <= y1; v++) {
        // Where the triangle is between two lines, as far as this row is seen from.
        const float top = float(v) + 0.5f - kReach, bottom = float(v) + 0.5f + kReach;
        float lo = 1e9f, hi = -1e9f;
        for (int k = 0; k < 3; k++) {
            const int n = (k + 1) % 3;
            const float from = std::max(std::min(y[k], y[n]), top), to = std::min(std::max(y[k], y[n]), bottom);
            if (from > to)
                continue;
            const bool level = y[n] == y[k];
            const auto at = [&](float line) { return x[k] + (x[n] - x[k]) * ((line - y[k]) / (y[n] - y[k])); };
            const float a = level ? x[k] : at(from), b = level ? x[n] : at(to);
            lo = std::min({lo, a, b}), hi = std::max({hi, a, b});
        }
        if (lo > hi)
            continue;
        const int u0 = up(lo - 0.5f - kReach), u1 = down(hi - 0.5f + kReach), row = m.v(v) - t.y0;
        if (row < 0 || row >= t.h)
            return false;
        if (m.u.mode == 1 || m.u.mode == 2) {
            if (!clear(row, m.u(u0), m.u(u1)))
                return false;
        } else if (u1 - u0 + 1 >= turn) {
            if (!clear(row, base, base + turn - 1))
                return false;
        } else if (const int a = m.u(u0), b = m.u(u1); a <= b ? !clear(row, a, b) : !clear(row, a, base + turn - 1) || !clear(row, base, b)) {
            return false;
        }
    }
    return true;
}
} // namespace

const SolidTexels::Mask& SolidTexels::of(const Material& m) {
    for (Mask& k : masks_)
        if (k.tex == m.tex && k.colours == m.colours)
            return k;
    Mask& k = masks_[next_++ % masks_.size()];
    k.tex = m.tex, k.colours = m.colours, k.none = false;
    const Texture& t = *m.tex;
    k.stride = size_t(t.w + 31) / 32;
    k.bits.assign(k.stride * size_t(t.h), 0);
    std::array<u8, 256> see;
    for (size_t i = 0; i < 256; i++)
        see[i] = (*m.colours)[i] >> 24 != kWhole;
    const u8* from = t.idx.data();
    size_t seen = 0;
    u32* to = k.bits.data();
    for (int y = 0; y < t.h; y++)
        for (int x = 0; x < t.w; x += 32) {
            u32 bits = 0;
            for (int n = std::min(32, t.w - x), i = 0; i < n; i++)
                bits |= u32(see[*from++]) << i;
            seen += size_t(std::popcount(bits)), *to++ = bits;
        }
    k.none = seen == size_t(t.w) * size_t(t.h), k.all = seen == 0;
    return k;
}

bool thin_edges(const Texture& t, const std::array<u32, 256>& colours) {
    const size_t w = size_t(t.w), h = size_t(t.h), words = (w + 31) / 32;
    if (w == 0 || h == 0)
        return true;
    std::array<u8, 256> soft;
    for (size_t i = 0; i < 256; i++)
        soft[i] = colours[i] >> 24 != 0 && colours[i] >> 24 != kWhole;
    // A bit for each texel, ones all round; then those that are still ones with their neighbours of the row.
    std::vector<u32> rows((h + 2) * words, ~0u);
    const u8* from = t.idx.data();
    for (size_t y = 1; y <= h; y++) {
        u32* const row = &rows[y * words];
        for (size_t x = 0; x < w; x += 32) {
            u32 bits = 0;
            const size_t n = std::min<size_t>(32, w - x);
            for (size_t k = 0; k < n; k++)
                bits |= u32(soft[*from++]) << k;
            row[x / 32] = n < 32 ? bits | ~0u << n : bits;
        }
        u32 before = ~0u;
        for (size_t k = 0; k < words; k++) {
            const u32 is = row[k], after = k + 1 < words ? row[k + 1] : ~0u;
            row[k] = is & (is << 1 | before >> 31) & (is >> 1 | after << 31), before = is;
        }
    }
    const u32 last = w % 32 ? ~0u >> (32 - w % 32) : ~0u;
    size_t inside = 0;
    for (size_t y = 1; y <= h; y++)
        for (size_t k = 0; k < words; k++)
            inside += size_t(std::popcount(rows[(y - 1) * words + k] & rows[y * words + k] & rows[(y + 1) * words + k] & (k + 1 == words ? last : ~0u)));
    return inside * 32 <= w * h;
}

bool SolidTexels::thin(const Material& m) {
    const auto [e, first] = thin_.try_emplace({m.tex.get(), m.colours.get()});
    if (first)
        e->second = {m.tex, m.colours, thin_edges(*m.tex, *m.colours)};
    return e->second.is;
}

bool cut_out(const Mesh& mesh, const MeshPart& part, const Material& m, SolidTexels& texels) {
    if (fate(m) != Fate::drawn || !m.own_alpha || m.depth != 2 || !m.tested || (m.test != 4 && m.test != 5) || m.least != kWhole || part.low != kWhole || part.high != kWhole || mesh.bones)
        return false;
    return texels.thin(m);
}

bool opaque(const Mesh& mesh, const MeshPart& part, const Material& m, SolidTexels& texels, bool blended) {
    if (!m.blend && !m.tested && m.depth == 2 && !m.shadow && !m.screen && !m.kept)
        return true; // nobody asks for its alpha
    return !(m.blend && !(blended && fate(m) == Fate::drawn)) && leaves_all(mesh, part, m, texels);
}

bool leaves_all(const Mesh& mesh, const MeshPart& part, const Material& m, SolidTexels& texels) {
    if (m.depth != 2 || !m.tex || !m.colours || m.tex->drawn || m.tex->idx.empty() || m.shadow || m.screen || m.kept || m.how != 0 || !passes(m))
        return false;
    const SolidTexels::Mask& mask = texels.of(m);
    const u32 wide = mesh.bones ? 2 : 1;
    for (u32 at = part.first; at < part.first + part.count; at += 3) {
        const u16* const i = &mesh.order[at];
        const MeshCorner* const c[3] = {&mesh.corners[wide * i[0]], &mesh.corners[wide * i[1]], &mesh.corners[wide * i[2]]};
        const bool moves = part.mirror || part.scrolls || (part.shade >= 0 && (mesh.shades[size_t(part.shade)].mirror || mesh.shades[size_t(part.shade)].look != 0)); // the texture over the triangle
        if (moves ? (m.own_alpha && !mask.all) || c[0]->rgba >> 24 != kWhole || c[1]->rgba >> 24 != kWhole || c[2]->rgba >> 24 != kWhole : !solid(m, mask, c))
            return false;
    }
    return true;
}

std::shared_ptr<const Material> unblended(const std::shared_ptr<const Material>& of) {
    if (fate(*of) != Fate::drawn)
        return of;
    auto look = of->plain.lock();
    if (!look) {
        const auto m = std::make_shared<Material>(*of);
        m->blend = m->tested = false, m->layer = true, m->slot = {}, m->plain.reset();
        look = m, of->plain = look;
    }
    return look;
}

Solid split_solid(const Mesh& mesh, const Looks& looks, SolidTexels& texels) {
    if (mesh.moving || mesh.bones || mesh.pairs || looks.size() != mesh.parts.size())
        return {};
    const auto may = [&](size_t k) { return mesh.parts[k].shade < 0 && !mesh.parts[k].scrolls && !mesh.parts[k].backdrop && looks[k] && fate(*looks[k]) != Fate::as_it_was; };
    bool any = false;
    for (size_t k = 0; k < looks.size(); k++)
        any |= may(k);
    if (!any)
        return {};
    std::vector<MeshPart> parts;
    std::vector<u16> order;
    order.reserve(mesh.order.size());
    auto made = std::make_shared<Looks>();
    bool found = false;
    for (size_t k = 0; k < looks.size(); k++) {
        const MeshPart& p = mesh.parts[k];
        std::vector<u16> whole, rest;
        const SolidTexels::Mask* const mask = may(k) ? &texels.of(*looks[k]) : nullptr;
        for (u32 at = p.first; at < p.first + p.count; at += 3) {
            const u16* const i = &mesh.order[at];
            auto& to = mask && solid(*looks[k], *mask, {&mesh.corners[i[0]], &mesh.corners[i[1]], &mesh.corners[i[2]]}) ? whole : rest;
            to.insert(to.end(), i, i + 3);
        }
        const auto put = [&](const std::vector<u16>& these, std::shared_ptr<const Material> look, bool all) {
            if (these.empty())
                return;
            MeshPart& n = parts.emplace_back(p);
            n.first = u32(order.size()), n.count = u32(these.size());
            if (all)
                n.low = n.high = kWhole;
            order.insert(order.end(), these.begin(), these.end()), made->push_back(std::move(look));
        };
        found |= !whole.empty();
        if (!whole.empty() && fate(*looks[k]) == Fate::drawn) {
            put(whole, unblended(looks[k]), true);
        }
        put(rest, looks[k], false);
    }
    if (!found || parts.empty())
        return {};
    const auto split = std::make_shared<Mesh>(mesh);
    split->id = next_mesh_id(), split->parts = std::move(parts), split->order = std::move(order);
    make_boxes(*split);
    return {split, made};
}

} // namespace t4r::gs
