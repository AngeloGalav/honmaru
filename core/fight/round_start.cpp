// A round's start (J8.5), ported from docs/specs/round_start.md.

#include "fight/round_start.h"

#include <bit>
#include <algorithm>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "base/ee_float.h"
#include "fight/body_pose.h"
#include "fight/dispatch.h"
#include "fight/draw_frame.h"
#include "fight/real.h"
#include "fight/second_pose.h"
#include "platform/side.h"
#include "fight/vec4.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kFighters = 0x2A9420, kG = 0x2A8BF8, kOne = 0x3F800000, kFighterSize = 0xF20;
constexpr u32 kPi = 0x354D34, kMinusPi = 0x354D3C, kTwoPi = 0x354D38, kTurn16 = 0x354D48; // 0x354D34..0x354E50 repeat these

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

s32 half(ByteSpan ram, u32 a) { return s16(rd16(ram, a)); }
F real(ByteSpan ram, u32 a) { return F::raw(rd32(ram, a)); }
F num(s32 v) { return ee::int_to_f(v); }
void put(std::span<u8> ram, u32 a, F v) { wr32(ram, a, v.bits); }
u32 fighter(ByteSpan ram, u32 i) { return rd32(ram, kFighters + 4 * i); }
u32 kind(ByteSpan ram) { return rd32(ram, kG); }

// An angle in radians as the fighters' 16-bit turn.
u16 turn16(ByteSpan ram, F v) {
    const F two_pi = real(ram, kTwoPi);
    if (real(ram, kPi) < v)
        v = v - two_pi;
    else if (v < real(ram, kMinusPi))
        v = v + two_pi;
    if (v < F())
        v = v + two_pi;
    return u16(ee::to_int((v * real(ram, kTurn16) / two_pi).bits));
}

// The position in the three places a fighter keeps it.
void stand_at(std::span<u8> ram, u32 f, u32 x, u32 z) {
    for (u32 at : {0u, 0x14u, 0xE00u})
        wr32(ram, f + at, x);
    for (u32 at : {8u, 0x1Cu, 0xE08u})
        wr32(ram, f + at, z);
}
void face(std::span<u8> ram, u32 f, u16 turn) {
    wr16(ram, f + 0xE, turn);
    wr16(ram, f + 0x7E, turn);
}
void turns_from(std::span<u8> ram, u32 f, u32 place) {
    wr16(ram, f + 0xC, turn16(ram, real(ram, place + 0x40)));
    face(ram, f, turn16(ram, real(ram, place + 0x44)));
    wr16(ram, f + 0x10, turn16(ram, real(ram, place + 0x48)));
}
bool in_crowd(ByteSpan ram, u32 f) { return rd32(ram, f + 0x4C) - 1 < 2; }

} // namespace

// ---- the places ------------------------------------------------------------------------------------------

void round_places(std::span<u8> ram, StepCall call, u32 act, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kPick = 0x3577E0;
    const u32 p0 = fighter(ram, 0), p1 = fighter(ram, 1);
    const auto sides = [&] {
        stand_at(ram, p0, 0xC47A0000, 0);
        stand_at(ram, p1, 0x447A0000, 0);
    };
    // Both at one marked place.
    const auto together = [&](u32 list, u32 count) {
        if (count == 0) {
            wr32(ram, kPick, 0);
            for (u32 f : {p0, p1}) {
                stand_at(ram, f, 0, 0);
                face(ram, f, 0);
                wr32(ram, f + 0x20, 0);
            }
            return;
        }
        const u32 place = list + 0x70 * (rd32(ram, kPick) % count);
        for (u32 f : {p0, p1}) {
            stand_at(ram, f, rd32(ram, place + 0x30), rd32(ram, place + 0x38));
            face(ram, f, turn16(ram, real(ram, place + 0x44)));
            wr32(ram, f + 0x20, rd32(ram, place + 0x44));
        }
    };
    switch (act) {
    case 0:
    case 1: {
        const u32 f = act ? p1 : p0;
        stand_at(ram, f, act ? 0x447A0000 : 0xC47A0000, 0x43FA0000);
        face(ram, f, 0);
        wr32(ram, f + 0x20, 0);
        break;
    }
    case 2:
    case 3:
    case 7:
    case 0xE: {
        const u32 s = out(0x20CAB8, {0});
        together(s ? rd32(ram, s + 0x3C) : 0, s ? rd32(ram, s + 0x38) : 0);
        break;
    }
    case 8:
    case 0x15: {
        // The places under 100 are counted; the count picks out of the whole list.
        const u32 s = out(0x20CAB8, {0});
        const u32 n = s ? rd32(ram, s + 0x40) : 0, list = s ? rd32(ram, s + 0x44) : 0;
        u32 count = 0;
        for (u32 i = 0; i < n; i++)
            count += s32(rd32(ram, list + 0x70 * i + 0x60)) < 100;
        together(list, count);
        break;
    }
    case 0xB: {
        const u32 pad = sp + 0x20, record = rd32(ram, 0x2DFBB8);
        out(0x267498, {pad, 3, 0x30, 0x10});
        wr32(ram, record + 0xC, rd32(ram, record + 0x10));
        out(0x268CB0, {record, record + 0xC});
        out(0x267608, {out(0x267730, {record}), pad});
        out(0x26A198, {pad, p0});
        out(0x26A198, {pad, p1});
        for (u32 f : {p0, p1})
            stand_at(ram, f, rd32(ram, f + 0xE00), rd32(ram, f + 0xE08));
        break;
    }
    case 0xF:
    case 0x21: {
        const u32 player = ram[p0 + 0x19D] != 0 ? p1 : p0, other = ram[p0 + 0x19D] != 1 ? p1 : p0;
        const u32 back = out(0x1AA110) ^ 0x80000000u;
        stand_at(ram, player, back, 0);
        stand_at(ram, other, 0, 0);
        break;
    }
    case 0x12: {
        const u32 at = sp, angle = sp + 0x10;
        if (out(0x25C490, {at, angle}) == 0) {
            sides();
            break;
        }
        for (u32 f : {p0, p1}) {
            const s32 turn = half(ram, angle);
            const F h = num(s16(turn % 0xFFFF));
            F yaw = (h + h) * real(ram, kPi) / real(ram, kTurn16);
            if (real(ram, kPi) < yaw)
                yaw = yaw - real(ram, kTwoPi);
            else if (yaw < real(ram, kMinusPi))
                yaw = yaw + real(ram, kTwoPi);
            face(ram, f, u16(turn));
            put(ram, f + 0x20, yaw);
            stand_at(ram, f, rd32(ram, at), rd32(ram, at + 8));
        }
        break;
    }
    default: {
        const u32 s = out(0x20CAB8, {0});
        const u32 n = s ? rd32(ram, s + 0x30) : 0, list = s ? rd32(ram, s + 0x34) : 0;
        if (n == 0) {
            wr32(ram, kPick, 0);
            sides();
            break;
        }
        const u32 pair = list + 0xD0 * (rd32(ram, kPick) % n);
        for (u32 i = 0; i < 2; i++) {
            const u32 f = i ? p1 : p0, place = pair + 0x60 * i;
            stand_at(ram, f, rd32(ram, place + 0x30), rd32(ram, place + 0x38));
            face(ram, f, turn16(ram, real(ram, place + 0x44)));
        }
    }
    }
    for (u32 f : {p0, p1}) {
        wr16(ram, f + 0x10, 0);
        wr16(ram, f + 0xC, 0);
        wr32(ram, f + 4, 0);
    }
    if (out(0x1978A0) == 6)
        return;
    const s32 n = s32(out(0x1B9DF8));
    u32 f = out(0x1B9E08, {0});
    const u32 s = out(0x20CAB8, {1});
    u32 place = s ? rd32(ram, s + 0x4C) : 0;
    for (s32 i = 0; i < n; i++, f += kFighterSize, place += 0x70) {
        out(0x259E00, {f, place + 0x30});
        turns_from(ram, f, place);
        wr32(ram, f + 0x20, rd32(ram, place + 0x44));
    }
}

