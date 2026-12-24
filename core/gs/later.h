#pragma once

// A picture's drawing kept for another thread, in its order: the 2D layers as they are, and the 3D scene as a piece of work, done when
// the rest is played. The game goes on meanwhile, as the console's does while its display list is on its way to the GS.

#include <functional>
#include <vector>

#include "gs/draw.h"

namespace t4r::gs {

class Later final : public Painter {
  public:
    explicit Later(Painter& to) : to_(to) {}
    void paint(const DrawState& state, std::span<const Prim> prims) override {
        steps_.push_back({state, prims_.size(), prims.size(), {}});
        prims_.insert(prims_.end(), prims.begin(), prims.end());
    }
    bool later(std::function<void()> work) override {
        steps_.push_back({{}, 0, 0, std::move(work)});
        return true;
    }
    void prepare(const std::shared_ptr<const Texture>& tex, const std::shared_ptr<const std::array<u32, 256>>& pal) override {
        steps_.push_back({{}, 0, 0, [to = &to_, tex, pal] { to->prepare(tex, pal); }});
    }
    Painter* direct() override { return &to_; }
    // All of it to the painter behind, on whatever thread; nobody else may touch this meanwhile.
    void play() {
        for (const Step& s : steps_)
            if (s.work)
                s.work();
            else
                to_.paint(s.state, {prims_.data() + s.first, s.count});
        steps_.clear(), prims_.clear();
    }
    void swap(Later& o) { steps_.swap(o.steps_), prims_.swap(o.prims_); }

  private:
    struct Step {
        DrawState state;
        size_t first, count;
        std::function<void()> work;
    };
    Painter& to_;
    std::vector<Step> steps_;
    std::vector<Prim> prims_;
};

} // namespace t4r::gs
