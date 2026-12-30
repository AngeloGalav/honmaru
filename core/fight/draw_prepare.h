#pragma once

// A fight's models and textures made before its first picture, some a frame while the VS screen is up. For the picture only: the RAM is
// read and never written, and what is not ready by then is made as it is drawn, as without this.

#include <vector>

#include "base/bytes.h"
#include "gs/scene.h"

namespace t4r::fight {

class DrawPrepare {
  public:
    void reset() { *this = {}; }
    // Some more of it, while `more()`. The sink sees each model at least once. False: there is nothing (more) to do now.
    template <class More> bool step(ByteSpan ram, gs::ModelSink& to, More more) {
        if (!begin(ram, to))
            return false;
        for (bool some = true; some; some = list(ram))
            if (!make(ram, to, more))
                return true;
        return false;
    }
    // The same in two halves. The first, on the game's thread, goes through what the game may change: the lists of what there is to make. The second
    // reads only what lies still from the loading on, so a helper may do it beside the game's steps.
    bool begin(ByteSpan ram, gs::ModelSink& to) { return begun_ || stage(ram, to); }
    bool list(ByteSpan ram);                                                                // the next ones; false: there are no more
    template <class More> bool make(ByteSpan ram, gs::ModelSink& to, More more) { // what is listed, while more(); whether all of it is made
        while (next_ < items_.size() && more())
            one(ram, to);
        return next_ == items_.size();
    }
    bool begun() const { return begun_; }
    bool done() const { return turn_ == 4 && next_ == items_.size(); }

  private:
    static constexpr u32 kTextures = ~0u, kJoined = ~0u - 1, kStill = ~0u - 2;
    struct Item { // bytes: a block of a fighter's; 0: a model of the stage's, `base` whether it fades; kTextures: the tag of the textures for what follows; kJoined: a pass of a fighter, `at` in joins_; kStill: `still_`
        u32 owner, at, bytes, base, offset;
    };
    bool stage(ByteSpan ram, gs::ModelSink& to);
    void one(ByteSpan ram, gs::ModelSink& to);
    void nodes(ByteSpan ram, u32 root, bool still = false);
    void eyes(ByteSpan ram); // where the camera will be
    void fighter(ByteSpan ram, u32 rig);
    void silhouette(ByteSpan ram, u32 mesh);
    void rest(ByteSpan ram);
    void clothes(ByteSpan ram, u32 rig, u32 which);
    std::vector<Item> items_;
    std::vector<std::vector<gs::RigBatch>> joins_;
    gs::StillModels still_;
    size_t next_ = 0;
    u32 turn_ = 0; // the two fighters, the rest, then the stage's list as a whole
    bool begun_ = false;
};

} // namespace t4r::fight