void crowd_places(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 s = out(0x20CAB8, {1}), first = out(0x1B9E08, {0});
    const s32 n = s32(out(0x1B9DF8)), base = s32(rd32(ram, 0x3577E0)) * 50 + 200;
    const u32 places = s ? rd32(ram, s + 0x40) : 0, list = s ? rd32(ram, s + 0x44) : 0;
    s32 at = 0;
    for (u32 i = 0; i < places; i++) {
        const u32 place = list + 0x70 * i;
        const s32 id = s32(rd32(ram, place + 0x60));
        if (id < base || id >= base + 50)
            continue;
        while (at < n && !in_crowd(ram, first + kFighterSize * u32(at)))
            at++;
        if (at >= n)
            break;
        const u32 f = first + kFighterSize * u32(at++);
        out(0x259E00, {f, place + 0x30});
        turns_from(ram, f, place);
    }
    // They face the middle of the two fighters.
    const u32 p0 = fighter(ram, 0), p1 = fighter(ram, 1);
    const F x = (real(ram, p0 + 0xE00) + real(ram, p1 + 0xE00)) * F(0.5f);
    const F z = (real(ram, p0 + 0xE08) + real(ram, p1 + 0xE08)) * F(0.5f);
    u32 f = out(0x1B9E08, {0});
    for (s32 i = 0; i < n; i++, f += kFighterSize) {
        if (!in_crowd(ram, f))
            continue;
        const F dx = num(ee::to_int((x - real(ram, f)).bits)), dz = num(ee::to_int((z - real(ram, f + 8)).bits));
        const F yaw = F::raw(out(0x297EA8, {}, {dx.bits, dz.bits}));
        face(ram, f, u16(ee::to_int((yaw * real(ram, 0x354E54)).bits)));
    }
}

void first_move_centre(std::span<u8> ram, StepCall call, u32 f, u32 sp) {
    const Out out{ram, call};
    const u32 now = rd32(ram, f + 0xC0), next = rd32(ram, f + 0x334), record = next ? next : now;
    if (((rd32(ram, now + 0x28) | rd32(ram, record + 0x28)) & 0x2000) != 0)
        return;
    const u32 origin = sp, start = sp + 0x10, end = sp + 0x20, a = sp + 0x30, b = sp + 0x40, sum = sp + 0x50;
    for (u32 to : {origin, start}) {
        for (u32 i = 0; i < 3; i++)
            wr32(ram, to + 4 * i, rd32(ram, f + 4 * i));
        wr32(ram, to + 0xC, kOne);
    }
    out(0x1A1570, {f, rd32(ram, record), start}, {0});
    out(0x1A1570, {f, rd32(ram, record), end}, {(num(ram[rd32(ram, f + 0xC0) + 0x1C]) - F(1.0f)).bits});
    out(0x1D4D38, {a, start, origin});
    out(0x1D4D38, {b, end, start});
    out(0x1D4CF8, {sum, a, b});
    const F x = F::raw(rd32(ram, sum) ^ 0x80000000u), z = F::raw(rd32(ram, sum + 8) ^ 0x80000000u);
    for (u32 at : {0u, 0x14u, 0xE00u})
        put(ram, f + at, real(ram, f + at) + x);
    for (u32 at : {8u, 0x1Cu, 0xE08u})
        put(ram, f + at, real(ram, f + at) + z);
    if (const u32 mode = rd32(ram, f + 0x4C); mode == 0 || mode == 6)
        for (u32 at : {4u, 0x18u, 0xE04u})
            wr32(ram, f + at, 0);
}

void round_state_first(std::span<u8> ram, u32 act) {
    // The first state of a round by its act; the others start in state 4.
    static constexpr u8 kStates[0x22] = {0xC, 0xC, 1,    2,    4,    4, 4,    4,   4,   0,    4,    5, 5,    5,    4,    0x10, 4,
                                         0x11, 0x12, 4, 0x15, 4, 0xD, 0xE, 0x10, 0x10, 3, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x10};
    const u32 state = act < 0x22 ? kStates[act] : 4;
    wr32(ram, 0x357834, state);
    wr32(ram, 0x357840, 0xFFFFFFFF);
    for (u32 at : {0x357820u, 0x357824u, 0x356100u, 0x35783Cu, 0x357848u})
        wr32(ram, at, 0);
    if (act != 7 && act != 8 && act != 0x15)
        wr32(ram, 0x357838, 0);
    wr32(ram, 0x357830, state);
}

u32 demo_player_place(std::span<u8> ram, StepCall call, u32 to, u32 angle) {
    if (Out{ram, call}(0x25C028) == 0)
        return 0;
    const u32 place = rd32(ram, rd32(ram, 0x357468) + 0x1DDC);
    if (place == 0)
        return 0;
    for (u32 i = 0; i < 3; i++)
        wr32(ram, to + 4 * i, rd32(ram, place + 4 * i));
    wr32(ram, to + 0xC, kOne);
    wr16(ram, angle, rd16(ram, place + 0xE));
    return 1;
}

// ---- the fighters' parts ---------------------------------------------------------------------------------

void push_boxes_update(std::span<u8> ram, StepCall call, u32 f) {
    const Out out{ram, call};
    const auto radius = [&](u32 i) { return f + 0x4C0 + 0x10 * i; };
    if (const u32 mode = rd32(ram, f + 0x4C); mode != 0) {
        for (u32 i = 0; i < 8; i++)
            wr32(ram, radius(i), mode == 6 ? 0x43960000 : 0x43C80000);
        return;
    }
    const u32 record = rd32(ram, f + 0xC0);
    const s32 flags = half(ram, record + 0x32);
    u32 table = rd32(ram, 0x2AFCB0 + 4 * u32(half(ram, f + 0x42)));
    if (kind(ram) == 7 && out(0x1AA0E0) != 0 && out(0x1AA100) == 0 && out(0x1AA360) != f)
        table = rd32(ram, 0x2AFCD4);
    const auto own = [&](u32 i) { return real(ram, table + 4 * i); };
    const F one(1.0f), half_(0.5f), wide(60.0f);
    if (const u32 shape = u32(flags) & 0xF; shape != 0) {
        for (u32 i = 0; i < 8; i++) {
            F v = own(i);
            switch (shape) {
            case 1: v = i == 0 || i == 3 ? v : one; break;
            case 2: v = one; break;
            case 3: v = v * half_; break;
            case 4: v = F(); break;
            case 5:
            case 6: v = i == 0 || i == 3 ? v * half_ : one; break;
            case 7: v = i == 0 ? v + wide : i >= 4 ? one : v; break;
            case 8: v = v + F(100.0f); break;
            case 9: v = i == 0 ? v + wide : F(); break;
            default: break;
            }
            put(ram, radius(i), v);
        }
    } else {
        bool drop = true;
        if ((flags >> 12 & 1) != 0 && ram[record + 0x30] != 0) {
            const s32 frame = half(ram, f + 0x94);
            drop = s32(ram[record + 0x30]) - 8 < frame && frame < s32(ram[record + 0x31]);
        }
        for (u32 i = 0; i < 8; i++)
            wr32(ram, radius(i), drop && (flags >> (i + 4) & 1) != 0 ? 0 : rd32(ram, table + 4 * i));
    }
    u32 off = 0; // the parts that touch nothing during an attack, a throw or in the air
    if (ram[record + 0x30] != 0)
        off = 0x06;
    else if (ram[f + 0x173] != 0 || (ram[f + 0x261] != 0 && !(real(ram, f + 0x644) < F())))
        off = 0xC0;
    else if ((rd32(ram, record + 0x28) & 0x10) != 0)
        off = 0xF0;
    for (u32 i = 0; i < 8; i++)
        if (off >> i & 1)
            wr32(ram, radius(i), 0);
}

