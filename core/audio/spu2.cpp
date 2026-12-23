#include "audio/spu2.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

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
constexpr s32 kMiddle = 0x4000;

// Of its 39 taps the even ones are of one half of the samples, every other one, and the middle one of the other half. A ring has 32 of a
// half, twice, one after the other. The taps' sizes add up to 47,526, so 32 bits hold the sum.
s32 half_band(const s16* ring, u32 newest) { // the even taps, before the shift
    static constexpr s16 kEven[10] = {10246, -2960, 1332, -616, 266, -103, 35, -10, 2, -1};
    static constexpr auto kAll = [] {
        std::array<s16, 20> t{};
        for (size_t k = 0; k < 10; k++)
            t[9 - k] = t[10 + k] = kEven[k];
        return t;
    }();
    const s16* const at = ring + 32 + (newest & 31) - 19;
#if defined(__ARM_NEON)
    int32x4_t v = vmull_s16(vld1_s16(at), vld1_s16(kAll.data()));
    for (int k = 4; k < 20; k += 4)
        v = vmlal_s16(v, vld1_s16(at + k), vld1_s16(kAll.data() + k));
    const int32x2_t two = vadd_s32(vget_low_s32(v), vget_high_s32(v));
    return vget_lane_s32(vpadd_s32(two, two), 0);
#else
    s32 v = 0;
    for (int k = 0; k < 20; k++)
        v += s32(kAll[size_t(k)]) * at[k];
    return v;
#endif
}
s32 middle(const s16* ring, u32 at) { return kMiddle * ring[at & 31]; }
void push(s16* ring, u32 at, s16 v) { ring[at & 31] = ring[32 + (at & 31)] = v; }

} // namespace

