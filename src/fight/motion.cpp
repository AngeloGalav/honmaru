#include "fight/motion.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

struct Out {
    std::span<u8> ram;
    MotionCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

} // namespace

u32 motion_relevel(std::span<u8> ram, u32 obj, u32 mode, u32 sp, MotionCall call) {
    const Out c{ram, call};
    const u32 m0 = sp, m1 = sp + 0x40, m2 = sp + 0x80, axis = sp + 0xC0;
    c(0x2A23C4, {axis, 0, 0x10});
    wr32(ram, axis + 4, 0xBF800000u); // (0, -1, 0, 0): the swc1 in the next jal's delay slot
    c(0x1D59D8, {m0});
    c(0x252C28, {m0, obj + 0x30});
    if (mode == 1)
        return 1;
    if (ee::compare(ee::abs(rd32(ram, m0 + 0x14)), rd32(ram, 0x355B08)) < 0)
        return 1;
    c(0x1D59D8, {m1});
    c(0x1D59D8, {m2});
    c(0x252C28, {m1, obj + 0x40});
    c(0x252C28, {m2, obj + 0x50});
    c(0x1D57C0, {m1, m0, m1});
    c(0x1D57C0, {m2, m0, m2});
    const u32 yaw = c(0x1844D8, {obj + 0x20});
    c(0x252B88, {obj + 0x30, axis}, {yaw});
    c(0x252C28, {m0, obj + 0x30});
    c(0x1D58F0, {m0, m0});
    c(0x18DD88, {m1, m0, m1});
    c(0x18DD88, {m2, m0, m2});
    c(0x252FE0, {obj + 0x40, m1});
    c(0x252FE0, {obj + 0x50, m2});
    return 0;
}

namespace {

// A byte offset global, truncated to even toward zero (the srl 31 / addu / sra 1 / sll 1).
u32 even_offset(ByteSpan ram, u32 global) {
    const s32 v = s32(rd32(ram, global));
    return u32((v / 2) * 2);
}

} // namespace

u32 motion_frame_values(std::span<u8> ram, u32 dst, u32 motion, u32 types, s32 frame, s32 n) {
    if (n > 0x300)
        return u32(-1);
    auto copy = [&](u32 src) {
        for (s32 i = 0; i < n; i++)
            wr16(ram, dst + 2 * u32(i), rd16(ram, src + 2 * u32(i)));
    };
    if (!(frame + 1 < s32(rd16(ram, motion)))) {
        copy(motion + even_offset(ram, 0x357BB0));
        return 0;
    }
    copy(motion + even_offset(ram, 0x357BAC));
    if (frame == 0)
        return 0;
    const s32 k = frame - 1;
    const u32 seg = u32(k / 16), steps = u32(k & 15) + 1;
    const s32 table = s32(rd32(ram, 0x357BB4)) / 2;
    u32 p = motion + 2 * u32(rd16(ram, motion + 2 * (seg + u32(table))));
    for (s32 i = 0; i < n; i++) {
        u32 bits = rd16(ram, p); // the header word: bits 0..8 the sub-stream length in words
        const u32 next = p + 2 * (bits & 0x1FF);
        p += 2;
        bits >>= 9;
        s32 have = 16 - 9;
        const u32 type = rd16(ram, types + 2 * u32(i / 3));
        const u32 shift = (type >= 5 && type < 9) ? 4 : 2;
        s32 v = s16(rd16(ram, dst + 2 * u32(i)));
        u32 repeat = 0, code = 0;
        for (u32 st = 0; st < steps; st++) {
            if (have < 16) {
                bits += u32(rd16(ram, p)) << have;
                p += 2;
                have += 16;
            }
            if (repeat != 0) {
                repeat--;
            } else {
                code = bits & 0xF;
                have -= 4;
                bits >>= 4;
                if (code >= 8) {
                    repeat = (bits & 0xF) + 1;
                    have -= 4;
                    bits >>= 4;
                    code -= 8;
                }
            }
            static const s32 kBias[8] = {0, -0x54, -0x14, -4, 1, 5, 0x15, 0};
            static const u32 kBits[8] = {0, 6, 4, 2, 2, 4, 6, 0};
            if (code == 0)
                continue;
            if (code == 7) {
                if (have < 12) {
                    bits += u32(rd16(ram, p)) << have;
                    p += 2;
                    have += 16;
                }
                const s32 abs12 = s32(bits << 20) >> 20;
                have -= 12;
                bits >>= 12;
                v = s16(u32(abs12) << shift);
            } else {
                const s32 d = kBias[code] + s32(bits & ((1u << kBits[code]) - 1));
                have -= s32(kBits[code]);
                bits >>= kBits[code];
                v = s16(u32(v + s32(u32(d) << shift)));
            }
        }
        wr16(ram, dst + 2 * u32(i), u16(v));
        p = next;
    }
    return 0;
}