namespace {

T4R_THREAD_LOCAL SkeletonStarts::Then s_then = SkeletonStarts::kWhole;

// The bones of a rig at rest, as they came out last time: the same for a whole fight, and wanted four times each time a round is set up.
struct Rest {
    static constexpr u32 kBones = 0x100, kBone = 0x90, kMade = 0x80; // a bone's own matrix and its world's; its parent is behind them
    std::vector<u8> given, made, now, out;
    u32 sign = 0;
    u32 vf9[4] = {}, signs = 0; // signs: a bit for each two signs in vf9 at the start (the first turn takes them over) that they came out like this with

    // What they are made of. False: not a rig that can be kept (a bone under one further on, or one outside of it).
    bool gather(ByteSpan ram, u32 rig, u32 f) {
        const u32 bones = rd32(ram, rig + 0x18C), n = rd32(ram, rig + 0x178), extra = rd32(ram, rig + 0x17C);
        if (n == 0 || n > kBones || extra > kBones || 0x6F + extra > n || half(ram, f + 0x42) == 0x12 || half(ram, f + 0x48) == 0x25)
            return false;
        now.resize(28 * n + 16);
        const u32 head[4] = {n, extra};
        std::memcpy(now.data(), head, 16);
        sign = 1u << (vu0_vf9()[0] >> 31 | vu0_vf9()[2] >> 31 << 1);
        std::memcpy(now.data() + 16, ram.data() + rd32(ram, rig + 0x1A0), 12 * n);
        std::memcpy(now.data() + 16 + 12 * n, ram.data() + rd32(ram, rig + 0x1A4), 12 * n);
        for (u32 i = 0; i < n; i++) {
            const u32 parent = rd32(ram, bones + kBone * i + 0x80);
            const bool own = parent + 0x40 == f + 0xDD0 || parent + 0x40 == f + 0xE10; // the fighter's, which turn nothing here
            const u32 at = parent == 0 ? ~0u : own ? ~1u : parent - bones;
            if (parent != 0 && !own && (at % kBone != 0 || at / kBone >= i))
                return false;
            std::memcpy(now.data() + 16 + 24 * n + 4 * i, &at, 4);
        }
        return true;
    }
    bool known() const { return (signs & sign) != 0 && now == given; }
    void put(std::span<u8> ram, u32 rig) const {
        const u32 bones = rd32(ram, rig + 0x18C), worlds = rd32(ram, rig + 0x194), n = u32(made.size()) / (kMade + 0x40);
        for (u32 i = 0; i < n; i++)
            std::memcpy(ram.data() + bones + kBone * i, made.data() + kMade * i, kMade);
        std::memcpy(ram.data() + worlds, made.data() + kMade * n, 0x40 * n), binds_anew();
        std::copy_n(vf9, 4, vu0_vf9());
    }
    void keep(ByteSpan ram, u32 rig) {
        const u32 bones = rd32(ram, rig + 0x18C), n = rd32(ram, rig + 0x178);
        out.resize((kMade + 0x40) * n);
        for (u32 i = 0; i < n; i++)
            std::memcpy(out.data() + kMade * i, ram.data() + bones + kBone * i, kMade);
        std::memcpy(out.data() + kMade * n, ram.data() + rd32(ram, rig + 0x194), 0x40 * n);
        const bool same = now == given && out == made && std::equal(vf9, vf9 + 4, vu0_vf9());
        signs = same ? signs | sign : sign;
        std::copy_n(vu0_vf9(), 4, vf9);
        given.swap(now), made.swap(out);
    }
};
T4R_THREAD_LOCAL Rest s_rest[2];

} // namespace

SkeletonStarts::SkeletonStarts(Then then) { s_then = then; }
SkeletonStarts::~SkeletonStarts() { s_then = kWhole; }

static void skeleton_rest(std::span<u8> ram, StepCall call, u32 f) {
    const Out out{ram, call};
    const u32 rig = rd32(ram, f + 0xF08), bones = rd32(ram, rig + 0x18C);
    const s32 n = s32(rd32(ram, rig + 0x178));
    const u32 turns = rd32(ram, rig + 0x1A0), offsets = rd32(ram, rig + 0x1A4), worlds = rd32(ram, rig + 0x194);
    const auto local = [&](u32 bone, u32 i) { // a bone's own matrix, from the rig's rest pose
        out(0x18D9E0, {bone, turns + 12 * i});
        for (u32 k = 0; k < 3; k++)
            wr32(ram, bone + 0x30 + 4 * k, rd32(ram, offsets + 12 * i + 4 * k));
        wr32(ram, bone + 0x3C, kOne);
    };
    const auto world = [&](u32 bone) { out(0x1D57C0, {bone + 0x40, rd32(ram, bone + 0x80) + 0x40, bone}); };
    for (u32 i = 0; s32(i) < n; i++) {
        const u32 bone = bones + 0x90 * i;
        local(bone, i);
        if (i == 0x6F) { // two characters' parts, each under a bone further on
            if (half(ram, f + 0x42) == 0x12) {
                local(bone + 0x360, i + 6);
                world(bone + 0x360);
            } else if (half(ram, f + 0x48) == 0x25) {
                for (u32 k = 27; k < 31; k++) {
                    local(bone + 0x90 * k, i + k);
                    world(bone + 0x90 * k);
                }
            }
        }
        if (rd32(ram, bone + 0x80) == 0)
            out(0x1D59D8, {bone + 0x40, 0x40});
        else
            world(bone);
        out(0x1D5990, {worlds + 0x40 * i, bone + 0x40});
    }
    const s32 extra = s32(rd32(ram, rig + 0x17C));
    for (u32 i = 0; s32(i) < extra; i++)
        out(0x18D9E0, {rd32(ram, rig + 0x18C) + 0x3E70 + 0x90 * i, rd32(ram, rig + 0x1A0) + 0x534 + 12 * i});
    binds_anew();
}

static bool the_games_own(StepCall call) { return !exact_picture && call == hook_call_f && dispatch_unwatched(); }

// Up to the world's matrices, and what comes after them.
static void skeleton_start_first(std::span<u8> ram, StepCall call, u32 f) {
    const Out out{ram, call};
    const u32 rig = rd32(ram, f + 0xF08);
    const bool own = the_games_own(call);
    out(0x1D59D8, {f + 0xDD0});
    out(0x1D59D8, {f + 0xE10});
    Rest& rest = s_rest[rd16(ram, f + 0x3C) & 1];
    if (const bool keeps = own && rest.gather(ram, rig, f); keeps && rest.known()) {
        rest.put(ram, rig);
    } else {
        skeleton_rest(ram, call, f);
        if (keeps)
            rest.keep(ram, rig);
    }
    for (u32 k = 0; k < 3; k++)
        wr32(ram, f + 0x30 + 4 * k, 0);
    for (u32 a : {0x183AD0u, 0x183F18u, 0x258260u, 0x186810u, 0x18B410u})
        out(a, {f});
    wr32(ram, f + 0xDC0, 0);
    for (u32 k = 1; k < 4; k++)
        wr32(ram, f + 0xDB0 + 4 * k, rd32(ram, f + 0xDB0));
    out(0x18DE48, {u32(half(ram, f + 0x3C)), 1});
    out(0x193A90, {rig, 1});
}
static void skeleton_start_last(std::span<u8> ram, StepCall call, u32 f) {
    const Out out{ram, call};
    const u32 rig = rd32(ram, f + 0xF08);
    out(0x18DE48, {u32(half(ram, f + 0x3C)), 1});
    out(0x193A90, {rig, 1});
    for (u32 a : {0x247E70u, 0x247F48u, 0x246D60u, 0x248030u, 0x246E90u})
        out(a, {f});
}

void fighter_skeleton_start(std::span<u8> ram, StepCall call, u32 f) {
    const Out out{ram, call};
    const SkeletonStarts::Then then = the_games_own(call) ? s_then : SkeletonStarts::kWhole;
    skeleton_start_first(ram, call, f);
    if (then != SkeletonStarts::kAgain)
        out(0x182B08, {f});
    if (then == SkeletonStarts::kWhole)
        out(0x193800, {rd32(ram, f + 0xF08), f + 0x660});
    skeleton_start_last(ram, call, f);
}

