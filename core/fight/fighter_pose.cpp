// A fighter's pose for the frame (J8.5), ported from docs/specs/fighter_pose.md.

#include "fight/fighter_pose.h"

#include <algorithm>
#include <initializer_list>
#include <utility>

#include "base/ee_float.h"
#include "base/rounding.h"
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
#include "platform/side.h"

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

// ---- what only the picture sees (docs/dev/PICTURE_FLOATS.md) ----

constexpr u32 kBones = 18, kHead = 2, kDepth = 11, kQuads = 0x2DBF08; // the quad of each bone; kDepth: the bone whose w camera_focus_weight.cpp reads

// Those that others hang on, a bit each: how they are turned says where the others are.
u32 with_children(ByteSpan ram, u32 pose) {
    const u32 parents = rd32(ram, pose + 0x1C);
    u32 of = 0;
    for (u32 k = 1; k < rd16(ram, pose + 0x18); k++)
        if (const u32 up = rd16(ram, parents + 2 * k); up < 32)
            of |= 1u << up;
    return of;
}
// The bones that are only drawn, so that their turns may be in ordinary floats: not kDepth's and those it hangs on, nor a head with something on
// it, whose turn goes by the frames before. None where the skeletons do more than that, or in the exact way.
u32 only_drawn(ByteSpan ram, StepCall call, u32 pose) {
    if (exact_picture || call != hook_call_f || !dispatch_unwatched() || demo_active(ram) || rd16(ram, pose + 0x18) < kBones)
        return 0;
    const u32 parents = rd32(ram, pose + 0x1C);
    u32 exact = 1 | (with_children(ram, pose) & 1u << kHead), steps = 0;
    for (u32 k = kDepth; k != 0; k = rd16(ram, parents + 2 * k)) {
        if (k >= kBones || steps++ == kBones)
            return 0;
        exact |= 1u << k;
    }
    return ((1u << kBones) - 1) & ~exact;
}
// quat_matrix (yaw.cpp) for `n` quads at once: each into its three rows of 16 bytes at `to`.
void quat_rows(ByteSpan ram, const u32* quads, float (*to)[3][4], u32 n) {
    static const float ones[4] = {1, 1, 1, 1};
    const Real4 one = Real4::at(ones);
    for (u32 at = 0; at < n; at += 4) {
        float q[4][4], r[9][4];
        for (u32 k = 0; k < 4; k++) {
            float own[4];
            Real4::ram(ram.data() + quads[std::min(at + k, n - 1)]).to(own);
            for (u32 c = 0; c < 4; c++)
                q[c][k] = own[c];
        }
        const Real4 x = Real4::at(q[0]), y = Real4::at(q[1]), z = Real4::at(q[2]), w = Real4::at(q[3]), x2 = x + x, y2 = y + y, z2 = z + z;
        const Real4 xx = x * x2, yy = y * y2, zz = z * z2, xy = x * y2, xz = x * z2, yz = y * z2, wx = w * x2, wy = w * y2, wz = w * z2;
        (one - (yy + zz)).to(r[0]), (xy - wz).to(r[1]), (xz + wy).to(r[2]);
        (xy + wz).to(r[3]), (one - (xx + zz)).to(r[4]), (yz - wx).to(r[5]);
        (xz - wy).to(r[6]), (yz + wx).to(r[7]), (one - (xx + yy)).to(r[8]);
        for (u32 k = 0; k < 4 && at + k < n; k++)
            for (u32 c = 0; c < 3; c++)
                to[at + k][c][0] = r[3 * c][k], to[at + k][c][1] = r[3 * c + 1][k], to[at + k][c][2] = r[3 * c + 2][k], to[at + k][c][3] = 0;
    }
}
// The turns of the bones in `which`, from the quads at `now` into the matrices at `m`.
void turns_drawn(std::span<u8> ram, u32 which, u32 now, u32 m) {
    u32 quads[kBones + 1], bones[kBones + 1], n = 0;
    for (u32 k = 0; k < kBones; k++)
        if (which >> k & 1)
            bones[n] = k, quads[n++] = now + 0x10 * rd16(ram, kQuads + 2 * k);
    if (which >> kHead & 1)
        quads[n++] = now + 0x80; // the neck's, before the head's own
    float rows[kBones + 1][3][4];
    quat_rows(ram, quads, rows, n);
    for (u32 i = 0; i < n - (which >> kHead & 1); i++) {
        const u32 to = m + 0x40 * bones[i];
        if (bones[i] == kHead) {
            const Real4 own[3] = {Real4::at(rows[i][0]), Real4::at(rows[i][1]), Real4::at(rows[i][2])};
            for (u32 r = 0; r < 3; r++)
                turned(own, Real4::at(rows[n - 1][r])).to(rows[i][r]);
        }
        std::memcpy(ram.data() + to, rows[i], 0x30);
        wr32(ram, to + 0x3C, kOne);
    }
}

