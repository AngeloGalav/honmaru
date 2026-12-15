// The head and eye aim and the arm pose, the original's 0x18B5E8(f) (J5), ported from the facts in
// docs/specs/head_aim.md. Every float step goes through t4r::ee in the original's operand order, so
// the results match the interpreter bit for bit. The scratch sits at the original's frame offsets:
// the track flag at sp+0x178 is carried in the stack from the previous frame's call when the game
// is not paused, so the port must read and leave it at the same address.

#include "fight/headaim.h"

#include "base/ee_float.h"
#include "fight/skeleton.h"
#include "fight/vec4.h"
#include "fight/yaw.h"
#include "sdk/atan2.h"
#include "sdk/vu0.h"

namespace t4r::fight {

using namespace vec;

namespace {

// The original's frame (the 0x270 bytes below the caller's $sp).
constexpr u32 kTgt = 0x00;   // the arm target (the second flag block)
constexpr u32 kHead = 0x10;  // the stage 1 target
constexpr u32 kHead2 = 0x20; // the stage 2 target, and the prologue's opponent head point
constexpr u32 kEye = 0x30;   // the head point
constexpr u32 kMat = 0x40;   // scratch matrix (a copy of a bone matrix)
constexpr u32 kEyeRow = 0x70; // row 3 of kMat: the eye
constexpr u32 kV80 = 0x80;
constexpr u32 kM90 = 0x90;
constexpr u32 kQ = 0xA0;
constexpr u32 kMB = 0xB0;
constexpr u32 kD = 0xD0;
constexpr u32 kAxis = 0xF0; // (0, -1, 0, 0)
constexpr u32 kQ100 = 0x100;
constexpr u32 kQ110 = 0x110;
constexpr u32 kV120 = 0x120;
constexpr u32 kM130 = 0x130;
constexpr u32 kF = 0x170;
constexpr u32 kSlot = 0x174;
constexpr u32 kTrack = 0x178; // the track flag (carried in the stack between frames)
constexpr u32 kSec = 0x17C;   // the second flag, or the &0x357B98[slot] pointer when not paused
constexpr u32 kPause = 0x180;
constexpr u32 kB1B0 = 0x184;  // fp + 0x1B0
constexpr u32 kM240 = 0x190;  // fp + 0x240
constexpr u32 kFlag = 0x198;  // the track flag copy (the stage 1 snap gate)
constexpr u32 kM280 = 0x19C;  // fp + 0x280
constexpr u32 kM1F0 = 0x1A8;  // fp + 0x1F0

// The per-slot state at 0x357B28 (stride 4).
constexpr u32 kCd = 0x357B28; // the stage countdown
constexpr u32 k2Yaw = 0x357B30, k2Pitch = 0x357B38, k2Code = 0x357B40; // stage 2 stored
constexpr u32 k1Yaw = 0x357B48, k1Pitch = 0x357B50, k1Code = 0x357B58; // stage 1 stored
constexpr u32 kSpin = 0x357B60;    // the arm spin angle
constexpr u32 kSecCd = 0x357B68;   // the second flag countdown
constexpr u32 kArm = 0x357B70;     // the arm target angle
constexpr u32 kArmClamp = 0x357B78;
constexpr u32 kArmCode = 0x357B80;
constexpr u32 kYawDiff = 0x357B88, kYawNew = 0x357B90;
constexpr u32 kPitchDiff = 0x357B98, kPitchNew = 0x357BA0;
constexpr u32 kForce = 0x357BA8; // the global force, cleared at the exit
constexpr u32 kArmLim = 0x1D42760; // 8 a slot: the arm clamp pair (+0 the high, +4 the low)
constexpr u32 kIkLen = 0x2D8270;   // 0x14 a slot: the arm lengths (+0, +4)

// Constants (the 0x355C24.. table read through gp, and the inline ones).
constexpr u32 kOne = 0x3F800000, kNeg1 = 0xBF800000;
constexpr u32 k400 = 0x43C80000, k1000 = 0x447A0000;
constexpr u32 kRate = 0x3E000000;     // 0.125, the stage smoothing rate
constexpr u32 kArmRate = 0x3D800000;  // 0.0625, the arm rate with the second flag
constexpr u32 kArmRate0 = 0x3F000000; // 0.5, the arm rate without it
constexpr u32 kFlat = 0x3F3504F3;    // 0.7071
constexpr u32 kScale = 0x38C90FDB;   // 2*pi/65536
constexpr u32 kPio2 = 0x3FC90FDB;
constexpr u32 k160n = 0xC032B8C2, k160p = 0x4032B8C2; // +-160 degrees
constexpr u32 k40p = 0x3F32B8C2, k40n = 0xBF32B8C2;   // +-40 degrees
constexpr u32 kSnap = 0x3DB2B8C2;    // 5 degrees
constexpr u32 kPMin = 0xBF11361E, kPMax = 0x3E860A92; // the pitch clamp

// The original's 0x251940: wrap to [-pi, pi] (fmodf-based, so it runs in the interpreter).
u32 wrap_pi(const HeadAimHooks& h, std::span<u8> ram, u32 x) { return h.call(ram, 0x251940, nullptr, 0, &x, 1); }

// The direction code of a yaw: 2, 1 when the yaw is positive, then 4 below -160 or 3 above +160.
s32 dir_code(u32 yaw) {
    s32 code = 2;
    if (lt(0, yaw))
        code = 1;
    if (lt(yaw, k160n))
        code = 4;
    else if (lt(k160p, yaw))
        code = 3;
    return code;
}

// A direction-code store (0x18C520.., the arm's 0x18BE34..): a code below 3 is stored (the b's
// delay slot); a code of 3 or 4 only while the stored code is below 3 - the bnel is a likely
// branch, so its delay-slot store runs only when taken.
void store_code(std::span<u8> ram, u32 at, s32 code) {
    if (code < 3 || s32(rd32(ram, at)) < 3)
        wr32(ram, at, u32(code));
}

// The stage's stores: the yaw, the pitch and the code (0x18C51C..).
void store_dir(std::span<u8> ram, u32 s5, u32 yaw, u32 pitch, s32 code, u32 gy, u32 gp, u32 gc) {
    wr32(ram, gy + s5, yaw);
    wr32(ram, gp + s5, pitch);
    store_code(ram, gc + s5, code);
}

// The original's smoothing block: stored + d * r with d = v - stored and r = min(rate, 1) - or
// min(2*rate, 1) when the stored difference has the opposite sign of d and |d|*rate stays below
// the difference in absolute value.
u32 smooth(std::span<u8> ram, u32 v, u32 stored_at, u32 diff_at, u32 rate) {
    const u32 s = rd32(ram, stored_at), diff = rd32(ram, diff_at);
    const u32 d = ee::sub(v, s);
    u32 r = rate;
    if (lt(ee::mul(diff, d), 0) && lt(ee::mul(ee::abs(d), rate), ee::abs(diff)))
        r = ee::add(rate, rate);
    if (lt(kOne, r))
        r = kOne;
    return ee::add(s, ee::mul(d, r));
}

// One aim stage: the original's 0x18C0D0..0x18C54C (stage 1) and 0x18C59C..0x18CA7C (stage 2),
// which differ only in the target, the stored fields and the setter. The countdown selects the
// raw store (<= 0, no clamp, no smoothing, no setter) or the smoothed path.
void aim_stage(std::span<u8> ram, u32 S, s32 slot, u32 s5, u32 rate, bool force, u32 gate, u32 target,
               u32 gy, u32 gp, u32 gc, u32 setter, u32 bone, const HeadAimHooks& h) {
    // d = target - eye, into the bone's frame: sp+0x80 = d * transpose(M(sp+0x40)), w zeroed.
    store(ram, S + kD, sub4(load(ram, S + target), load(ram, S + kEyeRow)));
    store_m(ram, S + kM90, transpose(load_m(ram, S + kMat)));
    wr32(ram, S + 0xDC, 0);
    store(ram, S + kV80, vec_mat(load_m(ram, S + kM90), load(ram, S + kD)));
    const u32 vx = rd32(ram, S + kV80), vy = rd32(ram, S + kV80 + 4), vz = rd32(ram, S + kV80 + 8);
    const u32 yaw = sdk::atan2f(vz, vy);
    const u32 pitch = sdk::atan2f(ee::neg(vx), ee::sqrt(ee::add(ee::mul(vz, vz), ee::mul(vy, vy))));
    const s32 code = dir_code(yaw);
    if (s32(rd32(ram, kCd + s5)) <= 0) {
        store_dir(ram, s5, yaw, pitch, code, gy, gp, gc);
        return;
    }
    // The smoothed path. The 0x357B78 sign adjustment, then the flip: a new 3 with stored 4 or a
    // new 4 with stored 3 takes the stored yaw and pitch instead of recomputing the pitch.
    u32 y = yaw, p = pitch;
    if (rd32(ram, S + kSec) != 0) {
        const u32 b78 = rd32(ram, kArmClamp + s5);
        if (lt(ee::mul(b78, y), 0))
            y = ee::add(y, ee::sub(b78, rd32(ram, kArm + s5)));
    }
    const s32 stored = s32(rd32(ram, gc + s5));
    if ((code == 3 && stored == 4) || (code == 4 && stored == 3)) {
        y = rd32(ram, gy + s5);
        p = rd32(ram, gp + s5);
    }
    // The tail: codes 3 and 4 zero the pitch; the latched replacements, then the +-40 clamp.
    if (code == 3 || code == 4)
        p = 0;
    if (code == 3 && stored == 3)
        y = k40p;
    else if (code == 4 && stored == 4)
        y = k40n;
    if (lt(y, k40n))
        y = k40n;
    if (lt(k40p, y))
        y = k40p;
    y = smooth(ram, y, gy + s5, kYawDiff + s5, rate);
    // The snap gate: with the flag set and no force, a yaw jump over 5 degrees or a pitch already
    // within 5 degrees of the stored pitch keeps the stored pitch; else the pitch is clamped and
    // smoothed the same way as the yaw.
    if (gate == 1 && !force) {
        if (lt(kSnap, ee::abs(ee::sub(y, rd32(ram, gy + s5)))) ||
            lt(ee::abs(ee::sub(p, rd32(ram, gp + s5))), kSnap))
            p = rd32(ram, gp + s5);
        else {
            if (lt(p, kPMin))
                p = kPMin;
            if (lt(kPMax, p))
                p = kPMax;
            p = smooth(ram, p, gp + s5, kPitchDiff + s5, rate);
        }
    } else {
        if (lt(p, kPMin))
            p = kPMin;
        if (lt(kPMax, p))
            p = kPMax;
        p = smooth(ram, p, gp + s5, kPitchDiff + s5, rate);
    }
    const u32 fargs[2] = {y, p}, args[2] = {bone, u32(slot)};
    h.call(ram, setter, args, 2, fargs, 2);
    store_dir(ram, s5, y, p, code, gy, gp, gc);
}

} // namespace

void head_aim(std::span<u8> ram, u32 f, u32 S, const HeadAimHooks& h) {
    const s32 slot = s16(rd16(ram, f + 0x3C));
    const u32 s5 = u32(slot) << 2;
    const u32 fp = rd32(ram, rd32(ram, f + 0xF08) + 0x18C);
    wr32(ram, S + kF, f);
    wr32(ram, S + kSlot, u32(slot));

    // The round state gate (0x18B640..): the flags are only recomputed in these states.
    const u32 state = h.call(ram, 0x1BB590, nullptr, 0, nullptr, 0);
    bool s1 = false;
    for (u32 v : {4u, 5u, 6u, 8u, 9u, 0xEu, 0xFu, 0x10u, 0x12u, 0x13u, 0x14u, 0x18u})
        s1 = s1 || state == v;
    const u32 pause = h.call(ram, 0x1A8F70, nullptr, 0, nullptr, 0) != 0 ? 1u : 0u;
    wr32(ram, S + kPause, pause);

    // The opponent head point (0x18B6BC..): in the demo the recorded fighter's anchor, raised by
    // 400, else the other side's rig point at +0x220.
    bool demo_target = false;
    if (h.call(ram, 0x25C028, nullptr, 0, nullptr, 0) != 0) {
        const u32 s0 = rd32(ram, f + 0x68);
        const u32 demo_f = h.call(ram, 0x25C0F0, &s0, 1, nullptr, 0);
        if (demo_f == 0 && s0 != 0) {
            const u32 v1 = rd32(ram, s0 + 0x4C);
            if (v1 < 8 && 0 < v1) {
                V4 t = load(ram, s0 + 0xE00);
                t.v[1] = ee::add(t.v[1], k400);
                store(ram, S + kHead2, t);
                demo_target = true;
            }
        }
    }
    if (!demo_target) {
        const u32 opp = h.call(ram, 0x1827F8, &f, 1, nullptr, 0);
        store(ram, S + kHead2, load(ram, rd32(ram, rd32(ram, opp + 0xF08) + 0x18C) + 0x220));
    }

    // The eye (0x18B734..): the copied bone matrix at fp+0x1B0, its translation row nudged by
    // fp+0x270 and fp+0x3878, times the bone world at rig+0x230; the forward kinematics then
    // leaves it at sp+0x30 (the call's delay slot copy).
    store_m(ram, S + kMat, load_m(ram, fp + 0x1B0));
    wr32(ram, S + kB1B0, fp + 0x1B0);
    wr32(ram, S + kEyeRow,
         ee::add(rd32(ram, S + kEyeRow), ee::add(rd32(ram, fp + 0x270), rd32(ram, fp + 0x3878))));
    store_m(ram, S + kMat, mat_mul(load_m(ram, S + kMat), load_m(ram, rd32(ram, fp + 0x230) + 0x40)));
    const u32 fk_args[2] = {f, fp};
    h.call(ram, 0x182A28, fk_args, 2, nullptr, 0);
    store(ram, S + kEye, load(ram, S + kEyeRow));

    if (pause == 0) {
        // The aim angles (0x18B798..): the yaw relative to the facing and its difference from the
        // stored one, then the pitch and its difference.
        const u32 yaw = sdk::atan2f(rd32(ram, fp + 0x170), rd32(ram, fp + 0x178));
        const u32 d1 = wrap_pi(h, ram, ee::sub(yaw, ee::from_int(s16(rd16(ram, f + 0x7E)))));
        const u32 yd = wrap_pi(h, ram, ee::sub(d1, rd32(ram, kYawNew + s5)));
        wr32(ram, kYawNew + s5, d1);
        wr32(ram, kYawDiff + s5, yd);
        const u32 neg174 = ee::neg(rd32(ram, fp + 0x174));
        const u32 p = h.call(ram, 0x297DA8, nullptr, 0, &neg174, 1);
        const u32 pd = wrap_pi(h, ram, ee::sub(p, rd32(ram, kPitchNew + s5)));
        wr32(ram, kPitchNew + s5, p);
        wr32(ram, kPitchDiff + s5, pd);
    }

    // The flag block (0x18B834..), run on both paths: the track flag and the second flag. Both
    // need the record bit 0x20000000 and f+0x6BC > 0; the record byte +0x30 either passes them or
    // compares the fighter's f+0x94 against the record's bytes. The second flag also needs
    // fp+0xD4 >= 0.7071 and uses the -7 threshold where the track flag uses -0x11.
    {
        u32 track = 0;
        if (s1) {
            const u32 rec = rd32(ram, f + 0xC0);
            if ((rd32(ram, rec + 0x28) & 0x20000000) != 0 && s32(rd32(ram, f + 0x6BC)) > 0) {
                const s32 v1 = s16(rd16(ram, f + 0x94));
                if (rd8(ram, rec + 0x30) == 0)
                    track = 1;
                else if (!(v1 < s32(rd8(ram, rec + 0x31))))
                    track = (v1 < s32(rd8(ram, rec + 0x1C)) - 0x11) ? 0u : 1u;
            }
        }
        // The demo on stage 12 with a long enough run forces the track flag off (0x18B8A4..).
        if (h.call(ram, 0x25C028, nullptr, 0, nullptr, 0) != 0 && h.call(ram, 0x197A98, nullptr, 0, nullptr, 0) == 12 &&
            h.call(ram, 0x25C570, nullptr, 0, nullptr, 0) != 0) {
            const u32 block = h.call(ram, 0x25C020, nullptr, 0, nullptr, 0);
            if (0x79u < rd32(ram, block + 0x1DD4))
                track = 0;
        }
        if (rd32(ram, kForce) != 0)
            track = 1;
        wr32(ram, S + kTrack, track);
        u32 sec = 0;
        if (s1) {
            const u32 rec = rd32(ram, f + 0xC0);
            if ((rd32(ram, rec + 0x28) & 0x20000000) != 0 && !lt(rd32(ram, fp + 0xD4), kFlat) &&
                s32(rd32(ram, f + 0x6BC)) > 0) {
                const s32 v1 = s16(rd16(ram, f + 0x94));
                if (rd8(ram, rec + 0x30) == 0)
                    sec = 1;
                else if (!(v1 < s32(rd8(ram, rec + 0x31))))
                    sec = (v1 < s32(rd8(ram, rec + 0x1C)) - 7) ? 0u : 1u;
            }
        }
        wr32(ram, S + kSec, sec);
    }

    // The aim targets (0x18B990..). Without the track flag the head aims at fixed points 1000
    // units along the +0x1F0 and +0x280 bone axes and the countdown drops by 2; with it the head
    // target is the stage-2 target pulled toward the eye by the spin-rotated offset and the
    // countdown climbs toward 6.
    if (rd32(ram, S + kTrack) == 0) {
        // Unpaused, the countdown drops by 2 (0x18B9B0..B8); then, paused or not, the bltzl at
        // 0x18B9C8 clamps a negative value to 0 (a likely branch: its delay-slot store runs only
        // when taken, so a positive countdown survives).
        if (pause == 0)
            wr32(ram, kCd + s5, rd32(ram, kCd + s5) - 2);
        if (s32(rd32(ram, kCd + s5)) < 0)
            wr32(ram, kCd + s5, 0);
        store(ram, S + kV80, load(ram, 0x32A1A0)); // (0, 1000, 0, 1)
        store_m(ram, S + kMat, load_m(ram, fp + 0x1F0));
        store(ram, S + kEyeRow, load(ram, S + kEye));
        store(ram, S + kHead, vec_mat(load_m(ram, S + kMat), load(ram, S + kV80)));
        store_m(ram, S + kMat, load_m(ram, fp + 0x280));
        wr32(ram, S + kV80, k1000);
        wr32(ram, S + kV80 + 4, 0); // (1000, 0, 0, 1)
        // The copy's last quad landed on the eye row at sp+0x70, but the original's delay-slot sq
        // puts the FK quad back before the callee reads the matrix, so the eye is the row used.
        store(ram, S + kEyeRow, load(ram, S + kEye));
        store(ram, S + kHead2, vec_mat(load_m(ram, S + kMat), load(ram, S + kV80)));
        store(ram, S + kEyeRow, load(ram, S + kEye));
    } else {
        store(ram, S + kM90, load(ram, 0x32A1B0)); // (0, 1, 0, 1)
        store(ram, S + kV80, sub4(load(ram, S + kHead2), load(ram, S + kEye)));
        store(ram, S + kM90, cross_vu(load(ram, S + kV80), load(ram, S + kM90)));
        store(ram, S + kM90, normalize3(load(ram, S + kM90)));
        quat_axis(ram, S + kQ, S + kM90, rd32(ram, kSpin + s5));
        quat_matrix(ram, S + kMB, S + kQ);
        wr32(ram, S + kV80 + 0xC, 0);
        store(ram, S + kV80, vec_mat(load_m(ram, S + kMB), load(ram, S + kV80)));
        store(ram, S + kHead2, add3(load(ram, S + kEye), load(ram, S + kV80)));
        wr32(ram, S + kHead2 + 0xC, kOne);
        store(ram, S + kHead, load(ram, S + kHead2));
        const s32 cd = s32(rd32(ram, kCd + s5));
        if (cd < 6 && pause == 0)
            wr32(ram, kCd + s5, u32(cd + 1));
    }

    // The arm target (0x18BB6C..): with the second flag the stage-2 target's x and the rig height
    // at fp+0x7C4; else a point 2000 units ahead of fp+0x7C0, turned by the body yaw.
    if (rd32(ram, S + kSec) != 0) {
        store(ram, S + kTgt, load(ram, S + kHead2)); // the whole head2 quad, then the y is replaced
        wr32(ram, kSecCd + s5, 2);
        wr32(ram, S + kTgt + 4, rd32(ram, fp + 0x7C4));
    } else {
        store(ram, S + kV80, load(ram, 0x32A1C0)); // (0, 0, 2000, 1)
        if (pause == 0)
            wr32(ram, kSecCd + s5, rd32(ram, kSecCd + s5) - 1);
        const u32 ang = ee::mul(ee::from_int(s16(rd16(ram, f + 0x7E))), kScale);
        const u32 mat_at = S + kMat;
        h.call(ram, 0x1D6918, &mat_at, 1, &ang, 1);
        store(ram, S + kTgt, vec_mat(load_m(ram, S + kMat), load(ram, S + kV80)));
        store(ram, S + kTgt, add4(load(ram, S + kTgt), load(ram, fp + 0x7C0)));
        wr32(ram, S + kTgt + 0xC, kOne);
    }

    // The arm block (0x18BC20..), skipped while the game is paused. The spin angle f21 is the
    // twist of fp+0x7A0/0x7A8 against the body yaw, zeroed past +-90 degrees; the target angle
    // f20 is the arm target's yaw against the same twist, flipped on a 3/4 swap, clamped to the
    // per-slot pair at 0x1D42760 and blended toward the stored angle at the rate.
    if (pause == 0) {
        for (u32 i = 0; i < 16; i++)
            ram[S + kAxis + i] = 0;
        wr32(ram, S + kAxis + 4, kNeg1); // the axis (0, -1, 0, 0)
        const u32 yaw0 = ee::mul(ee::from_int(s16(rd16(ram, f + 0x7E))), kScale);
        const u32 twist = sdk::atan2f(ee::neg(rd32(ram, fp + 0x7A0)), ee::neg(rd32(ram, fp + 0x7A8)));
        u32 f21 = wrap_pi(h, ram, ee::sub(twist, yaw0));
        if (lt(kPio2, ee::abs(f21)))
            f21 = 0;
        const u32 rate = rd32(ram, S + kSec) != 0 ? kArmRate : kArmRate0;
        store(ram, S + kV120, sub4(load(ram, S + kTgt), load(ram, fp + 0x7C0)));
        const u32 d_yaw = sdk::atan2f(rd32(ram, S + kV120), rd32(ram, S + kV120 + 8));
        u32 f20 = wrap_pi(h, ram, wrap_pi(h, ram, ee::sub(d_yaw, yaw0)));
        f20 = wrap_pi(h, ram, ee::sub(f20, f21));
        s32 code = 2;
        if (lt(0, f20))
            code = 1;
        if (lt(f20, k160n))
            code = 4;
        else if (lt(k160p, f20))
            code = 3;
        const s32 stored = s32(rd32(ram, kArmCode + s5));
        if ((code == 3 && stored == 4) || (code == 4 && stored == 3))
            f20 = wrap_pi(h, ram, ee::sub(rd32(ram, kArm + s5), f21));
        const u32 lo = ee::sub(rd32(ram, kArmLim + (u32(slot) << 3) + 4), f21);
        if (lt(f20, lo))
            f20 = lo;
        const u32 hi = ee::sub(rd32(ram, kArmLim + (u32(slot) << 3)), f21);
        if (lt(hi, f20))
            f20 = hi;
        wr32(ram, kArmClamp + s5, wrap_pi(h, ram, ee::add(f20, f21)));
        const u32 f1 = wrap_pi(h, ram, ee::sub(rd32(ram, kArm + s5), f21));
        u32 r = rate;
        if (lt(kOne, r))
            r = kOne;
        f20 = ee::add(f1, ee::mul(ee::sub(f20, f1), r));
        wr32(ram, kArm + s5, wrap_pi(h, ram, ee::add(f20, f21)));
        store_code(ram, kArmCode + s5, code); // the same likely-branch store (0x18BE58)
    }

    // The head quaternion chain (0x18BE60..): the root turned by the arm spin about (0, -1, 0),
    // then the bone matrix chain and the two arm IKs.
    quat_axis(ram, S + kQ100, S + kAxis, rd32(ram, kArm + s5));
    store(ram, S + kQ110, quat_mul(mat_quat(load_m(ram, fp)), load(ram, S + kQ100)));
    quat_matrix(ram, fp, S + kQ110);
    const auto bone_world = [&](u32 at) { return load_m(ram, rd32(ram, fp + at) + 0x40); };
    store_m(ram, fp + 0x40, mat_mul(load_m(ram, fp), bone_world(0x80)));
    store_m(ram, fp + 0xD0, mat_mul(load_m(ram, fp + 0x90), bone_world(0x110))); // [fp+0x110] = fp
    store_m(ram, fp + 0x160, mat_mul(load_m(ram, fp + 0x120), bone_world(0x1A0)));
    store_m(ram, fp + 0x1F0, mat_mul(load_m(ram, fp + 0x1B0), bone_world(0x230)));
    store_m(ram, fp + 0x280, mat_mul(load_m(ram, fp + 0x240), bone_world(0x2C0)));
    store_m(ram, fp + 0x790, mat_mul(load_m(ram, fp + 0x750), bone_world(0x7D0)));
    const u32 ik[2] = {rd32(ram, kIkLen + 20 * u32(slot)), rd32(ram, kIkLen + 20 * u32(slot) + 4)};
    const u32 ik_a[5] = {fp + 0x790, fp + 0x7E0, fp + 0x870, fp + 0x970, 1};
    h.call(ram, 0x186D78, ik_a, 5, ik, 2);
    store_m(ram, fp + 0x820, mat_mul(load_m(ram, fp + 0x7E0), bone_world(0x860)));
    store_m(ram, fp + 0x8B0, mat_mul(load_m(ram, fp + 0x870), bone_world(0x8F0)));
    store_m(ram, S + kM130, rigid_inverse(load_m(ram, fp + 0x8B0)));
    const u32 r3_a[3] = {fp + 0x900, S + kM130, fp + 0x940};
    h.call(ram, 0x18DE08, r3_a, 3, nullptr, 0);
    const u32 ik_b[5] = {fp + 0x790, fp + 0xA20, fp + 0xAB0, fp + 0xBB0, 1};
    h.call(ram, 0x186D78, ik_b, 5, ik, 2);
    store_m(ram, fp + 0xA60, mat_mul(load_m(ram, fp + 0xA20), bone_world(0xAA0)));
    store_m(ram, fp + 0xAF0, mat_mul(load_m(ram, fp + 0xAB0), bone_world(0xB30)));
    store_m(ram, S + kM130, rigid_inverse(load_m(ram, fp + 0xAF0)));
    const u32 r3_b[3] = {fp + 0xB40, S + kM130, fp + 0xB80};
    h.call(ram, 0x18DE08, r3_b, 3, nullptr, 0);

    // The common tail (0x18C044..): the fighter's facing plus the arm angle, the stage 1 bone
    // copy, and the force override (countdown 6, rate 1.0, the pause skip cancelled).
    wr32(ram, f + 0x78,
         wrap_pi(h, ram, ee::add(rd32(ram, kArm + s5), ee::mul(ee::from_int(s16(rd16(ram, f + 0x7E))), kScale))));
    store_m(ram, S + kMat, load_m(ram, fp + 0x160));
    store(ram, S + kEyeRow, load(ram, S + kEye));
    const bool force = rd32(ram, kForce) != 0;
    u32 skip = rd32(ram, S + kPause);
    u32 flag = rd32(ram, S + kTrack);
    if (force) {
        wr32(ram, kCd + s5, 6);
        skip = 0;
        flag = 1;
    }
    wr32(ram, S + kFlag, flag);
    if (skip == 0)
        aim_stage(ram, S, slot, s5, force ? kOne : kRate, force, flag, kHead, k1Yaw, k1Pitch, k1Code, 0x18B260,
                  fp + 0x1B0, h);
    else if (s32(rd32(ram, kCd + s5)) > 0) {
        // The skip reapplies the stored direction (0x18C560..).
        const u32 fa[2] = {rd32(ram, k1Yaw + s5), rd32(ram, k1Pitch + s5)}, ar[2] = {fp + 0x1B0, u32(slot)};
        h.call(ram, 0x18B260, ar, 2, fa, 2);
    }
    store_m(ram, fp + 0x1F0, mat_mul(load_m(ram, fp + 0x1B0), bone_world(0x230)));

    // Stage 2 (0x18C59C..): the same stage on the fp+0x240 bone and the 0x357B30 fields.
    store_m(ram, S + kMat, load_m(ram, fp + 0x1F0));
    store(ram, S + kEyeRow, load(ram, S + kEye));
    u32 skip2 = rd32(ram, S + kPause), rate2 = kRate, gate2 = rd32(ram, S + kTrack);
    if (force) {
        wr32(ram, kCd + s5, 6);
        rate2 = kOne;
        skip2 = 0;
        gate2 = 1;
    }
    if (skip2 != 0) {
        if (s32(rd32(ram, kCd + s5)) > 0) {
            const u32 fa[2] = {rd32(ram, k2Yaw + s5), rd32(ram, k2Pitch + s5)}, ar[2] = {fp + 0x240, u32(slot)};
            h.call(ram, 0x18B320, ar, 2, fa, 2);
        }
    } else
        aim_stage(ram, S, slot, s5, rate2, force, gate2, kHead2, k2Yaw, k2Pitch, k2Code, 0x18B320, fp + 0x240, h);

    wr32(ram, kForce, 0); // the exit clears the force (0x18CAE8)
}

u32 head_aim_set_bone(std::span<u8> ram, u32 bone, u32 slot, u32 yaw, u32 pitch, u32 S) {
    constexpr u32 kSix = 0x40C00000u, kState = 0x357B28;
    rot_z(ram, S + 0x20, pitch);                       // the jal 0x18DCC0
    sdk::rot_x_compose(ram, S + 0x20, S + 0x20, yaw);  // the jal 0x1D5BF0
    quat_from_matrix(ram, S, S + 0x20);                // the jal 0x252FE0: the new quaternion
    quat_from_matrix(ram, S + 0x10, bone);             // the jal 0x252FE0: the bone's quaternion
    const u32 w = ee::div(ee::from_int(s32(rd32(ram, kState + 4 * slot))), kSix);
    quat_slerp(ram, S, S + 0x10, S, w);                // the jal 0x252D38
    quat_matrix(ram, bone, S);                         // the jal 0x252C28
    // v0 is left by the last quad_scale inside quat_matrix (the mfc1 at 0x1D4DBC): the bits of
    // the slerped quaternion's z, the f12 of its third call (the lwc1 0x8 at 0x252C68).
    return rd32(ram, S + 8);
}

u32 head_aim_set_bone2(std::span<u8> ram, u32 bone, u32 slot, u32 yaw, u32 pitch, u32 S) {
    constexpr u32 kSix = 0x40C00000u, kState = 0x357B28, kHalfPi = 0x355C0C;
    const u32 half_pi = rd32(ram, kHalfPi);                  // the lwc1 at 0x18B358
    sdk::rot_y_transpose_write(ram, S + 0x20, pitch);        // the jal 0x1D6918
    sdk::rot_z_compose(ram, S + 0x20, S + 0x20, yaw);        // the jal 0x1D5CD0
    sdk::rot_z_compose(ram, S + 0x20, S + 0x20, half_pi);    // the second jal 0x1D5CD0
    sdk::rot_y_compose(ram, S + 0x20, S + 0x20, half_pi);    // the jal 0x1D5C60
    quat_from_matrix(ram, S, S + 0x20);                      // the jal 0x252FE0: the new quaternion
    quat_from_matrix(ram, S + 0x10, bone);                   // the jal 0x252FE0: the bone's quaternion
    const u32 w = ee::div(ee::from_int(s32(rd32(ram, kState + 4 * slot))), kSix);
    quat_slerp(ram, S, S + 0x10, S, w);                      // the jal 0x252D38
    quat_matrix(ram, bone, S);                               // the jal 0x252C28
    return rd32(ram, S + 8); // v0: quat_matrix's last quad_scale leaves the quaternion's z bits
}

} // namespace t4r::fight
