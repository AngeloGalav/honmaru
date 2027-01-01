#include "fight/motion.h"

#include <initializer_list>
#include <memory>

#include "base/ee_float.h"
#include "fight/direct.h"
#include "fight/real.h"
#include "fight/rig_frame.h"
#include "fight/second_motion.h"
#include "fight/second_pose.h"

namespace t4r::fight {

namespace {

struct Out {
    std::span<u8> ram;
    MotionCall call;
    [[gnu::always_inline]] u32 operator()(u32 addr, std::initializer_list<u32> a, std::initializer_list<u32> f = {}) const {
        return call_near(call, ram, addr, a, f);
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

u32 motion_frame_values(std::span<u8> ram, u32 dst, u32 motion, u32 types, s32 frame, s32 n, const MotionWork& work) {
    if (n > 0x300)
        return u32(-1);
    auto copy = [&](u32 src) {
        for (s32 i = 0; i < n; i++)
            wr16(ram, dst + 2 * u32(i), rd16(ram, src + 2 * u32(i)));
    };
    if (!(frame + 1 < s32(rd16(ram, motion)))) {
        copy(motion + even_offset(ram, work.layout + 4));
        return 0;
    }
    copy(motion + even_offset(ram, work.layout));
    if (frame == 0)
        return 0;
    const s32 k = frame - 1;
    const u32 seg = u32(k / 16), steps = u32(k & 15) + 1;
    const s32 table = s32(rd32(ram, work.layout + 8)) / 2;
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

void motion_sample(std::span<u8> ram, u32 bank, u32 out, u32 obj, u32 t, u32 sp, MotionCall call, const MotionWork& work) {
    const Out c{ram, call};
    const u32 kValues = work.rows, kNext = work.next_rows;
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
        c(0x184508, {bank, kNext, u32(frame + 1), 0x45});
        u32 a = kValues, b = kNext;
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

namespace {

// Tekken Force's enemies walk, wait and fall in the same few motions, and each asks for its pose anew in each frame: the last ones are kept, as they
// came out of the decoder. A pose hangs on the motion's bytes, the frame and the mode alone; the bytes are looked at again each time (`sum`).
class Kept {
public:
    static constexpr u32 kValues = 0x45, kChannels = 23, kQuats = 0xFFFFBC;
    struct Pose {
        u32 bank = 0, frame = 0, mode = 0, sum = 0, bytes = 0, used = 0, result = 0;
        u32 quads[4 * kChannels];
        u16 rows[kValues];
    };
    // The one kept for this, or null and `free` is where it can go.
    Pose* find(ByteSpan ram, u32 bank, u32 frame, u32 mode, Pose*& free) {
        if (!poses_)
            poses_ = std::make_unique<Pose[]>(kSets * kWays);
        Pose* set = &poses_[((bank >> 4) * 0x9E3779B1u >> 16 ^ (bank >> 2) ^ frame ^ mode << 7) % kSets * kWays];
        free = set;
        now_++;
        for (Pose* it = set; it < set + kWays; it++) {
            if (it->bank == bank && it->frame == frame && it->mode == mode) {
                free = it;
                if (it->sum != sum(ram, bank, frame, it->bytes))
                    return nullptr;
                it->used = now_;
                return it;
            }
            if (it->used < free->used)
                free = it;
        }
        return nullptr;
    }
    void keep(ByteSpan ram, Pose& it, u32 bank, u32 frame, u32 mode, u32 result, u32 out, u32 rows) {
        it.bank = bank, it.frame = frame, it.mode = mode, it.result = result, it.used = now_;
        it.bytes = 0;
        if (const u32 from = steps(ram, bank, frame)) {
            u32 end = from;
            for (u32 k = 0; k < kValues; k++)
                end += 2 * (rd16(ram, end) & 0x1FF);
            it.bytes = end - from;
        }
        it.sum = sum(ram, bank, frame, it.bytes);
        std::memcpy(it.quads, ram.data() + out, sizeof it.quads);
        std::memcpy(it.rows, ram.data() + rows, sizeof it.rows);
    }
    static void give(std::span<u8> ram, const Pose& it, u32 out, u32 rows) {
        for (u32 k = 0; k < kChannels; k++) // of those that are no rotations the fourth word stays as it was
            std::memcpy(ram.data() + out + 16 * k, it.quads + 4 * k, kQuats >> k & 1 ? 16 : 12);
        std::memcpy(ram.data() + rows, it.rows, sizeof it.rows);
    }

private:
    static constexpr u32 kSets = 256, kWays = 4;
    // Where the steps up to that frame begin (keyframe.cpp); 0: it takes none.
    static u32 steps(ByteSpan ram, u32 bank, u32 frame) {
        if (frame == 0 || s32(frame + 1) >= s32(rd16(ram, bank)))
            return 0;
        return bank + 2 * u32(rd16(ram, bank + 0x116 + 2 * ((frame - 1) >> 4)));
    }
    static u32 sum(ByteSpan ram, u32 bank, u32 frame, u32 bytes) {
        u32 h = rd16(ram, bank);
        const auto add = [&](u32 from, u32 n) {
            const u8* p = ram.subspan(from, n).data();
            for (; n >= 4; n -= 4, p += 4) {
                u32 w;
                std::memcpy(&w, p, 4);
                h = ((h << 5 | h >> 27) ^ w) * 0x9E3779B1u;
            }
            if (n) // an odd halfword
                h = ((h << 5 | h >> 27) ^ (p[0] | u32(p[1]) << 8)) * 0x9E3779B1u;
        };
        add(bank + (s32(frame + 1) >= s32(rd16(ram, bank)) ? 0x8C : 2), 2 * kValues);
        if (bytes)
            add(steps(ram, bank, frame), bytes);
        return h;
    }
    std::unique_ptr<Pose[]> poses_; // half a megabyte, once an enemy is there
    u32 now_ = 0;
};
T4R_THREAD_LOCAL Kept s_kept; // only the game's thread samples enemies

} // namespace

u32 motion_sample_relevel(std::span<u8> ram, u32 bank, u32 out, u32 obj, u32 mode, u32 t, MotionCall call) {
    const Out c{ram, call};
    if (!exact_picture && call == hook_call_f && dispatch_unwatched() && rd32(ram, obj + 0x4C) == 6) {
        const u32 g = rd32(ram, 0x2DFBBC); // a replay's steps have fractions
        const s32 frame = ee::to_int(t);
        if (g != 0x2DFC44 && g != 0x2DFC84 && frame >= 0) {
            Kept::Pose* free;
            if (const Kept::Pose* it = s_kept.find(ram, bank, u32(frame), mode, free))
                return Kept::give(ram, *it, out, kMotionWork.rows), it->result;
            c(0x184D30, {bank, out, obj, mode}, {t});
            const u32 result = c(0x185168, {out, mode});
            s_kept.keep(ram, *free, bank, u32(frame), mode, result, out, kMotionWork.rows);
            return result;
        }
    }
    c(0x184D30, {bank, out, obj, mode}, {t});
    return c(0x185168, {out, mode});
}

u32 motion_decode(std::span<u8> ram, u32 out, u32 bank, s32 entry, u32 t, u32 sp, MotionCall call, const MotionWork& work) {
    const Out c{ram, call};
    const u32 kA = work.rows, kB = work.next_rows;
    constexpr u32 kTwoM15 = 0x38000000, kOne = 0x3F800000;
    if ((bank & 1) || rd16(ram, bank + 4) < rd16(ram, bank + 6))
        return u32(-1);
    const u32 frac = c(0x297A90, {sp + 0x60}, {t});
    const s32 ip = ee::to_int(rd32(ram, sp + 0x60));
    const u32 rest = ee::sub(kOne, frac);
    const s32 count = s32(rd16(ram, bank + 2));
    if (!(entry < count) || entry < 0)
        entry = 0;
    const u32 ch = rd16(ram, bank + 4);
    wr32(ram, work.layout, 2);
    wr32(ram, work.layout + 4, ch * 6 + 2);
    wr32(ram, work.layout + 8, ch * 12 + 2);
    const u32 types = bank + 8 + 4 * u32(count);
    const u32 motion = bank + (rd32(ram, bank + 8 + 4 * u32(entry)) & ~1u);
    auto angle = [&](u32 src, u32 scale) {
        return ee::mul(ee::mul(ee::from_int(s32(s16(rd16(ram, src)))), scale), kTwoM15);
    };
    auto value = [&](u32 src) { return ee::from_int(s32(s16(rd16(ram, src)))); };
    auto quat = [&](u32 type) { return type >= 5 && type < 9; };
    u32 o = out;
    if (ee::compare(frac, rd32(ram, 0x355C98)) < 0) {
        if (c(0x185320, {kA, motion, types, u32(ee::to_int(t)), ch * 3}) != 0)
            return u32(-1);
        const u32 scale = rd32(ram, 0x355C9C);
        u32 a = kA;
        for (u32 i = 0; i < rd16(ram, bank + 4); i++, a += 6, o += 16) {
            if (quat(rd16(ram, types + 2 * i))) {
                c(0x1D68C0, {sp + 0x20}, {angle(a, scale)});
                c(0x1D5C60, {sp + 0x20, sp + 0x20}, {angle(a + 2, scale)});
                c(0x252B88, {o, sp + 0x40}, {angle(a + 4, scale)});
            } else {
                for (u32 k = 0; k < 3; k++)
                    wr32(ram, o + 4 * k, value(a + 2 * k));
                wr32(ram, o + 12, kOne);
            }
        }
        return 0;
    }
    if (c(0x185320, {kA, motion, types, u32(ip), ch * 3}) != 0)
        return u32(-1);
    c(0x185320, {kB, motion, types, u32(ip + 1), ch * 3});
    const u32 scale = rd32(ram, 0x355CA0);
    u32 a = kA, b = kB;
    for (u32 i = 0; i < rd16(ram, bank + 4); i++, a += 6, b += 6, o += 16) {
        if (quat(rd16(ram, types + 2 * i))) {
            c(0x1D68C0, {sp + 0x20}, {angle(a, scale)});
            c(0x1D5C60, {sp + 0x20, sp + 0x20}, {angle(a + 2, scale)});
            c(0x252B88, {sp, sp + 0x40}, {angle(a + 4, scale)});
            c(0x1D68C0, {sp + 0x20}, {angle(b, scale)});
            c(0x1D5C60, {sp + 0x20, sp + 0x20}, {angle(b + 2, scale)});
            c(0x252B88, {sp + 0x10, sp + 0x40}, {angle(b + 4, scale)});
            c(0x252D38, {o, sp, sp + 0x10}, {frac});
        } else {
            for (u32 k = 0; k < 3; k++)
                wr32(ram, o + 4 * k, ee::add(ee::mul(value(a + 2 * k), rest), ee::mul(value(b + 2 * k), frac)));
            wr32(ram, o + 12, kOne);
        }
    }
    return 0;
}

namespace {

// What both parts of the root-motion step do with the fighter.
struct Root {
    const Out c;
    const u32 f;
    u32 F(u32 off) const { return rd32(c.ram, f + off); }
    void W(u32 off, u32 v) const { wr32(c.ram, f + off, v); }
    u32 sinf(u32 a) const { return c(0x297B30, {}, {a}); }
    u32 cosf(u32 a) const { return c(0x297988, {}, {a}); }
    u32 s16f(u32 off) const { return ee::from_int(s32(s16(rd16(c.ram, f + off)))); }
    u32 neg16f(u32 off) const { return ee::from_int(s32(s16(u16(0u - rd16(c.ram, f + off))))); }
    bool weighted() const { return F(0xE74) != 0 && s32(F(0xE90)) > 0; }
};

} // namespace

void root_motion_sample(std::span<u8> ram, u32 f, u32 sp, MotionCall call, const MotionWork& work) {
    using namespace ee;
    const Out c{ram, call};
    const u32 K = work.root, R = work.pose;
    constexpr u32 kOne = 0x3F800000;
    const Root it{c, f};
    auto F = [&](u32 off) { return it.F(off); };
    auto W = [&](u32 off, u32 v) { it.W(off, v); };
    auto sinf = [&](u32 a) { return it.sinf(a); };
    auto cosf = [&](u32 a) { return it.cosf(a); };
    auto s16f = [&](u32 off) { return it.s16f(off); };
    auto neg16f = [&](u32 off) { return it.neg16f(off); };
    auto weighted = [&] { return it.weighted(); };
    const u32 c1 = rd32(ram, 0x355DB8);

    const u32 g = F(0xF08);
    c(0x207B80, {rd32(ram, g + 0x174), rd32(ram, g + 0x188) + 0x70});
    c(0x182820, {f});
    if (c(0x1A8F70, {}) == 0 && s32(F(0xDC0)) > 0)
        W(0xDC0, F(0xDC0) - 1);
    c(0x1847D0, {rd32(ram, F(0xBC)), K, f}, {sub(F(0xA8), kOne)});
    c(0x182CC8, {K, f});
    const u32 k0 = rd32(ram, K), k1 = rd32(ram, K + 4), k2 = rd32(ram, K + 8);
    const u32 k4 = rd32(ram, K + 0x10), k5 = rd32(ram, K + 0x14), k6 = rd32(ram, K + 0x18);
    W(0x24, k0);
    W(0x28, k1);
    W(0x2C, k2);
    W(0x30, k4);
    W(0x34, k5);
    W(0x6C, add(k0, k4));
    W(0x70, add(k1, k5));
    W(0x38, k6);
    W(0x74, add(k2, k6));
    const u32 p = F(0xBC);
    c(0x1852E0, {rd32(ram, p), R, f, rd32(ram, p + 0x28) >> 31}, {sub(F(0xA4), kOne)});
    const u32 y = c(0x1844D8, {R + 0x20});
    W(0x20, c(0x251940, {}, {add(mul(s16f(0x7E), c1), y)}));

    if (rd8(ram, f + 0x198) != 0) {
        u32 t = sub(sub(F(0xA8), mul(from_int(s32(F(0xCC))), 0x39800000u)), kOne);
        wr8(ram, f + 0x198, 0);
        if (compare(t, 0) < 0)
            t = 0;
        c(0x1847D0, {rd32(ram, F(0xBC)), sp, f}, {t});
        c(0x182CC8, {sp, f});
        u32 u = add(rd32(ram, sp), rd32(ram, sp + 0x10));
        u32 w = add(rd32(ram, sp + 8), rd32(ram, sp + 0x18));
        const u32 a = mul(neg16f(0xE), c1);
        if (weighted()) {
            const u32 q = div(from_int(s32(F(0xE98))), from_int(s32(F(0xE90))));
            const u32 e84 = mul(F(0xE84), q), e7c = mul(F(0xE7C), q);
            w = add(w, e84);
            u = add(u, e7c);
        }
        u32 x = mul(u, cosf(a));
        x = add(x, mul(w, sinf(a)));
        W(0, sub(F(0xE00), x));
        u32 z = mul(u, sinf(a));
        z = sub(z, mul(w, cosf(a)));
        W(8, sub(F(0xE08), z));
    }
}

void root_motion_move(std::span<u8> ram, u32 f, u32 sp, MotionCall call) {
    using namespace ee;
    const Out c{ram, call};
    constexpr u32 kOne = 0x3F800000;
    const Root it{c, f};
    auto F = [&](u32 off) { return it.F(off); };
    auto W = [&](u32 off, u32 v) { it.W(off, v); };
    auto sinf = [&](u32 a) { return it.sinf(a); };
    auto cosf = [&](u32 a) { return it.cosf(a); };
    auto s16f = [&](u32 off) { return it.s16f(off); };
    auto neg16f = [&](u32 off) { return it.neg16f(off); };
    auto weighted = [&] { return it.weighted(); };

    const u32 c2 = rd32(ram, 0x355DBC);
    wr32(ram, sp + 0x20, mul(s16f(0xC), c2));
    wr32(ram, sp + 0x24, mul(s16f(0x7E), c2));
    wr32(ram, sp + 0x28, mul(s16f(0x10), c2));
    c(0x18DB50, {f + 0xDD0, sp + 0x20});
    u32 d[3] = {F(0x30), F(0x34), F(0x38)};
    if (weighted()) {
        W(0xE88, div(from_int(s32(F(0xE98))), from_int(s32(F(0xE90)))));
        if ((rd32(ram, F(0xC0) + 0x28) & 0x08000000u) != 0) {
            W(0xE80, 0);
        } else if (rd16(ram, f + 0x31C) != 0) {
            W(0xE7C, 0);
            W(0xE80, 0);
            W(0xE84, 0);
        }
        const u32 q = F(0xE88);
        for (u32 k = 0; k < 3; k++)
            d[k] = add(mul(F(0xE7C + 4 * k), q), d[k]);
    } else {
        W(0xE88, kOne);
    }
    for (u32 k = 0; k < 3; k++) {
        wr32(ram, sp + 0x20 + 4 * k, d[k]);
        W(0xE60 + 4 * k, d[k]);
    }
    if ((rd32(ram, F(0xC0) + 0x28) & 0x08000000u) != 0) {
        for (u32 k = 0; k < 3; k++)
            wr32(ram, sp + 0x40 + 4 * k, F(4 * k));
        wr32(ram, sp + 0x4C, 0);
        for (u32 k = 0; k < 16; k += 4)
            wr32(ram, sp + 0x30 + k, rd32(ram, sp + 0x40 + k));
        const u32 h = c(0x189D18, {sp + 0x30});
        W(0xE64, sub(F(4), h));
    }
    W(0xE00, F(0));
    W(0xE04, F(4));
    W(0xE08, F(8));
    const u32 c3 = rd32(ram, 0x355DC0);
    const u32 a = mul(neg16f(0xE), c3), b = mul(neg16f(0x7E), c3);
    W(0x14, F(0));
    W(0x18, F(4));
    W(0x1C, F(8));
    const u8 mode = rd8(ram, f + 0x181);
    if (mode == 0) {
        u32 s = mul(d[0], cosf(b));
        s = add(s, mul(F(0x24), cosf(a)));
        s = add(s, mul(d[2], sinf(b)));
        s = add(s, mul(F(0x2C), sinf(a)));
        W(0xE00, add(F(0xE00), s));
        W(0xE04, add(F(0xE04), add(d[1], F(0x28))));
        s = mul(d[0], sinf(b));
        s = add(s, mul(F(0x24), sinf(a)));
        s = sub(s, mul(d[2], cosf(b)));
        s = sub(s, mul(F(0x2C), cosf(a)));
        W(0xE08, add(F(0xE08), s));
        s = mul(F(0x24), cosf(a));
        s = add(s, mul(F(0x2C), sinf(a)));
        W(0x18, add(F(0x18), F(0x28)));
        W(0x14, add(F(0x14), s));
        s = mul(F(0x24), sinf(a));
        s = sub(s, mul(F(0x2C), cosf(a)));
        W(0x1C, add(F(0x1C), s));
    } else if (mode == 2) {
        W(0xE04, add(F(0xE04), d[1]));
    }
}

void root_motion_step(std::span<u8> ram, u32 f, u32 sp, MotionCall call) {
    const Out c{ram, call};
    root_motion_sample(ram, f, sp, call);
    if (rd32(ram, 0x35607C) != 0)
        c(0x253440, {f});
    root_motion_move(ram, f, sp, call);
    c(0x183170, {f});
}

void fighters_motion_tick(std::span<u8> ram, u32 all, MotionCall call) {
    const Out c{ram, call};
    const u32 p[2] = {rd32(ram, 0x2A9420), rd32(ram, 0x2A9424)};
    auto active = [&](u32 i) { return all != 0 || c(0x215E60, {0x40, i}) != 0; };
    auto hooked = [&] { return rd32(ram, 0x2DFBBC) == 0x2DFC18u; };
    auto vcall = [&](u32 arg) {
        const u32 o = rd32(ram, 0x2DFBB8);
        const u32 self = o + u32(s32(s16(rd16(ram, o + 0x18))));
        const u32 v = c(0x267730, {o});
        c(rd32(ram, o + 0x1C), {self, v, arg});
    };
    c(0x2075F8, {});
    chains_over(); // the last field's, if nobody drew it
    const bool ahead = active(0) && active(1) && second_motion_start(ram, p[1], dispatch_sp(), call);
    for (u32 i = 0; i < 2; i++)
        if (i == 1 && ahead)
            second_motion_over(ram);
        else if (active(i))
            c(0x1833D0, {p[i]});
    if (hooked())
        vcall(0x2DFEE8);
    if (c(0x1A8F70, {}) == 0)
        c(0x1A6270, {});
    if (c(0x1A8F70, {}) == 0)
        c(0x1B8C88, {p[0], p[1]});
    c(0x1B9398, {p[0], p[1]});
    if (hooked()) {
        c(0x26A1C8, {0x2E0050, p[0]});
        c(0x26A1C8, {0x2E0050, p[1]});
        vcall(0x2E0050);
        c(0x269760, {0x2DFE78, p[0], p[1]});
        vcall(0x2DFE78);
    }
    const bool on[2] = {active(0), active(1)};
    cloth_older_over(); // the bones it hangs on come now
    const bool beside = on[0] && on[1] && second_pose_start(ram, p[1], dispatch_sp(), call);
    cloth_gather(call);
    for (u32 i = 0; i < 2; i++) {
        if (!on[i])
            continue;
        if (i == 1 && beside)
            second_pose_over(ram);
        else if (beside)
            first_pose(ram, p[0]);
        else
            c(0x182B08, {p[i]});
        c(0x193800, {rd32(ram, p[i] + 0xF08), p[i] + 0x660});
        if (hooked() && !cloth_record(ram, p[i]))
            c(0x26AA50, {p[i]});
    }
    cloth_start(ram);
}

} // namespace t4r::fight