Spu2::Spu2() : ram_(kRamSize) {
    const std::array<s16, 512> g = kernel();
    for (u32 f = 0; f < 256; f++) // for the four samples, the oldest first
        gauss_[f] = {g[0xFF - f], g[0x1FF - f], g[0x100 + f], g[f]};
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
        std::fill_n(s.pcm, 31, s16(0));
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
        s.pcm[3 + i] = s16(x);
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

// The reverb of a run of samples: `io` has what is sent to it, and gets what comes back.
void Spu2::run_reverb(Core& c, s32 (*io)[2], u32 n) {
    const Reverb& r = c.rv;
    const u32 size = c.end - c.base;
    u32 from_base = c.cursor - c.base; // under `size`
    u8* const area = ram_.data() + c.base;
    const auto wrap = [&](s32 byte) {
        // An offset within the area, or some before it, as the presets have them: a division is dear on some processors.
        if (byte < 0)
            byte += s32(size);
        if (u32(byte) >= size)
            byte = s32(s64(byte) % s64(size) + (byte < 0 ? s64(size) : 0)), byte = byte == s32(size) ? 0 : byte;
        const u32 at = from_base + u32(byte);
        return at >= size ? at - size : at;
    };
    const auto get = [&](s32 byte) {
        s16 v;
        std::memcpy(&v, area + wrap(byte), 2);
        return s32(v);
    };
    const auto put = [&](s32 byte, s32 v) {
        const s16 to = s16(clamp16(v));
        std::memcpy(area + wrap(byte), &to, 2);
    };
    for (u32 k = 0; k < n; k++) {
        const u32 t = c.tick++, at = t >> 1;
        const int s = int(t & 1); // left on even samples, right on odd ones: 24 kHz each
        for (int side = 0; side < 2; side++)
            push(c.down[side][s], at, s16(clamp16(io[k][side])));
        const s32 x = ((half_band(c.down[s][s], at) + middle(c.down[s][s ^ 1], (t - 19) >> 1)) >> 15) * r.in[s] >> 15;
        const auto reflect = [&](u16 to, u16 from) {
            const s32 old = get(8 * s32(to) - 2);
            put(8 * s32(to), (clamp16(x + (get(8 * s32(from)) * r.wall >> 15) - old) * r.iir >> 15) + old);
        };
        reflect(r.same[s], r.same_src[s]);
        reflect(r.diff[s], r.diff_src[s ^ 1]);
        s32 v = clamp16((get(8 * s32(r.comb1[s])) * r.comb[0] >> 15) + (get(8 * s32(r.comb2[s])) * r.comb[1] >> 15) +
                        (get(8 * s32(r.comb3[s])) * r.comb[2] >> 15) + (get(8 * s32(r.comb4[s])) * r.comb[3] >> 15));
        const auto all_pass = [&](u16 to, s16 len, s16 gain) {
            const s32 late = get(8 * (s32(to) - len));
            v = clamp16(v - (late * gain >> 15));
            put(8 * s32(to), v);
            v = clamp16((v * gain >> 15) + late);
        };
        all_pass(r.all1[s], r.apf1, r.apf_gain1);
        all_pass(r.all2[s], r.apf2, r.apf_gain2);
        push(c.up[s], at, s16(v));
        if (s == 1 && (from_base += 2) >= size)
            from_base = 0;
        // Back to 48 kHz: the other side has nothing at this sample, and only its middle tap falls on one of its own.
        io[k][s] = clamp16(2 * (half_band(c.up[s], at) >> 15)) * c.depth[s] >> 15;
        io[k][s ^ 1] = clamp16(2 * (middle(c.up[s ^ 1], (t - 19) >> 1) >> 15)) * c.depth[s ^ 1] >> 15;
    }
    c.cursor = c.base + from_base;
}

// A voice's next samples, before its volumes; fewer than n when it ends.
u32 Spu2::run_voice(int core, int v, s32* to, u32 n) {
    Core& c = core_[core];
    Voice& s = c.voice[v];
    const u32 pitch = std::min<u32>(s.pitch, 0x3FFF);
    u32 k = 0;
    while (k < n && s.env != kOff) {
        const bool steady = s.env == kSustain && s.level == 0x7FFF; // most of the time
        do {
            const s16* const at = s.pcm + (s.phase >> 12);
            const s16* const g = gauss_[s.phase >> 4 & 0xFF].data();
            to[k++] = ((g[0] * at[0] + g[1] * at[1] + g[2] * at[2] + g[3] * at[3]) >> 15) * s.level >> 15;
            if (!steady)
                envelope(s);
            s.phase += pitch;
        } while (k < n && s.phase >> 12 < 28 && s.env != kOff);
        if (s.phase >> 12 >= 28) {
            s.phase -= 28 << 12;
            std::copy(s.pcm + 28, s.pcm + 31, s.pcm);
            s.at = (s.at + 16) & (kRamSize - 1);
            if (s.flags & 1) { // the last block: loop, or stop
                c.ended |= 1u << v;
                s.at = s.loop;
                if (!(s.flags & 2)) {
                    s.env = kOff;
                    s.level = 0;
                }
            }
            load_block(core, v);
        }
    }
    return k;
}

// How many samples there are, n at most, up to the one at whose end a voice of core 1 reaches the block that is watched for.
u32 Spu2::until_reached(u32 n) const {
    for (const Voice& s : core_[1].voice) {
        if (s.env == kOff)
            continue;
        const u32 pitch = std::min<u32>(s.pitch, 0x3FFF);
        u32 phase = s.phase, at = s.at, loop = s.loop;
        u8 flags = s.flags;
        for (u32 k = 0; k < n;) {
            while (k < n && phase >> 12 < 28)
                phase += pitch, k++;
            if (phase >> 12 < 28)
                break;
            phase -= 28 << 12;
            at = flags & 1 ? loop : (at + 16) & (kRamSize - 1);
            if (at == watch_) {
                n = k;
                break;
            }
            if ((flags & 3) == 1)
                break; // it stops
            flags = ram_[at + 1];
            if (flags & 4)
                loop = at;
        }
    }
    return n;
}

u32 Spu2::run(s16* out, u32 n) {
    constexpr s32 kMaster = 0x3F00 * 2; // both cores' master volume, as the driver sets it
    constexpr u32 kRun = 64;
    n = reached_ ? std::min(n, 1u) : until_reached(std::min(n, kRun));
    s32 carry[kRun][2] = {}; // core 0's output, core 1's input
    for (int k = 0; k < kCores; k++) {
        Core& c = core_[k];
        s32 wet[kRun][2] = {}, one[kRun];
        for (int v = 0; v < kVoices; v++) {
            if (c.voice[v].env == kOff)
                continue;
            const s32 left = c.voice[v].vol[0] * 2, right = c.voice[v].vol[1] * 2;
            const u32 m = run_voice(k, v, one, n);
            if (c.sends >> v & 1)
                for (u32 i = 0; i < m; i++) {
                    const s32 l = one[i] * left >> 15, r = one[i] * right >> 15;
                    carry[i][0] += l, carry[i][1] += r, wet[i][0] += l, wet[i][1] += r;
                }
            else
                for (u32 i = 0; i < m; i++)
                    carry[i][0] += one[i] * left >> 15, carry[i][1] += one[i] * right >> 15;
        }
        run_reverb(c, wet, n);
        for (u32 i = 0; i < n; i++)
            for (int side = 0; side < 2; side++)
                carry[i][side] = clamp16(clamp16(carry[i][side]) + wet[i][side]) * kMaster >> 15;
    }
    for (u32 i = 0; i < n; i++)
        out[2 * i] = s16(carry[i][0]), out[2 * i + 1] = s16(carry[i][1]);
    return n;
}

} // namespace t4r::audio
