#include "gs/join.h"

#include <algorithm>
#include <cstring>
#include <unordered_map>

namespace t4r::gs {
namespace {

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

} // namespace t4r::gs
