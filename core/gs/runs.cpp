#include "gs/runs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <cstring>

namespace t4r::gs {

namespace {
bool solid(const Material& l) { return !l.blend && !l.tested && l.depth == 2; }

// Whether a part lies on the very triangles of solid ones of its model, as a painted wall's gloss does: then it shows only where they do, and it is as good as
// solid as long as it comes after what it lies on.
bool on_solid(const Mesh& mesh, const Looks& looks, size_t k) {
    const auto corner = [&](u32 at) {
        const MeshCorner& c = mesh.corners[mesh.order[at]];
        return std::array<float, 4>{c.x, c.y, c.z, c.bias};
    };
    const auto key = [&](u32 at) { // from the least corner on: the same side
        std::array<std::array<float, 4>, 3> t{corner(at), corner(at + 1), corner(at + 2)};
        std::rotate(t.begin(), std::min_element(t.begin(), t.end()), t.end());
        return t;
    };
    std::vector<std::array<std::array<float, 4>, 3>> under;
    for (size_t j = 0; j < k; j++)
        if (const MeshPart& p = mesh.parts[j]; solid(*looks[j]) && p.shade < 0 && p.both_sides == mesh.parts[k].both_sides)
            for (u32 at = p.first; at < p.first + p.count; at += 3)
                under.push_back(key(at));
    std::sort(under.begin(), under.end());
    const MeshPart& p = mesh.parts[k];
    for (u32 at = p.first; at < p.first + p.count; at += 3)
        if (!std::binary_search(under.begin(), under.end(), key(at)))
            return false;
    return looks[k]->depth == 2;
}
} // namespace

u64 Runs::kind(const Mesh& mesh, const Looks& looks) {
    if (mesh.parts.empty() || looks.size() != mesh.parts.size() || mesh.bones || mesh.pairs || mesh.moving || mesh.boxes.size() != mesh.parts.size())
        return 0;
    bool all = true;
    for (size_t k = 0; k < mesh.parts.size(); k++) {
        const MeshPart& p = mesh.parts[k];
        const Material* const l = looks[k].get();
        if (!l || p.backdrop || l->shadow || l->screen || l->kept || (p.shade >= 0 && mesh.shades[size_t(p.shade)].thrown))
            return 0;
        if (p.shade >= 0) { // a gloss, by where the eye is: the only one of its kind that goes with others
            if (!on_solid(mesh, looks, k))
                return 0;
        } else
            all = all && solid(*l);
    }
    if (all)
        return kSolid;
    if (mesh.parts.size() > 1)
        return kAny;
    const MeshPart& p = mesh.parts[0];
    u64 key = reinterpret_cast<uintptr_t>(looks[0].get());
    for (const u32 v : {p.prim, u32(p.low) << 16 | u32(p.high) << 8 | u32(p.both_sides) << 1 | u32(p.scrolls)})
        key = (key ^ v) * 0x9E3779B97F4A7C15ull, key ^= key >> 29;
    return key | 2;
}

Runs::Runs() = default;
Runs::~Runs() = default;

bool Runs::placed(const Model& a, const Model& b) {
    return a.at.turned == b.at.turned && a.at.fog == b.at.fog && a.at.fog_by_w == b.at.fog_by_w && a.at.alpha == b.at.alpha && a.at.scroll[0] == b.at.scroll[0] && a.at.scroll[1] == b.at.scroll[1];
}

void Runs::times(const float (&a)[4][4], const float (&b)[4][4], float (&to)[4][4]) {
    typedef float F4 __attribute__((vector_size(16)));
    F4 r[4];
    std::memcpy(r, b, sizeof r);
    for (u32 k = 0; k < 4; k++) {
        const F4 v = r[0] * a[k][0] + r[1] * a[k][1] + r[2] * a[k][2] + r[3] * a[k][3];
        std::memcpy(to[k], &v, sizeof v);
    }
}

// A few hundredths of a pixel, and next to no depth.
bool Runs::same(const One& one, const float (&row)[4][4], const float (&its)[4][4]) {
    typedef float F4 __attribute__((vector_size(16)));
    typedef s32 I4 __attribute__((vector_size(16)));
    float at[4][4];
    times(one.from, row, at);
    F4 a[4], b[4];
    std::memcpy(a, at, sizeof a), std::memcpy(b, its, sizeof b);
    const auto size = [](F4 v) { return F4(I4(v) & 0x7FFFFFFF); };
    const MeshBox& box = one.mesh->round;
    const F4 mid = (a[0] - b[0]) * box.mid[0] + (a[1] - b[1]) * box.mid[1] + (a[2] - b[2]) * box.mid[2] + (a[3] - b[3]);
    const F4 off = size(mid) + size(a[0] - b[0]) * box.half[0] + size(a[1] - b[1]) * box.half[1] + size(a[2] - b[2]) * box.half[2];
    const F4 place = size(b[0] * box.mid[0] + b[1] * box.mid[1] + b[2] * box.mid[2] + b[3]);
    const float w = place[3] + 1;
    return off[0] < 0.03f * w && off[1] < 0.03f * w && off[2] < 4e-6f * place[2] + 1 && off[3] < 1e-4f * w;
}

// `of` times what undoes `in`. By the places on the picture and w alone: the depth goes with w, and would only bring its rounding in.
bool Runs::between(const float (&of)[4][4], const float (&in)[4][4], float (&to)[4][4]) {
    constexpr u32 kColumns[3] = {0, 1, 3};
    double m[3][3], r[3][3];
    for (u32 k = 0; k < 3; k++)
        for (u32 c = 0; c < 3; c++)
            m[k][c] = in[k][kColumns[c]];
    const auto minor = [&](u32 a, u32 b, u32 c, u32 d) { return m[a][c] * m[b][d] - m[a][d] * m[b][c]; };
    const double all = m[0][0] * minor(1, 2, 1, 2) - m[0][1] * minor(1, 2, 0, 2) + m[0][2] * minor(1, 2, 0, 1);
    if (!(std::fabs(all) > 1e-12))
        return false;
    r[0][0] = minor(1, 2, 1, 2) / all, r[0][1] = -minor(0, 2, 1, 2) / all, r[0][2] = minor(0, 1, 1, 2) / all;
    r[1][0] = -minor(1, 2, 0, 2) / all, r[1][1] = minor(0, 2, 0, 2) / all, r[1][2] = -minor(0, 1, 0, 2) / all;
    r[2][0] = minor(1, 2, 0, 1) / all, r[2][1] = -minor(0, 2, 0, 1) / all, r[2][2] = minor(0, 1, 0, 1) / all;
    bool plain = true;
    for (u32 k = 0; k < 4; k++) {
        double v[3];
        for (u32 c = 0; c < 3; c++)
            v[c] = double(of[k][kColumns[c]]) - (k == 3 ? in[3][kColumns[c]] : 0);
        for (u32 c = 0; c < 3; c++)
            to[k][c] = float(v[0] * r[0][c] + v[1] * r[1][c] + v[2] * r[2][c]), plain = plain && (k == 3 || std::fabs(to[k][c] - (k == c)) < 1e-5f);
        to[k][3] = k == 3;
    }
    for (u32 k = 0; k < 3 && plain; k++) // only moved
        for (u32 c = 0; c < 3; c++)
            to[k][c] = k == c;
    return true;
}

void Runs::back(const float (&m)[4][4], double (&to)[4][4]) {
    const auto minor = [&](u32 a, u32 b, u32 c, u32 d) { return double(m[a][c]) * m[b][d] - double(m[a][d]) * m[b][c]; };
    const double all = m[0][0] * minor(1, 2, 1, 2) - m[0][1] * minor(1, 2, 0, 2) + m[0][2] * minor(1, 2, 0, 1);
    to[0][0] = minor(1, 2, 1, 2) / all, to[0][1] = -minor(0, 2, 1, 2) / all, to[0][2] = minor(0, 1, 1, 2) / all;
    to[1][0] = -minor(1, 2, 0, 2) / all, to[1][1] = minor(0, 2, 0, 2) / all, to[1][2] = -minor(0, 1, 0, 2) / all;
    to[2][0] = minor(1, 2, 0, 1) / all, to[2][1] = -minor(0, 2, 0, 1) / all, to[2][2] = minor(0, 1, 0, 1) / all;
    for (u32 c = 0; c < 3; c++)
        to[3][c] = -(m[3][0] * to[0][c] + m[3][1] * to[1][c] + m[3][2] * to[2][c]), to[c][3] = 0;
    to[3][3] = 1;
}

void Runs::stretch(const Row& row, size_t from, size_t to, Found& f) {
    const_cast<Row&>(row).seen = frames_;
    // Painters know a part by its place in the mesh, so it is the same one each time.
    f.mesh = row.mesh, f.looks = row.looks.data();
    // Only what was drawn and what is now is touched: a row can have many parts.
    std::vector<u16>& drawn = const_cast<Row&>(row).drawn;
    for (const u16 k : drawn)
        row.mesh->parts[k].count = 0;
    drawn.clear();
    if (from <= to)
        for (size_t k = 0; k < row.mesh->parts.size(); k++) {
            if (row.still && !hits_[k])
                continue;
            const u32* const at = &row.at[k * (row.ones.size() + 1)];
            if (const u32 first = at[from], count = at[to + 1] - first; count) {
                MeshPart& p = row.mesh->parts[k];
                p.first = first, p.count = count, drawn.push_back(u16(k));
            }
        }
    f.parts = drawn;
}

void Runs::learn(std::span<const Model> list, size_t k, size_t saves) {
    if (frames_ - made_ < kPause)
        return;
    const u64 kind = list[k].row;
    if (kind == kAny)
        return;
    size_t end = k + 1, corners = list[k].mesh->corners.size();
    while (end < list.size() && end - k < kMost && alike(list[k], list[end]) && (corners += list[end].mesh->corners.size()) <= kCorners)
        end++;
    size_t gain = end - k;
    if (kind != kSolid) {
        gain--;
    } else { // a draw for each look
        std::vector<const Material*> looks;
        for (size_t j = k; j < end; j++)
            for (const auto& l : *list[j].looks)
                looks.push_back(l.get());
        std::sort(looks.begin(), looks.end()), gain = looks.size() - size_t(std::unique(looks.begin(), looks.end()) - looks.begin());
    }
    if (end - k < 2 || gain < saves + kGain)
        return;
    Seen* s = nullptr;
    for (Seen& e : seen_)
        if (e.kind == kind && e.ones.size() == end - k && std::equal(e.ones.begin(), e.ones.end(), list.begin() + std::ptrdiff_t(k), [](const One& a, const Model& b) { return a.mesh == b.mesh && wears(a, b); })) {
            s = &e;
            break;
        }
    if (!s) {
        if (seen_.size() >= 64)
            return;
        s = &seen_.emplace_back();
        s->kind = kind;
    } else if (s->last == frames_) {
        return;
    }
    bool still = s->times > 0;
    for (size_t j = 0; j < s->ones.size() && still; j++)
        still = same(s->ones[j], list[k].at.clip, list[k + j].at.clip);
    s->last = frames_;
    if (!still) { // new, or something of it moves
        s->times = 1, s->ones.clear();
        for (size_t j = k; j < end; j++) {
            One& o = s->ones.emplace_back();
            o.mesh = list[j].mesh, o.looks = list[j].looks;
            if (!between(list[j].at.clip, list[k].at.clip, o.from))
                return void(seen_.erase(seen_.begin() + (s - seen_.data())));
        }
    } else {
        s->times++;
    }
}

// Its mesh, model by model. How much is done at a time makes no difference to what comes out.
struct Runs::Laying {
    Laying(Row& row, bool apart)
        : row(row), apart(apart), shaded(std::any_of(row.ones.begin(), row.ones.end(), [](const One& o) { return !o.mesh->shades.empty(); })) {
        row.looks.clear(), row.at.clear();
    }
    bool more(size_t most); // goes on until it has cost so much, in faces looked at; false: nothing was left but end()
    std::vector<u32> end();

