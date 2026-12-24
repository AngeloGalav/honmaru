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
    // Some more of it, until `spent()` (what the sink has made so far) grew by `most`. The sink sees each model at least once.
    // False: there is nothing (more) to do now.
    template <class Spent> bool step(ByteSpan ram, gs::ModelSink& to, u32 most, Spent spent) {
        if (!begun_ && !stage(ram, to))
            return false;
        for (const u32 from = spent(); spent() - from < most;)
            if (!one(ram, to))
                return false;
        return true;
    }
    bool begun() const { return begun_; }

  private:
    static constexpr u32 kTextures = ~0u;
    struct Item { // bytes: a block of a fighter's; 0: a model of the stage's; kTextures: the tag of the textures for what follows
        u32 owner, at, bytes, base, offset;
    };
    bool stage(ByteSpan ram, gs::ModelSink& to);
    bool one(ByteSpan ram, gs::ModelSink& to);
    void fighter(ByteSpan ram, u32 rig);
    void clothes(ByteSpan ram, u32 rig, u32 which);
    std::vector<Item> items_;
    size_t next_ = 0;
    u32 fighters_ = 0;
    bool begun_ = false;
};

} // namespace t4r::fight
