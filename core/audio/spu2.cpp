#include "audio/spu2.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <utility>

#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#if defined(__ARM_FEATURE_DSP)
#include <arm_acle.h>
#endif

namespace t4r::audio {

namespace {

s32 clamp16(s32 v) {
#if defined(__ARM_FEATURE_SAT)
    return __ssat(v, 16);
#else
    return std::clamp(v, -0x8000, 0x7FFF);
#endif
}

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

constexpr u32 kPast = 32, kHalf = Spu2::kRun / 2 + 1; // samples of one half that are kept, and that a run may have

// Of its 39 taps the even ones are of one half of the samples, every other one, and the middle one of the other half. The taps' sizes add
// up to 47,526, so 32 bits hold the sum. This is the even taps before the shift, for the n samples from `newest` on; it may write up to
// three more.
void half_band(const s16* newest, u32 n, s32* to) {
    static constexpr s16 kEven[10] = {10246, -2960, 1332, -616, 266, -103, 35, -10, 2, -1};
    static constexpr auto kAll = [] {
        std::array<s16, 20> t{};
        for (size_t k = 0; k < 10; k++)
            t[9 - k] = t[10 + k] = kEven[k];
        return t;
    }();
    const s16* at = newest - 19;
#if defined(__ARM_NEON)
    const int16x4_t t0 = vld1_s16(kAll.data()), t1 = vld1_s16(kAll.data() + 4), t2 = vld1_s16(kAll.data() + 8);
    for (u32 i = 0; i < n; i += 4, at += 4) { // each tap by four neighbours; the last eight are the first eight backwards
        const int16x8_t a = vld1q_s16(at), b = vld1q_s16(at + 8), c = vld1q_s16(at + 16);
        const int16x4_t a0 = vget_low_s16(a), a1 = vget_high_s16(a), b0 = vget_low_s16(b), b1 = vget_high_s16(b), c0 = vget_low_s16(c), c1 = vget_high_s16(c);
        int32x4_t v = vmull_lane_s16(a0, t0, 0);
        v = vmlal_lane_s16(v, vext_s16(a0, a1, 1), t0, 1), v = vmlal_lane_s16(v, vext_s16(a0, a1, 2), t0, 2), v = vmlal_lane_s16(v, vext_s16(a0, a1, 3), t0, 3);
        v = vmlal_lane_s16(v, a1, t1, 0), v = vmlal_lane_s16(v, vext_s16(a1, b0, 1), t1, 1), v = vmlal_lane_s16(v, vext_s16(a1, b0, 2), t1, 2), v = vmlal_lane_s16(v, vext_s16(a1, b0, 3), t1, 3);
        v = vmlal_lane_s16(v, b0, t2, 0), v = vmlal_lane_s16(v, vext_s16(b0, b1, 1), t2, 1), v = vmlal_lane_s16(v, vext_s16(b0, b1, 2), t2, 2), v = vmlal_lane_s16(v, vext_s16(b0, b1, 3), t2, 3);
        v = vmlal_lane_s16(v, b1, t1, 3), v = vmlal_lane_s16(v, vext_s16(b1, c0, 1), t1, 2), v = vmlal_lane_s16(v, vext_s16(b1, c0, 2), t1, 1), v = vmlal_lane_s16(v, vext_s16(b1, c0, 3), t1, 0);
        v = vmlal_lane_s16(v, c0, t0, 3), v = vmlal_lane_s16(v, vext_s16(c0, c1, 1), t0, 2), v = vmlal_lane_s16(v, vext_s16(c0, c1, 2), t0, 1), v = vmlal_lane_s16(v, vext_s16(c0, c1, 3), t0, 0);
        vst1q_s32(to + i, v);
    }
#else
    for (u32 i = 0; i < n; i++, at++) {
        s32 v = 0;
        for (int k = 0; k < 20; k++)
            v += s32(kAll[size_t(k)]) * at[k];
        to[i] = v;
    }
#endif
}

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
#if defined(__ARM_NEON) && defined(__ARM_FEATURE_DSP)
    // The nibbles all at once, the low one first; then the filter, which hears itself.
    const uint8x16_t bytes = vcombine_u8(vld1_u8(b + 2), vext_u8(vld1_u8(b + 8), vdup_n_u8(0), 2));
    const uint8x16x2_t halves = vzipq_u8(vshlq_n_u8(bytes, 4), vandq_u8(bytes, vdupq_n_u8(0xF0)));
    const int16x8_t down = vdupq_n_s16(s16(-shift));
    alignas(16) s16 plain[32];
    for (int k = 0; k < 2; k++) {
        const uint8x16_t from = halves.val[k];
        vst1q_s16(plain + 16 * k, vshlq_s16(vreinterpretq_s16_u16(vshll_n_u8(vget_low_u8(from), 8)), down));
        vst1q_s16(plain + 16 * k + 8, vshlq_s16(vreinterpretq_s16_u16(vshll_n_u8(vget_high_u8(from), 8)), down));
    }
    if (f == 0) {
        std::memcpy(s.pcm + 3, plain, 28 * sizeof(s16));
        s.hist[0] = plain[27], s.hist[1] = plain[26];
        return;
    }
    const s32 by = s32(u32(kF0[f]) | u32(kF1[f]) << 16);
    s32 last = s32((u32(s.hist[0]) & 0xFFFF) | u32(s.hist[1]) << 16); // the last one below, the one before it above
    s16* const to = s.pcm + 3;
    for (int i = 0; i < 28; i++) {
        const s32 x = __ssat(plain[i] + (__smlad(last, by, 32) >> 6), 16);
        last = s32((u32(x) & 0xFFFF) | u32(last) << 16);
        to[i] = s16(x);
    }
    s.hist[0] = s16(last), s.hist[1] = last >> 16;
#else
    for (int i = 0; i < 28; i++) {
        const s32 nibble = s32(u32(b[2 + i / 2] >> (i & 1 ? 4 : 0)) << 28) >> 16;
        const s32 x = clamp16((nibble >> shift) + ((s.hist[0] * kF0[f] + s.hist[1] * kF1[f] + 32) >> 6));
        s.hist[1] = s.hist[0];
        s.hist[0] = x;
        s.pcm[3 + i] = s16(x);
    }
#endif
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
    c.empty = false, c.look = c.tick;
}

std::span<u8> Spu2::ram(u32 at, u32 size) {
    for (Core& c : core_)
        if (at < c.end && at + size > c.base)
            c.empty = false, c.look = c.tick;
    return std::span(ram_).subspan(at, size);
}

void Spu2::look(Core& c) {
    if (c.empty || !c.deaf() || s32(c.tick - c.look) < 0)
        return;
    c.look = c.tick + kRate / 8;
    const auto zeros = [](const void* from, size_t n) { // n is even
        const u8* p = static_cast<const u8*>(from);
        for (; n >= 32; n -= 32, p += 32) {
            u64 v[4];
            std::memcpy(v, p, 32);
            if ((v[0] | v[1] | v[2] | v[3]) != 0)
                return false;
        }
        for (; n; n--)
            if (*p++)
                return false;
        return true;
    };
    // (The last of `up` is a sample still to come, but for the left side's at an odd tick.)
    c.empty = zeros(c.up[0], (32 + (c.tick & 1)) * sizeof(s16)) && zeros(c.up[1], 32 * sizeof(s16)) && zeros(ram_.data() + c.base, c.end - c.base);
    if (c.empty) {
        std::memset(c.up, 0, sizeof c.up);
        if (c.unheard >= 2 * 33)
            std::memset(c.down, 0, sizeof c.down);
    }
}

bool Spu2::rests(Core& c, const s32 (*in)[2], u32 n) {
    if (!c.empty || !c.deaf() || (in && (c.rv.in[0] | c.rv.in[1]) != 0))
        return false;
    const u32 end = c.tick + n, on = (end >> 1) - (c.tick >> 1);
    if (in || c.unheard < 2 * 33) // it takes nothing in now, but with the next setting it may: what it heard last stays known
        for (u32 half = 0; half < 2; half++) {
            const u32 skip = (c.tick + half) & 1; // the first sample of this half in the run
            const u32 have = (n + 1 - skip) / 2;
            for (int side = 0; side < 2; side++) {
                s16 line[33 + kRun / 2 + 1];
                std::memcpy(line, c.down[side][half], sizeof c.down[side][half]);
                s16* const to = line + 32 + (half < (c.tick & 1)); // (its place by the run's first tick / 2)
                for (u32 k = 0; k < have; k++)
                    to[k] = in ? s16(clamp16(in[skip + 2 * k][side])) : s16(0);
                std::memcpy(c.down[side][half], line + on, sizeof c.down[side][half]);
            }
        }
    c.cursor = c.base + (c.cursor - c.base + 2 * on) % (c.end - c.base);
    c.tick = end;
    if (c.unheard = in ? 0 : std::min(c.unheard + n, 2 * 33u); c.unheard == 2 * 33)
        std::memset(c.down, 0, sizeof c.down);
    return true;
}

// The reverb of a run of samples, kRun at most: `io` has what is sent to it, and gets what comes back. Its left side works on the even samples
// and its right one on the odd, 24 kHz each; a filter comes before and one after. Those go through the run at once, and only what is
// between them, which hears itself, goes sample by sample.
void Spu2::run_reverb(Core& c, s32 (*io)[2], u32 n) {
    const Reverb& r = c.rv;
    const u32 t0 = c.tick, first = t0 >> 1, end = t0 + n;
    // Sample t is number t / 2 - first of its half.
    const auto from = [&](u32 half) { return (t0 + 1 - half) / 2 - first; }; // the first of a half in this run
    const auto to = [&](u32 half) { return (end + 1 - half) / 2 - first; };  // and the one after its last
    s16 down[2][2][kPast + kHalf + 8], up[2][kPast + kHalf + 8]; // (the filter reads up to seven past its last)
    for (int side = 0; side < 2; side++) {
        for (int half = 0; half < 2; half++)
            std::memcpy(down[side][half], c.down[side][half], sizeof c.down[side][half]);
        std::memcpy(up[side], c.up[side], sizeof c.up[side]);
        for (u32 k = 0; k < n; k++)
            down[side][(t0 + k) & 1][kPast + ((t0 + k) >> 1) - first] = s16(clamp16(io[k][side]));
    }
    s32 in[2][kHalf + 3];
    for (u32 s = 0; s < 2; s++) {
        const u32 a = from(s), b = to(s);
        half_band(down[s][s] + kPast + a, b - a, in[s] + a);
        const s16* const middle = down[s][s ^ 1] + kPast - 10 + s; // sample t - 19
        for (u32 i = a; i < b; i++)
            in[s][i] = ((in[s][i] + kMiddle * middle[i]) >> 15) * r.in[s] >> 15;
    }

    const u32 size = c.end - c.base;
    u32 from_base = c.cursor - c.base; // under `size`
    u8* const area = ram_.data() + c.base;
    enum { kSame, kSameWas, kSameFrom, kDiff, kDiffWas, kDiffFrom, kComb1, kComb2, kComb3, kComb4, kAll1, kLate1, kAll2, kLate2, kTaps };
    s32 taps[2][kTaps];
    for (int s = 0; s < 2; s++) {
        const s32 bytes[kTaps] = {8 * r.same[s], 8 * r.same[s] - 2, 8 * r.same_src[s], 8 * r.diff[s], 8 * r.diff[s] - 2, 8 * r.diff_src[s ^ 1], 8 * r.comb1[s], 8 * r.comb2[s],
                                  8 * r.comb3[s], 8 * r.comb4[s], 8 * r.all1[s], 8 * (r.all1[s] - r.apf1), 8 * r.all2[s], 8 * (r.all2[s] - r.apf2)};
        for (int k = 0; k < kTaps; k++) { // an offset within the area, or some before it, as the presets have them: a division is dear on some processors
            s32 byte = bytes[k] < 0 ? bytes[k] + s32(size) : bytes[k];
            if (u32(byte) >= size)
                byte = s32((s64(byte) % s64(size) + s64(size)) % s64(size));
            taps[s][k] = byte;
        }
    }
    for (u32 t = t0; t < end;) {
        // Where each tap is, and how many steps there are until one of them comes to the area's end.
        u8* at[2][kTaps];
        u32 room = (size - from_base) / 2;
        for (int s = 0; s < 2; s++)
            for (int k = 0; k < kTaps; k++) {
                const u32 sum = from_base + u32(taps[s][k]), p = sum >= size ? sum - size : sum;
                at[s][k] = area + p, room = std::min(room, (size - p) / 2);
            }
        const u32 start = t >> 1, stop = std::min(end, 2 * (start + room));
        for (; t < stop; t++) {
            const u32 s = t & 1, step = 2 * ((t >> 1) - start), i = (t >> 1) - first;
            u8* const* const p = at[s];
            const auto get = [&](int k) {
                s16 v;
                std::memcpy(&v, p[k] + step, 2);
                return s32(v);
            };
            const auto put = [&](int k, s32 v) {
                const s16 one = s16(clamp16(v));
                std::memcpy(p[k] + step, &one, 2);
            };
            const s32 x = in[s][i];
            const auto reflect = [&](int to, int was, int from) {
                const s32 old = get(was);
                put(to, (clamp16(x + (get(from) * r.wall >> 15) - old) * r.iir >> 15) + old);
            };
            reflect(kSame, kSameWas, kSameFrom);
            reflect(kDiff, kDiffWas, kDiffFrom);
            s32 v = clamp16((get(kComb1) * r.comb[0] >> 15) + (get(kComb2) * r.comb[1] >> 15) + (get(kComb3) * r.comb[2] >> 15) + (get(kComb4) * r.comb[3] >> 15));
            const auto all_pass = [&](int to, int from, s16 gain) {
                const s32 late = get(from);
                v = clamp16(v - (late * gain >> 15));
                put(to, v);
                v = clamp16((v * gain >> 15) + late);
            };
            all_pass(kAll1, kLate1, r.apf_gain1);
            all_pass(kAll2, kLate2, r.apf_gain2);
            up[s][kPast + i] = s16(v);
        }
        from_base += 2 * ((t >> 1) - start);
        if (from_base >= size)
            from_base = 0;
    }
    c.cursor = c.base + from_base;

    // Back to 48 kHz: the other side has nothing at a sample, and only its middle tap falls on one of its own.
    for (u32 s = 0; s < 2; s++) {
        const u32 a = from(s), b = to(s);
        s32 even[kHalf + 3];
        half_band(up[s] + kPast + a, b - a, even);
        for (u32 i = a; i < b; i++)
            io[2 * (first + i) + s - t0][s] = clamp16(2 * (even[i - a] >> 15)) * c.depth[s] >> 15;
        const u32 o = s ^ 1; // this side at the other half's samples
        const s16* const middle = up[s] + kPast - 10 + o;
        for (u32 i = from(o); i < to(o); i++)
            io[2 * (first + i) + o - t0][s] = clamp16(2 * (kMiddle * middle[i] >> 15)) * c.depth[s] >> 15;
    }
    const u32 on = (end >> 1) - first;
    for (int side = 0; side < 2; side++) {
        for (int half = 0; half < 2; half++)
            std::memcpy(c.down[side][half], down[side][half] + on, sizeof c.down[side][half]);
        std::memcpy(c.up[side], up[side] + on, sizeof c.up[side]);
    }
    c.tick = end;
}

// A voice's next samples, before its volumes; fewer than n when it ends.
u32 Spu2::run_voice(int core, int v, s32* to, u32 n) {
    Core& c = core_[core];
    Voice& s = c.voice[v];
    const u32 pitch = std::min<u32>(s.pitch, 0x3FFF);
    u32 k = 0;
    while (k < n && s.env != kOff) {
#if defined(__ARM_NEON)
        if (s.env == kSustain && s.level == 0x7FFF) { // four at a time, while the block lasts
            const s16* const pcm = s.pcm;
            const s16* const gauss = gauss_[0].data();
            u32 phase = s.phase;
            for (; k + 4 <= n && phase + 3 * pitch < 28 << 12; k += 4, phase += 4 * pitch) {
                const auto four = [&](u32 at) { return vmull_s16(vld1_s16(pcm + (at >> 12)), vld1_s16(gauss + (at >> 2 & 0x3FC))); };
                const int32x4_t a = four(phase), b = four(phase + pitch), c4 = four(phase + 2 * pitch), d = four(phase + 3 * pitch);
                const int32x2_t ab = vpadd_s32(vadd_s32(vget_low_s32(a), vget_high_s32(a)), vadd_s32(vget_low_s32(b), vget_high_s32(b)));
                const int32x2_t cd = vpadd_s32(vadd_s32(vget_low_s32(c4), vget_high_s32(c4)), vadd_s32(vget_low_s32(d), vget_high_s32(d)));
                const int32x4_t v = vshrq_n_s32(vcombine_s32(ab, cd), 15);
                vst1q_s32(to + k, vshrq_n_s32(vsubq_s32(vshlq_n_s32(v, 15), v), 15)); // times 0x7FFF
            }
            s.phase = phase;
        }
        if (k < n && s.phase >> 12 < 28) {
#else
        {
#endif
        const auto sample = [&] {
            const s16* const at = s.pcm + (s.phase >> 12);
            const s16* const g = gauss_[s.phase >> 4 & 0xFF].data();
#if defined(__ARM_FEATURE_DSP)
            s32 a[2], b[2]; // two products at a time
            std::memcpy(a, at, 8), std::memcpy(b, g, 8);
            return s32(__smlad(a[1], b[1], __smuad(a[0], b[0]))) >> 15;
#else
            return (g[0] * at[0] + g[1] * at[1] + g[2] * at[2] + g[3] * at[3]) >> 15;
#endif
        };
        if (s.env == kSustain && s.level == 0x7FFF) { // most of the time
            do {
                to[k++] = sample() * 0x7FFF >> 15;
                s.phase += pitch;
            } while (k < n && s.phase >> 12 < 28);
        } else {
            do {
                to[k++] = sample() * s.level >> 15;
                envelope(s);
                s.phase += pitch;
            } while (k < n && s.phase >> 12 < 28 && s.env != kOff);
        }
        }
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
            constexpr u32 kBlock = 28 << 12;
            if (phase + (n - k) * pitch < kBlock)
                break; // it stays in its block
            const u32 steps = (kBlock - phase + pitch - 1) / pitch;
            k += steps, phase += steps * pitch - kBlock;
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
    n = reached_ ? std::min(n, 1u) : until_reached(std::min(n, kRun));
    s32 carry[kRun][2] = {}; // core 0's output, core 1's input
    for (int k = 0; k < kCores; k++) {
        Core& c = core_[k];
        s32 wet[kRun][2], one[kRun];
        bool sent = false; // to its reverb
        for (int v = 0; v < kVoices; v++) {
            if (c.voice[v].env == kOff)
                continue;
            const s32 left = c.voice[v].vol[0] * 2, right = c.voice[v].vol[1] * 2;
            const u32 m = run_voice(k, v, one, n);
            if (c.sends >> v & 1) {
                if (!std::exchange(sent, true))
                    std::memset(wet, 0, sizeof wet);
                for (u32 i = 0; i < m; i++) {
                    const s32 l = one[i] * left >> 15, r = one[i] * right >> 15;
                    carry[i][0] += l, carry[i][1] += r, wet[i][0] += l, wet[i][1] += r;
                }
            } else
                for (u32 i = 0; i < m; i++)
                    carry[i][0] += one[i] * left >> 15, carry[i][1] += one[i] * right >> 15;
        }
        if (rests(c, sent ? wet : nullptr, n)) {
            for (u32 i = 0; i < n; i++)
                for (int side = 0; side < 2; side++)
                    carry[i][side] = clamp16(carry[i][side]) * kMaster >> 15;
            continue;
        }
        if (!sent)
            std::memset(wet, 0, sizeof wet);
        run_reverb(c, wet, n);
        c.empty = false;
        c.unheard = sent ? 0 : std::min(c.unheard + n, 2 * 33u), look(c);
        for (u32 i = 0; i < n; i++)
            for (int side = 0; side < 2; side++)
                carry[i][side] = clamp16(clamp16(carry[i][side]) + wet[i][side]) * kMaster >> 15;
    }
    for (u32 i = 0; i < n; i++)
        out[2 * i] = s16(carry[i][0]), out[2 * i + 1] = s16(carry[i][1]);
    return n;
}

} // namespace t4r::audio
