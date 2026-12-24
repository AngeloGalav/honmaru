#pragma once

// Where the time goes, for a port that asks: T4R_PROBES names its header with probe_now(), in microseconds. Otherwise nothing at all.

#ifdef T4R_PROBES
#include T4R_PROBES

namespace t4r {
struct Probe {
    enum Of { kStep, kLists, kChain, kUnpack, kProgram, kKick, kDirect, kMesh, kRegisters, kPalette, kState, kTexture, kPaint, kImage, kFront, kFind, kRemember, kBake, kWhole, kPlaced, kFlats, kSync, kCount };
    static constexpr const char* kNames[kCount] = {"game's routines", "display lists", "chain", "unpack", "programs", "their packets", "direct", "meshes", "their registers", "palettes", "states", "textures", "painter", "transfers", "2D", "finding them", "their states kept", "meshes made", "whole meshes", "placed here", "shapes", "the rest at the end"};
    static inline unsigned spent[kCount], times[kCount];
    static inline bool on = true; // a port may time a frame now and then only: asking the time so often is dear on some
    explicit Probe(Of of) : of_(of), on_(on), from_(on ? probe_now() : 0) {}
    ~Probe() {
        if (on_)
            spent[of_] += probe_now() - from_, times[of_]++;
    }

private:
    Of of_;
    bool on_;
    unsigned from_;
};
} // namespace t4r
#define T4R_PROBE(of) const ::t4r::Probe probe_##of(::t4r::Probe::of)
#define T4R_PROBE_AS(which) const ::t4r::Probe probe_as(which)
#else
#define T4R_PROBE(of) (void)0
#define T4R_PROBE_AS(which) (void)0
#endif
