#pragma once

// The last results of a function of one 32-bit number, by that number: angles come again and again within a frame and from one to the next.
// The whole number is kept beside the result, so what is found is what would be worked out. Threads may share one: an entry is read and
// written in one piece.

#include <atomic>

#include "base/bytes.h"

namespace t4r {

template <u32 kWords = 1> // words of the result
class Memo32 {
public:
    template <class Work>
    void get(u32 key, u32 (&r)[kWords], Work work) {
        Word* const at = e_ + kWords * (key * 0x9E3779B1u >> 24);
        bool found = true;
        for (u32 k = 0; k < kWords; k++) {
            const u64 e = at[k].load(std::memory_order_relaxed);
            found &= u32(e >> 32) == key, r[k] = u32(e);
        }
        if (found)
            return;
        work(r);
        for (u32 k = 0; k < kWords; k++)
            at[k].store(u64(key) << 32 | r[k], std::memory_order_relaxed);
    }

private:
    struct Word {
        std::atomic<u64> v;
        constexpr Word(u64 x = 0) : v(x) {}
        u64 load(std::memory_order o) const { return v.load(o); }
        void store(u64 x, std::memory_order o) { v.store(x, o); }
    };
    // 0 belongs in the first entry, which must not look as if it had it: 1, which belongs elsewhere, stands there.
    Word e_[256 * kWords] = {u64(1) << 32, u64(1) << 32};
};

} // namespace t4r
