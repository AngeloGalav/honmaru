// A fighter's pose for the frame (J8.5), ported from docs/specs/fighter_pose.md.

#include "fight/fighter_pose.h"

#include <algorithm>
#include <initializer_list>

#include "base/ee_float.h"
#include "fight/body.h"
#include "fight/body_pose.h"
#include "fight/bones.h"
#include "fight/moveset.h"
#include "fight/frame.h"
#include "fight/vec4.h"
#include "fight/yaw.h"
#include "sdk/atan2.h"
#include "sdk/modf.h"
#include "sdk/trig.h"
#include "fight/direct.h"
#include "fight/real.h"
#include "fight/stage.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kFighters = 0x2A9420, kOne = 0x3F800000, kMode = 0x2DFBBC;

struct Out {
    std::span<u8> ram;
    StepCall call;
    [[gnu::always_inline]] u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call_near(call, ram, addr, a, f);
    }
};

s32 half(ByteSpan ram, u32 a) { return s16(rd16(ram, a)); }
s32 word(ByteSpan ram, u32 a) { return s32(rd32(ram, a)); }
F real(ByteSpan ram, u32 a) { return F::raw(rd32(ram, a)); }
F num(s32 v) { return ee::int_to_f(v); }
void put(std::span<u8> ram, u32 a, F v) { wr32(ram, a, v.bits); }
F cosine(F a) { return F::raw(sdk::cosf(a.bits)); }
F sine(F a) { return F::raw(sdk::sinf(a.bits)); }
F absolute(F a) { return F::raw(a.bits & 0x7FFFFFFF); }
void quad(std::span<u8> ram, u32 to, u32 from) { vec::store(ram, to & ~15u, vec::load(ByteSpan(ram), from & ~15u)); }
// The replay and demo steps, where the frames have a fraction.
bool stepped(ByteSpan ram) {
    const u32 m = rd32(ram, kMode);
    return m == 0x2DFC44 || m == 0x2DFC84;
}
F turn(ByteSpan ram, u32 f, u32 scale) { return num(s16(-rd16(ram, f + 0xE))) * real(ram, scale); }
// How far the blend is, 0..1.
F blend(ByteSpan ram, u32 f) { return num(word(ram, f + 0xE98)) / num(word(ram, f + 0xE90)); }

} // namespace

// ---- the motion ------------------------------------------------------------------------------------------

void motion_pose_sample(std::span<u8> ram, StepCall call, u32 id, u32 out_at, u32 f, u32 mode, u32 frame) {
    const Out out{ram, call};
    u32 e = rd32(ram, 0x357BF8);
    const s32 n = word(ram, 0x357464);
    s32 i = 0;
    for (; i < n && rd32(ram, e) != id; i++)
        e += 8;
    if (i >= n) {
        out(0x1852E0, {id, out_at, f, mode}, {frame});
        return;
    }
    const u32 cache = rd32(ram, e + 4);
    const s32 count = word(ram, cache);
    s32 at = ee::to_int(frame);
    if (at >= count)
        at = count - 1;
    const u32 rec = cache + 4 + u32(at) * 0x170;
    first_pose(ram, call, id, cache + 4, u32(at));
    if (stepped(ram)) {
        const u32 part = sdk::modff(frame).first;
        if (!(F::raw(part) < real(ram, 0x355DC4)) && at < count - 1) {
            first_pose(ram, call, id, cache + 4, u32(at) + 1);
            // The quads 1, 7, 8.. are rotations; 0, 1, 6 and 22 (from the end) are plain vectors.
            for (u32 k = 0; k < 23; k++) {
                const u32 a = rec + 0x10 * k, b = a + 0x170, to = out_at + 0x10 * k;
                if (0xFFFFBC >> (22 - k) & 1)
                    out(0x252D38, {to, a, b}, {part});
                else
                    out(0x1D4ED8, {to, b, a}, {part});
            }
            return;
        }
    }
    for (u32 k = 0; k < 23; k++)
        quad(ram, out_at + 0x10 * k, rec + 0x10 * k);
}