    std::unique_ptr<Row> own; // the row, if nobody else has it yet
    Row& row;

private:
    static constexpr float kNear = 4;
    void place(One& o);
    void part(const One& o, size_t k);
    const bool apart, shaded;
    const std::shared_ptr<Mesh> made = std::make_shared<Mesh>();
    std::vector<u32> which, base, first;
    // Of one that is not joined later (not `apart`): the faces in each part, and the lot it is of.
    std::vector<std::vector<std::shared_ptr<const PartFaces>>> in;
    std::vector<size_t> lots;
    std::vector<u16> order;
    size_t lot = 0, work = 0, spent = 0;
    size_t one = 0, next = 0; // the model that is laid, and its part
};

bool Runs::make(Seen& seen) {
    // One that has some of these grows; its own come between them where they came before.
    Row* row = nullptr;
    size_t mine = 0, its = 0;
    for (; mine < seen.ones.size() && !row; mine++) {
        const auto [a, b] = where_.equal_range(seen.ones[mine].mesh.get());
        for (auto e = a; e != b && !row; ++e)
            if (!e->second.row->still && e->second.row->kind == seen.kind && *e->second.row->ones[e->second.k].looks == *seen.ones[mine].looks)
                row = e->second.row, its = e->second.k;
    }
    if (row && frames_ - row->made < kGrows)
        return false;
    made_ = frames_;
    if (row) {
        mine--;
        double b[4][4];
        back(seen.ones[mine].from, b);
        float over[4][4], t[4][4]; // from the new row's space to the old one's
        for (u32 k = 0; k < 4; k++)
            for (u32 c = 0; c < 4; c++)
                over[k][c] = float(b[k][0] * row->ones[its].from[0][c] + b[k][1] * row->ones[its].from[1][c] + b[k][2] * row->ones[its].from[2][c] + b[k][3] * row->ones[its].from[3][c]);
        std::vector<One> all;
        const auto near = [](const One& a, const One& b) {
            if (a.mesh != b.mesh || *a.looks != *b.looks)
                return false;
            float far = 0, size = 1;
            for (u32 k = 0; k < 4; k++)
                for (u32 c = 0; c < 3; c++)
                    far = std::max(far, std::fabs(a.from[k][c] - b.from[k][c])), size = std::max(size, std::fabs(a.from[k][c]));
            return far < 1e-4f * size;
        };
        size_t j = 0, corners = 0;
        for (One o : seen.ones) {
            times(o.from, over, t), std::memcpy(o.from, t, sizeof t);
            for (size_t n = j; n < row->ones.size(); n++)
                if (near(row->ones[n], o)) {
                    all.insert(all.end(), row->ones.begin() + std::ptrdiff_t(j), row->ones.begin() + std::ptrdiff_t(n));
                    o = row->ones[n], j = n + 1;
                    break;
                }
            all.push_back(o);
        }
        all.insert(all.end(), row->ones.begin() + std::ptrdiff_t(j), row->ones.end());
        if (all.size() == row->ones.size()) // nothing is new: it saves what it can, and the painter has it already
            return row->made = frames_, true;
        for (const One& o : all)
            corners += o.mesh->corners.size();
        if (all.size() <= kMost && corners <= kCorners)
            seen.ones = std::move(all);
        else
            row = nullptr; // too much for one
    }
    if (!row && std::count_if(rows_.begin(), rows_.end(), [](const auto& r) { return !r->still; }) >= 128)
        return true;
    auto anew = std::make_unique<Row>();
    anew->ones = std::move(seen.ones), anew->kind = seen.kind, grows_ = row;
    laying_ = std::make_unique<Laying>(*anew, false), laying_->own = std::move(anew);
    return true;
}

bool Runs::Laying::more(size_t most) {
    for (spent = 0; one < row.ones.size(); one++, next = 0) {
        One& o = row.ones[one];
        if (next == 0)
            place(o), spent += o.mesh->corners.size() / 8;
        while (next < o.mesh->parts.size()) {
            part(o, next++);
            if (spent >= most)
                return true;
        }
    }
    return spent > 0; // the end is for another time
}

void Runs::Laying::place(One& o) {
    double b[4][4];
    back(o.from, b);
    for (u32 k = 0; k < 4; k++)
        for (u32 c = 0; c < 4; c++)
            o.back[k][c] = float(b[k][c]);
    const MeshBox& r = o.mesh->round;
    for (u32 c = 0; c < 3; c++) {
        o.box.mid[c] = r.mid[0] * o.from[0][c] + r.mid[1] * o.from[1][c] + r.mid[2] * o.from[2][c] + o.from[3][c];
        o.box.half[c] = std::fabs(r.half[0] * o.from[0][c]) + std::fabs(r.half[1] * o.from[1][c]) + std::fabs(r.half[2] * o.from[2][c]);
    }
    base.push_back(u32(made->corners.size()));
    for (MeshCorner c : o.mesh->corners) {
        const float x = c.x, y = c.y, z = c.z;
        c.x = x * o.from[0][0] + y * o.from[1][0] + z * o.from[2][0] + o.from[3][0];
        c.y = x * o.from[0][1] + y * o.from[1][1] + z * o.from[2][1] + o.from[3][1];
        c.z = x * o.from[0][2] + y * o.from[1][2] + z * o.from[2][2] + o.from[3][2];
        made->corners.push_back(c);
    }
    if (shaded)
        for (size_t c = 0; c < o.mesh->corners.size(); c++) {
            const std::array<float, 3> n = o.mesh->normals.empty() ? std::array<float, 3>{} : o.mesh->normals[c];
            std::array<float, 3>& to = made->normals.emplace_back();
            for (u32 k = 0; k < 3; k++)
                to[k] = n[0] * o.from[0][k] + n[1] * o.from[1][k] + n[2] * o.from[2][k];
        }
    first.push_back(u32(which.size()));
}

void Runs::Laying::part(const One& o, size_t k) {
    MeshPart q = o.mesh->parts[k];
    if (q.shade >= 0) {
        const MeshShade& s = o.mesh->shades[size_t(q.shade)];
        const auto e = std::find(made->shades.begin(), made->shades.end(), s);
        q.shade = s32(e - made->shades.begin());
        if (e == made->shades.end())
            made->shades.push_back(s);
    }
    size_t n = made->parts.size();
    if (!apart) {
        const std::span<const u16> its(o.mesh->order.data() + q.first, q.count);
        order.resize(its.size());
        std::transform(its.begin(), its.end(), order.begin(), [&](u16 i) { return u16(base.back() + i); });
        const auto faces = faces_of(*made, order);
        spent += its.size() / 3 + made->parts.size();
        const auto on = [&](size_t part) { return std::any_of(in[part].begin(), in[part].end(), [&](const auto& f) { return lies_on(*faces, *f, kNear, work, &spent); }); };
        // A gloss is drawn after all that is solid; what comes later and lies on it begins the next lot.
        bool under = false;
        for (size_t m = lot; m < made->parts.size() && q.shade < 0 && !under; m++)
            under = made->parts[m].shade >= 0 && on(m);
        if (under)
            lot = made->parts.size();
        // The last of its kind takes it, unless it lies on something that comes between.
        size_t kin = made->parts.size();
        while (kin-- > lot)
            if (const MeshPart& p = made->parts[kin]; row.looks[kin] == (*o.looks)[k] && p.both_sides == q.both_sides && p.scrolls == q.scrolls && p.prim == q.prim && p.shade == q.shade)
                break;
        bool free = kin + 1 > lot;
        for (size_t m = kin + 1; free && m < made->parts.size(); m++)
            free = (q.shade >= 0) != (made->parts[m].shade >= 0) || !on(m);
        if (free)
            n = kin;
        if (n == made->parts.size())
            in.emplace_back(), lots.push_back(lot);
        in[n].push_back(faces);
    }
    if (n == made->parts.size())
        made->parts.push_back(q), row.looks.push_back((*o.looks)[k]);
    MeshPart& p = made->parts[n];
    p.low = std::min(p.low, q.low), p.high = std::max(p.high, q.high), which.push_back(u32(n));
}

std::vector<u32> Runs::Laying::end() {
    if (shaded && !apart) { // of each lot what lies on others comes last
        std::vector<u32> by(made->parts.size()), to(by.size());
        std::iota(by.begin(), by.end(), 0u);
        std::stable_sort(by.begin(), by.end(), [&](u32 a, u32 b) { return std::pair(lots[a], made->parts[a].shade >= 0) < std::pair(lots[b], made->parts[b].shade >= 0); });
        std::vector<MeshPart> parts;
        std::vector<std::shared_ptr<const Material>> looks;
        for (const u32 n : by)
            to[n] = u32(parts.size()), parts.push_back(made->parts[n]), looks.push_back(std::move(row.looks[n]));
        made->parts = std::move(parts), row.looks = std::move(looks);
        for (u32& n : which)
            n = to[n];
    }
    // The models' parts by the row's, in their order.
    struct Piece {
        u32 one, part;
    };
    std::vector<u32> begins(made->parts.size() + 1);
    size_t corners = 0;
    for (const u32 n : which)
        begins[n + 1]++;
    std::partial_sum(begins.begin(), begins.end(), begins.begin());
    std::vector<Piece> pieces(which.size());
    std::vector<u32> filled(begins.begin(), begins.end() - 1);
    for (u32 j = 0; j < row.ones.size(); j++)
        for (u32 k = 0; k < row.ones[j].mesh->parts.size(); k++)
            pieces[filled[which[first[j] + k]]++] = {j, k}, corners += row.ones[j].mesh->parts[k].count;
    made->order.reserve(corners), row.at.reserve(made->parts.size() * (row.ones.size() + 1));
    for (size_t n = 0; n < made->parts.size(); n++) {
        made->parts[n].first = u32(made->order.size());
        size_t at = begins[n];
        for (size_t j = 0; j < row.ones.size(); j++) {
            row.at.push_back(u32(made->order.size()));
            const Mesh& m = *row.ones[j].mesh;
            for (; at < begins[n + 1] && pieces[at].one == j; at++) {
                const MeshPart& p = m.parts[pieces[at].part];
                for (u32 e = p.first; e < p.first + p.count; e++)
                    made->order.push_back(u16(base[j] + m.order[e]));
            }
        }
        row.at.push_back(u32(made->order.size()));
        made->parts[n].count = u32(made->order.size()) - made->parts[n].first;
    }
    made->id = next_mesh_id(), make_boxes(*made);
    row.mesh = made;
    row.drawn.resize(made->parts.size()); // all, until the first time
    std::iota(row.drawn.begin(), row.drawn.end(), u16(0));
    return std::move(which);
}

std::vector<u32> Runs::lay(Row& row, bool apart) {
    Laying it(row, apart);
    it.more(~size_t(0));
    return it.end();
}

// Between two pictures: some of the row that is made; the one it takes the place of is drawn until it is whole.
void Runs::lay_on() {
    made_ = frames_; // nothing else is looked for meanwhile
    if (laying_->more(kLaid))
        return;
    laying_->end();
    std::unique_ptr<Row> row = std::move(laying_->own);
    laying_ = nullptr;
    row->seen = row->made = frames_;
    const auto was = std::find_if(rows_.begin(), rows_.end(), [&](const auto& r) { return r.get() == grows_ && !r->still; });
    if (was != rows_.end())
        *was = std::move(row);
    else
        rows_.push_back(std::move(row));
    look_up();
}

void Runs::join(Row& row, const std::vector<u32>& which, Sheets* sheets, SolidTexels& texels) {
    const std::shared_ptr<const Mesh> laid = row.mesh;
    std::vector<size_t> whose; // of each of its parts
    RowJoin how{row.eyes, 0, {}};
    for (size_t j = 0; j < row.ones.size(); j++) {
        row.first.push_back(u32(whose.size()));
        whose.insert(whose.end(), row.ones[j].mesh->parts.size(), j);
        for (const float half : row.ones[j].box.half)
            how.size = std::max(how.size, half);
    }
    row.first.push_back(u32(whose.size()));
    auto looks = std::make_shared<const Looks>(row.looks);
    const auto joined = join_row(*laid, looks, texels, row.turned, sheets, how);
    if (!joined)
        return row.looks.clear();
    for (size_t k = 0; k < which.size(); k++)
        row.parts.push_back({laid->boxes[which[k]], 0});
    row.mesh = std::make_shared<Mesh>(*joined), row.looks = *looks, row.at.clear();
    row.drawn.resize(joined->parts.size());
    for (size_t n = 0; n < how.from.size(); n++) {
        u32 at = joined->parts[n].first;
        size_t e = 0;
        for (size_t j = 0; j < row.ones.size(); j++)
            for (row.at.push_back(at); e < how.from[n].size() && whose[how.from[n][e]] == j; e++)
                at += laid->parts[how.from[n][e]].count, row.parts[how.from[n][e]].to = u32(n);
        row.at.push_back(at);
    }
}

const Runs::Row* Runs::Still::some() {
    while (next_ < list_.size()) {
        const size_t k = next_;
        const Model& a = list_[k];
        size_t end = k + 1, corners = a.row ? a.mesh->corners.size() : 0, parts = a.row ? a.mesh->parts.size() : 0;
        for (; a.row && end < list_.size() && end - k < kStill && list_[end].row && placed(a, list_[end]); end++) {
            const Mesh& m = *list_[end].mesh;
            if ((corners += m.corners.size()) > kCorners || (parts += m.parts.size()) > kParts)
                break;
        }
        next_ = end;
        if (end - k < 2)
            continue;
        auto row = std::make_unique<Row>();
        double b[4][4];
        float home[4][4]; // from the world to the first one's own space
        back(a.at.clip, b);
        for (u32 r = 0; r < 4; r++)
            for (u32 c = 0; c < 4; c++)
                home[r][c] = float(b[r][c]);
        for (size_t j = k; j < end; j++) {
            One& o = row->ones.emplace_back();
            o.mesh = list_[j].mesh, o.looks = list_[j].looks, times(list_[j].at.clip, home, o.from);
        }
        std::vector<EyeBox> eyes = eyes_;
        if (walks_) { // round the row
            constexpr float kFar = 9000, kBelow = 2000, kAbove = 5000;
            EyeBox& near = eyes.emplace_back(EyeBox{{1e30f, 1e30f, 1e30f}, {-1e30f, -1e30f, -1e30f}});
            for (size_t j = k; j < end; j++) {
                const MeshBox& r = list_[j].mesh->round;
                const float(&m)[4][4] = list_[j].at.clip;
                for (u32 c = 0; c < 3; c++) {
                    const float mid = r.mid[0] * m[0][c] + r.mid[1] * m[1][c] + r.mid[2] * m[2][c] + m[3][c];
                    const float half = std::fabs(r.half[0] * m[0][c]) + std::fabs(r.half[1] * m[1][c]) + std::fabs(r.half[2] * m[2][c]);
                    near.low[c] = std::min(near.low[c], mid - half - (c == 1 ? kBelow : kFar)), near.high[c] = std::max(near.high[c], mid + half + (c == 1 ? kAbove : kFar));
                }
            }
        }
        for (const EyeBox& e : eyes) {
            EyeBox& to = row->eyes.emplace_back();
            for (u32 c = 0; c < 3; c++) {
                float mid = home[3][c], half = 0;
                for (u32 r = 0; r < 3; r++)
                    mid += (e.low[r] + e.high[r]) / 2 * home[r][c], half += std::fabs((e.high[r] - e.low[r]) / 2 * home[r][c]);
                to.low[c] = mid - half, to.high[c] = mid + half;
            }
        }
        row->still = true;
        const auto which = lay(*row, true);
        join(*row, which, use_sheets_ ? &sheets_ : nullptr, texels_);
        if (row->looks.empty()) // nothing of it goes together
            continue;
        return rows.emplace_back(std::move(row)).get();
    }
    return nullptr;
}

void Runs::take(std::vector<std::unique_ptr<Row>> rows) {
    const std::lock_guard held(coming_lock_);
    coming_ = std::move(rows), come_ = true;
}

// The eye is where x, y and w are nothing.
bool Runs::in(const std::vector<EyeBox>& eyes, const float (&m)[4][4]) {
    constexpr u32 kRows[3] = {0, 1, 3};
    const auto of = [&](u32 a, u32 b, u32 c) {
        const auto at = [&](u32 col, u32 r) { return double(m[col][kRows[r]]); };
        return at(a, 0) * (at(b, 1) * at(c, 2) - at(c, 1) * at(b, 2)) - at(b, 0) * (at(a, 1) * at(c, 2) - at(c, 1) * at(a, 2)) + at(c, 0) * (at(a, 1) * at(b, 2) - at(b, 1) * at(a, 2));
    };
    const double all = of(0, 1, 2), eye[3] = {-of(3, 1, 2) / all, -of(0, 3, 2) / all, -of(0, 1, 3) / all};
    return std::any_of(eyes.begin(), eyes.end(), [&](const EyeBox& e) { // (none, if there is no such place)
        return eye[0] >= e.low[0] && eye[0] <= e.high[0] && eye[1] >= e.low[1] && eye[1] <= e.high[1] && eye[2] >= e.low[2] && eye[2] <= e.high[2];
    });
}

void Runs::look_up() {
    where_.clear(), was_.clear(), is_.clear(), next_ = 0;
    for (const auto& r : rows_)
        for (size_t k = 0; k < r->ones.size(); k++)
            where_.emplace(r->ones[k].mesh.get(), Where{r.get(), k, 0, nullptr});
}

void Runs::frame() {
    frames_++;
    was_.swap(is_), is_.clear(), next_ = 0;
    // Only here, between two pictures: a row that grows has others at its places, and in a picture they may have been found already.
    if (laying_)
        lay_on();
    else if (frames_ - made_ >= kPause)
        for (auto s = seen_.begin(); s != seen_.end(); ++s)
            if (s->times >= kTimes && s->last + 1 == frames_ && make(*s)) {
                seen_.erase(s);
                break;
            }
    if (come_) {
        const std::lock_guard held(coming_lock_);
        std::erase_if(rows_, [](const auto& r) { return r->still; });
        for (auto& r : coming_)
            r->seen = frames_, rows_.push_back(std::move(r));
        coming_.clear(), come_ = false, look_up();
    }
    std::erase_if(seen_, [&](const Seen& s) { return frames_ - s.last > kPatience; });
    if (frames_ % 256 == 0) { // those made ahead stay together: the camera may yet turn to them
        u32 last = 0;
        for (const auto& r : rows_)
            if (r->still)
                last = std::max(last, r->seen);
        if (std::erase_if(rows_, [&](const auto& r) { return frames_ - (r->still ? last : r->seen) > kKeptFrames; }))
            look_up();
    }
}

} // namespace t4r::gs
