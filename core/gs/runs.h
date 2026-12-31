#pragma once

// Neighbours in a stage's list that stand still to each other, as one mesh: a row that is drawn alike (the airport's lamps), which is one draw then, with
// nothing in another order; or solid things of any looks, a draw for each look, for the nearest shows in whatever order they come; the gloss on some of them
// (Mesh::shades) comes after all that is solid. They are found in the
// fight itself: a row that came the same way in some frames is made into a mesh, each of its models moved to where it stands from the first one. From then
// on what a frame has of the row is looked up in it, and any stretch of it can be drawn. A row grows when others of it come into the picture.
//
// A stage's own list is known before the fight, with where each of it stands. Of that rows are made ahead (`still`), and of all neighbours, whatever they are drawn with:
// their parts are joined as those of one model are (gs/join.h). Many of those can only change places as long as the eye does not come where one hides the other,
// so such a row is for the eyes of some boxes, and used while the picture's is in one.

#include <algorithm>
#include <atomic>
#include <bitset>
#include <memory>
#include <mutex>
#include <span>
#include <unordered_map>
#include <vector>

#include "gs/geometry.h"
#include "gs/join.h"
#include "gs/solid.h"

namespace t4r::gs {

class Runs {
  public:
    using Model = Geometry::Model;
    struct Found {
        size_t models = 0; // of the list, from the one asked about; 0: draw that one by itself
        size_t saves = 0;  // draws
        std::shared_ptr<const Mesh> mesh; // its parts are what to draw of it, until the next is asked for; count 0: nothing
        const std::shared_ptr<const Material>* looks = nullptr; // of each part
        std::span<const u16> parts; // those with something to draw
        float clip[4][4]; // where it is
        size_t shaded = ~size_t(0); // the first of `models` with a shade, and from the row's own space to its: the shade's matrices are of that one's
        const float (*back)[4] = nullptr;
    };
    static u64 kind(const Mesh& mesh, const Looks& looks); // Model::row: those of the same can be in a row, if they are placed alike
    void frame(); // one is done
    // A row for each stretch of `list`, whose `clip` is where each stands in the world; `eyes` are there too. A bit at a time, on any thread; `take` has them
    // used from the next frame on, in place of those from before.
    struct Row;
    class Still {
      public:
        Still(std::vector<Model> list, std::vector<EyeBox> eyes, bool sheets, bool packs, bool walks = false) : list_(std::move(list)), eyes_(std::move(eyes)), walks_(walks), use_sheets_(sheets) { sheets_.packs = packs; }
        const Row* some(); // one more; null: that was all
        std::vector<std::unique_ptr<Row>> rows;
        static const std::vector<std::shared_ptr<const Material>>& looks(const Row& r) { return r.looks; }

