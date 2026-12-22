#include "audio/spu2.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace t4r::audio {

namespace {

s32 clamp16(s32 v) { return std::clamp(v, -0x8000, 0x7FFF); }

// The chip's interpolation kernel, from its closed form (§8.2): a windowed sinc, each phase's four taps corrected to
// the same sum. Its values are the documented hardware table's (peak 0x59B3).
std::array<s16, 512> kernel() {
    using std::numbers::pi;
    std::array<double, 512> t{};
    double sum = 0;
    for (int n = 0; n < 512; n++) {
        const double k = n + 0.5, s = std::sin(pi * k * 2.048 / 1024);
        const double w = 1 + (std::cos(pi * k * 2 / 1023) - 1) * 0.5 + (std::cos(pi * k * 4 / 1023) - 1) * 0.08;
        sum += t[511 - n] = s * w / k;
    }
    for (double& v : t)
        v *= 0x7F80 * 128 / sum;
    std::array<s16, 512> g{};
    for (int p = 0; p < 128; p++) {
        const int at[4] = {p, p + 256, 511 - p, 255 - p};
        double four = 0;
        for (int i : at)
            four += t[i];
        for (int i : at)
            g[i] = s16(std::lround(t[i] - (four - 0x7F80) / 4));
    }
    return g;
}

// The reverb's half-band filter, 48 to 24 kHz and back (the odd taps are 0 but the middle one).
constexpr s32 kHalf[10] = {-1, 2, -10, 35, -103, 266, -616, 1332, -2960, 10246};
constexpr s32 kMiddle = 0x4000;

s32 half_band(const s16* ring, u32 newest) { // 39 taps of a 64-entry ring
    s64 v = s64(kMiddle) * ring[(newest - 19) & 63];
    for (u32 k = 0; k < 10; k++)
        v += s64(kHalf[k]) * (ring[(newest - 2 * k) & 63] + ring[(newest - 38 + 2 * k) & 63]);
    return s32(v >> 15);
}

} // namespace

Spu2::Spu2() : ram_(kRamSize), gauss_(kernel()) {
    // The library's start: a work area at the end of each core's megabyte part.
    for (int c = 0; c < kCores; c++) {
        core_[c].end = c == 0 ? 0x1E0000 : 0x200000;
        core_[c].base = core_[c].cursor = core_[c].end - 0x10;
    }
}

void Spu2::volume(int core, int voice, int side, u16 v) { core_[core].voice[voice].vol[side] = v; }
void Spu2::pitch(int core, int voice, u16 v) { core_[core].voice[voice].pitch = v; }
void Spu2::start_address(int core, int voice, u32 byte) { core_[core].voice[voice].start = byte & (kRamSize - 16); }
void Spu2::reverb_sends(int core, u32 mask) { core_[core].sends = mask; }

void Spu2::key_on(int core, u32 mask) {
    for (int v = 0; v < kVoices; v++) {
        if (!(mask >> v & 1))
            continue;
        Voice& s = core_[core].voice[v];
        s.at = s.loop = s.start;
        s.phase = 0;
        s.hist[0] = s.hist[1] = 0;
        std::fill(std::begin(s.before), std::end(s.before), s16(0));
        s.env = kAttack;
        s.level = 0;
        core_[core].ended &= ~(1u << v);
        load_block(core, v);
    }
}

void Spu2::key_off(int core, u32 mask) {
    for (int v = 0; v < kVoices; v++)
        if ((mask >> v & 1) && core_[core].voice[v].env != kOff)
            core_[core].voice[v].env = kRelease;
}

void Spu2::load_block(int core, int v) {
    static constexpr s32 kF0[5] = {0, 60, 115, 98, 122}, kF1[5] = {0, 0, -52, -55, -60};
    Voice& s = core_[core].voice[v];
    if (core == 1 && s.at == watch_)
        reached_ = true;
    const u8* b = ram_.data() + s.at;
    s.flags = b[1];
    if (s.flags & 4)
        s.loop = s.at;
    const int shift = std::min(b[0] & 15, 12), f = std::min(b[0] >> 4, 4); // (values above: not in the game's data)
    for (int i = 0; i < 28; i++) {
        const s32 nibble = s32(u32(b[2 + i / 2] >> (i & 1 ? 4 : 0)) << 28) >> 16;
        const s32 x = clamp16((nibble >> shift) + ((s.hist[0] * kF0[f] + s.hist[1] * kF1[f] + 32) >> 6));
        s.hist[1] = s.hist[0];
        s.hist[0] = x;
        s.pcm[i] = s16(x);
    }
}

// The game leaves every ADSR register at 0 (§8.1): full level within a few samples, off within two.
void Spu2::envelope(Voice& v) {
    constexpr s32 kUp = 7 << 11, kDown = -8 * (1 << 11);
    switch (v.env) {
    case kAttack:
        if ((v.level += kUp) >= 0x7FFF) {
            v.level = 0x7FFF;
            v.env = kDecay;
        }
        break;
    case kDecay:
        if ((v.level += kDown * v.level >> 15) <= 0x800)
            v.env = kSustain;
        break;
    case kSustain: v.level = std::min(v.level + kUp, 0x7FFF); break;
    case kRelease:
        if ((v.level += kDown) <= 0) {
            v.level = 0;
            v.env = kOff;
        }
        break;
    case kOff: break;
    }
}