// A person whose drawn part is still to do, and what that goes by that may change before it is done: it is done beside the game (people_may).
struct Person {
    u32 f, pose, whose; // whose: the pose whose bones it has: its own, or that of the one who leads its row
    u32 still, turns, drawn, exact; // turns: the bones still to be turned (only_drawn), now or by one before it; exact: those that are on the screen already, to the bit
    s32 next; // the next one with the same bones, for each turns the head its own way; -1: none
    bool hidden; // nothing of it is seen, whatever its bones say (camera_focus_weight.cpp)
    u8 lights[0x40];
    vec::Mat root; // its place, which the pushes of the same frame may change
};
struct Looked { // the two fighters, as the heads that turn to them see them
    bool can[2];
    u32 at[2][4];
};
struct People {
    std::span<u8> ram;
    u32 drawn = 0; // of the person whose motion is being sampled (only_drawn)
    bool may = false, on = false;
    u32 n = 0;
    Looked fighters;
    vec::Mat view;
    u32 near_at = 0, depth = 0;
    Person who[80]; // the airport has some 60
    u32 rows = 0; // each a part of the work: those with the same bones
    s32 first[80]; // of each; -1: done already
    std::function<void()> after;
};
T4R_THREAD_LOCAL People s_people;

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

namespace {

void sample_begin(std::span<u8> ram, StepCall call, u32 f) {
    const Out out{ram, call};
    if (out(0x25C028) != 0) {
        wr32(ram, f + 0xDB4, rd32(ram, f + 0xDB0));
        wr32(ram, f + 0xDB8, rd32(ram, f + 0xDB0));
    }
    out(0x255E78, {f});
}

void sample_rest(std::span<u8> ram, StepCall call, u32 f, u32 still, u32 sp) {
    const Out out{ram, call};
    const u32 q = rd32(ram, rd32(ram, f + 0xF0C) + 0x2C); // the pose's quads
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
    const u32 drawn = call == hook_call_f ? s_people.drawn : 0; // those come after, in person_drawn
    for (u32 k = kBones; k-- > 0;)
        if ((drawn >> k & 1) == 0)
            quat_matrix(ram, m + 0x40 * k, now + 0x10 * rd16(ram, kQuads + 2 * k));
    if ((drawn >> kHead & 1) == 0) {
        quat_matrix(ram, sp + 0x20, now + 0x80);
        out(0x18DE08, {m + 0x80, m + 0x80, sp + 0x20});
    }
    wr32(ram, pose + 0x48, 1);
}

} // namespace