      private:
        std::vector<Model> list_;
        size_t next_ = 0;
        std::vector<EyeBox> eyes_;
        bool walks_; // StillModels::walks
        bool use_sheets_;
        Sheets sheets_;
        SolidTexels texels_;
    };
    void take(std::vector<std::unique_ptr<Row>> rows);
    Runs();
    ~Runs();
    // What the list has from `k` on. `sight` makes a PartSight of a place.
    template <class Sight> Found at(std::span<const Model> list, size_t k, Sight sight) {
        if (k + 1 >= list.size() || !list[k].row || !list[k + 1].row || !placed(list[k], list[k + 1]))
            return {};
        Found best;
        Where what{};
        size_t from = 0, to = 0;
        size_t stop = list.size();
        const auto attempt = [&](const Where& e) {
            const Row& r = *e.row;
            const One* const ones = r.ones.data();
            const size_t n = r.ones.size();
            if ((!r.still && r.kind != list[k].row) || (list[k].at.turned && !r.turned) || ones[e.k].mesh != list[k].mesh || !wears(ones[e.k], list[k]))
                return;
            Found f;
            size_t low = ~size_t(0), high = 0;
            times(ones[e.k].back, list[k].at.clip, f.clip); // where the row is when this one of it is there
            if (r.still && !in(r.eyes, f.clip))
                return;
            const auto eye = sight(f.clip);
            const size_t holes = r.still ? n : kHoles;
            size_t own = 0;
            if (r.still)
                hit_.reset();
            size_t j = k, one = e.k;
            for (; j < stop && one < n && (j == k || (r.still ? placed(list[k], list[j]) : alike(list[k], list[j]))); j++, one++) {
                size_t next = one;
                const auto here = [&] { return ones[next].mesh == list[j].mesh && wears(ones[next], list[j]) && same(ones[next], f.clip, list[j].at.clip); };
                bool is = j == k || here();
                while (!is && next + 1 < n && next < one + holes && eye.of(ones[next].box) == PartSight::kNone) // the game left it out, and so it may be there
                    next++, is = here();
                if (!is)
                    break;
                one = next;
                if (!f.back && !ones[one].mesh->shades.empty())
                    f.shaded = j - k, f.back = ones[one].back;
                if (const auto all = eye.of(ones[one].box); all != PartSight::kNone) {
                    low = std::min(low, one), high = one;
                    if (!r.still)
                        own += ones[one].mesh->parts.size();
                    else // a part of the row is only drawn if one of those it is made of may be in the picture, and only such ones would be drawn without it
                        for (u32 p = r.first[one]; p < r.first[one + 1]; p++)
                            if (all == PartSight::kAll || eye.of(r.parts[p].box) != PartSight::kNone)
                                hit_[r.parts[p].to] = true, own++;
                }
            }
            f.models = j - k;
            size_t drawn = 0;
            if (r.still)
                drawn = hit_.count();
            else if (low <= high)
                for (size_t p = 0; p < r.looks.size(); p++)
                    drawn += r.at[p * (n + 1) + high + 1] > r.at[p * (n + 1) + low];
            f.saves = own - std::min(own, drawn);
            if (f.models > 1 && (!r.still || f.saves) && (f.saves > best.saves || (f.saves == best.saves && f.models > best.models))) {
                best = f, what = e, from = low, to = high;
                if (r.still)
                    hits_ = hit_;
            }
        };
        const auto more = [&] { // whether others would go with them
            const size_t end = k + std::max<size_t>(best.models, 1);
            return end < list.size() && list[k].row != kAny && alike(list[k], list[end]);
        };
        // Most often it is as it was in the last picture; now and then each is looked for anew, for there may be a better one by now.
        bool known = false;
        if ((frames_ + is_.size()) % kAnew != 0)
            for (size_t h = 0; h < 16 && next_ + h < was_.size(); h++)
                if (const Where& e = was_[next_ + h]; e.mesh == list[k].mesh.get()) {
                    if (e.row)
                        stop = e.stop ? std::min(k + e.stop, list.size()) : list.size(), attempt(e), stop = list.size();
                    if (known = !e.row || best.models > 1; known) {
                        next_ += h + 1, what.stop = e.stop;
                        break;
                    }
                }
        if (!known || (best.models && !what.row->still && more() && !steady(what.row))) {
            const auto [a, b] = where_.equal_range(list[k].mesh.get());
            for (auto e = a; e != b; ++e)
                attempt(e->second);
        }
        if (!known && best.models > 1 && what.row->still) {
            // One made ahead can begin a little before a long one that saves more: then it ends there.
            const Found first = best;
            const Where whole = what;
            const auto kept = hits_;
            const size_t start = k, low = from, high = to;
            size_t cut = 0;
            for (size_t j = start + 1; j < start + first.models && !cut; j++) {
                if (list[j].row == kAny || alike(list[j - 1], list[j]))
                    continue;
                k = j, best = {};
                const auto [a, b] = where_.equal_range(list[j].mesh.get());
                for (auto e = a; e != b; ++e)
                    if (!e->second.row->still)
                        attempt(e->second);
                if (best.saves > first.saves)
                    cut = j;
                else
                    learn(list, j, std::max(first.saves, best.saves));
            }
            k = start, best = first, what = whole, from = low, to = high, hits_ = kept;
            if (cut)
                stop = cut, best = {}, attempt(whole), stop = list.size(), what.stop = u32(cut - start);
        }
        if (best.models < 2)
            best.models = 0;
        if (best.models && what.row->still ? !known : more())
            learn(list, k, best.saves);
        if (!best.models)
            what = {};
        what.mesh = list[k].mesh.get(), is_.push_back(what);
        if (best.models)
            stretch(*what.row, from, to, best);
        return best;
    }