void pose_blend_start(std::span<u8> ram, StepCall call, u32 f, u32 sp) {
    const Out out{ram, call};
    const s32 kind = word(ram, f + 0xE74);
    const u32 rec = rd32(ram, f + 0xC0), pose = rd32(ram, f + 0xF0C);
    if (kind == 1) {
        wr32(ram, f + 0xE9C, rd32(ram, f + 0xE78));
        wr32(ram, f + 0xEA4, u32(half(ram, f + 0x96) - 1));
        wr32(ram, f + 0xEA0, rec);
        wr32(ram, f + 0xEA8, u32(half(ram, f + 0x94) - 1));
        wr32(ram, f + 0xE94, rd32(ram, f + 0xE6C) - 1);
        wr32(ram, f + 0xE98, rd32(ram, f + 0xE70) - 0x1000);
    } else if (kind == 2 && rd32(ram, f + 0xC4) != 0) {
        wr32(ram, f + 0xE9C, rec);
        wr32(ram, f + 0xEA4, ram[f + 0x17C] + rd32(ram, f + 0xE6C) - 1);
        wr32(ram, f + 0xEA0, rd32(ram, f + 0xC4));
        wr32(ram, f + 0xEA8, u32(ram[f + 0x17A]) - 1);
    } else if (kind == 2) {
        wr32(ram, f + 0xE9C, rec);
        wr32(ram, f + 0xEA4, u32(half(ram, f + 0x322)));
        wr32(ram, f + 0xEA0, moveset_record(ram, f, rd16(ram, f + 0x328)));
        wr32(ram, f + 0xEA8, out(0x1A4278, {f}));
    } else if (kind == 3) {
        wr32(ram, f + 0xE9C, rec);
        wr32(ram, f + 0xEA4, half(ram, f + 0x14A) < 1 ? 0 : ram[rec + 0x1C]);
        wr32(ram, f + 0xEA0, moveset_record(ram, f, rd16(ram, rec + 0x10)));
        wr32(ram, f + 0xEA8, 0);
    }
    if (kind < 1 || kind > 3)
        return;
    wr32(ram, f + 0xE8C, rd32(ram, f + 0xE6C));
    wr32(ram, f + 0xE90, rd32(ram, f + 0xE70));
    if (kind == 1) { // from the pose the fighter had
        for (u32 k = 23; k-- > 0;)
            quad(ram, rd32(ram, pose + 0x30) + 0x10 * k, rd32(ram, pose + 0x2C) + 0x10 * k);
        return;
    }
    wr32(ram, f + 0xE94, 0);
    wr32(ram, f + 0xE98, 0);
    constexpr u32 kFrom = 0x2D9020;
    out(0x259C88, {rd32(ram, rd32(ram, f + 0xE9C)), kFrom, f}, {num(word(ram, f + 0xEA4)).bits});
    out(0x182CC8, {kFrom, f});
    const u32 to = rd32(ram, pose + 0x30), next = rd32(ram, f + 0xEA0);
    out(0x259AA0, {rd32(ram, next), to, f, rd32(ram, next + 0x28) >> 31}, {num(word(ram, f + 0xEA8)).bits});
    out(0x182CC8, {to, f});
    if (out(0x25C028) != 0) { // the demo's fighters keep the old move's heading
        const F x = real(ram, to + 0x10), z = real(ram, to + 0x18);
        out(0x252C28, {sp, kFrom + 0x30});
        put(ram, to + 0x10, real(ram, sp) * x + real(ram, sp + 8) * z);
        put(ram, to + 0x18, real(ram, sp + 0x20) * x + real(ram, sp + 0x28) * z);
    }
    for (u32 k = 0; k < 3; k++)
        put(ram, f + 0xE7C + 4 * k, real(ram, to + 0x10 + 4 * k) - real(ram, kFrom + 0x10 + 4 * k));
}

void pose_blend_step(std::span<u8> ram, StepCall call, u32 f) {
    const Out out{ram, call};
    if (out(0x1A8F70) != 0)
        return;
    if (stepped(ram)) {
        const u32 m = rd32(ram, kMode);
        if (rd32(ram, m + 0x20) == 0 || rd32(ram, m + 0xC) == 1)
            return;
    }
    const u32 state = f + 0xE74;
    const auto decide = [&] {
        if (rd32(ram, 0x356088) != 0) {
            out(0x255E08, {f});
            return;
        }
        const u32 rec = rd32(ram, f + 0xC0), flags = rd32(ram, rec + 0x28);
        ram[f + 0x26E] = 0;
        bool no_arm = (flags & 1) != 0 || ram[f + 0x173] != 0;
        bool no_window = (flags & 2) != 0 || ram[f + 0x330] != 0 ||
                         (ram[rec + 0x30] != 0 && half(ram, f + 0x94) <= ram[rec + 0x31]) ||
                         rd16(ram, f + 0x15A) != 0 || (ram[f + 0x261] != 0 && ram[f + 0x173] != 0);
        if (ram[f + 0x257] != 0)
            no_arm = no_window = true;
        const s32 kind = word(ram, state), at = word(ram, f + 0xE98), end = word(ram, f + 0xE90);
        if (kind == 1) {
            if (at < 1 || no_arm)
                wr32(ram, state, 0);
        } else if (kind == 2) {
            if (at >= end || no_window)
                wr32(ram, state, 0);
        } else if (kind == 3) {
            if (at >= end || ram[f + 0x25F] != 0 || no_window)
                wr32(ram, state, 0);
        }
        if (!no_arm && out(0x2560C8, {f}) != 0)
            return;
        const u32 now = rd32(ram, state);
        if (now == 1 || no_window || now == 2)
            return;
        if (out(0x2561A0, {f}) != 0 || rd32(ram, state) != 0)
            return;
        out(0x2562B8, {f});
    };
    decide();
    out(ram[f + 0x26E] == 0 ? 0x256600 : 0x256318, {f});
}

