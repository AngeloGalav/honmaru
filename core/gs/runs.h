#pragma once

// Neighbours in a stage's list that stand still to each other, as one mesh: a row that is drawn alike (the airport's lamps), which is one draw then, with
// nothing in another order; or solid things of any looks, a draw for each look, for the nearest shows in whatever order they come. They are found in the
// fight itself: a row that came the same way in some frames is made into a mesh, each of its models moved to where it stands from the first one. From then
// on what a frame has of the row is looked up in it, and any stretch of it can be drawn. A row grows when others of it come into the picture.

#include <algorithm>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

#include "gs/geometry.h"
#include "gs/solid.h"

namespace t4r::gs {

class Runs {
  public:
    using Model = Geometry::Model;
    struct Found {
        size_t models = 0; // of the list, from the one asked about; 0: draw that one by itself
        std::shared_ptr<const Mesh> mesh; // its parts are what to draw of it, until the next is asked for; count 0: nothing
        const std::shared_ptr<const Material>* looks = nullptr; // of each part
        float clip[4][4]; // where it is
    };
    static u64 kind(const Mesh& mesh, const Looks& looks); // Model::row: those of the same can be in a row, if they are placed alike
    void frame(); // one is done
    // What the list has from `k` on. `sight` makes a PartSight of a place.
    template <class Sight> Found at(std::span<const Model> list, size_t k, Sight sight) {
        if (k + 1 >= list.size() || !list[k].row || !alike(list[k], list[k + 1]))
            return {};
        Found best;
        Where what{};
        size_t from = 0, to = 0;
        const auto attempt = [&](const Where& e) {
            const Row& r = *e.row;
            const One* const ones = r.ones.data();
            const size_t n = r.ones.size();
            if (r.kind != list[k].row || ones[e.k].mesh != list[k].mesh || !wears(ones[e.k], list[k]))
                return;
            Found f;
            size_t low = ~size_t(0), high = 0;
            times(ones[e.k].back, list[k].at.clip, f.clip); // where the row is when this one of it is there
            const PartSight eye = sight(f.clip);
            size_t j = k, one = e.k;
            for (; j < list.size() && one < n && (j == k || alike(list[k], list[j])); j++, one++) {
                size_t next = one;
                const auto here = [&] { return ones[next].mesh == list[j].mesh && wears(ones[next], list[j]) && same(ones[next], f.clip, list[j].at.clip); };
                bool is = j == k || here();
                while (!is && next + 1 < n && next < one + kHoles && eye.of(ones[next].box) == PartSight::kNone) // the game left it out, and so it may be there
                    next++, is = here();
                if (!is)
                    break;
                one = next;
                if (eye.of(ones[one].box) != PartSight::kNone)
                    low = std::min(low, one), high = one;
            }
            if (f.models = j - k; f.models > best.models)
                best = f, what = e, from = low, to = high;
        };
        const auto more = [&] { // whether others would go with them
            const size_t end = k + std::max<size_t>(best.models, 1);
            return end < list.size() && alike(list[k], list[end]);
        };
        // Most often it is as it was in the last picture.
        for (size_t h = 0; h < 4 && next_ + h < was_.size(); h++)
            if (const Where& e = was_[next_ + h]; e.row->ones[e.k].mesh == list[k].mesh) {
                attempt(e);
                if (best.models > 1) {
                    next_ += h + 1;
                    break;
                }
            }
        if (best.models < 2 || (more() && !steady(what.row))) {
            const auto [a, b] = where_.equal_range(list[k].mesh.get());
            for (auto e = a; e != b; ++e)
                attempt(e->second);
        }
        if (best.models < 2)
            best.models = 0;
        if (more())
            learn(list, k);
        if (best.models)
            is_.push_back(what), stretch(*what.row, from, to, best);
        return best;
    }

  private:
    static constexpr u64 kSolid = 1;
    static constexpr size_t kHoles = 8, kCorners = 16384, kMost = 256;
    static constexpr u32 kTimes = 4, kPatience = 30, kPause = 4, kGrows = 16; // frames
    static constexpr size_t kGain = 2; // draws
    struct One {
        std::shared_ptr<const Mesh> mesh; // kept, for its address is what it is known by
        float from[4][4], back[4][4];     // its own space to the first one's, and the way back
        MeshBox box;                      // round it, in the first one's
        std::shared_ptr<const Looks> looks;
    };
    struct Row {
        std::vector<One> ones;
        std::shared_ptr<Mesh> mesh;
        std::vector<std::shared_ptr<const Material>> looks; // of the mesh's parts
        std::vector<u32> at; // for each part, where each one's begins in `order`, and the end
        u64 kind = 0;
        u32 seen = 0, made = 0;
    };
    struct Seen { // not made yet
        std::vector<One> ones;
        u64 kind = 0;
        u32 times = 0, last = 0;
    };
    struct Where {
        Row* row;
        size_t k;
    };
    static bool alike(const Model& a, const Model& b);
    static bool wears(const One& one, const Model& m) { return one.looks == m.looks || *one.looks == *m.looks; }
    static void times(const float (&a)[4][4], const float (&b)[4][4], float (&to)[4][4]);
    static bool same(const One& one, const float (&row)[4][4], const float (&its)[4][4]); // whether it is where the row has it
    static bool between(const float (&of)[4][4], const float (&in)[4][4], float (&to)[4][4]); // the one's own space to the other's
    static void back(const float (&m)[4][4], double (&to)[4][4]);
    static bool steady(const Row* row) { return row && row->ones.size() >= kMost; }
    void stretch(const Row& row, size_t from, size_t to, Found& f);
    void learn(std::span<const Model> list, size_t k);
    bool make(Seen& seen); // false: not now
    void look_up();
    std::vector<std::unique_ptr<Row>> rows_;
    std::vector<Seen> seen_;
    std::unordered_multimap<const Mesh*, Where> where_;
    std::vector<Where> was_, is_; // what the last picture had and this one has, in turn
    size_t next_ = 0;             // in `was_`
    u32 frames_ = 0, made_ = 0; // when one was made last: the painter has to take it over, so not all at once
};

} // namespace t4r::gs