  private:
    static constexpr u64 kSolid = 1, kAny = 4; // kAny: only in one that is made ahead
    static constexpr size_t kHoles = 8, kCorners = 16384, kMost = 256, kStill = 24, kParts = 256; // the last two of one made ahead
    static constexpr u32 kTimes = 4, kPatience = 30, kPause = 4, kGrows = 16, kAnew = 16; // frames
    static constexpr size_t kGain = 2; // draws
    static constexpr size_t kLaid = 600; // faces a picture, Laying
    struct One {
        std::shared_ptr<const Mesh> mesh; // kept, for its address is what it is known by
        float from[4][4], back[4][4];     // its own space to the first one's, and the way back
        MeshBox box;                      // round it, in the first one's
        std::shared_ptr<const Looks> looks;
    };
  public:
    struct Row {
        std::vector<One> ones;
        std::shared_ptr<Mesh> mesh;
        std::vector<std::shared_ptr<const Material>> looks; // of the mesh's parts
        std::vector<u32> at; // for each part, where each one's begins in `order`, and the end
        u64 kind = 0;
        u32 seen = 0, made = 0;
        bool turned = true; // it is also good for models that are turned
        // Of one made ahead:
        bool still = false;
        std::vector<EyeBox> eyes; // in its own space
        struct Part { // one of a one's: round it, and which of the row's it went into
            MeshBox box;
            u32 to;
        };
        std::vector<Part> parts;
        std::vector<u32> first; // each one's in `parts`, and the end
        std::vector<u16> drawn; // the mesh's parts that had something to draw the last time
    };

  private:
    struct Seen { // not made yet
        std::vector<One> ones;
        u64 kind = 0;
        u32 times = 0, last = 0;
    };
    struct Where {
        Row* row = nullptr;       // none: it is drawn by itself
        size_t k = 0;             // in its `ones`
        u32 stop = 0;             // so many of the list at most, then a better one begins; 0: any
        const Mesh* mesh = nullptr; // what was asked about
    };
    static bool placed(const Model& a, const Model& b); // whether one draw may have both, but for what they are drawn with
    static bool alike(const Model& a, const Model& b) { return a.row == b.row && placed(a, b); }
    static bool in(const std::vector<EyeBox>& eyes, const float (&clip)[4][4]); // whether the eye is
    static bool wears(const One& one, const Model& m) { return one.looks == m.looks || *one.looks == *m.looks; }
    static void times(const float (&a)[4][4], const float (&b)[4][4], float (&to)[4][4]);
    static bool same(const One& one, const float (&row)[4][4], const float (&its)[4][4]); // whether it is where the row has it
    static bool between(const float (&of)[4][4], const float (&in)[4][4], float (&to)[4][4]); // the one's own space to the other's
    static void back(const float (&m)[4][4], double (&to)[4][4]);
    static bool steady(const Row* row) { return row && (row->still || row->ones.size() >= kMost); }
    void stretch(const Row& row, size_t from, size_t to, Found& f);
    void learn(std::span<const Model> list, size_t k, size_t saves); // saves: what is saved without
    bool make(Seen& seen); // false: not now
    void look_up();
    struct Laying; // a row's mesh, begun
    void lay_on();
    static std::vector<u32> lay(Row& row, bool apart); // its mesh, of its `ones`; `apart`: each part stays one. For each one's parts, the row's
    static void join(Row& row, const std::vector<u32>& which, Sheets* sheets, SolidTexels& texels);
    std::vector<std::unique_ptr<Row>> rows_;
    std::vector<Seen> seen_;
    std::unique_ptr<Laying> laying_; // the row that is made now, a part of it after every picture: all of a long one at once was a picture too late
    Row* grows_ = nullptr;           // the one whose place it takes; none: it is a new one
    std::unordered_multimap<const Mesh*, Where> where_;
    std::vector<Where> was_, is_; // what the last picture had and this one has, in turn
    size_t next_ = 0;             // in `was_`
    std::bitset<kParts> hit_, hits_; // the parts to draw of a row made ahead: of the one that is looked at, of the best
    std::mutex coming_lock_;
    std::vector<std::unique_ptr<Row>> coming_;
    std::atomic<bool> come_{false};
    u32 frames_ = 0, made_ = 0; // when one was made last: the painter has to take it over, so not all at once
};

} // namespace t4r::gs