void fighter_root_place(std::span<u8> ram, u32 f, u32 sp) {
    const F unit = real(ram, 0x355DD4);
    put(ram, sp, num(half(ram, f + 0xC)) * unit);
    put(ram, sp + 4, num(half(ram, f + 0x7E)) * unit);
    put(ram, sp + 8, num(half(ram, f + 0x10)) * unit);
    euler_matrix_zyx(ram, f + 0xDD0, sp);
    F off[3] = {real(ram, f + 0x30), real(ram, f + 0x34), real(ram, f + 0x38)};
    if (rd32(ram, f + 0xE74) != 0 && word(ram, f + 0xE90) > 0) {
        const F t = blend(ram, f);
        put(ram, f + 0xE88, t);
        if ((rd32(ram, rd32(ram, f + 0xC0) + 0x28) & 0x8000000) != 0) {
            wr32(ram, f + 0xE80, 0);
        } else if (rd16(ram, f + 0x31C) != 0) {
            for (u32 k = 0; k < 3; k++)
                wr32(ram, f + 0xE7C + 4 * k, 0);
        }
        for (u32 k = 0; k < 3; k++)
            off[k] = real(ram, f + 0xE7C + 4 * k) * t + off[k];
    } else {
        wr32(ram, f + 0xE88, kOne);
    }
    for (u32 k = 0; k < 3; k++) {
        put(ram, f + 0xE60 + 4 * k, off[k]);
        wr32(ram, f + 0xE00 + 4 * k, rd32(ram, f + 4 * k));
        wr32(ram, f + 0x14 + 4 * k, rd32(ram, f + 4 * k));
    }
    const u32 who = rd32(ram, f + 0x4C), hold = ram[f + 0x181];
    const F x = real(ram, f + 0x24), y = real(ram, f + 0x28), z = real(ram, f + 0x2C);
    if (hold != 0) {
        if (hold == 2 && !(who == 1 || who == 4 || who == 5))
            put(ram, f + 0xE04, real(ram, f + 0xE04) + off[1]);
        return;
    }
    if (who == 1 || who == 4 || who == 5) { // the extra fighters' places come from elsewhere
        put(ram, f + 0xE04, real(ram, f + 0xE04) + (off[1] + y));
        put(ram, f + 0x18, real(ram, f + 0x18) + y);
        return;
    }
    const F a = turn(ram, f, 0x355DD8), c = cosine(a), s = sine(a);
    put(ram, f + 0xE00, real(ram, f + 0xE00) + ((off[0] + x) * c + (off[2] + z) * s));
    put(ram, f + 0xE04, real(ram, f + 0xE04) + (off[1] + y));
    put(ram, f + 0xE08, real(ram, f + 0xE08) + ((off[0] + x) * s - (off[2] + z) * c));
    put(ram, f + 0x14, real(ram, f + 0x14) + (x * c + z * s));
    put(ram, f + 0x18, real(ram, f + 0x18) + y);
    put(ram, f + 0x1C, real(ram, f + 0x1C) + (x * s - z * c));
}

void fighter_pose_sample(std::span<u8> ram, StepCall call, u32 f, u32 still, u32 sp) {
    const Out out{ram, call};
    const u32 q = rd32(ram, rd32(ram, f + 0xF0C) + 0x2C); // the pose's quads
    if (out(0x25C028) != 0) {
        wr32(ram, f + 0xDB4, rd32(ram, f + 0xDB0));
        wr32(ram, f + 0xDB8, rd32(ram, f + 0xDB0));
    }
    out(0x255E78, {f});
    const u32 motion = rd32(ram, f + 0xBC);
    const F one = F::raw(kOne);
    out(0x259AA0, {rd32(ram, motion), q, f, rd32(ram, motion + 0x28) >> 31}, {(real(ram, f + 0xA4) - one).bits});
    out(0x182CC8, {q, f});
    if (rd32(ram, f + 0xE74) == 1 && rd32(ram, f + 0xE98) == rd32(ram, f + 0xE90) - 0x1000 && still == 0) {
        // The blend's first frame: how far the old root is from the new one.
        const u32 pose = rd32(ram, f + 0xF0C);
        if (out(0x25C028) != 0) {
            const u32 m = rd32(ram, pose + 0x20), old = rd32(ram, pose + 0x30);
            const F x = real(ram, old + 0x10), z = real(ram, old + 0x18);
            put(ram, old + 0x10, real(ram, m) * x + real(ram, m + 8) * z);
            put(ram, old + 0x18, real(ram, m + 0x20) * x + real(ram, m + 0x28) * z);
        }
        for (u32 k = 0; k < 3; k++)
            put(ram, f + 0xE7C + 4 * k, real(ram, f + 0xE60 + 4 * k) - real(ram, rd32(ram, pose + 0x2C) + 0x10 + 4 * k));
    }
    for (u32 k = 0; k < 3; k++) {
        const F a = real(ram, q + 4 * k), b = real(ram, q + 0x10 + 4 * k);
        put(ram, f + 0x24 + 4 * k, a);
        put(ram, f + 0x30 + 4 * k, b);
        put(ram, f + 0x6C + 4 * k, a + b);
    }
    const F yaw = num(half(ram, f + 0x7E)) * real(ram, 0x355DE0) + F::raw(quat_yaw(ram, q + 0x20));
    wr32(ram, f + 0x20, out(0x251940, {}, {yaw.bits}));

    // Where the root was in the frame before: what a turn or a jump back in the motion must keep.
    const auto before = [&](F& x, F& z) {
        F t = (real(ram, f + 0xA8) - num(word(ram, f + 0xCC)) * F::raw(0x39800000)) - one;
        if (t < F())
            t = F();
        out(0x259C88, {rd32(ram, rd32(ram, f + 0xBC)), sp, f}, {t.bits});
        out(0x182CC8, {sp, f});
        x = real(ram, sp) + real(ram, sp + 0x10);
        z = real(ram, sp + 8) + real(ram, sp + 0x18);
        if (rd32(ram, f + 0xE74) != 0 && word(ram, f + 0xE90) > 0) {
            const F b = blend(ram, f);
            z = z + real(ram, f + 0xE84) * b;
            x = x + real(ram, f + 0xE7C) * b;
        }
    };
    if (ram[f + 0x198] != 0) {
        ram[f + 0x198] = 0;
        F x, z;
        before(x, z);
        const F a = turn(ram, f, 0x355DE0), c = cosine(a), s = sine(a);
        put(ram, f, real(ram, f + 0xE00) - (x * c + z * s));
        put(ram, f + 8, real(ram, f + 0xE08) - (x * s - z * c));
    }
    if (ram[f + 0x19A] != 0) {
        F x, z;
        before(x, z);
        x = x - real(ram, f + 0x6C);
        z = z - real(ram, f + 0x74);
        const F a = turn(ram, f, 0x355DE4), c = cosine(a), s = sine(a);
        put(ram, f, real(ram, f) - (x * c + z * s));
        ram[f + 0x19A] = 0;
        put(ram, f + 8, real(ram, f + 8) - (x * s - z * c));
    }
    if (rd32(ram, 0x35607C) != 0)
        out(0x255DE0, {f});
    out(0x25A158, {f});

    const u32 pose = rd32(ram, f + 0xF0C), old = rd32(ram, pose + 0x30), m = rd32(ram, pose + 0x20),
              now = rd32(ram, pose + 0x2C);
    if (rd32(ram, f + 0xE74) != 0 && word(ram, f + 0xE98) > 0) {
        const u32 t = blend(ram, f).bits;
        for (u32 k = 22; k > 3; k--) {
            const u32 a = now + 0x10 * k, b = old + 0x10 * k;
            if (0xFFFFB8 >> k & 1)
                quat_slerp(ram, a, a, b, t);
            else
                vec::lerp4_to(ram, a, b, a, t);
        }
    }
    for (u32 k = 18; k-- > 0;)
        quat_matrix(ram, m + 0x40 * k, now + 0x10 * rd16(ram, 0x2DBF08 + 2 * k));
    quat_matrix(ram, sp + 0x20, now + 0x80);
    out(0x18DE08, {m + 0x80, m + 0x80, sp + 0x20});
    wr32(ram, pose + 0x48, 1);
}