void fighter_pose_sample(std::span<u8> ram, StepCall call, u32 f, u32 still, u32 sp) {
    sample_begin(ram, call, f);
    sample_rest(ram, call, f, still, sp);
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

namespace {

// The head's turn, with the console's numbers.
struct HeadExact {
    using F = ee::F;
    std::span<u8> ram;
    Out out;
    u32 m, world, rot, target, sp;
    F get(u32 a) const { return real(ram, a); }
    u32 fighter(u32 k) const { return rd32(ram, kFighters + 4 * k); }
    bool can(u32 k) const { return ram[fighter(k) + 0x19B] != 0; }
    F there(u32 k, u32 c) const { return real(ram, fighter(k) + 0xE00 + 4 * c); }
    void at(u32 k) const { quad(ram, target, fighter(k) + 0xE00); }
    bool demo() const {
        if (out(0x25C028) == 0)
            return false;
        quad(ram, target, out(0x25C068) + 0xE00);
        return true;
    }
    void start(u32 root) const {
        vec::mat_mul_to(ram, world, root, m);
        vec::mat_mul_to(ram, world, world, m + 0x40);
    }
    F place(u32 k) const { return real(ram, world + 0x30 + 4 * k); }
    void ahead() const { // where the motion's own head looks
        for (u32 k = 0; k < 3; k++)
            wr32(ram, target + 4 * k, rd32(ram, m + 0x80 + 4 * k));
        wr32(ram, target + 0xC, kOne);
        out(0x1D5750, {target, world, target});
    }
    void own() const { quad(ram, sp, m + 0x80); }
    void toward() const { out(0x2518B0, {sp, world, target}); }
    F yaw() const { return F::raw(sdk::atan2f(rd32(ram, sp + 8), rd32(ram, sp + 4))); }
    F pitch() const {
        const F x = real(ram, sp), y = real(ram, sp + 4), z = real(ram, sp + 8);
        return F::raw(sdk::atan2f((-x).bits, ee::sqrt(z * z + y * y).bits));
    }
    void turn(F yaw, F pitch, u32 quarter) const { // about the vertical, then up or down
        const u32 k = rd32(ram, quarter);
        out(0x1D6918, {rot}, {pitch.bits});
        out(0x1D5CD0, {rot, rot}, {yaw.bits});
        out(0x1D5CD0, {rot, rot}, {k});
        out(0x1D5C60, {rot, rot}, {k});
        for (u32 r = 0; r < 3; r++)
            quad(ram, m + 0x80 + 0x10 * r, rot + 0x10 * r);
    }
    static F size(F a) { return absolute(a); }
    static u32 bits(F a) { return a.bits; }
};

// And with ordinary ones, where the head is only drawn.
struct HeadDrawn {
    using F = Real;
    std::span<u8> ram;
    u32 m;
    const Looked& fighters;
    const vec::Mat& root;
    float world[4][4], target[4], v[4];
    F get(u32 a) const { return Real::raw(rd32(ram, a)); }
    bool can(u32 k) const { return fighters.can[k]; }
    F there(u32 k, u32 c) const { return Real::raw(fighters.at[k][c]); }
    void at(u32 k) {
        for (u32 c = 0; c < 4; c++)
            target[c] = there(k, c).v;
    }
    bool demo() const { return false; }
    void start(u32) {
        const Rows4 base = Rows4::of(root), hip = Rows4::ram(ram, m), chest = Rows4::ram(ram, m + 0x40);
        Real4 first[4];
        for (u32 r = 0; r < 4; r++)
            first[r] = moved(base.r, hip.r[r]);
        for (u32 r = 0; r < 4; r++)
            moved(first, chest.r[r]).to(world[r]);
    }
    F place(u32 k) const { return {world[3][k]}; }
    void ahead() {
        const Real4 rows[4] = {Real4::at(world[0]), Real4::at(world[1]), Real4::at(world[2]), Real4::at(world[3])};
        Real4::ram(ram.data() + m + 0x80).to(target);
        target[3] = 1;
        moved(rows, Real4::at(target)).to(target);
    }
    void own() { Real4::ram(ram.data() + m + 0x80).to(v); }
    void toward() {
        float to[3];
        for (u32 k = 0; k < 3; k++)
            to[k] = target[k] - target[3] * world[3][k];
        for (u32 k = 0; k < 3; k++)
            v[k] = world[k][0] * to[0] + world[k][1] * to[1] + world[k][2] * to[2];
    }
    F yaw() const { return {std::atan2(v[2], v[1])}; }
    F pitch() const { return {std::atan2(-v[0], std::sqrt(v[2] * v[2] + v[1] * v[1]))}; }
    void turn(F yaw, F pitch, u32 quarter) const {
        const float k = get(quarter).v, sp = std::sin(pitch.v), cp = std::cos(pitch.v), sy = std::sin(yaw.v + k), cy = std::cos(yaw.v + k), sk = std::sin(k), ck = std::cos(k);
        const float rot[3][3] = {{cp, 0, -sp}, {0, 1, 0}, {sp, 0, cp}};
        for (u32 r = 0; r < 3; r++) {
            const float x = cy * rot[r][0] - sy * rot[r][1], y = sy * rot[r][0] + cy * rot[r][1], z = rot[r][2];
            const float row[4] = {ck * x + sk * z, y, ck * z - sk * x, 0};
            std::memcpy(ram.data() + m + 0x80 + 0x10 * r, row, 16);
        }
    }
    static F size(F a) { return {std::fabs(a.v)}; }
    static u32 bits(F a) { return a.bits(); }
};

template <class Head>
void head_turn(std::span<u8> ram, Head head, u32 f, u32 still) {
    using N = typename Head::F;
    const u32 pose = rd32(ram, f + 0xF0C);
    const u32 yaw_at = pose + 0x40, pitch_at = pose + 0x44, side_at = pose + 0x3C, left = pose + 0x38;
    head.start(f + 0xDD0);
    const bool looks = (rd32(ram, rd32(ram, f + 0xC0) + 0x28) >> 29 & 1) != 0;
    const auto keep = [&](u32 at, N v) { wr32(ram, at, Head::bits(v)); };
    N step;
    if (looks && (head.can(0) || head.can(1))) {
        if (!head.demo()) { // the nearer of the two fighters that can be looked at
            const auto far = [&](u32 k) { return Head::size(head.place(0) - head.there(k, 0)) + Head::size(head.place(2) - head.there(k, 2)); };
            const N first = head.can(0) ? far(0) : head.get(0x357440);
            head.at(head.can(1) && !(first < far(1)) ? 1 : 0);
        }
        step = N::raw(0x3E000000);
        wr32(ram, left, 4);
    } else if (word(ram, left) > 0) { // back to the motion's own head
        wr32(ram, left, rd32(ram, left) - 1);
        step = N::raw(0x3E800000);
        head.ahead();
    } else {
        head.own();
        keep(yaw_at, head.yaw());
        keep(pitch_at, head.pitch());
        return;
    }
    if (still != 0) {
        head.turn(head.get(yaw_at), head.get(pitch_at), 0x355D7C);
        return;
    }
    head.toward();
    N yaw = head.yaw();
    // 1 and 2: to the left or right; 3 and 4: past the limit on either side.
    u32 side = N() < yaw ? 1 : 2;
    if (yaw < head.get(0x355D54))
        side = 4;
    else if (head.get(0x355D58) < yaw)
        side = 3;
    const u32 was = rd32(ram, side_at);
    const N yaw0 = head.get(yaw_at), pitch0 = head.get(pitch_at);
    N pitch;
    if ((side == 3 && was == 4) || (side == 4 && was == 3))
        yaw = yaw0;
    else
        pitch = head.pitch();
    if (side >= 3)
        pitch = N();
    if (side == 3 && was == 3)
        yaw = head.get(0x355D5C);
    else if (side == 4 && was == 4)
        yaw = head.get(0x355D60);
    if (yaw < head.get(0x355D64))
        yaw = head.get(0x355D64);
    if (head.get(0x355D68) < yaw)
        yaw = head.get(0x355D68);
    yaw = yaw0 + (yaw - yaw0) * step;
    const N small = head.get(0x355D6C);
    if (looks && (small < Head::size(yaw - yaw0) || Head::size(pitch - pitch0) < small)) {
        pitch = pitch0;
    } else {
        if (pitch < head.get(0x355D70))
            pitch = head.get(0x355D70);
        if (head.get(0x355D74) < pitch)
            pitch = head.get(0x355D74);
        pitch = pitch0 + (pitch - pitch0) * step;
    }
    head.turn(yaw, pitch, 0x355D78);
    keep(yaw_at, yaw);
    keep(pitch_at, pitch);
    if (side < 3 || word(ram, side_at) < 3)
        wr32(ram, side_at, side);
}

} // namespace

void fighter_head_turn(std::span<u8> ram, StepCall call, u32 g, u32 f, u32 still, u32 sp) {
    const u32 m = rd32(ram, rd32(ram, g + 0xF0C) + 0x20);
    head_turn(ram, HeadExact{ram, {ram, call}, m, sp + 0x10, sp + 0x50, sp + 0x90, sp}, f, still);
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

// kDepth's place on the screen, whose w the camera's weights read: to the bit, with the bones it hangs on. Which those are, a bit each.
u32 depth_on_screen(std::span<u8> ram, const vec::Mat& view, u32 local, u32 screen, u32 parents, u32 root, u32 depth) {
    if (depth == 0)
        return 0;
    u32 exact = 1;
    for (u32 k = depth; k != 0; k = rd16(ram, parents + 2 * k))
        exact |= 1u << k;
    const vec::Mat first = vec::mat_mul(vec::load_m(ByteSpan(ram), root), view);
    vec::store_m(ram, screen, vec::mat_mul(vec::load_m(ByteSpan(ram), local), first));
    for (u32 k = 1; k <= depth; k++)
        if (exact >> k & 1)
            vec::mat_mul_to(ram, screen + 0x70 * k, screen + 0x70 * rd16(ram, parents + 2 * k), local + 0x40 * k);
    return exact;
}
// The other bones on the screen, in ordinary floats: they are only drawn (docs/dev/PICTURE_FLOATS.md). But whether one of ten bones is in the
// picture is what the crowd's players go by: a bone near an edge doesn't tell. False: none told, and all of it has to be done the exact way.
bool bones_on_screen(std::span<u8> ram, const Rows4& light, const Rows4& view, u32 near_at, u32 local, u32 screen, u32 parents, u32 n, const Rows4& world, u32 exact, u32& seen) {
    constexpr u32 kMost = 32;
    if (n > kMost)
        return false;
    Rows4 at[kMost], turn[kMost], base, lamps;
    for (u32 r = 0; r < 4; r++)
        base.r[r] = moved(view.r, world.r[r]), lamps.r[r] = moved(light.r, world.r[r]);
    for (u32 k = 0; k < n; k++) {
        const u32 to = screen + 0x70 * k, up = rd16(ram, parents + 2 * k);
        const Rows4 own = Rows4::ram(ram, local + 0x40 * k);
        const Rows4 &from = k ? at[up] : base, &lit = k ? turn[up] : lamps;
        if (k != 0 && up >= k)
            return false;
        if (exact >> k & 1) {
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

// Whether any of ten bones is in the picture.
u32 any_on_screen(ByteSpan ram, u32 screen, u32 near_at) {
    const F near = F::raw(near_at);
    u32 seen = 0;
    for (u32 k = 0; k < kBones && seen == 0; k++) {
        if ((0x36E64 >> k & 1) == 0)
            continue;
        const u32 b = screen + 0x70 * k;
        const F w = real(ram, b + 0x3C), r = F::raw(kOne) / w;
        const F x = real(ram, b + 0x30) * r, y = real(ram, b + 0x34) * r;
        if (w + near < F())
            continue;
        seen = real(ram, 0x355DF0) < x && x < real(ram, 0x355DF4) && real(ram, 0x355DF8) < y && y < real(ram, 0x355DFC);
    }
    return seen;
}

// What is left of a person once its motion is sampled and its place and light are known: the turns of the bones that are only drawn, the head, the
// bones on the screen. Only its own memory is written, and of the rest only what never changes in a fight is read.
void person_drawn(std::span<u8> ram, const People& all, const Person& who) {
    const u32 pose = who.pose, local = rd32(ram, who.whose + 0x20), screen = rd32(ram, pose + 0x28), parents = rd32(ram, pose + 0x1C), now = rd32(ram, who.whose + 0x2C);
    const u32 n = rd16(ram, pose + 0x18);
    if (who.turns)
        turns_drawn(ram, who.turns, now, local);
    if (who.drawn >> kHead & 1)
        head_turn(ram, HeadDrawn{ram, local, all.fighters, who.root, {}, {}, {}}, who.f, who.still);
    vec::Mat lights;
    std::memcpy(&lights, who.lights, 0x40);
    u32 seen = 0;
    if (!bones_on_screen(ram, Rows4::of(lights), Rows4::of(all.view), all.near_at, local, screen, parents, n, Rows4::of(who.root), who.exact, seen)) {
        // The exact way, with the turns of the bones that others hang on: what is told here is the game's.
        for (u32 again = who.drawn & with_children(ram, who.whose), k = 0; k < kBones; k++)
            if (again >> k & 1)
                quat_matrix(ram, local + 0x40 * k, now + 0x10 * rd16(ram, kQuads + 2 * k));
        const vec::Mat &at = who.root, first = vec::load_m(ByteSpan(ram), local);
        vec::store_m(ram, screen, vec::mat_mul(first, vec::mat_mul(at, all.view)));
        const vec::Mat lit = vec::mat_mul(first, vec::mat_mul(at, lights));
        for (u32 r = 0; r < 3; r++)
            vec::store(ram, screen + 0x40 + 0x10 * r, lit[r]);
        for (u32 k = 1; k < n; k++) {
            const u32 to = screen + 0x70 * k, from = screen + 0x70 * rd16(ram, parents + 2 * k);
            vec::mat_mul_to(ram, to, from, local + 0x40 * k);
            vec::vec_mat3_to(ram, to + 0x40, from + 0x40, local + 0x40 * k);
        }
        seen = any_on_screen(ram, screen, all.near_at);
    }
    wr32(ram, pose + 0x10, seen);
}

void row_drawn(std::span<u8> ram, People& all, u32 row) {
    for (s32 k = std::exchange(all.first[row], -1); k >= 0; k = all.who[k].next)
        person_drawn(ram, all, all.who[k]);
}
// The row with the bones of `whose`, or how many there are.
u32 row_of(const People& all, u32 whose) {
    for (u32 row = 0; row < all.rows; row++)
        if (all.first[row] >= 0 && all.who[all.first[row]].whose == whose)
            return row;
    return all.rows;
}
// Whoever was to be drawn from the bones of `whose` is, before they change.
void row_now(std::span<u8> ram, u32 whose) {
    if (const u32 row = row_of(s_people, whose); row < s_people.rows)
        row_drawn(ram, s_people, row);
}

} // namespace

void people_may(bool may) { s_people.may = may && side().any(); }
bool people_may() { return s_people.may; }

void people_start(std::span<u8> ram) {
    People& it = s_people;
    it.may = false;
    if (it.n == 0)
        return;
    it.ram = ram, it.on = true;
    side().start(Side::kPeople, it.rows, [&it](u32 k) {
        const ee::Chopping chopping;
        row_drawn(it.ram, it, k);
    });
}

bool person_hidden(u32 pose) {
    for (u32 k = 0; k < s_people.n; k++)
        if (s_people.who[k].pose == pose)
            return s_people.who[k].hidden = true;
    return false;
}

void people_after(std::function<void()> work) {
    if (!s_people.on)
        return work();
    s_people.after = std::move(work);
}

void people_over(std::span<u8> ram) {
    People& it = s_people;
    if (!it.on)
        return;
    side().over(Side::kPeople);
    for (u32 k = 0; k < it.n; k++)
        if (it.who[k].hidden)
            wr32(ram, it.who[k].pose + 0x10, 0);
    it.on = false, it.n = it.rows = 0;
    if (const auto after = std::exchange(it.after, nullptr))
        after();
}

namespace {

// After the motion: the floor, the head, the bones in the world.
void bones_placed(std::span<u8> ram, StepCall call, u32 g, u32 f, u32 still) {
    const Out out{ram, call};
    const u32 pose = rd32(ram, f + 0xF0C);
    if (out(0x25C028) != 0)
        out(0x25A498, {f, still});
    out(0x257D88, {g, f, still});
    if (out(0x25C028) != 0) {
        const u32 parents = rd32(ram, pose + 0x1C), n = rd16(ram, pose + 0x18), local = rd32(ram, pose + 0x20), world = rd32(ram, pose + 0x24);
        vec::mat_mul_to(ram, world, f + 0xDD0, local);
        for (u32 k = 1; k < n; k++)
            vec::mat_mul_to(ram, world + 0x40 * k, world + 0x40 * rd16(ram, parents + 2 * k), local + 0x40 * k);
    }
}
void pose_frame(std::span<u8> ram, StepCall call, u32 f, u32 still, u32 sp, bool placed);

} // namespace

bool pose_goes_apart(ByteSpan ram, u32 f) {
    // Of a motion whose poses are kept (motion_pose_sample), some may still have to be worked out, into what all share.
    const u32 id = rd32(ram, rd32(ram, f + 0xBC)), kept = rd32(ram, 0x357BF8);
    for (s32 k = 0; k < word(ram, 0x357464); k++)
        if (rd32(ram, kept + 8 * u32(k)) == id)
            return false;
    return demo_active(ram) && rd32(ram, f + 0x4C) != 5 && half(ram, rd32(ram, f + 0xF0C) + 0x14) == 0;
}
void pose_begin(std::span<u8> ram, StepCall call, u32 f) { sample_begin(ram, call, f); }
void pose_middle(std::span<u8> ram, StepCall call, u32 f, u32 still, u32 sample_sp) {
    sample_rest(ram, call, f, still, sample_sp);
    bones_placed(ram, call, f, f, still);
}
void pose_end(std::span<u8> ram, StepCall call, u32 f, u32 still, u32 sp) { pose_frame(ram, call, f, still, sp, true); }

void fighter_pose_frame(std::span<u8> ram, StepCall call, u32 f, u32 still, u32 sp) { pose_frame(ram, call, f, still, sp, false); }

namespace {

// `placed`: pose_middle was here.
void pose_frame(std::span<u8> ram, StepCall call, u32 f, u32 still, u32 sp, bool placed) {
    const Out out{ram, call};
    u32 g = f; // whose motion it is
    bool follows = false;
    const u32 pose = rd32(ram, f + 0xF0C);
    const bool draws = half(ram, pose + 0x14) == 0 && rd16(ram, pose + 0x18) >= kBones;
    // The motion, and which of its bones are still to be turned after it (person_drawn).
    u32 turns = 0;
    const auto sample = [&](u32 who) {
        const u32 whose = rd32(ram, who + 0xF0C);
        row_now(ram, whose);
        turns = s_people.drawn = draws ? only_drawn(ram, call, whose) : 0;
        out(0x25A5D0, {who, still});
        s_people.drawn = 0;
    };
    const s32 place = s32(rd16(ram, f + 0x3E)) - 0x14, in_row = place % 5;
    if (rd32(ram, f + 0x4C) == 5 && in_row != 0) {
        const s32 lead = place - in_row + 18, last = s32(out(0x1B9DF8)) - 2;
        const u32 who = out(0x1B9E08, {u32(std::min(std::max(lead, 0), last))});
        if (rd32(ram, who + 0x4C) == 5) {
            g = who;
            follows = true;
            const bool done = rd32(ram, rd32(ram, g + 0xF0C) + 0x48) != 0;
            if (!done)
                sample(g);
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
    if (!follows && !placed)
        sample(f);
    const u32 whose = rd32(ram, g + 0xF0C), drawn = draws ? only_drawn(ram, call, whose) : 0;
    // What is only drawn, once its bones' places are there: beside the game, or at once.
    const auto draw = [&](u32 turns, u32 drawn) {
        People& it = s_people;
        const bool later = it.may && it.n < std::size(it.who);
        Person here, &who = later ? it.who[it.n] : here;
        who = {f, pose, whose, still, turns, drawn, 0, -1, false, {}, vec::load_m(ByteSpan(ram), f + 0xDD0)};
        if (it.n == 0 || !later) { // the same for all of them
            for (u32 k = 0; k < 2; k++) {
                const u32 fighter = rd32(ram, kFighters + 4 * k);
                it.fighters.can[k] = ram[fighter + 0x19B] != 0;
                std::memcpy(it.fighters.at[k], ram.data() + fighter + 0xE00, 16);
            }
            it.view = vec::load_m(ByteSpan(ram), out(0x216670, {0}));
            it.near_at = out(0x216688, {1});
            it.depth = flow_get_357d5c(ram) == 8 || demo_active(ram) ? 0 : kDepth; // camera_focus_weight.cpp: there no weight goes by it
        }
        out(0x208D38, {sp, pose, f + 0xE00});
        std::memcpy(who.lights, ram.data() + sp, 0x40);
        out(0x1D5750, {pose + 0x70, out(0x216640, {0}), f + 0xE00});
        who.exact = depth_on_screen(ram, it.view, rd32(ram, whose + 0x20), rd32(ram, pose + 0x28), rd32(ram, pose + 0x1C), f + 0xDD0, it.depth);
        if (!later) {
            row_now(ram, whose);
            person_drawn(ram, it, who);
        } else if (const u32 row = row_of(it, whose); row == it.rows) {
            it.first[it.rows++] = s32(it.n++);
        } else {
            s32 last = it.first[row];
            while (it.who[last].next >= 0)
                last = it.who[last].next;
            it.who[last].next = s32(it.n++);
        }
    };
    if (drawn)
        return draw(turns, drawn);
    row_now(ram, whose);
    if (half(ram, pose + 0x14) != 0) {
        if (half(ram, pose + 0x14) == 1)
            wr32(ram, pose + 0x10, 0);
    } else {
        if (!placed)
            bones_placed(ram, call, g, f, still);
        const u32 parents = rd32(ram, pose + 0x1C), n = rd16(ram, pose + 0x18), root = f + 0xDD0;
        if (!exact_picture && call == hook_call_f && dispatch_unwatched() && draws && !follows && demo_active(ram)) {
            draw(0, 0); // the bones in the world are the game's, those on the screen are not
        } else {
            // The bones on the screen (0x70 bytes each: the projection, then the light directions).
            const u32 local = rd32(ram, rd32(ram, g + 0xF0C) + 0x20), screen = rd32(ram, pose + 0x28);
            out(0x208D38, {sp, pose, f + 0xE00});
            out(0x1D5750, {pose + 0x70, out(0x216640, {0}), f + 0xE00});
            vec::mat_mul_to(ram, sp + 0x80, out(0x216670, {0}), root);
            vec::mat_mul_to(ram, sp + 0xC0, sp, root);
            vec::mat_mul_to(ram, screen, sp + 0x80, local);
            vec::mat_mul_to(ram, screen + 0x40, sp + 0xC0, local);
            for (u32 k = 1; k < n; k++) {
                const u32 to = screen + 0x70 * k, from = screen + 0x70 * rd16(ram, parents + 2 * k);
                vec::mat_mul_to(ram, to, from, local + 0x40 * k);
                out(0x18DE08, {to + 0x40, from + 0x40, local + 0x40 * k});
            }
            const u32 seen = any_on_screen(ram, screen, out(0x216688, {1}));
            wr32(ram, pose + 0x10, seen);
        }
    }
    if (out(0x25C028) != 0)
        out(0x1B89C8, {f});
}

} // namespace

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
