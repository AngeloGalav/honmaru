#pragma once

// How the processor rounds, for a while and on this thread. The game's floats (base/ee_float.h) are the processor's own and are only the
// console's when it chops and takes the smallest numbers for nothing, as the PS2 does: Chopping, around everything that runs the game's code.
// A 32-bit ARM's vectors never chop, so the game's numbers don't go through them.

#include "base/bytes.h"

#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#elif !defined(__arm__) && !defined(__aarch64__)
#error "how does this processor chop?"
#endif

namespace t4r::ee {

class Chopping {
  public:
    Chopping() : was_(get()) {
        if ((was_ & kChop) != kChop)
            set(was_ | kChop);
    }
    ~Chopping() {
        if ((was_ & kChop) != kChop)
            set(was_);
    }
    Chopping(const Chopping&) = delete;
    Chopping& operator=(const Chopping&) = delete;

  private:
#if defined(__x86_64__) || defined(_M_X64)
    static constexpr u32 kChop = 0xE040; // towards zero, small results and small operands are nothing
    static u32 get() { return _mm_getcsr(); }
    static void set(u32 v) { _mm_setcsr(v); }
#else
    static constexpr u32 kChop = 0x1C00000;
#if defined(__aarch64__)
    static u32 get() {
        u64 v;
        __asm__ volatile("mrs %0, fpcr" : "=r"(v));
        return u32(v);
    }
    static void set(u32 v) { __asm__ volatile("msr fpcr, %0" ::"r"(u64(v))); }
#else
    static u32 get() {
        u32 v;
        __asm__ volatile("vmrs %0, fpscr" : "=r"(v));
        return v;
    }
    static void set(u32 v) { __asm__ volatile("vmsr fpscr, %0" ::"r"(v)); }
#endif
#endif
    u32 was_;
};

} // namespace t4r::ee