// ---- the floor, the head, the lights ---------------------------------------------------------------------

void fighter_floor_follow(std::span<u8> ram, StepCall call, u32 f, u32 still) {
    const Out out{ram, call};
    const u32 pose = rd32(ram, f + 0xF0C), at = pose + 0x58, speed = pose + 0x5C;
    if (out(0x1BB590) == 0x11) {
        wr32(ram, pose + 0x60, 0);
    } else {
        F h = F::raw(out(0x189D18, {f + 0xE00}));
        put(ram, pose + 0x60, h);
        if (h < F())
            h = F();
        if ((rd32(ram, rd32(ram, f + 0xC0) + 0x28) & 0x8000000) != 0) {
            put(ram, at, h);
            return;
        }
        if (still == 0) {
            const F cur = real(ram, at);
            if (out(0x197DB8) != 0) {
                put(ram, at, h);
            } else if (h < cur) {
                put(ram, speed, real(ram, speed) + real(ram, 0x355DDC));
                if (cur + real(ram, speed) < h)
                    put(ram, speed, h - cur);
                put(ram, at, cur + real(ram, speed));
            } else {
                const F two = F::raw(0x3F000000);
                wr32(ram, speed, 0);
                put(ram, at, cur * two + h * two);
            }
        }
    }
    put(ram, f + 0xE04, real(ram, f + 0xE04) + real(ram, at));
}