bool skeletons_start_beside(std::span<u8> ram, u32 f0, u32 f1) {
    constexpr StepCall call = hook_call_f;
    if (!the_games_own(call) || !side().any())
        return false;
    skeleton_start_first(ram, call, f0), skeleton_start_first(ram, call, f1);
    const bool beside = second_pose_start(ram, f1, dispatch_sp(), call);
    const Out out{ram, call};
    out(0x182B08, {f0});
    if (beside)
        second_pose_over(ram), chains_over(); // the last of it reads them
    else
        out(0x182B08, {f1});
    for (const u32 f : {f0, f1})
        skeleton_start_last(ram, call, f), out(0x1A7180, {f, 1});
    return true;
}

void fighter_parts_find(std::span<u8> ram, u32 f) {
    const u32 rig = rd32(ram, f + 0xF08), motion = rd32(ram, f + 0xED8);
    const u32 names = rd32(ram, rig + 0x204 + 0xB0 * rd32(ram, rig + 0x1EC)) + 0xDE0; // {.., name} of 0x20 per extra bone
    const s32 n = s32(rd32(ram, rig + 0x17C));
    const u32 id = u32(half(ram, f + 0x3C)), bones = rd32(ram, rig + 0x18C);
    const u32 slots = 0x2DB2E8 + 0x30 * id, found = 0x357BD8 + 4 * id;
    wr32(ram, f + 0xEDC, 0);
    wr16(ram, f + 0xEE2, 0);
    wr32(ram, found, 0);
    wr32(ram, 0x357BE0 + 4 * id, kOne);
    const auto index = [&](u32 name) {
        for (s32 i = 0; i < n; i++)
            if (rd32(ram, names + 0x20 * u32(i) + 0x1C) == name)
                return i;
        return -1;
    };
    const auto slot = [&](u32 k, u32 name, u32 other) {
        const s32 i = index(name);
        wr32(ram, slots + 4 * k, bones + (i < 0 ? other : 0x3E70 + 0x90 * u32(i)));
    };
    const s32 body = half(ram, f + 0x48);
    if (const s32 c = half(ram, f + 0x42); c == 4 || c == 0x12) {
        for (u32 k = 0; k < 3; k++)
            slot(k, rd16(ram, 0x357448 + 2 * k), 0x6C0);
    } else if (body == 0x1C || body == 0x1E) {
        for (u32 k = 0; k < 12; k++)
            slot(k, 1000 + k, k < 6 ? 0x990 : 0xBD0);
    }
    const u32 count = rd16(ram, motion + 4);
    if (count == 0 || (body != 0x25 && body != 0x10) || count >= 11)
        return;
    const u32 ids = motion + 8 + 4 * u32(rd16(ram, motion + 2)) + 2 * count;
    for (u32 k = 0; k < count; k++) {
        const s32 i = index(rd16(ram, ids + 2 * k) + 0x3E9u);
        wr32(ram, 0x1D437B0 + 0x28 * id + 4 * k, i < 0 ? 0 : u32(i) + 0x6F);
        if (i >= 0)
            wr32(ram, found, rd32(ram, found) + 1);
    }
}

void feet_start(std::span<u8> ram, StepCall call, u32 f) {
    const Out out{ram, call};
    const u32 id = u32(half(ram, f + 0x3C)), bones = rd32(ram, rd32(ram, f + 0xF08) + 0x18C);
    out(0x1866D8, {f});
    wr32(ram, 0x357400, 1);
    for (u32 i = 0; i < 7; i++) {
        const u32 row = 0x1CE6630 + 0x310 * id + 0x70 * i;
        for (u32 k = 0; k < 4; k++) {
            for (u32 at : {0u, 0x10u, 0x20u, 0x30u, 0x50u})
                wr32(ram, row + at + 4 * k, 0);
            wr32(ram, row + 0x40 + 4 * k, rd32(ram, 0x35740C));
        }
        wr32(ram, row + 0x60, rd32(ram, 0x357410));
    }
    for (u32 at : {0xE00u, 0xE40u}) {
        wr32(ram, f + at, rd32(ram, f));
        wr32(ram, f + at + 8, rd32(ram, f + 8));
    }
    const u32 floor = out(0x189D18, {f + 0xE40});
    const u32 ground = 0x1CE6C50 + 0x14 * id;
    wr32(ram, ground, floor);
    const F y = real(ram, f + 4) + F::raw(floor) + real(ram, 0x355B10);
    put(ram, f + 0xE04, y);
    put(ram, f + 0xE44, y);
    for (u32 i = 0; i < 7; i++) {
        const u32 row = 0x1CE6DA0 + 0x54 * id + 12 * i;
        wr32(ram, row, 0);
        wr32(ram, row + 4, floor);
        wr32(ram, row + 8, floor);
    }
    wr32(ram, 0x357B00 + 4 * id, 0);
    for (u32 k = 1; k < 4; k++)
        wr32(ram, ground + 4 * k, 0);
    wr32(ram, ground + 0x10, floor);
    static constexpr u32 kLengths[5] = {0x8A0, 0x930, 0x420, 0x4B0, 0x1E0};
    for (u32 k = 0; k < 5; k++)
        wr32(ram, 0x2D8270 + 0x14 * id + 4 * k, rd32(ram, bones + kLengths[k]));
    for (u32 k = 0; k < 4; k++) {
        wr32(ram, 0x1CE6D60 + 0x10 * id + 4 * k, 0);
        wr32(ram, 0x1CE6D80 + 0x10 * id + 4 * k, 0);
    }
    // The feet's sizes, shares of a bone's length that three characters have of their own.
    const F length = real(ram, bones + 0xC98);
    u32 side = 0x355B14, back = 0, front = 0x355B30;
    switch (half(ram, f + 0x42)) {
    case 3: side = 0x355B18, back = 0x355B1C, front = 0x355B1C; break;
    case 4: side = 0x355B2C; break;
    case 0xB: side = 0x355B20, back = 0x355B24, front = 0x355B28; break;
    default: break;
    }
    const u32 size = 0x1CE6E50 + 0x10 * id;
    put(ram, size, length * real(ram, side));
    wr32(ram, size + 4, 0);
    put(ram, size + 8, length * (back ? real(ram, back) : F(0.5f)));
    wr32(ram, size + 0xC, kOne);
    put(ram, 0x357B20 + 4 * id, length * real(ram, front));
}

void head_aim_start(std::span<u8> ram, StepCall call, u32 f) {
    const u32 id = u32(half(ram, f + 0x3C));
    wr32(ram, 0x1D42760 + 8 * id, rd32(ram, 0x355C10));
    wr32(ram, 0x1D42764 + 8 * id, rd32(ram, 0x355C14));
    for (u32 at = 0x357B28; at <= 0x357BA0; at += 8)
        if (at != 0x357B60)
            wr32(ram, at + 4 * id, 0);
    wr32(ram, 0x357BA8, 0);
    const s32 c = half(ram, f + 0x40);
    wr32(ram, 0x357B60 + 4 * id, rd32(ram, c == 5 || c == 7 || c == 0x10 ? 0x355C18 : 0x355C1C));
    const F yaw = num(half(ram, f + 0x7E)) * real(ram, 0x355C20);
    wr32(ram, f + 0x78, Out{ram, call}(0x251940, {}, {(real(ram, 0x357B70 + 4 * id) + yaw).bits}));
}

// ---- the trails of the hands and feet --------------------------------------------------------------------

