#include "gs/solid.h"

#include <algorithm>
#include <array>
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
    const int y0 = int(std::floor(std::min({y[0], y[1], y[2]}) - 0.5f - kReach)), y1 = int(std::ceil(std::max({y[0], y[1], y[2]}) - 0.5f + kReach));
    for (int v = y0; v <= y1; v++) {
        // Where the triangle is between two lines, as far as this row is seen from.
        const float top = float(v) + 0.5f - kReach, bottom = float(v) + 0.5f + kReach;
        float lo = 1e9f, hi = -1e9f;
        for (int k = 0; k < 3; k++) {
            const int n = (k + 1) % 3;
            const float from = std::max(std::min(y[k], y[n]), top), to = std::min(std::max(y[k], y[n]), bottom);
            if (from > to)
                continue;
            const auto at = [&](float line) { return y[n] == y[k] ? x[k] : x[k] + (x[n] - x[k]) * ((line - y[k]) / (y[n] - y[k])); };
            for (const float p : {at(from), at(to), y[n] == y[k] ? x[n] : at(to)})
                lo = std::min(lo, p), hi = std::max(hi, p);
        }
        if (lo > hi)
            continue;
        const int u0 = int(std::ceil(lo - 0.5f - kReach)), u1 = int(std::floor(hi - 0.5f + kReach)), row = m.v(v) - t.y0;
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
    for (int y = 0; y < t.h; y++)
        for (int x = 0; x < t.w; x++) {
            const u32 is = see[*from++];
            seen += is, k.bits[size_t(y) * k.stride + size_t(x >> 5)] |= is << (x & 31);
        }
    k.none = seen == size_t(t.w) * size_t(t.h), k.all = seen == 0;
    return k;
}

bool cut_out(const Mesh& mesh, const MeshPart& part, const Material& m) {
    if (fate(m) != Fate::drawn || !m.own_alpha || m.depth != 2 || !m.tested || (m.test != 4 && m.test != 5) || m.least != kWhole || part.low != kWhole || part.high != kWhole || mesh.bones)
        return false;
    const Texture& t = *m.tex;
    const auto alpha = [&](int x, int y) { return (*m.colours)[t.idx[size_t(y) * size_t(t.w) + size_t(x)]] >> 24; };
    size_t inside = 0;
    for (int y = 0; y < t.h; y++)
        for (int x = 0; x < t.w; x++) {
            if (const u32 a = alpha(x, y); a == 0 || a == kWhole)
                continue;
            bool edge = false;
            for (int v = std::max(0, y - 1); v <= std::min(int(t.h) - 1, y + 1) && !edge; v++)
                for (int u = std::max(0, x - 1); u <= std::min(int(t.w) - 1, x + 1) && !edge; u++)
                    edge = alpha(u, v) == 0 || alpha(u, v) == kWhole;
            inside += !edge;
        }
    return inside * 32 <= size_t(t.w) * size_t(t.h);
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
    std::map<const Material*, std::shared_ptr<const Material>> plain; // as they are without the blend and the test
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
            auto& look = plain[looks[k].get()];
            if (!look) {
                const auto m = std::make_shared<Material>(*looks[k]);
                m->blend = m->tested = false, m->layer = true, m->slot = {};
                look = m;
            }
            put(whole, look, true);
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
