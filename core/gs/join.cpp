#include "gs/join.h"
#include "gs/sheet.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <unordered_map>

namespace t4r::gs {
namespace {

constexpr size_t kMostPairs = 150000; // of triangles looked at in one model: it has to be done while the VS screen is up

using Names = std::vector<u32>; // in order, none twice

Names both(const Names& a, const Names& b) {
    Names all;
    std::set_union(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(all));
    return all;
}

MeshHold hold_of(const Mesh& m, u32 corner) {
    MeshHold h;
    std::memcpy(&h, &m.corners[2 * corner + 1], sizeof h);
    return h;
}

struct Piece { // a part of a batch
    const SkinBatch* of;
    const MeshPart* part;
    Names bones;
};
struct Run { // what becomes one part
    std::vector<Piece> pieces;
    Names bones;
};

bool alike(const MeshPart& a, const MeshPart& b) {
    return std::memcmp(a.head, b.head, sizeof a.head) == 0 && a.prim == b.prim && a.both_sides == b.both_sides && a.shine == b.shine && a.shine_doubled == b.shine_doubled &&
           a.shine_by == b.shine_by && a.mirror == b.mirror;
}

u64 mixed(u64 sum, u64 with) {
    sum = (sum ^ with) * 0x9E3779B97F4A7C15ull;
    return sum ^ sum >> 32;
}

// For each corner of a batch, a sum of where it is and what it hangs on, whatever its colour and its texture are.
std::vector<u64> places(const SkinBatch& b) {
    const Mesh& m = *b.mesh;
    std::vector<u64> to(m.corners.size() / 2);
    for (u32 c = 0; c < to.size(); c++) {
        const MeshCorner& p = m.corners[2 * c];
        const MeshHold h = hold_of(m, c);
        u32 w[4];
        std::memcpy(w, &p.x, 12), std::memcpy(&w[3], &p.bias, 4);
        u64 sum = mixed(mixed(1, w[0] | u64(w[1]) << 32), w[2] | u64(w[3]) << 32);
        for (u32 j = 0; j < 4; j++)
            if (j == 0 || h.weight[j] != 0) {
                std::memcpy(w, &h.weight[j], 4);
                sum = mixed(sum, b.bones[h.bone[j]] | u64(w[0]) << 32);
            }
        to[c] = sum;
    }
    return to;
}
u64 triangle(const std::vector<u64>& places, const u16* order) { // the same whichever corner comes first
    const u64 a = places[order[0]], b = places[order[1]], c = places[order[2]];
    return mixed(a + b + c, a ^ b ^ c);
}

Joined made(std::span<const Run* const> runs, const Names& bones) {
    const auto mesh = std::make_shared<Mesh>();
    const Mesh& first = *runs[0]->pieces[0].of->mesh;
    mesh->base = first.base, mesh->offset = first.offset, mesh->last_pc = first.last_pc, mesh->bones = u32(bones.size());
    std::vector<std::pair<const Mesh*, std::vector<u16>>> known; // a batch's corners here, and one
    for (const Run* run : runs) {
        MeshPart part = *run->pieces[0].part;
        part.first = u32(mesh->order.size()), part.low = 255, part.high = 0;
        for (const Piece& p : run->pieces) {
            const Mesh& from = *p.of->mesh;
            part.low = std::min(part.low, p.part->low), part.high = std::max(part.high, p.part->high);
            auto its = std::find_if(known.begin(), known.end(), [&](const auto& e) { return e.first == &from; });
            if (its == known.end())
                its = known.insert(known.end(), {&from, std::vector<u16>(from.corners.size() / 2)});
            for (u32 k = p.part->first; k < p.part->first + p.part->count; k++) {
                const u32 c = from.order[k];
                u16& at = its->second[c];
                if (!at) {
                    at = u16(mesh->corners.size() / 2 + 1);
                    MeshHold h = hold_of(from, c);
                    for (u32 b = 0; b < 4; b++)
                        if (b == 0 || h.weight[b] != 0)
                            h.bone[b] = u8(std::lower_bound(bones.begin(), bones.end(), p.of->bones[h.bone[b]]) - bones.begin());
                        else
                            h.bone[b] = 0;
                    mesh->corners.push_back(from.corners[2 * c]), mesh->corners.emplace_back();
                    std::memcpy(static_cast<void*>(&mesh->corners.back()), &h, sizeof h);
                }
                mesh->order.push_back(u16(at - 1));
            }
        }
        part.count = u32(mesh->order.size()) - part.first;
        mesh->parts.push_back(part);
    }
    if (mesh->corners.size() / 2 > 65534)
        return {};
    mesh->id = next_mesh_id();
    return {mesh, bones};
}

} // namespace

std::vector<Joined> join_skins(std::span<const SkinBatch> batches, SolidTexels& texels) {
    constexpr size_t most = MeshSkin::kBones;
    std::vector<Joined> out;
    // What hides all behind it is level 0, and what lies on the very triangles of a level the next one: a shine, a second solid layer. Of a level no two parts
    // are on the same triangle, and of all that is seen at a place only the nearest is left: they come in any order.
    std::vector<std::vector<Run>> levels;
    std::unordered_map<u64, u32> known; // the levels it has so far
    std::vector<Run> rest; // what is none of those keeps its order; anything of a level that comes later has to wait for it
    bool good = true;
    const auto put = [&](std::span<const Run* const> runs, const Names& bones) {
        Joined j = made(runs, bones);
        good &= j.mesh != nullptr, out.push_back(std::move(j));
    };
    const auto close = [&] {
        for (auto& runs : levels) {
            // Runs whose bones fit together go into one mesh: those that need the most first, each where it adds the least.
            std::stable_sort(runs.begin(), runs.end(), [](const Run& a, const Run& b) { return a.bones.size() > b.bones.size(); });
            struct Group {
                std::vector<const Run*> runs;
                Names bones;
            };
            std::vector<Group> groups;
            for (const Run& r : runs) {
                Group* best = nullptr;
                size_t adds = ~size_t(0);
                for (Group& g : groups)
                    if (const size_t n = both(g.bones, r.bones).size(); n <= most && n - g.bones.size() < adds)
                        best = &g, adds = n - g.bones.size();
                if (!best)
                    best = &groups.emplace_back();
                best->bones = both(best->bones, r.bones), best->runs.push_back(&r);
            }
            for (const Group& g : groups)
                put(g.runs, g.bones);
        }
        for (size_t k = 0; k < rest.size();) {
            std::vector<const Run*> runs{&rest[k]};
            Names bones = rest[k].bones;
            for (k++; k < rest.size() && both(bones, rest[k].bones).size() <= most; k++)
                bones = both(bones, rest[k].bones), runs.push_back(&rest[k]);
            put(runs, bones);
        }
        levels.clear(), rest.clear();
    };
    for (const SkinBatch& b : batches) {
        const Mesh& m = *b.mesh;
        if (!m.bones || m.pairs || m.moving || b.looks.size() != m.parts.size() || m.base != batches[0].mesh->base || m.offset != batches[0].mesh->offset)
            return {};
        const std::vector<u64> where = places(b);
        for (size_t k = 0; k < m.parts.size(); k++) {
            const MeshPart& p = m.parts[k];
            if (!b.looks[k] || p.shade >= 0 || p.backdrop || p.scrolls)
                return {};
            Piece piece{&b, &p, {}};
            u32 used = 0; // a bit each
            for (u32 c = p.first; c < p.first + p.count; c++) {
                const MeshHold h = hold_of(m, m.order[c]);
                for (u32 j = 0; j < 4; j++)
                    if (j == 0 || h.weight[j] != 0)
                        used |= 1u << h.bone[j];
            }
            for (u32 j = 0; j < MeshSkin::kBones; j++)
                if (used >> j & 1)
                    piece.bones.push_back(b.bones[j]);
            std::sort(piece.bones.begin(), piece.bones.end()), piece.bones.erase(std::unique(piece.bones.begin(), piece.bones.end()), piece.bones.end());
            if (piece.bones.size() > most)
                return {};
            std::vector<u64> on;
            u32 bare = 0, level = 0; // those that lie on none yet, and the most levels under one
            for (u32 at = p.first; at < p.first + p.count; at += 3) {
                const auto e = known.find(on.emplace_back(triangle(where, &m.order[at])));
                bare += e == known.end(), level = std::max(level, e == known.end() ? 0 : e->second);
            }
            if ((bare == 0 && b.looks[k]->depth == 2) || opaque(m, p, *b.looks[k], texels)) {
                if (!rest.empty())
                    close();
                for (const u64 t : on)
                    known[t] = level + 1;
                if (levels.size() <= level)
                    levels.resize(level + 1);
                Run* best = nullptr;
                size_t adds = ~size_t(0);
                for (Run& r : levels[level])
                    if (alike(*r.pieces[0].part, p))
                        if (const size_t n = both(r.bones, piece.bones).size(); n <= most && n - r.bones.size() < adds)
                            best = &r, adds = n - r.bones.size();
                if (!best)
                    best = &levels[level].emplace_back();
                best->bones = both(best->bones, piece.bones), best->pieces.push_back(std::move(piece));
                continue;
            }
            if (rest.empty() || !alike(*rest.back().pieces[0].part, p) || both(rest.back().bones, piece.bones).size() > most)
                rest.emplace_back();
            rest.back().bones = both(rest.back().bones, piece.bones), rest.back().pieces.push_back(std::move(piece));
        }
    }
    close();
    if (!good || out.empty())
        return {};
    // The double buffer turns as often as with all the batches.
    u32 calls = 0;
    for (const SkinBatch& b : batches)
        calls += b.mesh->calls;
    const auto last = std::make_shared<Mesh>(*out.back().mesh);
    last->calls = calls, out.back().mesh = last;
    return out;
}

Solid join_pairs(const Mesh& mesh, const Looks& looks, SolidTexels& texels, bool solids) {
    const size_t n = mesh.parts.size();
    if (mesh.pairs != 1 || n < 2 || looks.size() != n || std::find(looks.begin(), looks.end(), nullptr) != looks.end())
        return {};
    Mesh plain; // the textures' places, as the questions about a texture want them; all of it as bright as one that shows whole
    std::vector<u64> where(mesh.corners.size() / 2);
    for (size_t c = 0; c < where.size(); c++) {
        MeshPair p;
        std::memcpy(static_cast<void*>(&p), &mesh.corners[2 * c], sizeof p);
        MeshCorner& to = plain.corners.emplace_back();
        to.rgba = 0x80808080, to.s = p.s, to.t = p.t;
        u64 sum = p.bone[0] | u64(p.bone[1]) << 8;
        for (const float* const of : {p.a, p.b}) {
            u64 w[2];
            std::memcpy(w, of, sizeof w), sum = mixed(mixed(sum, w[0]), w[1]);
        }
        where[c] = sum;
    }
    plain.order = mesh.order;
    // As with a fighter's: of a level no two parts have a triangle at the same place, and of what is seen at a place only the nearest is left.
    struct Set {
        std::vector<size_t> parts;
        bool solid = false; // drawn without a blend
    };
    std::vector<std::vector<Set>> levels;
    std::vector<Set> cut, out;
    std::unordered_map<u64, u32> known;
    const auto into = [&](std::vector<Set>& sets, size_t k, bool last, bool solid = false) {
        for (Set& s : sets)
            if (const size_t of = s.parts[0]; (!last || &s == &sets.back()) && looks[of] == looks[k] && alike(mesh.parts[of], mesh.parts[k]))
                return s.parts.push_back(k);
        sets.push_back({{k}, solid});
    };
    const auto close = [&] {
        for (auto& level : levels)
            out.insert(out.end(), level.begin(), level.end());
        out.insert(out.end(), cut.begin(), cut.end()), levels.clear(), cut.clear();
    };
    for (size_t k = 0; k < n; k++) {
        const MeshPart& p = mesh.parts[k];
        if (p.shade >= 0 || p.backdrop || p.scrolls || p.shine || p.mirror)
            return {};
        if (opaque(plain, p, *looks[k], texels, true)) {
            u32 level = 0;
            std::vector<u64> on;
            for (u32 at = p.first; at < p.first + p.count; at += 3)
                if (const auto e = known.find(on.emplace_back(triangle(where, &mesh.order[at]))); e != known.end())
                    level = std::max(level, e->second);
            for (const u64 t : on)
                known[t] = level + 1;
            if (levels.size() <= level)
                levels.resize(level + 1);
            into(levels[level], k, false, solids);
        } else if (cut_out(plain, p, *looks[k], texels))
            into(cut, k, true);
        else
            close(), into(out, k, true);
    }
    close();
    if (out.size() == n)
        return {};
    const auto made = std::make_shared<Mesh>(mesh);
    const auto wear = std::make_shared<Looks>();
    made->id = next_mesh_id(), made->order.clear(), made->parts.clear();
    for (const Set& s : out) {
        MeshPart& part = made->parts.emplace_back(mesh.parts[s.parts[0]]);
        part.first = u32(made->order.size());
        for (const size_t k : s.parts)
            made->order.insert(made->order.end(), mesh.order.begin() + mesh.parts[k].first, mesh.order.begin() + mesh.parts[k].first + mesh.parts[k].count);
        part.count = u32(made->order.size()) - part.first;
        wear->push_back(s.solid ? unblended(looks[s.parts[0]]) : looks[s.parts[0]]);
    }
    return {made, wear, true};
}

namespace {
struct V3 {
    float x, y, z;
    V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    float dot(const V3& o) const { return x * o.x + y * o.y + z * o.z; }
    V3 cross(const V3& o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
};
struct Face {
    V3 at[3], up; // up: to the side that shows, where the model's matrix does not mirror; its length is one, or nothing for a triangle that is none
};
struct Flat { // a part as it lies in the model
    std::vector<Face> faces;
    bool opaque = false, plain = false; // plain: it can be told what hides it
    bool cut = false;  // cut_out(): what hides all behind it may come before it, its soft edges are the better for it; two of the kind keep their order
    bool both = false; // its two sides show
    float bias = 0;
    bool on = false;   // each of its triangles is also one of an opaque part before it: it shows only where that one does, what is behind is hidden already, and
                       // the depth there is its own, whether it leaves it or not
    V3 low{1e30f, 1e30f, 1e30f}, high{-1e30f, -1e30f, -1e30f}; // the box round it
    bool apart(const Flat& o, float slack) const {
        return low.x > o.high.x + slack || o.low.x > high.x + slack || low.y > o.high.y + slack || o.low.y > high.y + slack || low.z > o.high.z + slack || o.low.z > high.z + slack;
    }
};

// Whether some eye of the box is on the side a face shows.
bool seen(const Face& f, const EyeBox& eyes) {
    const V3 to = {f.up.x > 0 ? eyes.high[0] : eyes.low[0], f.up.y > 0 ? eyes.high[1] : eyes.low[1], f.up.z > 0 ? eyes.high[2] : eyes.low[2]};
    return f.up.dot(to - f.at[0]) > 0;
}
bool hides(const Face& p, const Face& q, const EyeBox& eyes, float slack) {
    float a[3][3], b[3][3];
    std::memcpy(a, p.at, sizeof a), std::memcpy(b, q.at, sizeof b);
    return hides(a, b, eyes, slack);
}

// Whether some eye may see a face of `a` in front of one of `b`; `eyes`: the boxes they are in, null: anywhere.
bool before(const Flat& a, const Flat& b, float slack, const std::vector<EyeBox>* eyes) {
    // From which boxes a face shows, a bit each.
    const auto from = [&](const Flat& of) {
        std::vector<u32> all(eyes ? of.faces.size() : 0, ~0u);
        for (size_t k = 0; k < all.size() && !of.both; k++)
            for (size_t e = all[k] = 0; e < eyes->size(); e++)
                all[k] |= u32(seen(of.faces[k], (*eyes)[e])) << e;
        return all;
    };
    const std::vector<u32> from_a = from(a), from_b = from(b);
    const auto hidden = [&](size_t i, size_t j) {
        const u32 both = from_a[i] & from_b[j] & u32((u64(1) << eyes->size()) - 1);
        if (both == 0)
            return false;
        if ((both & (both - 1)) != 0) { // several: mostly there is none in the box round them
            EyeBox all{{1e30f, 1e30f, 1e30f}, {-1e30f, -1e30f, -1e30f}};
            for (size_t e = 0; e < eyes->size(); e++)
                for (u32 c = 0; both >> e & 1 && c < 3; c++)
                    all.low[c] = std::min(all.low[c], (*eyes)[e].low[c]), all.high[c] = std::max(all.high[c], (*eyes)[e].high[c]);
            if (!hides(a.faces[i], b.faces[j], all, slack))
                return false;
        }
        for (size_t e = 0; e < eyes->size(); e++)
            if (both >> e & 1 && hides(a.faces[i], b.faces[j], (*eyes)[e], slack))
                return true;
        return false;
    };
    for (const Face& p : a.faces)
        for (const Face& q : b.faces) {
            float low = 1e30f, high = -1e30f, low2 = 1e30f, high2 = -1e30f;
            for (u32 k = 0; k < 3; k++) {
                const float d = p.up.dot(q.at[k] - p.at[0]), e = q.up.dot(p.at[k] - q.at[0]);
                low = std::min(low, d), high = std::max(high, d), low2 = std::min(low2, e), high2 = std::max(high2, e);
            }
            // An eye that sees p's shown side has q behind it only if some of q is below p; and p is before q only if some of p is on the side q shows.
            if ((low < -slack || (a.both && high > slack)) && (high2 > slack || (b.both && low2 < -slack)) && (!eyes || hidden(size_t(&p - a.faces.data()), size_t(&q - b.faces.data()))))
                return true;
        }
    return false;
}
// Whether two faces lie on each other, or nearly.
bool touch(const Flat& a, const Flat& b, float slack) {
    for (const Face& p : a.faces)
        for (const Face& q : b.faces) {
            float least = 1e30f, most = -1e30f;
            for (u32 k = 0; k < 3; k++) {
                const float d = p.up.dot(q.at[k] - p.at[0]);
                least = std::min(least, d), most = std::max(most, d);
            }
            if (least > slack || most < -slack || std::fabs(p.up.dot(q.up)) < 0.7f)
                continue;
            bool apart = false; // some line in p's plane has them on its two sides
            for (u32 side = 0; side < 6 && !apart; side++) {
                const Face& of = side < 3 ? p : q;
                const V3 along = of.at[(side + 1) % 3] - of.at[side % 3], out = along.cross(p.up);
                const float size = std::sqrt(out.dot(out));
                if (!(size > 0))
                    continue;
                float a0 = 1e30f, a1 = -1e30f, b0 = 1e30f, b1 = -1e30f;
                for (u32 k = 0; k < 3; k++) {
                    const float d = out.dot(p.at[k] - of.at[side % 3]) / size, e = out.dot(q.at[k] - of.at[side % 3]) / size;
                    a0 = std::min(a0, d), a1 = std::max(a1, d), b0 = std::min(b0, e), b1 = std::max(b1, e);
                }
                apart = a1 <= b0 + slack / 8 || b1 <= a0 + slack / 8;
            }
            if (!apart)
                return true;
        }
    return false;
}
} // namespace

constexpr size_t kMostLaid = 12000; // the same for a row that is made in the fight
struct PartFaces {
    Flat flat;
};
std::shared_ptr<const PartFaces> faces_of(const Mesh& mesh, std::span<const u16> order) {
    const auto made = std::make_shared<PartFaces>();
    Flat& f = made->flat;
    f.faces.reserve(order.size() / 3);
    for (size_t at = 0; at + 3 <= order.size(); at += 3) {
        Face& t = f.faces.emplace_back();
        for (u32 j = 0; j < 3; j++) {
            const MeshCorner& c = mesh.corners[order[at + j]];
            t.at[j] = {c.x, c.y, c.z};
            f.low = {std::min(f.low.x, c.x), std::min(f.low.y, c.y), std::min(f.low.z, c.z)}, f.high = {std::max(f.high.x, c.x), std::max(f.high.y, c.y), std::max(f.high.z, c.z)};
        }
        t.up = (t.at[1] - t.at[0]).cross(t.at[2] - t.at[0]);
        const float l = std::sqrt(t.up.dot(t.up));
        t.up = l > 0 ? V3{t.up.x / l, t.up.y / l, t.up.z / l} : V3{0, 0, 0};
    }
    return made;
}
bool lies_on(const PartFaces& a, const PartFaces& b, float near, size_t& work, size_t* looked) {
    if (a.flat.apart(b.flat, near))
        return false;
    if (looked)
        *looked += a.flat.faces.size() + b.flat.faces.size();
    // Only faces where the other one is.
    const auto there = [&](const Flat& of, const Flat& other) {
        Flat to;
        for (const Face& f : of.faces) {
            Flat one;
            for (const V3& v : f.at)
                one.low = {std::min(one.low.x, v.x), std::min(one.low.y, v.y), std::min(one.low.z, v.z)}, one.high = {std::max(one.high.x, v.x), std::max(one.high.y, v.y), std::max(one.high.z, v.z)};
            if (!one.apart(other, near))
                to.faces.push_back(f);
        }
        return to;
    };
    const Flat p = there(a.flat, b.flat), q = p.faces.empty() ? Flat{} : there(b.flat, a.flat);
    work += p.faces.size() * q.faces.size();
    if (looked)
        *looked += p.faces.size() * q.faces.size();
    return work >= kMostLaid || touch(p, q, near);
}

namespace {
constexpr size_t kTexelsADraw = 16384, kTexelsFaded = 8192; // what a sheet may cost for each draw it saves: it is one more texture in the memory; for a model while it fades

// `out`: the looks that go on no sheet. `again`: more of them are, for theirs would cost too much; without them it may come out otherwise.
std::shared_ptr<const Mesh> join_once(const Mesh& mesh, std::shared_ptr<const Looks>& looks, SolidTexels& texels, bool& turned, Sheets* sheets, std::map<const Material*, bool>& out, bool& again, bool faded, RowJoin* row) {
    const size_t n = mesh.parts.size();
    if (n < 2 || (n < 3 && !sheets) || n > 256 || mesh.moving || mesh.bones || mesh.pairs || looks->size() != n)
        return nullptr;
    // What of each texture its parts show. One goes on a sheet with all its parts or not at all, or the two kinds could not be told apart in what follows.
    std::vector<bool> piece(n);
    std::map<const Material*, Reach> shown;
    for (size_t k = 0; k < n && sheets; k++) {
        const MeshPart& p = mesh.parts[k];
        const Material* const m = (*looks)[k].get();
        if (!m || out[m])
            continue;
        float low[2] = {1e30f, 1e30f}, high[2] = {-1e30f, -1e30f};
        for (u32 at = p.first; at < p.first + p.count; at++) {
            const MeshCorner& c = mesh.corners[mesh.order[at]];
            low[0] = std::min(low[0], c.s), high[0] = std::max(high[0], c.s), low[1] = std::min(low[1], c.t), high[1] = std::max(high[1], c.t);
        }
        const auto from = [](float v, int size) { return int(std::floor(v * float(size) + 1.0f / 64)); };
        const auto to = [](float v, int size) { return int(std::ceil(v * float(size) - 1.0f / 64)); };
        if (!Sheet::may(*m) || p.shade >= 0 || p.scrolls || p.mirror || p.backdrop || !p.count || !(low[0] > -4 && low[1] > -4 && high[0] < 4 && high[1] < 4)) {
            out[m] = true;
            continue;
        }
        Reach r{from(low[0], m->u.size), from(low[1], m->v.size), to(high[0], m->u.size), to(high[1], m->v.size)};
        r.u1 = std::max(r.u1, r.u0 + 1), r.v1 = std::max(r.v1, r.v0 + 1);
        if (const auto [e, first] = shown.try_emplace(m, r); !first)
            r = {std::min(r.u0, e->second.u0), std::min(r.v0, e->second.v0), std::max(r.u1, e->second.u1), std::max(r.v1, e->second.v1)};
        shown[m] = r, out[m] = r.u1 - r.u0 + 2 * Sheet::kRound > Sheet::kMost || r.v1 - r.v0 + 2 * Sheet::kRound > Sheet::kMost;
    }
    for (size_t k = 0; k < n && sheets; k++)
        piece[k] = (*looks)[k] && !out[(*looks)[k].get()];
    const auto alike = [&](size_t a, size_t b) {
        const MeshPart &p = mesh.parts[a], &q = mesh.parts[b];
        return ((*looks)[a] == (*looks)[b] || (piece[a] && piece[b] && Sheet::alike(*(*looks)[a], *(*looks)[b]))) && p.both_sides == q.both_sides && p.scrolls == q.scrolls && p.shade == q.shade && p.prim == q.prim;
    };
    bool any = false;
    for (size_t a = 0; a < n; a++) {
        if (!(*looks)[a] || mesh.parts[a].backdrop)
            return nullptr;
        for (size_t b = 0; b < a && !any; b++)
            any = alike(a, b);
    }
    if (!any)
        return nullptr;
    std::vector<Flat> flat(n);
    float size = 0;
    for (size_t k = 0; k < n; k++) {
        const MeshPart& p = mesh.parts[k];
        Flat& f = flat[k];
        f.opaque = opaque(mesh, p, *(*looks)[k], texels, true), f.cut = !f.opaque && cut_out(mesh, p, *(*looks)[k], texels), f.both = p.both_sides, f.plain = (*looks)[k]->depth == 2 && !(*looks)[k]->screen && !(*looks)[k]->kept;
        for (u32 at = p.first; at < p.first + p.count; at += 3) {
            Face& t = f.faces.emplace_back();
            for (u32 j = 0; j < 3; j++) {
                const MeshCorner& c = mesh.corners[mesh.order[at + j]];
                t.at[j] = {c.x, c.y, c.z}, size = std::max({size, std::fabs(c.x), std::fabs(c.y), std::fabs(c.z)});
                f.low = {std::min(f.low.x, c.x), std::min(f.low.y, c.y), std::min(f.low.z, c.z)}, f.high = {std::max(f.high.x, c.x), std::max(f.high.y, c.y), std::max(f.high.z, c.z)};
                f.plain &= at + j == p.first || c.bias == f.bias, f.bias = c.bias;
            }
            t.up = (t.at[1] - t.at[0]).cross(t.at[2] - t.at[0]);
            const float l = std::sqrt(t.up.dot(t.up));
            t.up = l > 0 ? V3{t.up.x / l, t.up.y / l, t.up.z / l} : V3{0, 0, 0};
        }
    }
    // Which triangles, their corners in the order that tells the side, an opaque part has had by then; whether both sides of it show.
    std::map<std::array<u32, 10>, bool> had;
    const auto key = [](const Face& t, float bias) {
        std::array<std::array<u32, 3>, 3> c;
        for (u32 k = 0; k < 3; k++) {
            const float v[3] = {t.at[k].x + 0.0f, t.at[k].y + 0.0f, t.at[k].z + 0.0f}; // no zero below nothing
            std::memcpy(c[k].data(), v, 12);
        }
        std::rotate(c.begin(), std::min_element(c.begin(), c.end()), c.end());
        std::array<u32, 10> r;
        std::memcpy(r.data(), c.data(), 36), std::memcpy(&r[9], &bias, 4);
        return r;
    };
    for (Flat& f : flat) {
        f.on = f.plain && !f.opaque && std::all_of(f.faces.begin(), f.faces.end(), [&](const Face& t) {
            const auto e = had.find(key(t, f.bias));
            return e != had.end() && (e->second || !f.both);
        });
        if (f.plain && f.opaque)
            for (const Face& t : f.faces)
                had[key(t, f.bias)] |= f.both;
    }
    // How near faces may be and still change places: seen from far away their order can show. With 1/256 a strip of the airport's jet bridge changed.
    if (row)
        size = row->size;
    const std::vector<EyeBox>* const eyes = row ? &row->eyes : nullptr;
    const size_t most_pairs = row ? kMostPairs / 3 : kMostPairs; // a row's cost more each
    const float slack = size / 4096, near = size / 64;
    const auto group = [&] {
        std::vector<s8> free(n * n, -1); // whether the second may come before the first after all
        size_t work = 0;
        const auto swaps = [&](size_t a, size_t b) {
            if (faded)
                return false;
            s8& is = free[a * n + b];
            if (is < 0) {
                const Flat &p = flat[a], &q = flat[b];
                const bool see_p = !p.opaque && !p.on && !(p.cut && q.opaque), see_q = !q.opaque && !q.on, close = !p.apart(q, near);
                is = p.plain && q.plain && p.bias == q.bias;
                if (is && (see_p || see_q || close))
                    work += p.faces.size() * q.faces.size(), is = work < most_pairs && !(see_p && before(p, q, slack, eyes)) && !(see_q && before(q, p, slack, eyes)) && !(close && touch(p, q, near));
            }
            return is > 0;
        };
        // Layers of other textures on one place stay draws of their own: a painter lifts each a little over the one before.
        const auto beside = [&](size_t a, size_t b) {
            const Flat &p = flat[a], &q = flat[b];
            if ((*looks)[a] == (*looks)[b] || p.apart(q, near))
                return true;
            work += p.faces.size() * q.faces.size();
            return work < most_pairs && !touch(p, q, near);
        };
        std::vector<std::vector<size_t>> runs;
        for (size_t k = 0; k < n; k++) {
            bool put = false;
            for (size_t r = runs.size(); r-- > 0 && !put;) {
                if (alike(runs[r][0], k) && std::all_of(runs[r].begin(), runs[r].end(), [&](size_t j) { return beside(j, k); }))
                    runs[r].push_back(k), put = true;
                else if (!std::all_of(runs[r].begin(), runs[r].end(), [&](size_t j) { return swaps(j, k); }))
                    break;
            }
            if (!put)
                runs.push_back({k});
        }
        return runs;
    };
    const auto runs = group();
    if (runs.size() == n)
        return nullptr;
    for (Flat& f : flat)
        for (Face& t : f.faces)
            t.up = {-t.up.x, -t.up.y, -t.up.z};
    turned = group() == runs;
    // Each run as far as a sheet has room; one that has a single look keeps it.
    struct Cut {
        std::vector<size_t> parts;
        size_t sheet = ~size_t(0);
    };
    std::vector<Cut> cuts;
    std::vector<Sheet> on;
    const auto put = [&](size_t s, size_t k) { return Sheet::alike(*(*looks)[k], *on[s].first()) && on[s].add((*looks)[k], shown[(*looks)[k].get()]); };
    for (const auto& run : runs) {
        cuts.push_back({{run[0]}});
        for (size_t r = 1; r < run.size(); r++) {
            const size_t k = run[r];
            Cut& c = cuts.back();
            if (c.sheet == ~size_t(0) && (*looks)[k] == (*looks)[c.parts[0]]) {
                c.parts.push_back(k);
                continue;
            }
            if (c.sheet == ~size_t(0)) { // the first other look: a sheet that takes both, or a new one
                size_t s = 0;
                for (; s < on.size(); s++) {
                    const Sheet was = on[s];
                    if (put(s, c.parts[0]) && put(s, k))
                        break;
                    on[s] = was;
                }
                if (s == on.size()) {
                    Sheet fresh(sheets->packs ? sheets : nullptr);
                    if (fresh.add((*looks)[c.parts[0]], shown[(*looks)[c.parts[0]].get()]) && fresh.add((*looks)[k], shown[(*looks)[k].get()]))
                        on.push_back(std::move(fresh));
                }
                if (s < on.size())
                    c.sheet = s, c.parts.push_back(k);
                else
                    cuts.push_back({{k}});
            } else if (put(c.sheet, k)) {
                c.parts.push_back(k);
            } else {
                cuts.push_back({{k}});
            }
        }
    }
    std::vector<size_t> saves(on.size());
    for (const Cut& c : cuts)
        if (c.sheet != ~size_t(0)) {
            std::vector<const Material*> own;
            for (const size_t k : c.parts)
                own.push_back((*looks)[k].get());
            std::sort(own.begin(), own.end());
            saves[c.sheet] += size_t(std::unique(own.begin(), own.end()) - own.begin()) - 1;
        }
    for (size_t s = 0; s < on.size(); s++)
        if (on[s].texels() > (faded ? kTexelsFaded : kTexelsADraw) * saves[s])
            for (const auto& l : *looks)
                if (on[s].has(l))
                    out[l.get()] = again = true;
    if (again || cuts.size() == n)
        return nullptr;
    std::vector<std::shared_ptr<const Material>> sheet;
    for (const Sheet& s : on)
        sheet.push_back(sheets->of(s));
    const auto made = std::make_shared<Mesh>(mesh);
    const auto wear = std::make_shared<Looks>();
    made->id = next_mesh_id(), made->parts.clear(), made->order.clear();
    for (const Cut& cut : cuts) {
        const auto& run = cut.parts;
        MeshPart p = mesh.parts[run[0]];
        p.first = u32(made->order.size());
        for (const size_t k : run) {
            const MeshPart& q = mesh.parts[k];
            p.low = std::min(p.low, q.low), p.high = std::max(p.high, q.high);
            if (cut.sheet == ~size_t(0)) {
                made->order.insert(made->order.end(), mesh.order.begin() + q.first, mesh.order.begin() + q.first + q.count);
                continue;
            }
            float to[4];
            on[cut.sheet].place((*looks)[k], to);
            std::map<u16, u16> moved; // its corners get another place on the texture, so they are its own
            for (u32 at = q.first; at < q.first + q.count; at++) {
                const auto [e, first] = moved.try_emplace(mesh.order[at], u16(made->corners.size()));
                if (first) {
                    MeshCorner c = mesh.corners[mesh.order[at]];
                    c.s = c.s * to[0] + to[2], c.t = c.t * to[1] + to[3];
                    made->corners.push_back(c);
                    if (!mesh.normals.empty())
                        made->normals.push_back(mesh.normals[mesh.order[at]]);
                }
                made->order.push_back(e->second);
            }
        }
        p.count = u32(made->order.size()) - p.first;
        made->parts.push_back(p), wear->push_back(cut.sheet == ~size_t(0) ? (*looks)[run[0]] : sheet[cut.sheet]);
    }
    if (made->corners.size() > 65535)
        return nullptr;
    if (!on.empty()) { // those that nothing goes by any more
        std::vector<MeshCorner> corners;
        std::vector<std::array<float, 3>> normals;
        std::vector<u32> to(made->corners.size(), ~0u);
        for (u16& i : made->order) {
            if (to[i] == ~0u) {
                to[i] = u32(corners.size()), corners.push_back(made->corners[i]);
                if (!made->normals.empty())
                    normals.push_back(made->normals[i]);
            }
            i = u16(to[i]);
        }
        made->corners = std::move(corners), made->normals = std::move(normals);
    }
    if (row) {
        row->from.clear();
        for (Cut& c : cuts)
            row->from.push_back(std::move(c.parts));
    }
    make_boxes(*made);
    looks = wear;
    return made;
}

std::shared_ptr<const Mesh> join_some(const Mesh& mesh, std::shared_ptr<const Looks>& looks, SolidTexels& texels, bool& turned, Sheets* sheets, bool faded, RowJoin* row) {
    std::map<const Material*, bool> out;
    for (u32 times = 0;; times++) {
        bool again = false;
        auto made = join_once(mesh, looks, texels, turned, times < 4 ? sheets : nullptr, out, again, faded, row);
        if (!again)
            return made;
    }
}

} // namespace

std::shared_ptr<const Mesh> join_parts(const Mesh& mesh, std::shared_ptr<const Looks>& looks, SolidTexels& texels, bool& turned, Sheets* sheets, bool faded) {
    return join_some(mesh, looks, texels, turned, sheets, faded, nullptr);
}

std::shared_ptr<const Mesh> join_row(const Mesh& mesh, std::shared_ptr<const Looks>& looks, SolidTexels& texels, bool& turned, Sheets* sheets, RowJoin& row) {
    return join_some(mesh, looks, texels, turned, sheets, false, &row);
}

} // namespace t4r::gs