void fighter_head_turn(std::span<u8> ram, StepCall call, u32 g, u32 f, u32 still, u32 sp) {
    const Out out{ram, call};
    const u32 m = rd32(ram, rd32(ram, g + 0xF0C) + 0x20), pose = rd32(ram, f + 0xF0C);
    const u32 world = sp + 0x10, rot = sp + 0x50, target = sp + 0x90;
    const u32 yaw_at = pose + 0x40, pitch_at = pose + 0x44, side_at = pose + 0x3C, left = pose + 0x38;
    vec::mat_mul_to(ram, world, f + 0xDD0, m);
    vec::mat_mul_to(ram, world, world, m + 0x40);
    const u32 p[2] = {rd32(ram, kFighters), rd32(ram, kFighters + 4)};
    const bool looks = (rd32(ram, rd32(ram, f + 0xC0) + 0x28) >> 29 & 1) != 0;
    // The turn that looks along v: about the vertical, then up or down.
    const auto pitch_of = [&] {
        const F x = real(ram, sp), y = real(ram, sp + 4), z = real(ram, sp + 8);
        return F::raw(sdk::atan2f((-x).bits, ee::sqrt(z * z + y * y).bits));
    };
    const auto turn_bone = [&](F yaw, F pitch, u32 quarter) {
        const u32 k = rd32(ram, quarter);
        out(0x1D6918, {rot}, {pitch.bits});
        out(0x1D5CD0, {rot, rot}, {yaw.bits});
        out(0x1D5CD0, {rot, rot}, {k});
        out(0x1D5C60, {rot, rot}, {k});
        for (u32 r = 0; r < 3; r++)
            quad(ram, m + 0x80 + 0x10 * r, rot + 0x10 * r);
    };
    F step;
    if (looks && (ram[p[0] + 0x19B] != 0 || ram[p[1] + 0x19B] != 0)) {
        if (out(0x25C028) != 0) {
            quad(ram, target, out(0x25C068) + 0xE00);
        } else { // the nearer of the two fighters that can be looked at
            const auto far = [&](u32 who) {
                return absolute(real(ram, world + 0x30) - real(ram, who + 0xE00)) +
                       absolute(real(ram, world + 0x38) - real(ram, who + 0xE08));
            };
            const F first = ram[p[0] + 0x19B] != 0 ? far(p[0]) : real(ram, 0x357440);
            quad(ram, target, (ram[p[1] + 0x19B] != 0 && !(first < far(p[1])) ? p[1] : p[0]) + 0xE00);
        }
        step = F::raw(0x3E000000);
        wr32(ram, left, 4);
    } else if (word(ram, left) > 0) { // back to the motion's own head
        wr32(ram, left, rd32(ram, left) - 1);
        step = F::raw(0x3E800000);
        for (u32 k = 0; k < 3; k++)
            wr32(ram, target + 4 * k, rd32(ram, m + 0x80 + 4 * k));
        wr32(ram, target + 0xC, kOne);
        out(0x1D5750, {target, world, target});
    } else {
        quad(ram, sp, m + 0x80);
        wr32(ram, yaw_at, sdk::atan2f(rd32(ram, sp + 8), rd32(ram, sp + 4)));
        put(ram, pitch_at, pitch_of());
        return;
    }
    if (still != 0) {
        turn_bone(real(ram, yaw_at), real(ram, pitch_at), 0x355D7C);
        return;
    }
    out(0x2518B0, {sp, world, target});
    F yaw = F::raw(sdk::atan2f(rd32(ram, sp + 8), rd32(ram, sp + 4)));
    // 1 and 2: to the left or right; 3 and 4: past the limit on either side.
    u32 side = F() < yaw ? 1 : 2;
    if (yaw < real(ram, 0x355D54))
        side = 4;
    else if (real(ram, 0x355D58) < yaw)
        side = 3;
    const u32 was = rd32(ram, side_at);
    const F yaw0 = real(ram, yaw_at), pitch0 = real(ram, pitch_at);
    F pitch;
    if ((side == 3 && was == 4) || (side == 4 && was == 3))
        yaw = yaw0;
    else
        pitch = pitch_of();
    if (side >= 3)
        pitch = F();
    if (side == 3 && was == 3)
        yaw = real(ram, 0x355D5C);
    else if (side == 4 && was == 4)
        yaw = real(ram, 0x355D60);
    if (yaw < real(ram, 0x355D64))
        yaw = real(ram, 0x355D64);
    if (real(ram, 0x355D68) < yaw)
        yaw = real(ram, 0x355D68);
    yaw = yaw0 + (yaw - yaw0) * step;
    const F small = real(ram, 0x355D6C);
    if (looks && (small < absolute(yaw - yaw0) || absolute(pitch - pitch0) < small)) {
        pitch = pitch0;
    } else {
        if (pitch < real(ram, 0x355D70))
            pitch = real(ram, 0x355D70);
        if (real(ram, 0x355D74) < pitch)
            pitch = real(ram, 0x355D74);
        pitch = pitch0 + (pitch - pitch0) * step;
    }
    turn_bone(yaw, pitch, 0x355D78);
    put(ram, yaw_at, yaw);
    put(ram, pitch_at, pitch);
    if (side < 3 || word(ram, side_at) < 3)
        wr32(ram, side_at, side);
}

