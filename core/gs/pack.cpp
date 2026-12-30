#include "gs/pack.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

namespace t4r::gs {

namespace {

constexpr int wide(int v, int bits) { return bits == 5 ? v << 3 | v >> 2 : v << 2 | v >> 4; }

// For each value of a channel the two ends whose first third is nearest to it: a block of one colour is better so than by one end.
struct Ends {
    u8 a = 0, b = 0;
};
constexpr std::array<Ends, 256> ends(int bits) {
    std::array<Ends, 256> all{};
    std::array<int, 256> off{};
    off.fill(1 << 20);
    for (int a = 0; a < 1 << bits; a++)
        for (int b = std::max(0, a - 3); b < std::min(1 << bits, a + 4); b++) {
            const int is = (2 * wide(a, bits) + wide(b, bits)) / 3;
            for (int v = std::max(0, is - 8); v <= std::min(255, is + 8); v++)
                if (const int d = std::abs(is - v) * 8 + std::abs(a - b); d < off[size_t(v)])
                    off[size_t(v)] = d, all[size_t(v)] = {u8(a), u8(b)};
        }
    return all;
}
constexpr std::array<Ends, 256> kFive = ends(5), kSix = ends(6);

u32 packed(const float (&c)[3]) {
    const auto part = [](float v, int most) { return u32(std::clamp(int(v * float(most) / 255 + 0.5f), 0, most)); };
    return part(c[0], 31) << 11 | part(c[1], 63) << 5 | part(c[2], 31);
}

void four(u32 a, u32 b, int (&to)[4][3]) {
    const auto open = [](u32 c, int (&o)[3]) { o[0] = wide(int(c >> 11), 5), o[1] = wide(int(c >> 5 & 63), 6), o[2] = wide(int(c & 31), 5); };
    open(a, to[0]), open(b, to[1]);
    for (int k = 0; k < 3; k++)
        to[2][k] = (2 * to[0][k] + to[1][k]) / 3, to[3][k] = (to[0][k] + 2 * to[1][k]) / 3;
}

// The nearest of the four for each texel; what that is off in all.
int choose(const int (&c)[16][4], u32 a, u32 b, u32& which) {
    int is[4][3], all = 0;
    four(a, b, is);
    which = 0;
    for (u32 t = 0; t < 16; t++) {
        int least = 1 << 30;
        u32 best = 0;
        for (u32 k = 0; k < 4; k++) {
            const int x = c[t][0] - is[k][0], y = c[t][1] - is[k][1], z = c[t][2] - is[k][2], d = x * x + y * y + z * z;
            if (d < least)
                least = d, best = k;
        }
        which |= best << (2 * t), all += least * c[t][3];
    }
    return all;
}

u64 colours(const u32 (&texels)[16]) {
    int c[16][4]; // and how much it counts: what is not seen shows only through the filter
    float mean[3] = {}, whole = 0;
    bool one = true;
    for (u32 t = 0; t < 16; t++) {
        const u32 v = texels[t];
        c[t][0] = int(v & 255), c[t][1] = int(v >> 8 & 255), c[t][2] = int(v >> 16 & 255), c[t][3] = v >> 24 ? 16 : 1;
        one &= (v ^ texels[0]) << 8 == 0;
        for (int k = 0; k < 3; k++)
            mean[k] += float(c[t][k] * c[t][3]);
        whole += float(c[t][3]);
    }
    if (one) {
        const Ends r = kFive[size_t(c[0][0])], g = kSix[size_t(c[0][1])], b = kFive[size_t(c[0][2])];
        return u64(u32(r.a) << 11 | u32(g.a) << 5 | b.a) | u64(u32(r.b) << 11 | u32(g.b) << 5 | b.b) << 16 | u64(0xAAAAAAAA) << 32;
    }
    for (float& m : mean)
        m /= whole;
    // The way they are spread the most, and the ends of that.
    float s[6] = {};
    for (const auto& t : c) {
        const float x = float(t[0]) - mean[0], y = float(t[1]) - mean[1], z = float(t[2]) - mean[2], w = float(t[3]);
        s[0] += w * x * x, s[1] += w * x * y, s[2] += w * x * z, s[3] += w * y * y, s[4] += w * y * z, s[5] += w * z * z;
    }
    float d[3] = {s[0], s[1], s[2]}; // begun with the channel that varies most: never square to what is sought
    if (s[3] >= s[0] && s[3] >= s[5])
        d[0] = s[1], d[1] = s[3], d[2] = s[4];
    else if (s[5] >= s[0])
        d[0] = s[2], d[1] = s[4], d[2] = s[5];
    for (int k = 0; k < 5; k++) {
        const float x = d[0] * s[0] + d[1] * s[1] + d[2] * s[2], y = d[0] * s[1] + d[1] * s[3] + d[2] * s[4], z = d[0] * s[2] + d[1] * s[4] + d[2] * s[5];
        const float most = std::max({std::abs(x), std::abs(y), std::abs(z)});
        if (most < 1e-9f)
            break;
        d[0] = x / most, d[1] = y / most, d[2] = z / most;
    }
    const float length = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
    float low = 1e30f, high = -1e30f;
    for (const auto& t : c) {
        const float at = length > 0 ? ((float(t[0]) - mean[0]) * d[0] + (float(t[1]) - mean[1]) * d[1] + (float(t[2]) - mean[2]) * d[2]) / length : 0;
        low = std::min(low, at), high = std::max(high, at);
    }
    float p[3], q[3];
    for (int k = 0; k < 3; k++)
        p[k] = mean[k] + high * d[k], q[k] = mean[k] + low * d[k];
    u32 a = packed(p), b = packed(q), which = 0;
    int off = choose(c, a, b, which);
    // The ends that suit what each texel has chosen best, while it helps.
    for (int times = 0; times < 2; times++) {
        static constexpr float kOf[4] = {1, 0, 2.0f / 3, 1.0f / 3};
        float aa = 0, ab = 0, bb = 0, x[3] = {}, y[3] = {};
        for (u32 t = 0; t < 16; t++) {
            const float u = kOf[which >> (2 * t) & 3], v = 1 - u, w = float(c[t][3]);
            aa += w * u * u, ab += w * u * v, bb += w * v * v;
            for (int k = 0; k < 3; k++)
                x[k] += w * u * float(c[t][k]), y[k] += w * v * float(c[t][k]);
        }
        const float det = aa * bb - ab * ab;
        if (std::abs(det) < 1e-3f)
            break;
        for (int k = 0; k < 3; k++)
            p[k] = (x[k] * bb - y[k] * ab) / det, q[k] = (y[k] * aa - x[k] * ab) / det;
        const u32 na = packed(p), nb = packed(q);
        u32 now = 0;
        const int is = choose(c, na, nb, now);
        if (is >= off)
            break;
        off = is, a = na, b = nb, which = now;
    }
    return u64(a) | u64(b) << 16 | u64(which) << 32; // in this form the ends' order means nothing
}

u64 alphas(const u32 (&texels)[16]) {
    int low = 255, high = 0;
    for (const u32 v : texels)
        low = std::min(low, int(v >> 24)), high = std::max(high, int(v >> 24));
    u64 to = u64(high) | u64(low) << 8;
    if (low == high)
        return to;
    for (u32 t = 0; t < 16; t++) {
        const int step = ((high - int(texels[t] >> 24)) * 14 + (high - low)) / (2 * (high - low)); // 0 the most, 7 the least
        to |= u64(step == 0 ? 0 : step == 7 ? 1 : step + 1) << (16 + 3 * t);
    }
    return to;
}

u32 nearest(const u32 (&of)[4]) {
    int sum[4] = {}, least = 1 << 30;
    for (const u32 c : of)
        for (int k = 0; k < 4; k++)
            sum[k] += int(c >> (8 * k) & 255);
    u32 best = of[0];
    for (const u32 c : of) {
        int off = 0;
        for (int k = 0; k < 4; k++)
            off += std::abs(int(c >> (8 * k) & 255) * 4 - sum[k]);
        if (off < least)
            least = off, best = c;
    }
    return best;
}

} // namespace

void pack_block(const u32 (&texels)[16], u64 (&to)[2]) { to[0] = alphas(texels), to[1] = colours(texels); }

void unpack_block(const u64 (&from)[2], u32 (&texels)[16]) {
    const int a = int(from[0] & 255), b = int(from[0] >> 8 & 255);
    int alpha[8] = {a, b}, colour[4][3];
    for (int k = 2; k < 8; k++)
        alpha[k] = a > b ? ((8 - k) * a + (k - 1) * b) / 7 : k == 6 ? 0 : k == 7 ? 255 : ((6 - k) * a + (k - 1) * b) / 5;
    four(u32(from[1] & 0xFFFF), u32(from[1] >> 16 & 0xFFFF), colour);
    for (u32 t = 0; t < 16; t++) {
        const auto& c = colour[from[1] >> (32 + 2 * t) & 3];
        texels[t] = u32(c[0]) | u32(c[1]) << 8 | u32(c[2]) << 16 | u32(alpha[from[0] >> (16 + 3 * t) & 7]) << 24;
    }
}

std::shared_ptr<const Texture::Packed> pack(std::vector<u32>& rgba, int w, int h) {
    const auto made = std::make_shared<Texture::Packed>();
    for (const u32 c : rgba)
        made->low = std::min(made->low, u8(c >> 24)), made->high = std::max(made->high, u8(c >> 24));
    made->blocks.reserve(size_t(w) * size_t(h) / 8 * 4 / 3 + 2);
    for (made->levels = 0;; w /= 2, h /= 2) {
        made->levels++;
        for (int y = 0; y < h; y += 4)
            for (int x = 0; x < w; x += 4) {
                u32 t[16];
                for (int k = 0; k < 4; k++)
                    std::copy_n(&rgba[size_t(y + k) * size_t(w) + size_t(x)], 4, t + 4 * k);
                u64 to[2];
                pack_block(t, to);
                made->blocks.insert(made->blocks.end(), to, to + 2);
            }
        if (std::min(w, h) < 16)
            return made;
        for (int y = 0; y < h / 2; y++) // in its own place: what is written has been read
            for (int x = 0; x < w / 2; x++) {
                const u32* const p = &rgba[size_t(2 * y) * size_t(w) + size_t(2 * x)];
                rgba[size_t(y) * size_t(w / 2) + size_t(x)] = nearest({p[0], p[1], p[w], p[w + 1]});
            }
    }
}

bool packs_well(const Texture& t, const std::array<u32, 256>& colours) {
    size_t seen = 0, far = 0;
    for (int y = 0; y + 4 <= t.h; y += 4)
        for (int x = 0; x + 4 <= t.w; x += 4) {
            u32 is[16], now[16];
            u64 to[2];
            for (int k = 0; k < 16; k++)
                is[k] = colours[t.idx[size_t(y + k / 4) * size_t(t.w) + size_t(x + k % 4)]];
            pack_block(is, to), unpack_block(to, now);
            for (int k = 0; k < 16; k++) {
                if (is[k] >> 24 == 0)
                    continue;
                int most = 0;
                for (int c = 0; c < 24; c += 8)
                    most = std::max(most, std::abs(int(is[k] >> c & 255) - int(now[k] >> c & 255)));
                seen++, far += most > 16;
            }
        }
    return far * 20 <= seen;
}

} // namespace t4r::gs
