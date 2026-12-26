#pragma once

// The PS2's sound chip as the game uses it (docs/specs/sound.md §8): 2 MB of sound RAM, two cores of 24 voices
// (PS-ADPCM, ADSR, gaussian interpolation), one reverb per core, core 0 mixed into core 1, 48 kHz stereo.
// Platform-free (D21): the caller asks for PCM.

#include <array>
#include <vector>

#include "base/bytes.h"

namespace t4r::audio {

class Spu2 {
public:
    static constexpr u32 kRamSize = 0x200000;
    static constexpr u32 kRun = 64; // samples at a time
    static constexpr int kRate = 48000, kCores = 2, kVoices = 24;

    // A reverb preset (the sound library's: §8.3): sizes and gains, then the work area's offsets, as on the chip.
    struct Reverb {
        s16 apf1 = 0, apf2 = 0, iir = 0, comb[4] = {}, wall = 0, apf_gain1 = 0, apf_gain2 = 0;
        u16 same[2] = {}, comb1[2] = {}, comb2[2] = {}, same_src[2] = {}, diff[2] = {}, comb3[2] = {}, comb4[2] = {}, diff_src[2] = {},
            all1[2] = {}, all2[2] = {};
        s16 in[2] = {};
        u32 size = 0x10; // bytes of the work area
    };

    Spu2();
    std::span<u8> ram() { return ram(0, kRamSize); }
    // `size` bytes from `at` on, to be written: a reverb whose work area is not among them needn't look whether it still is empty.
    std::span<u8> ram(u32 at, u32 size);

    void volume(int core, int voice, int side, u16 v); // 0..0x3FFF, the chip's fixed volumes
    void pitch(int core, int voice, u16 v);            // 0x1000 = 48 kHz
    void start_address(int core, int voice, u32 byte);
    void key_on(int core, u32 mask);
    void key_off(int core, u32 mask);
    void reverb_sends(int core, u32 mask);
    void reverb(int core, const Reverb& r, s16 depth_left, s16 depth_right);
    struct ReverbState {
        Reverb set;
        s16 depth[2];
        u32 start; // the work area's first byte
    };
    ReverbState reverb_state(int core) const { return {core_[core].rv, {core_[core].depth[0], core_[core].depth[1]}, core_[core].base}; }
    u32 ended(int core) const { return core_[core].ended; } // ENDX
    // The address interrupt, on core 1: true from the moment one of its voices reaches the block at `byte`.
    void watch(u32 byte) { watch_ = byte & ~15u; reached_ = false; }
    bool reached() const { return reached_; }
    u32 position(int core, int voice) const { return core_[core].voice[voice].at; }

    // Up to n output frames (left, right); fewer when the watched block is reached, right after that one. How many.
    u32 run(s16* out, u32 n);
    void step(s16 out[2]) { run(out, 1); }

private:
    enum Phase : u8 { kOff, kAttack, kDecay, kSustain, kRelease };
    struct Voice {
        u16 vol[2] = {}, pitch = 0;
        u32 start = 0, at = 0, loop = 0, phase = 0; // the position in the block, 12 fraction bits
        s16 pcm[31] = {};                           // the block, after the three samples before it
        s32 hist[2] = {};
        u8 flags = 0;
        Phase env = kOff;
        s32 level = 0;
    };
    struct Core {
        Voice voice[kVoices];
        u32 ended = 0, sends = 0;
        Reverb rv;
        s16 depth[2] = {};
        u32 base = 0, end = 0, cursor = 0;
        // The reverb's filters' last samples, by side and by the sample's being even or odd: kPast before tick / 2, and that one.
        s16 down[2][2][33] = {}, up[2][33] = {};
        u32 tick = 0;
        // Most stages have no reverb, and core 0's hears nothing in any. One that has nothing in it and gets nothing gives nothing, for ever.
        bool empty = false; // the work area and `up` are all zeros
        u32 unheard = 0;    // samples since something was sent to it, up to some hundred
        u32 look = 0;       // the tick from which on it is worth looking again whether it is empty
        bool deaf() const { return (rv.in[0] | rv.in[1]) == 0 || unheard >= 2 * 33; } // what it has heard so far comes to nothing
    };
    void load_block(int core, int v);
    bool rests(Core& c, const s32 (*in)[2], u32 n); // the reverb gives nothing in this run, and has gone on; `in` is null when nothing is sent
    void look(Core& c);
    void run_reverb(Core& c, s32 (*io)[2], u32 n);
    u32 run_voice(int core, int voice, s32* to, u32 n);
    u32 until_reached(u32 n) const;
    static void envelope(Voice& v);

    std::vector<u8> ram_;
    std::array<Core, kCores> core_;
    std::array<std::array<s16, 4>, 256> gauss_;
    u32 watch_ = ~0u;
    bool reached_ = false;
};

} // namespace t4r::audio