void fighter_lights(std::span<u8> ram, StepCall call, u32 dst, u32 pose, u32 pos, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kSets = 0x1B21790;
    // A light's direction is a column of dst, its colour a row of dst + 0x40; the ambient is the last row.
    const auto direction = [&](u32 i, u32 from) {
        for (u32 k = 0; k < 3; k++)
            wr32(ram, dst + 0x10 * k + 4 * i, rd32(ram, from + 4 * k));
    };
    const u32 stage = 0x2C6040 + 8 * out(0x197A98), gain = rd32(ram, stage + 4);
    const bool plain = out(0x2154F0, {7}) == 0 && rd32(ram, stage) == 0;
    zero_64(ram, dst);
    zero_64(ram, dst + 0x40);
    if (out(0x2154F0, {7}) == 0 && plain) {
        const u32 n = rd32(ram, kSets + 0xB8), dirs = rd32(ram, kSets + 0xA4), colours = rd32(ram, kSets + 0xA8);
        for (u32 i = 0; s32(i) < s32(n); i++) {
            quad(ram, dst + 0x40 + 0x10 * i, colours + 0x10 * i);
            direction(i, dirs + 0x10 * i);
        }
        quad(ram, dst + 0x70, rd32(ram, kSets + 0xB0));
        return;
    }
    if (out(0x25C028) == 0) {
        for (u32 i = 0; i < 3; i++) {
            const u32 e = rd32(ram, kSets + 0xC) + 0x40 * i;
            vec::store(ram, dst + 0x40 + 0x10 * i, vec::scale4(vec::load(ByteSpan(ram), e & ~15u), gain));
            direction(i, e + 0x10);
        }
        quad(ram, dst + 0x70, rd32(ram, kSets + 8));
        return;
    }
    const u32 set = kSets + u32(half(ram, out(0x25C068) + 0x3C)) * 0x50, own = rd32(ram, set + 4);
    for (u32 i = 0; i < 2; i++) {
        quad(ram, dst + 0x40 + 0x10 * i, own + 0x30 * i);
        direction(i, own + 0x30 * i + 0x10);
    }
    quad(ram, dst + 0x70, rd32(ram, set));
    if (half(ram, 0x357978) < 1) {
        quad(ram, pose + 0x90, own + 0x60);
        quad(ram, pose + 0x80, own + 0x70);
        quad(ram, dst + 0x60, own + 0x60);
        direction(2, own + 0x70);
        return;
    }
    // The third light follows the lamp at 0x1B21920.
    const u32 to = kSets + 0x40 + u32(half(ram, out(0x25C068) + 0x3C)) * 0x50, v = sp + 0x10;
    F t = num(half(ram, 0x357978)) * real(ram, 0x355430);
    vec::store(ram, v, vec::sub4(vec::load(ByteSpan(ram), 0x1B21920), vec::load(ByteSpan(ram), pos & ~15u)));
    t = t * F::raw(progress_ratio(vec::len3(ram, v), 0x447A0000, rd32(ram, 0x355434)));
    vec::normalize3_to(ram, v, v);
    obj_lerp_quad_w0(ram, sp, v, pose + 0x80, t.bits);
    obj_lerp_quad_w0(ram, dst + 0x60, to, pose + 0x90, t.bits);
    direction(2, sp);
}

// ---- the whole pose --------------------------------------------------------------------------------------

namespace {

// The bones on the screen in ordinary floats: they are only drawn (docs/dev/PICTURE_FLOATS.md), but for two things that stay as they are to the bit.
// `depth`, the bone whose w the camera's weights read, gets its matrices the exact way, with those it hangs on. And whether one of ten bones is in the
// picture, which the crowd's players go by: a bone near an edge doesn't tell. False: none told, and all of it has to be done the exact way.
bool bones_on_screen(std::span<u8> ram, u32 lights, u32 screen_view, u32 near_at, u32 local, u32 screen, u32 parents, u32 n, u32 root, u32 depth, u32& seen) {
    constexpr u32 kMost = 32;
    if (n > kMost)
        return false;
    u32 exact = 0; // a bit for each bone up to `depth`
    for (u32 k = depth; k != 0 && k < n; k = rd16(ram, parents + 2 * k))
        exact |= 1u << k;
    if (depth != 0) {
        exact |= 1;
        const vec::Mat first = vec::mat_mul(vec::load_m(ByteSpan(ram), root), vec::load_m(ByteSpan(ram), screen_view));
        vec::store_m(ram, screen, vec::mat_mul(vec::load_m(ByteSpan(ram), local), first));
    }
    Rows4 at[kMost], turn[kMost], base, lamps;
    const Rows4 view = Rows4::ram(ram, screen_view), light = Rows4::ram(ram, lights), world = Rows4::ram(ram, root);
    for (u32 r = 0; r < 4; r++)
        base.r[r] = moved(view.r, world.r[r]), lamps.r[r] = moved(light.r, world.r[r]);
    for (u32 k = 0; k < n; k++) {
        const u32 to = screen + 0x70 * k, up = rd16(ram, parents + 2 * k);
        const Rows4 own = Rows4::ram(ram, local + 0x40 * k);
        const Rows4 &from = k ? at[up] : base, &lit = k ? turn[up] : lamps;
        if (k != 0 && up >= k)
            return false;
        if (exact >> k & 1) {
            if (k != 0)
                vec::mat_mul_to(ram, to, screen + 0x70 * up, local + 0x40 * k);
            at[k] = Rows4::ram(ram, to);
        } else {
            for (u32 r = 0; r < 4; r++)
                (at[k].r[r] = moved(from.r, own.r[r])).to(ram.data() + to + 0x10 * r);
        }
        for (u32 r = 0; r < 3; r++)
            (turn[k].r[r] = k ? turned(lit.r, own.r[r]) : moved(lit.r, own.r[r])).to(ram.data() + to + 0x40 + 0x10 * r);
    }
    const float near = ee::to_host(near_at);
    const auto edge = [&](u32 a) { return ee::to_host(rd32(ram, a)); };
    const float left = edge(0x355DF0), right = edge(0x355DF4), top = edge(0x355DF8), bottom = edge(0x355DFC);
    constexpr float kRoom = 2, kNear = 100; // of a point of the screen, and of the game's units: thousands of times what the floats are off by
    bool sure = true;
    seen = 0;
    for (u32 k = 0; k < 18; k++) {
        if ((0x36E64 >> k & 1) == 0)
            continue;
        float p[4];
        at[k].r[3].to(p);
        const float w = p[3];
        if (w + near < -kRoom)
            continue;
        if (w < kNear || w + near < kRoom) {
            sure = false;
            continue;
        }
        const float x = p[0] / w, y = p[1] / w;
        if (left + kRoom < x && x < right - kRoom && top + kRoom < y && y < bottom - kRoom)
            return seen = 1, true;
        if (!(x < left - kRoom || x > right + kRoom || y < top - kRoom || y > bottom + kRoom))
            sure = false;
    }
    return sure;
}

} // namespace