void trail_set_start(std::span<u8> ram, StepCall call, u32 to, u32 f) {
    const u32 id = u32(half(ram, f + 0x3C)), bones = rd32(ram, rd32(ram, f + 0xF08) + 0x18C);
    // Per body: its trails' names and the bones that carry them.
    struct Set {
        u32 n;
        u32 names[4], bone[4];
    };
    constexpr u32 kHandL = 0x3840, kHandR = 0x3D50, kKneeL = 0x2250, kKneeR = 0x2AC0, kArmL = 0x3F0, kArmR = 0x630;
    Set s{2, {0x16, 0x17}, {kKneeR, kKneeL}};
    switch (rd16(ram, f + 0x48)) {
    case 0x10: s = {2, {0, 1}, {kHandR, kHandL}}; break;
    case 0x11: s = {2, {2, 3}, {kHandR, kHandL}}; break;
    case 0x48: s = {half(ram, f + 0x2C8) != 0 ? 2u : 4u, {4, 5, 8, 9}, {kHandR, kHandL, kKneeR, kKneeL}}; break;
    case 0x49: s = {4, {6, 7, 10, 11}, {kHandR, kHandL, kKneeR, kKneeL}}; break;
    case 0x1D: s = {2, {0xC, 0xD}, {kArmR, kArmL}}; break;
    case 0x2D: s = {2, {0x14, 0x15}, {kArmR, kArmL}}; break;
    case 0x1C: { // six, four of them on parts found by name
        const u32 parts = 0x2DB2E8 + 0x30 * id;
        for (u32 k = 0; k < 6; k++)
            wr32(ram, to + 0x24 + 4 * k, 0xC + k);
        wr32(ram, to + 0x3C, bones + kArmR);
        wr32(ram, to + 0x40, bones + kArmL);
        for (u32 k = 0; k < 4; k++)
            wr32(ram, to + 0x44 + 4 * k, rd32(ram, parts + 0x28 - 0xC * k));
        s.n = 6;
        break;
    }
    default: break;
    }
    if (s.n != 6) {
        const u32 written = s.bone[2] ? 4 : 2;
        for (u32 k = 0; k < written; k++) {
            wr32(ram, to + 0x24 + 4 * k, s.names[k]);
            wr32(ram, to + 0x3C + 4 * k, bones + s.bone[k]);
        }
    }
    wr32(ram, to, s.n);
    wr32(ram, to + 0x1C, 1);
    wr32(ram, to + 0x14, 1);
    wr32(ram, to + 0x18, 0);
    Out{ram, call}(0x245610, {to + 4, 0x1CE06B0 + 0x600 * id, 0x1CE12B0 + 0x180 * id, 0, s.n});
}

void trail_start(std::span<u8> ram, StepCall call, u32 f) {
    const u32 set = 0x2D5530 + 0x54 * u32(half(ram, f + 0x3C));
    Out{ram, call}(0x245CB0, {set, f});
    wr32(ram, set + 0x20, 1);
}

void trails_start(std::span<u8> ram, StepCall call, u32 f0, u32 f1) {
    for (u32 i = 0; i < 2; i++) {
        const u32 set = 0x2D5530 + 0x54 * i;
        Out{ram, call}(0x245CB0, {set, i ? f1 : f0});
        wr32(ram, set + 0x20, 1);
    }
}

// ---- the first poses, sampled once -----------------------------------------------------------------------

// The original samples all of them here, some thousand in one frame. A pose hangs on nothing but its motion, its frame and the motion's
// mode (at a whole frame the fighter's state makes no difference), so here each gets a mark, with the mode, and is sampled when it is first
// read. The mark stands in the pose's first word, which is a 16-bit number made a float: never this.
constexpr u32 kPoseWaits = 0x7FC0DEA0;

namespace {
// The table's motions that somebody has begun, how far first_poses_some has come in each, and how many poses were sampled since it was last there.
struct Ahead {
    u64 begun = 0; // a bit each: the table has 0x40 at most
    u16 next[64] = {}, left[64] = {}; // of its poses: on from the one that was read last, and round
    u32 sampled = 0;
};
T4R_THREAD_LOCAL Ahead s_ahead;
} // namespace

void first_poses_cache(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kDone = 0x357460, kCount = 0x357464, kTable = 0x357BF8;
    const s32 n = s32(out(0x1B9DF8));
    if (rd32(ram, kDone) != 0)
        return;
    wr32(ram, kDone, 1);
    s_ahead = {};
    if (n == 0)
        return;
    const u32 room = (out(0x213F18, {2}) - 0xC800) & ~3u;
    if (room < 0x370)
        return;
    const u32 at = out(0x213E70, {2, room, 0x50000, 4});
    wr32(ram, kTable, at);
    if (at == 0)
        return;
    u32 to = at + 0x200;
    const auto left = [&] { return s32(rd32(ram, kCount)) < 0x40; };
    u32 f = out(0x1B9E08, {0});
    for (s32 i = 0; i < n && left(); i++, f += kFighterSize)
        to = out(0x259798, {to, at + room, rd32(ram, f + 0xBC), f});
    f = out(0x1B9E08, {0});
    for (s32 i = 0; i < n; i++, f += kFighterSize) {
        const u32 moves = rd32(ram, f + 0x54);
        for (s32 k = 0; k < s32(rd32(ram, moves + 0x120)) && left(); k++)
            to = out(0x259798, {to, at + room, rd32(ram, moves + 0x11C) + 0x34 * u32(k), f});
    }
}

u32 first_poses_add(std::span<u8> ram, StepCall call, u32 to, u32 end, u32 record, u32 f) {
    constexpr u32 kCount = 0x357464, kTable = 0x357BF8;
    const u32 table = rd32(ram, kTable), motion = rd32(ram, record), frames = ram[record + 0x1C];
    const s32 n = s32(rd32(ram, kCount));
    for (s32 i = 0; i < n; i++)
        if (rd32(ram, table + 8 * u32(i)) == motion)
            return to;
    const u32 at = (to + 15) & ~15u;
    if (at + 0x170 * frames + 0xC >= end)
        return to;
    wr32(ram, table + 8 * u32(n), motion);
    wr32(ram, table + 8 * u32(n) + 4, at + 0xC);
    wr32(ram, at + 0xC, frames);
    to = at + 0x10;
    for (u32 i = 0; i < frames; i++, to += 0x170)
        wr32(ram, to, kPoseWaits | rd32(ram, record + 0x28) >> 31);
    wr32(ram, kCount, rd32(ram, kCount) + 1);
    return to;
}

void first_pose(std::span<u8> ram, StepCall call, u32 motion, u32 first, u32 i) {
    const u32 to = first + 0x170 * i, mark = rd32(ram, to);
    if ((mark & ~1u) != kPoseWaits)
        return;
    s_ahead.sampled++, Out{ram, call}(0x1852E0, {motion, to, fighter(ram, 0), mark & 1}, {num(s32(i)).bits});
    const u32 table = rd32(ram, 0x357BF8), n = std::min(rd32(ram, 0x357464), 64u);
    for (u32 k = 0; k < n; k++)
        if (rd32(ram, table + 8 * k + 4) + 4 == first)
            s_ahead.begun |= u64(1) << k, s_ahead.next[k] = u16(i + 1), s_ahead.left[k] = u16(rd32(ram, first - 4));
}

// Half of the table and more is never read, and who begins a motion goes on through it: so only the rest of those that were begun.
void first_poses_some(std::span<u8> ram, StepCall call, u32 most) {
    Ahead& a = s_ahead;
    const u32 table = rd32(ram, 0x357BF8);
    for (u64 left = a.begun; left && a.sampled < most; left &= left - 1) {
        const u32 k = u32(std::countr_zero(left)), at = rd32(ram, table + 8 * k + 4), frames = rd32(ram, at);
        while (a.sampled < most && a.left[k]) {
            const u32 i = a.next[k] < frames ? a.next[k] : 0, others = a.left[k] - 1u;
            first_pose(ram, call, rd32(ram, table + 8 * k), at + 4, i);
            a.next[k] = u16(i + 1), a.left[k] = u16(others);
        }
        if (!a.left[k])
            a.begun &= ~(u64(1) << k); // no pose of it waits any more
    }
    a.sampled = 0;
}

void first_poses_finish(std::span<u8> ram, StepCall call) {
    const u32 table = rd32(ram, 0x357BF8), n = rd32(ram, 0x357464);
    for (u32 k = 0; k < n; k++) {
        const u32 motion = rd32(ram, table + 8 * k), at = rd32(ram, table + 8 * k + 4);
        for (u32 i = 0; i < rd32(ram, at); i++)
            first_pose(ram, call, motion, at + 4, i);
    }
}