void motion_sample(std::span<u8> ram, u32 bank, u32 out, u32 obj, u32 t, u32 sp, MotionCall call) {
    const Out c{ram, call};
    constexpr u32 kValues = 0x2D96A0;
    constexpr u32 kQuatMask = 0xFFFFBC;
    constexpr u32 kTwoM15 = 0x38000000; // 2^-15
    const u32 frac = c(0x297A90, {sp + 0x60}, {t});
    const u32 m = rd32(ram, obj + 0x4C);
    bool single;
    if (m >= 1 && m < 8) {
        const u32 g = rd32(ram, 0x2DFBBC);
        single = !(g == 0x2DFC44 || g == 0x2DFC84);
    } else {
        single = false;
    }
    if (!single)
        single = ee::compare(frac, rd32(ram, 0x355AFC)) < 0;
    auto angle = [&](u32 src, u32 scale) {
        return ee::mul(ee::mul(ee::from_int(s32(s16(rd16(ram, src)))), scale), kTwoM15);
    };
    auto value = [&](u32 src) { return ee::from_int(s32(s16(rd16(ram, src)))); };
    const s32 frame = ee::to_int(rd32(ram, sp + 0x60));
    u32 o = out;
    if (single) {
        const u32 scale = rd32(ram, 0x355B00);
        c(0x184508, {bank, kValues, u32(frame), 0x45});
        u32 a = kValues;
        for (u32 ch = 0; ch < 23; ch++) {
            if ((kQuatMask >> ch) & 1) {
                c(0x1D68C0, {sp + 0x20}, {angle(a, scale)});
                c(0x1D5C60, {sp + 0x20, sp + 0x20}, {angle(a + 2, scale)});
                c(0x252B88, {o, sp + 0x40}, {angle(a + 4, scale)});
            } else {
                for (u32 k = 0; k < 3; k++)
                    wr32(ram, o + 4 * k, value(a + 2 * k));
            }
            a += 6;
            o += 16;
        }
    } else {
        const u32 scale = rd32(ram, 0x355B04);
        const u32 rest = ee::sub(0x3F800000u, frac);
        c(0x184508, {bank, kValues, u32(frame), 0x45});
        c(0x184508, {bank, kValues + 0x600, u32(frame + 1), 0x45});
        u32 a = kValues, b = kValues + 0x600;
        for (u32 ch = 0; ch < 23; ch++) {
            if ((kQuatMask >> ch) & 1) {
                c(0x1D68C0, {sp + 0x20}, {angle(a, scale)});
                c(0x1D5C60, {sp + 0x20, sp + 0x20}, {angle(a + 2, scale)});
                c(0x252B88, {sp, sp + 0x40}, {angle(a + 4, scale)});
                c(0x1D68C0, {sp + 0x20}, {angle(b, scale)});
                c(0x1D5C60, {sp + 0x20, sp + 0x20}, {angle(b + 2, scale)});
                c(0x252B88, {sp + 0x10, sp + 0x40}, {angle(b + 4, scale)});
                c(0x252D38, {o, sp, sp + 0x10}, {frac});
            } else {
                for (u32 k = 0; k < 3; k++)
                    wr32(ram, o + 4 * k,
                         ee::add(ee::mul(value(a + 2 * k), rest), ee::mul(value(b + 2 * k), frac)));
            }
            a += 6;
            b += 6;
            o += 16;
        }
    }
    wr32(ram, out + 8, rd32(ram, out + 8) ^ 0x80000000u);
    wr32(ram, out + 0x18, rd32(ram, out + 0x18) ^ 0x80000000u);
}

u32 motion_sample_relevel(std::span<u8> ram, u32 bank, u32 out, u32 obj, u32 mode, u32 t, MotionCall call) {
    const Out c{ram, call};
    c(0x184D30, {bank, out, obj, mode}, {t});
    return c(0x185168, {out, mode});
}

} // namespace t4r::fight