void fighter_pose_frame(std::span<u8> ram, StepCall call, u32 f, u32 still, u32 sp) {
    const Out out{ram, call};
    u32 g = f; // whose motion it is
    bool follows = false;
    const s32 place = s32(rd16(ram, f + 0x3E)) - 0x14, in_row = place % 5;
    if (rd32(ram, f + 0x4C) == 5 && in_row != 0) {
        const s32 lead = place - in_row + 18, last = s32(out(0x1B9DF8)) - 2;
        const u32 who = out(0x1B9E08, {u32(std::min(std::max(lead, 0), last))});
        if (rd32(ram, who + 0x4C) == 5) {
            g = who;
            follows = true;
            const u32 pose = rd32(ram, g + 0xF0C);
            const bool done = rd32(ram, pose + 0x48) != 0;
            if (!done)
                out(0x25A5D0, {g, still});
            for (u32 k = 0; k < 6; k++)
                wr32(ram, f + 0x24 + 4 * k, rd32(ram, g + 0x24 + 4 * k));
            if (done)
                for (u32 k = 0; k < 3; k++)
                    put(ram, f + 0x6C + 4 * k, real(ram, g + 0x24 + 4 * k) + real(ram, g + 0x30 + 4 * k));
            const F yaw = num(half(ram, f + 0x7E)) * real(ram, done ? 0x355DEC : 0x355DE8) +
                          F::raw(quat_yaw(ram, rd32(ram, rd32(ram, g + 0xF0C) + 0x2C) + 0x20));
            wr32(ram, f + 0x20, out(0x251940, {}, {yaw.bits}));
            out(0x25A158, {f});
        }
    }
    if (!follows)
        out(0x25A5D0, {f, still});

    const u32 pose = rd32(ram, f + 0xF0C);
    if (half(ram, pose + 0x14) != 0) {
        if (half(ram, pose + 0x14) == 1)
            wr32(ram, pose + 0x10, 0);
    } else {
        if (out(0x25C028) != 0)
            out(0x25A498, {f, still});
        out(0x257D88, {g, f, still});
        const u32 parents = rd32(ram, pose + 0x1C), n = rd16(ram, pose + 0x18), root = f + 0xDD0;
        if (out(0x25C028) != 0) { // the bones in the world
            const u32 local = rd32(ram, pose + 0x20), world = rd32(ram, pose + 0x24);
            vec::mat_mul_to(ram, world, root, local);
            for (u32 k = 1; k < n; k++)
                vec::mat_mul_to(ram, world + 0x40 * k, world + 0x40 * rd16(ram, parents + 2 * k), local + 0x40 * k);
        }
        // The bones on the screen (0x70 bytes each: the projection, then the light directions).
        const u32 local = rd32(ram, rd32(ram, g + 0xF0C) + 0x20), screen = rd32(ram, pose + 0x28);
        u32 seen = 0;
        out(0x208D38, {sp, pose, f + 0xE00});
        out(0x1D5750, {pose + 0x70, out(0x216640, {0}), f + 0xE00});
        const u32 depth = flow_get_357d5c(ram) == 8 ? 0 : 11; // camera_focus_weight.cpp: there no weight goes by it
        if (exact_picture || call != hook_call_f || !dispatch_unwatched() || out(0x25C028) != 0 || n < 18 ||
            !bones_on_screen(ram, sp, out(0x216670, {0}), out(0x216688, {1}), local, screen, parents, n, root, depth, seen)) {
            vec::mat_mul_to(ram, sp + 0x80, out(0x216670, {0}), root);
            vec::mat_mul_to(ram, sp + 0xC0, sp, root);
            vec::mat_mul_to(ram, screen, sp + 0x80, local);
            vec::mat_mul_to(ram, screen + 0x40, sp + 0xC0, local);
            for (u32 k = 1; k < n; k++) {
                const u32 to = screen + 0x70 * k, from = screen + 0x70 * rd16(ram, parents + 2 * k);
                vec::mat_mul_to(ram, to, from, local + 0x40 * k);
                out(0x18DE08, {to + 0x40, from + 0x40, local + 0x40 * k});
            }
            // Whether any of ten bones is in the picture.
            const F near = F::raw(out(0x216688, {1}));
            seen = 0;
            for (u32 k = 0; k < 18 && seen == 0; k++) {
                if ((0x36E64 >> k & 1) == 0)
                    continue;
                const u32 b = screen + 0x70 * k;
                const F w = real(ram, b + 0x3C), r = F::raw(kOne) / w;
                const F x = real(ram, b + 0x30) * r, y = real(ram, b + 0x34) * r;
                if (w + near < F())
                    continue;
                seen = real(ram, 0x355DF0) < x && x < real(ram, 0x355DF4) && real(ram, 0x355DF8) < y && y < real(ram, 0x355DFC);
            }
        }
        wr32(ram, pose + 0x10, seen);
    }
    if (out(0x25C028) != 0)
        out(0x1B89C8, {f});
}