void motion_pose_world(std::span<u8> ram, StepCall call, u32 f, u32 t) {
    const Out out{ram, call};
    constexpr u32 kPose = 0x2D9020, kBones = 0x1D40EA0;
    out(0x1852E0, {rd32(ram, rd32(ram, f + 0xBC)), kPose, f, 1}, {t});
    out(0x182CC8, {kPose, f});
    wr32(ram, kBones + 0x80, f + 0xDD0);
    const u32 bones = rd32(ram, rd32(ram, f + 0xF08) + 0x18C);
    for (u32 i = 0; i < 22; i++)
        for (u32 k = 0; k < 4; k++)
            wr32(ram, kBones + 0x30 + 0x90 * i + 4 * k, rd32(ram, bones + 0x90 * i + 0x30 + 4 * k));
    const auto p = [&](u32 at) { return real(ram, kPose + at); };
    put(ram, kBones + 0x30, p(0) + p(0x10));
    put(ram, kBones + 0x34, p(4) + p(0x14) - real(ram, f + 0xE04));
    put(ram, kBones + 0x38, F::raw(p(8).bits ^ 0x80000000u) - p(0x18));
    wr32(ram, kBones + 0x3C, kOne);
    out(0x182D28, {rd16(ram, f + 0x3E), f, kPose, kBones});
    out(0x182A28, {f, kBones});
}

void scene_push(std::span<u8> ram, StepCall, u32 body, u32 point, u32) {
    const u32 f = rd32(ram, body + 0xC0);
    wr8(ram, f + 0x19A, 1);
    for (u32 k = 0; k < 4; k++)
        wr32(ram, body + 0xF0 + 4 * k, k == 3 ? kOne : 0);
    const u32 state = rd32(ram, f + 0xF0C);
    const auto at = [&](u32 a, u32 k) { return real(ram, a + 4 * k); };
    const auto inverse_length = [](const F* v) {
        const u32 sum = ee::madd(ee::madd(ee::mul(v[0].bits, v[0].bits), v[1].bits, v[1].bits), v[2].bits, v[2].bits);
        return F::raw(ee::rsqrt(kOne, sum));
    };
    F x, z;
    if (rd32(ram, state + 0x10) != 0 && rd32(ram, state + 0xC) != 0 && rd32(ram, state) == 0) {
        const F share = real(ram, body + 0x10C);
        if (!(F() < share))
            return;
        const F v[3] = {at(body + 0x90, 0), at(body + 0x90, 1), at(body + 0x90, 2)};
        const F least = share * real(ram, 0x355D44);
        F by = ee::sqrt(F::raw(ee::madd(ee::mul(v[0].bits, v[0].bits), v[2].bits, v[2].bits))) * real(ram, 0x355D48);
        if (by < least)
            by = least;
        if (F(30.0f) < by)
            by = F(30.0f);
        const F inv = inverse_length(v);
        x = v[0] * inv * by;
        z = v[2] * inv * by;
    } else {
        if (rd16(ram, body + 0x114) == 0)
            return;
        // Away from the middle of the fighters, and along the body's own way.
        F away[3], way[3];
        for (u32 k = 0; k < 3; k++)
            away[k] = at(body + 0x30, k) - (at(fighter(ram, 0) + 0xE40, k) + at(fighter(ram, 1) + 0xE40, k)) * F(0.5f);
        const F inv = inverse_length(away);
        for (u32 k = 0; k < 3; k++)
            way[k] = at(body + 0x90, k) + away[k] * inv;
        const F inv2 = inverse_length(way);
        x = way[0] * inv2 * F(100.0f);
        z = way[2] * inv2 * F(100.0f);
    }
    put(ram, point, at(point, 0) + x);
    put(ram, point + 8, at(point, 2) + z);
}

// ---- the camera ------------------------------------------------------------------------------------------

void camera_round_start(std::span<u8> ram, StepCall call, u32 f0, u32 f1, u32) {
    const Out out{ram, call};
    u32 behind = 0;
    if (ram[0x2A8C21] == 1)
        behind = (kind(ram) == 7 && out(0x1AA0B0) != 0) || kind(ram) == 8;
    out(0x21E630, {0x2CA540});
    out(0x217088, {f0, f1, behind});
}

void camera_place_side(std::span<u8> ram, StepCall call, u32 f0, u32 f1, u32 behind, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kCamera = 0x2CA540;
    const u32 eye = sp, middle = sp + 0x10, a = sp + 0x20, b = sp + 0x30;
    out(0x21D770, {kCamera, a, f0});
    out(0x21D770, {kCamera, b, f1});
    u32 turn = out(0x21D9A0, {kCamera}, {(real(ram, b) - real(ram, a)).bits, (real(ram, b + 8) - real(ram, a + 8)).bits});
    if (behind != 0)
        turn += 0x8000;
    wr32(ram, 0x1CC98EC, turn);
    out(0x21E280, {kCamera, middle, f0, f1, 1, 1});
    turn &= 0xFFFF;
    const F angle = num(turn < 0x8000 ? s32(turn) : s32(turn) - 0x10000);
    for (u32 k = 0; k < 4; k++)
        wr32(ram, eye + 4 * k, rd32(ram, middle + 4 * k));
    const u32 yaw = (angle * real(ram, 0x355550)).bits;
    put(ram, eye, real(ram, eye) + F::raw(out(0x297B30, {}, {yaw})) * F(4000.0f));
    put(ram, eye + 8, real(ram, eye + 8) + F::raw(out(0x297988, {}, {yaw})) * F(4000.0f));
    wr32(ram, eye + 0xC, kOne);
    constexpr u32 kFifty = 0x42480000;
    out(0x2167D0, {}, {0x43480000});
    out(0x2167F0, {}, {rd32(ram, 0x35555C)});
    out(0x217000, {eye, middle}, {kFifty});
    out(0x2167A8, {eye, middle, 0}, {kFifty});
    wr32(ram, kCamera + 4, kind(ram) == 1 || kind(ram) == 10 ? 0 : 1);
    wr32(ram, 0x1CC98E4, rd32(ram, 0x355560));
    for (u32 at : {0x1CC98E8u, 0x1CC9908u, 0x1CC98F0u, 0x1CC98F4u, 0x1CC98F8u, 0x1CC9904u})
        wr32(ram, at, 0);
    out(0x2164F0, {f0, f1});
    out(0x2164F0, {f1, f0});
}

// ---- the computer players --------------------------------------------------------------------------------

namespace {
constexpr u32 kRecords = 0x361060, kRecordSize = 0x480, kRecord = 0x356178;

// How a record's player thinks: 0x78 bytes for a level (0 to 4) and a rank (0 to 7).
void level_write(std::span<u8> ram, u32 record, u32 from, u32 level, u32 rank) {
    for (u32 k = 0; k < 0x78; k += 4)
        wr32(ram, record + 0x334 + k, rd32(ram, from + k));
    wr32(ram, record + 0x3C4, level);
    wr32(ram, record + 0x3C8, rank);
    wr32(ram, record + 0x254, u32(std::max(half(ram, record + 0x36C), half(ram, record + 0x370))));
}
u32 level_table(ByteSpan, bool demo, u32 level, u32 rank) {
    return (demo ? 0x2B3958u : 0x2B2698u) + 0x3C0 * level + 0x78 * rank;
}
} // namespace

