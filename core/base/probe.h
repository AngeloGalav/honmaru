#pragma once

// Where the time goes, for a port that asks: T4R_PROBES names its header with probe_now(), in microseconds. Otherwise nothing at all.

#ifdef T4R_PROBES
#include T4R_PROBES

namespace t4r {
struct Probe {
    enum Of { kStep, kLists, kChain, kUnpack, kProgram, kKick, kDirect, kMesh, kRegisters, kPalette, kState, kTexture, kPaint, kImage, kFront, kCount };
    static constexpr const char* kNames[kCount] = {"game's routines", "display lists", "chain", "unpack", "programs", "their packets", "direct", "meshes", "their registers", "palettes", "states", "textures", "painter", "transfers", "2D"};
    static inline unsigned spent[kCount], times[kCount];
    explicit Probe(Of of) : of_(of), from_(probe_now()) {}
    ~Probe() { spent[of_] += probe_now() - from_, times[of_]++; }

private:
    Of of_;
    unsigned from_;
};
} // namespace t4r
#define T4R_PROBE(of) const ::t4r::Probe probe_##of(::t4r::Probe::of)
#else
#define T4R_PROBE(of) (void)0
#endif
