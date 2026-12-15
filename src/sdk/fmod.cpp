#include "sdk/fmod.h"

#include "base/ee_float.h"

namespace t4r::sdk {

namespace {

u32 signed_zero(ByteSpan ram, u32 sx) { return rd32(ram, 0x353890 + 4 * (sx >> 31)); }

bool isnan_bits(u32 v) { return ((0x7F800000u - (v & 0x7FFFFFFFu)) >> 31) != 0; }

} // namespace

u32 fmodf_raw(ByteSpan ram, u32 x, u32 y) {
    const u32 sx = x & 0x80000000u;
    u32 hx = x ^ sx;
    const u32 hy = y & 0x7FFFFFFFu;
    if (hy == 0 || s32(hx) > 0x7F7FFFFF || s32(hy) > 0x7F800000) {
        const u32 p = ee::mul(x, y);
        return ee::div(p, p);
    }
    if (s32(hx) < s32(hy))
        return x;
    if (hx == hy)
        return signed_zero(ram, sx);
    s32 ix, iy;
    if (s32(hx) > 0x7FFFFF) {
        ix = (s32(hx) >> 23) - 0x7F;
    } else {
        ix = -0x7E;
        for (s32 v = s32(hx << 8); v > 0; v = s32(u32(v) << 1))
            ix--;
    }
    if (s32(hy) > 0x7FFFFF) {
        iy = (s32(hy) >> 23) - 0x7F;
    } else {
        iy = -0x7E;
        for (s32 v = s32(hy << 8); v >= 0; v = s32(u32(v) << 1))
            iy--;
    }
    u32 mx = ix < -0x7E ? hx << u32(-0x7E - ix) : (hx & 0x7FFFFF) | 0x800000;
    const u32 my = iy < -0x7E ? hy << u32(-0x7E - iy) : (hy & 0x7FFFFF) | 0x800000;
    for (s32 n = ix - iy; n != 0; n--) {
        const s32 d = s32(mx - my);
        if (d < 0) {
            mx <<= 1;
        } else {
            if (d == 0)
                return signed_zero(ram, sx);
            mx = u32(d) << 1;
        }
    }
    const s32 d = s32(mx - my);
    if (d >= 0)
        mx = u32(d);
    if (mx == 0)
        return signed_zero(ram, sx);
    while (s32(mx) <= 0x7FFFFF) {
        mx <<= 1;
        iy--;
    }
    if (iy < -0x7E)
        return u32(s32(mx) >> (-0x7E - iy)) | sx;
    return ((mx - 0x800000u) | (u32(iy + 0x7F) << 23)) | sx;
}

std::optional<u32> fmodf(ByteSpan ram, u32 x, u32 y) {
    const u32 z = fmodf_raw(ram, x, y);
    if (s32(rd32(ram, 0x353D2C)) == -1 || isnan_bits(y) || isnan_bits(x))
        return z;
    if (ee::compare(y, 0) != 0)
        return z;
    return std::nullopt; // the matherr / errno path
}

std::optional<u32> angle_wrap_pi(ByteSpan ram, u32 a) {
    const u32 t = rd32(ram, 0x355B98);
    const std::optional<u32> r = fmodf(ram, a, t);
    if (!r)
        return std::nullopt;
    if (ee::compare(rd32(ram, 0x355B9C), *r) < 0)
        return ee::sub(*r, t);
    if (ee::compare(*r, rd32(ram, 0x355BA0)) < 0)
        return ee::add(*r, t);
    return *r;
}

} // namespace t4r::sdk