void computer_players_start(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const s32 n = out(0x25C028) ? s32(out(0x1B9DF8)) + 2 : 2;
    const auto weights = [&](u32 to, u32 c) {
        for (u32 k = 0; k < 3; k++)
            wr32(ram, to + 4 * k, rd32(ram, 0x2B4D08 + 12 * c + 4 * k));
    };
    for (u32 i = 0; s32(i) < n; i++) {
        const u32 w = kRecords + kRecordSize * i, self = fighter(ram, i);
        wr32(ram, kRecord, w);
        wr32(ram, w, i < 1 ? 0 : 1);
        wr16(ram, w + 4, u16(i));
        wr32(ram, 0x35617C, self);
        u32 other = fighter(ram, i < 1 ? 1 : 0);
        if (out(0x25C028) != 0 && rd32(ram, self + 0x4C) == 6)
            other = fighter(ram, ram[fighter(ram, 0) + 0x19D] != 0 ? 1 : 0);
        wr32(ram, 0x356180, other);
        wr16(ram, w + 8, 0);
        wr16(ram, w + 6, 0);
        wr32(ram, w + 0x38, rd32(ram, self + 0x6BC));
        for (u32 k : {0x0Fu, 0x1Au, 0x31u, 0x19u, 0x11u, 0x1Fu, 0x18u, 0x17u, 0x1Cu, 0x16u, 0x32u, 0xC4u, 0x25u, 0xACu, 0x47u})
            wr32(ram, w + 4 * k, 0xFFFFFFFF);
        for (u32 k : {0x10u, 0x13u, 0x1Bu, 0x12u, 0x20u, 0x40u, 0x14u, 0x0Du, 0x0Cu, 0x22u, 0x08u, 0x09u, 0xC5u, 0xC6u, 0x24u,
                      0x2Au, 0x29u, 0x49u, 0x4Au, 0x4Fu, 0x51u, 0x52u, 0x83u, 0x85u, 0x86u, 0x87u, 0x92u, 0x94u, 0x3Du, 0x3Eu,
                      0x48u, 0x96u, 0x99u, 0x9Au, 0x9Bu, 0x9Cu, 0x9Du, 0x03u, 0x27u, 0x28u, 0x26u, 0xADu, 0x9Fu, 0xA0u, 0xA1u,
                      0x3Cu, 0x37u, 0x36u, 0x39u, 0x38u, 0x3Au, 0x3Bu})
            wr32(ram, w + 4 * k, 0);
        for (u32 k = 0; k < 20; k++)
            wr32(ram, w + 4 * (0xB0 + k), 0);
        out(0x1C2D60);
        weights(w + 4 * 0xEB, i < 2 ? u32(half(ram, self + 0x42)) : 0);
        weights(w + 4 * 0xEE, u32(half(ram, other + 0x42)));
        wr32(ram, w + 4 * 0x2B, out(0x1D3DE8, {1, i < 2 ? u32(half(ram, fighter(ram, 1 - i) + 0x40)) : 0}));
        wr32(ram, w + 4 * 0x2C, out(0x1D3DE8, {0, u32(half(ram, self + 0x40))}));
        const s32 wait = half(ram, w + 0x33E) * s32(out(0x20E038, {0x80}));
        wr32(ram, w + 0x8C, u32((wait < 0 ? wait + 0xFF : wait) >> 8) + 60);
        wr32(ram, w + 0x54, out(0x20E038, {0x30}) + 50);
        for (u32 k = 0; k < 0xB4; k++)
            wr16(ram, 0x365CE0 + 12 * k, 0xFFFF);
        for (u32 k = 0; k < 20; k++)
            wr32(ram, w + 0x430 + 4 * k, 0xFFFFFFFF);
    }
}

void computer_level_start(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 mode = kind(ram), stage = rd32(ram, kG + 0x30);
    const auto chosen = [&] { return out(0x197B18); };
    u32 level = 0, rank = 0;
    if (out(0x25C028) != 0) { // Tekken Force: both by the chosen difficulty and how far the player is
        const u32 at = 16 * std::min(chosen(), 4u) + 4 * std::min(stage, 3u);
        level = rd32(ram, 0x30BF20 + at);
        rank = rd32(ram, 0x30BF70 + at);
    } else if (mode == 6) { // Survival: by the wins, {up to, level, first rank, last rank}
        const s32 n = s32(rd32(ram, 0x356170));
        for (s32 i = 0; i < n; i++) {
            const u32 row = 0x2B4C18 + 8 * u32(i);
            if (rd16(ram, row) < rd32(ram, kG + 0x50))
                continue;
            const u32 own = rd16(ram, row + 2);
            level = (out(0x20E038, {0xFF}) & 1) != 0 || own == 0 ? own : 1;
            const u32 first = rd16(ram, row + 4);
            rank = first + out(0x20E038, {rd16(ram, row + 6) - (first - 1)});
            break;
        }
    } else if (mode == 5) {
        level = 1;
        rank = stage;
    } else {
        level = chosen();
        rank = rd32(ram, kG + (mode == 4 ? 0x44 : 0x30));
    }
    level = std::min(level, 4u);
    rank = std::min(rank, 7u);
    const u32 from = mode == 1 || mode == 10 ? 0x2B4C90 : level_table(ram, out(0x25C028) != 0, level, rank);
    level_write(ram, rd32(ram, kRecord), from, level, rank);
}

void computer_level_set(std::span<u8> ram, StepCall call, u32 f, s32 level, s32 rank) {
    level = std::min(level, 4);
    rank = std::min(rank, 7);
    const u32 record = kRecords + kRecordSize * std::min(u32(rd16(ram, f + 0x3E)), 0x10u);
    wr32(ram, kRecord, record);
    level_write(ram, record, level_table(ram, Out{ram, call}(0x25C028) != 0, u32(level), u32(rank)), u32(level), u32(rank));
}

// ---- beside the fight ------------------------------------------------------------------------------------

void move_names_draw(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kShown = 0x2AE63C, kSelect = 0x100;
    const u32 p0 = fighter(ram, 0), p1 = fighter(ram, 1);
    const bool pressed = (ram[p0 + 0x19D] == 0 && (rd32(ram, 0x356028) & kSelect) != 0) ||
                         (ram[p1 + 0x19D] == 0 && (rd32(ram, 0x35602C) & kSelect) != 0);
    const bool practice = kind(ram) == 7;
    const auto state = [&] { return out(0x1BB590); };
    if (pressed && !practice && state() != 9 && state() != 10 && state() != 0x1C) {
        wr32(ram, kShown, rd32(ram, kShown) ^ 1);
        const bool on = rd32(ram, kShown) != 0;
        out(0x2248A0, {8, 0, 0x100});
        if (!on)
            out(0x1AA9F0);
    }
    if (practice) {
        if (out(0x1AC448) == 0)
            return;
    } else if (state() == 0x15 || state() == 0x11 || rd32(ram, kShown) == 0) {
        return;
    }
    out(0x22BAF8, {0x3560B8, 6, 7});
    for (u32 i = 0; i < 2; i++) {
        if (ram[fighter(ram, i) + 0x19D] != 0 && !(kind(ram) == 7 && (out(0x1AC2D8) == 2 || out(0x1AC2E8) == 10)))
            continue;
        for (u32 k = 0; k < 8; k++) { // {frames left, name}
            const u32 slot = 0x2AE944 + 0x40 * i + 8 * k;
            const s32 left = s32(rd32(ram, slot));
            if (left <= 0)
                continue;
            const u32 name = rd32(ram, rd32(ram, slot + 4) + 4);
            const u32 x = i == 0 ? 0x32 : 0x24E - out(0x22C2B0, {6, name});
            wr32(ram, slot, u32(left - 1));
            const s32 alpha = std::min((left - 1) * 0xFE / 0x78, 0x7F);
            out(0x22BAF8, {0x30A328, u32(alpha), x, u32(0x148 - (0x78 - left) / 2), name});
        }
    }
}