void Spu2::reverb(int core, const Reverb& r, s16 left, s16 right) {
    Core& c = core_[core];
    c.rv = r;
    c.depth[0] = left;
    c.depth[1] = right;
    c.base = c.cursor = c.end - r.size;
}

void Spu2::run_reverb(Core& c, const s32 in[2], s32 out[2]) {
    const u32 t = c.tick++;
    const Reverb& r = c.rv;
    for (int s = 0; s < 2; s++)
        c.down[s][t & 63] = s16(clamp16(in[s]));
    const u32 size = c.end - c.base;
    const auto wrap = [&](s64 byte) { return c.base + u32((s64(c.cursor - c.base) + byte % size + size) % size); };
    const auto get = [&](s64 byte) { return s32(s16(rd16(ram_, wrap(byte)))); };
    const auto put = [&](s64 byte, s32 v) { wr16(ram_, wrap(byte), u16(clamp16(v))); };
    const int s = int(t & 1); // left on even samples, right on odd ones: 24 kHz each
    {
        const s32 x = half_band(c.down[s], t) * r.in[s] >> 15;
        const auto reflect = [&](u16 to, u16 from) {
            const s32 old = get(8 * s64(to) - 2);
            put(8 * s64(to), (clamp16(x + (get(8 * s64(from)) * r.wall >> 15) - old) * r.iir >> 15) + old);
        };
        reflect(r.same[s], r.same_src[s]);
        reflect(r.diff[s], r.diff_src[s ^ 1]);
        s32 v = clamp16((get(8 * s64(r.comb1[s])) * r.comb[0] >> 15) + (get(8 * s64(r.comb2[s])) * r.comb[1] >> 15) +
                        (get(8 * s64(r.comb3[s])) * r.comb[2] >> 15) + (get(8 * s64(r.comb4[s])) * r.comb[3] >> 15));
        const auto all_pass = [&](u16 at, s16 len, s16 gain) {
            const s32 late = get(8 * (s64(at) - len));
            v = clamp16(v - (late * gain >> 15));
            put(8 * s64(at), v);
            v = clamp16((v * gain >> 15) + late);
        };
        all_pass(r.all1[s], r.apf1, r.apf_gain1);
        all_pass(r.all2[s], r.apf2, r.apf_gain2);
        c.up[s][t & 63] = s16(v);
        c.up[s ^ 1][t & 63] = 0;
    }
    if (s == 1 && (c.cursor += 2) >= c.end)
        c.cursor = c.base;
    for (int k = 0; k < 2; k++)
        out[k] = clamp16(2 * half_band(c.up[k], t)) * c.depth[k] >> 15;
}

void Spu2::step(s16 out[2]) {
    constexpr s32 kMaster = 0x3F00 * 2; // both cores' master volume, as the driver sets it
    s32 carry[2] = {};                  // core 0's output, core 1's input
    for (int n = 0; n < kCores; n++) {
        Core& c = core_[n];
        s32 dry[2] = {carry[0], carry[1]}, wet[2] = {};
        for (int v = 0; v < kVoices; v++) {
            Voice& s = c.voice[v];
            if (s.env == kOff)
                continue;
            const int i = int(s.phase >> 12);
            const u32 f = s.phase >> 4 & 0xFF;
            const auto at = [&](int k) { return s32(k >= 0 ? s.pcm[k] : s.before[k + 3]); };
            const s32 x = (gauss_[0xFF - f] * at(i - 3) + gauss_[0x1FF - f] * at(i - 2) + gauss_[0x100 + f] * at(i - 1) + gauss_[f] * at(i)) >> 15;
            const s32 e = x * s.level >> 15;
            for (int k = 0; k < 2; k++) {
                const s32 y = e * s32(s.vol[k] * 2) >> 15;
                dry[k] += y;
                if (c.sends >> v & 1)
                    wet[k] += y;
            }
            envelope(s);
            s.phase += std::min<u32>(s.pitch, 0x3FFF);
            if (s.phase >> 12 >= 28) {
                s.phase -= 28 << 12;
                std::copy(s.pcm + 25, s.pcm + 28, s.before);
                s.at = (s.at + 16) & (kRamSize - 1);
                if (s.flags & 1) { // the last block: loop, or stop
                    c.ended |= 1u << v;
                    s.at = s.loop;
                    if (!(s.flags & 2)) {
                        s.env = kOff;
                        s.level = 0;
                    }
                }
                load_block(n, v);
            }
        }
        s32 back[2];
        run_reverb(c, wet, back);
        for (int k = 0; k < 2; k++)
            carry[k] = clamp16(clamp16(dry[k]) + back[k]) * kMaster >> 15;
    }
    out[0] = s16(carry[0]);
    out[1] = s16(carry[1]);
}

} // namespace t4r::audio