void extra_wall_push(std::span<u8> ram, StepCall call, u32 f, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kPoints = 6;
    const u32 world = rd32(ram, rd32(ram, f + 0xF0C) + 0x24), pushed_at = sp + 0x60, was = sp + 0xC0, move = sp + 0x130;
    u32 by[2] = {};
    fighter_clear_wall_hits(ram, f);
    if (rd32(ram, f + 0x4C) != 6 || ram[f + 0x19B] == 0)
        return;
    for (u32 k = 0; k < kPoints; k++) {
        const u32 b = world + 0x40 * node_index(ram, rd32(ram, 0x2AFD40 + 4 * k)) + 0x30;
        quad(ram, sp + 0x10 * k, b);
        quad(ram, was + 0x10 * k, b);
    }
    bool any = false;
    for (u32 pass = 0; pass < 100; pass++) {
        bool hit = false;
        for (u32 i : {0u, 5u}) {
            const u32 at = sp + 0x10 * i, to = pushed_at + 0x10 * i;
            if (out(0x1B8450, {f, at, to, i}, {rd32(ram, 0x2AFD58 + 4 * i)}) != 0)
                hit = any = true;
            vec::sub4_to(ram, move, to, at);
            wr32(ram, move + 0xC, 0);
            wr32(ram, move + 4, 0);
            for (u32 k = 0; k < kPoints; k++)
                vec::add4_to(ram, sp + 0x10 * k, sp + 0x10 * k, move);
        }
        if (!hit)
            break;
    }
    if (any) {
        if (rd16(ram, f + 0x14C) != 0 && half(ram, f + 0x9C) != 1)
            wr16(ram, f + 0x168, 1);
        const vec::V4 d = vec::sub4(vec::load(ByteSpan(ram), sp), vec::load(ByteSpan(ram), was));
        by[0] = d.v[0], by[1] = d.v[2];
    }
    for (u32 k = 0; k < kPoints; k++)
        quad(ram, f + 0x5B0 + 0x10 * k, sp + 0x10 * k);
    vec::store(ram, f + 0x650, {{by[0], 0, by[1], 0}});
}

// ---- the sounds and the replay's count -------------------------------------------------------------------

u32 sound_gate(std::span<u8> ram, u32 i) {
    const u32 at = 0x2CCE70 + 12 * i;
    if (word(ram, at) >= 0)
        return 0;
    wr32(ram, at, rd32(ram, at + 4));
    return 1;
}

void character_sound(std::span<u8> ram, StepCall call, u32 f, u32 id) {
    const Out out{ram, call};
    const u32 who = rd32(ram, f + 0x4C);
    if (word(ram, f + 0x44) >= 0x17 || (who != 0 && who != 6))
        return;
    if (who == 0 && rd32(ram, rd32(ram, f + 0xF08) + 0x170) == 99)
        return;
    if (rd32(ram, f + 0xEF8) != 0)
        return;
    const u32 table = out(0x226DE0, {rd32(ram, f + 0x44)}), bank = (id & 0xFFFF) >> 12;
    id &= 0xFFF;
    if (bank != 7) {
        s32 n = 0;
        u32 list = 0;
        if (bank >= 2 && bank <= 4) {
            n = half(ram, table + 2 * (bank - 1));
            list = rd32(ram, table + 4 * bank);
        }
        id = n < 1 || list == 0 || n <= s32(id) ? 0 : rd16(ram, list + 2 * id);
    }
    out(0x2248A0, {id, rd16(ram, f + 0x3C), 0x10F});
}

void effect_sound(std::span<u8> ram, StepCall call, u32 f, s32 how, u32 id) {
    const Out out{ram, call};
    const u32 bank = u32(s32(id) >> 12) & 0xFFFF, plain = id & 0xFFFF;
    if (bank == 5)
        return;
    if (how == 0) {
        out(0x2248A0, {plain, 0, 0x100});
        return;
    }
    if (how < 0 || how > 2 || f == 0)
        return;
    if (bank >= 2 && bank <= 4) {
        out(0x2256B0, {f, plain, 4});
        return;
    }
    u32 sound = plain, gate = 0;
    switch (id & 0xFFF) {
    case 0x281: gate = 1; break;
    case 0x18: gate = 2; break;
    case 0x282: gate = 0; break;
    default: gate = 3; break;
    }
    if (gate != 3) { // the steps and falls, by the ground they are on
        if (rd32(ram, f + 0x4C) == 6 && out(0x2254F8, {gate, plain}) == 0)
            return;
        const u32 ground = out(0x225530, {f, 6});
        sound = gate == 0 ? out(0x224038, {f, ground}) : out(0x2240B8, {f, ground, rd32(ram, f + 0xEF4) >> 3 & 1});
    }
    out(0x2248A0, {sound, rd16(ram, f + 0x3C), 0x10F});
}

void replay_damage_add(std::span<u8> ram, StepCall call, u32 hook, u32 v) {
    const Out out{ram, call};
    const u32 set = out(0x20CAB8, {2});
    if (set == 0 || rd32(ram, 0x3577C8) != 1)
        return;
    const s32 n = word(ram, set + 0x50);
    u32 e = rd32(ram, rd32(ram, 0x3577C0) + 0x6C);
    for (s32 i = 0; i < n; i++, e += 8)
        if (rd32(ram, e) == rd32(ram, hook + 0x60))
            wr32(ram, e + 4, rd32(ram, e + 4) + v);
}

} // namespace t4r::fight