void pause_menu_tick(std::span<u8> ram, StepCall call, u32 first, u32 paused) {
    const Out out{ram, call};
    constexpr u32 kAsk = 0x3560AC, kFade = 0x3580D4, kLine = 0x3580D8, kYes = 0x3580DC, kLevel = 0x3577E8;
    constexpr u32 kUp = 0x1000, kRight = 0x2000, kDown = 0x4000, kLeft = 0x8000, kButtons = 0xF0;
    const bool ready = out(0x201A88, {0x6B}) != 0;
    const auto ask = [&](u32 on) {
        wr32(ram, kAsk, on);
        out(0x270078, {on});
    };
    const auto yes = [&](u32 on) {
        out(0x270080, {on});
        wr32(ram, kYes, on);
    };
    const auto sound = [&](u32 id) { out(0x2248A0, {id, 0, 0x100}); };
    if (first != 0) {
        for (u32 at : {kAsk, kFade, kYes})
            wr32(ram, at, 0);
        out(0x270080, {0});
        out(0x270078, {0});
    }
    s32 line = s32(rd32(ram, kLine));
    if (paused == 0) {
        if (s32(rd32(ram, kFade)) < 1)
            return;
        wr32(ram, kFade, rd32(ram, kFade) - 1);
    } else {
        if (!ready)
            return;
        if (s32(rd32(ram, kFade)) < 0x10)
            wr32(ram, kFade, rd32(ram, kFade) + 1);
    }
    const u32 p0 = fighter(ram, 0), p1 = fighter(ram, 1), mode = kind(ram);
    const bool cpu0 = ram[p0 + 0x19D] != 0, cpu1 = ram[p1 + 0x19D] != 0;
    // The menus: 0 with the difficulty's line, 1 Practice's (Tekken Force's kind), 2 without it.
    const u32 menu = mode == 9 ? 1 : (!cpu0 && !cpu1) || mode == 6 || mode == 8 || mode == 5 ? 2 : 0;
    out(0x2700B0, {menu});
    if (paused == 0)
        return;
    u32 player = p0, now, held;
    if (!cpu0 && !cpu1) {
        now = rd32(ram, 0x356054);
        held = rd32(ram, 0x356058);
    } else if (cpu0 && !cpu1) {
        player = p1;
        now = rd32(ram, 0x35602C);
        held = rd32(ram, 0x356034);
    } else {
        now = rd32(ram, 0x356028);
        held = rd32(ram, 0x356030);
    }
    u32 moves = now | held;
    const s32 lines = menu == 2 ? 4 : 5;
    if (first != 0 && line == lines - 1)
        line = 0;
    const auto close = [&] {
        ask(0);
        wr32(ram, kYes, 0);
        out(0x270080, {0});
    };
    // Resume, the command list, the difficulty, restart, quit; without the lines a menu lacks.
    enum { resume, commands, level, restart, reset, quit, nothing } item = nothing;
    if (line >= 0 && line < lines) {
        static constexpr decltype(item) kItems[3][5] = {{resume, commands, level, restart, quit},
                                                        {resume, reset, commands, restart, quit},
                                                        {resume, commands, restart, quit, nothing}};
        item = kItems[menu][line];
    }
    switch (item) {
    case resume:
        close();
        if (now & kButtons) {
            sound(8);
            out(0x1A8FF0, {2});
        }
        break;
    case reset:
        if (now & kButtons) {
            wr32(ram, 0x3580C4, 1);
            out(0x272990, {1});
            sound(8);
        }
        break;
    case commands:
        if (now & kButtons) {
            sound(8);
            out(0x1AA758);
            out(0x24A690, {u32(half(ram, player + 0x3C)), 0});
            out(0x1A9008, {1, u32(half(ram, player + 0x3E))});
        }
        break;
    case level: {
        if (rd32(ram, 0x3560B0) == 0) {
            wr32(ram, kLevel, out(0x1E21F0));
            wr32(ram, 0x3560B0, 1);
        }
        s32 v = s32(out(0x1E21F0));
        if (moves & kLeft)
            v--;
        else if (moves & kRight)
            v++;
        v = v < 0 ? v + 5 : v > 4 ? v - 5 : v;
        wr32(ram, kLevel, u32(v));
        out(0x197B08, {u32(v)});
        out(0x1E21B0, {u32(v)});
        if (moves & (kLeft | kRight)) {
            sound(8);
            out(0x1E2138, {u32(v) & 0xFF});
            for (u32 i = 0; i < 2; i++)
                out(0x1D36B8, {fighter(ram, i), rd32(ram, kLevel), rd32(ram, kG + 0x30)});
        }
        break;
    }
    case restart:
        close();
        if (now & kButtons) {
            if (menu == 2)
                sound(8);
            out(0x272990, {1});
            if (menu != 2) {
                wr32(ram, 0x3580C0, 1);
                sound(8);
            }
            out(0x1A9030, {1});
        }
        break;
    case quit:
        if (rd32(ram, kAsk) == 0) {
            if (now & kButtons) {
                ask(1);
                sound(0xB);
            }
            break;
        }
        if ((now & kRight) != 0 && rd32(ram, kYes) == 1) {
            yes(0);
            sound(0xB);
        }
        if ((now & kLeft) != 0 && rd32(ram, kYes) == 0) {
            yes(1);
            sound(0xB);
        }
        if (now & kButtons) {
            ask(0);
            if (rd32(ram, kYes) == 0) {
                sound(0xB);
            } else {
                sound(8);
                out(0x1DDE98);
            }
        }
        break;
    case nothing: break;
    }
    if (moves & kUp)
        line--;
    else if (moves & kDown)
        line++;
    line = line < 0 ? line + lines : line >= lines ? line - lines : line;
    out(0x270270, {u32(line) & 0xFF});
    if (moves & (kUp | kDown)) {
        wr32(ram, kYes, 0);
        sound(0xB);
    }
    wr32(ram, kLine, u32(line));
}

void pause_line_set(std::span<u8> ram, u8 line) {
    const u8 was = ram[0x1E346BE];
    ram[0x1E346BF] = was;
    ram[0x1E346BE] = line;
    ram[0x1E346BD] = was != line;
}

// ---- the stage's sounds, by where the camera is ----------------------------------------------------------

void stage_sound_levels(std::span<u8> ram, StepCall call, u32 near_, u32 far_, u32 at, u32 left, u32 right, u32 sp) {
    const Out out{ram, call};
    const u32 v = sp, m = sp + 0x10;
    const F span = F::raw(far_) - F::raw(near_), one(1.0f), two(2.0f), zero;
    wr32(ram, at + 0xC, kOne);
    out(0x1D5990, {m, out(0x216640, {0})});
    out(0x1D5750, {v, m, at});
    const F x = real(ram, v), y = real(ram, v + 4), z = real(ram, v + 8);
    F far_by = ee::sqrt(x * x + y * y + z * z) - F::raw(near_);
    wr32(ram, v + 4, 0);
    if (z < zero)
        put(ram, v + 8, z * real(ram, 0x3557B8));
    if (far_by < zero)
        far_by = zero;
    else if (span < far_by || span.bits == far_by.bits)
        far_by = span;
    const F loud = (span - far_by) / span;
    out(0x1D4E90, {v, v});
    const F side = one - F::raw(out(0x1D4F78, {0x2CBF10, v}) & 0x7FFFFFFFu) + one, rest = two - side;
    const bool on_left = real(ram, v) < zero;
    put(ram, left, (on_left ? side : rest) * loud * F(0.5f));
    put(ram, right, (on_left ? rest : side) * loud * F(0.5f));
}

void stage_sound_near(std::span<u8> ram, StepCall call, u32 at, u32 near_, u32 far_, u32 sp) {
    const Out out{ram, call};
    out(0x221778, {at + 0x10, sp, sp + 4}, {near_, far_});
    out(0x2246E8, {rd16(ram, at + 4)}, {rd32(ram, sp), rd32(ram, sp + 4)});
}

void stage_sound_again(std::span<u8> ram, StepCall call, u32 at) {
    const Out out{ram, call};
    if (rd32(ram, 0x1CC9CB4) != 0 || s32(rd32(ram, at + 0x30)) >= 1 || rd32(ram, out(0x2155C0)) == 1)
        return;
    out(0x224758, {rd16(ram, at + 4), 0, 0x207, 0}, {kOne, kOne});
    wr32(ram, at + 0x30, 0x960);
}

void stage_sounds_wait(std::span<u8> ram, StepCall call) {
    for (u32 i = 0; i < 6; i++) {
        const u32 slot = 0x1CC9CC8 + 0x10 * i;
        if (rd32(ram, slot) == 0)
            Out{ram, call}(0x224758, {u32(half(ram, slot + 4)), 0, 0x207, 0}, {rd32(ram, slot + 8), rd32(ram, slot + 0xC)});
        if (const s32 left = s32(rd32(ram, slot)); left > -1)
            wr32(ram, slot, u32(left - 1));
    }
}

} // namespace t4r::fight
