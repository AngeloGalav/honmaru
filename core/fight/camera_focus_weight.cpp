// The camera focus weight (the original's 0x25B330): the per-frame task that refreshes every
// fighter's view state object (f+0xF0C). Facts in docs/specs/camera_focus_weight.md.
//
// The values that look like stale registers are not: block 3's $s0 = slot+0x4C is the delay slot of
// a plain beqz at the loop head, block 4's $s3 = slot+0x4C that of a plain bc1f, and the approach
// helper's a0 = 0 that of another plain bc1f — plain branch delay slots always execute.

#include "fight/camera_focus_weight.h"

#include "base/ee_float.h"
#include "fight/demo.h"
#include "fight/dispatch.h"
#include "fight/fighter_pose.h"
#include "fight/fighters.h"
#include "fight/frame.h"
#include "fight/second_motion.h"
#include "fight/vec4.h"
#include "sdk/atan2.h"
#include "sdk/fmod.h"

namespace t4r::fight {
namespace {

constexpr u32 k1 = 0x3F800000u;        // 1.0
constexpr u32 kHalf = 0x3F000000u;     // 0.5
constexpr u32 kQuarter = 0x3E800000u;  // 0.25
constexpr u32 kThreeQ = 0x3F400000u;   // 0.75
constexpr u32 kEps = 0x3C000000u;      // 0.0078125
constexpr u32 kRate125 = 0x3E000000u;  // 0.125
constexpr u32 kRate0625 = 0x3D800000u; // 0.0625
constexpr u32 k1000 = 0x447A0000u;
constexpr u32 k500 = 0x43FA0000u;
constexpr u32 k1200 = 0x44960000u;
constexpr u32 k800 = 0x44480000u;
constexpr u32 k4000 = 0x457A0000u;

// The jump table 0x32A5A0[id-2]: 0x25B788 (case A) for these char ids, 0x25B8A0 otherwise.
bool case_a(u32 id) {
    if (id >= 2 && id <= 21)
        return true;
    switch (id) {
    case 24: case 26: case 28: case 39: case 45: case 49: case 53: case 60: case 65:
        return true;
    default:
        return false;
    }
}

} // namespace

void camera_focus_weight(std::span<u8> ram, u32 sp,
                         u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    // s4 = flow_paused(): the daddu is flow_get_357784's delay slot, so it runs before that
    // callee and captures flow_paused's result; flow_get_357784 only feeds the gate test below.
    const u32 s4 = flow_paused(ram);
    if (flow_get_357784(ram) == 0 && flow_test_3579e0(ram, 0x800) == 0)
        return;

    // The gate, one logic behind four unrolled copies (spec §4). It only guards the 0x25ABA0
    // call: every "skip" target continues with whatever the loop has left to do.
    auto due = [&](u32 f) {
        const u32 slot = rd32(ram, f + 0xF0C); // the lw in the demo_active jal's delay slot
        const bool demo = demo_active(ram) != 0;
        bool b = false;
        if (rd16(ram, slot + 0x14) != 0) {
            b = true; // the bnel's delay slot loads v1 = f+0xC0 and jumps to the call
        } else if (demo) {
            wr32(ram, slot + 0x48, 0);
            b = rd8(ram, f + 0x19B) != 0 && !(rd32(ram, slot) & 1) && rd32(ram, slot + 0x34) != 0;
        } else {
            // The sw is the bnez(slot&2) delay slot: cleared on every non-demo move==0 path.
            wr32(ram, slot + 0x48, 0);
            b = !(rd32(ram, slot) & 2) && rd32(ram, slot + 0xC) != 0 &&
                rd32(ram, slot + 0x34) != 0;
        }
        if (b) {
            // The sh is the jal's delay slot: slot+0x16 gets the move id (v0), stored before the
            // callee runs, and 0x25ABA0's return value is discarded.
            const u32 mv = rd16(ram, rd32(ram, f + 0xC0));
            wr16(ram, slot + 0x16, u16(mv));
        }
        return b;
    };
    auto gate = [&](u32 f) {
        if (due(f)) {
            const u32 args[2] = {f, s4};
            call(ram, 0x0025ABA0, args, 2);
        }
    };

    if (demo_active(ram)) {
        const u32 cam = camera_slot_ptr(0);
        u32 f = fighter_at(ram, 0);
        // s2 = fighter_count(): the daddu is the flow_submode jal's delay slot, so it captures
        // the fighter_count result; sub only picks which loop runs (0x13 or the other).
        const s32 count = s32(fighter_count(ram));
        const s32 sub = s32(flow_submode(ram));
        auto demo_loop = [&](u32 f22, u32 f20) {
            const auto weigh = [&](u32 f) {
                vec::vec_mat_to(ram, sp, cam, f + 0xE00);
                const u32 y = ee::sub(rd32(ram, sp + 8), f22);
                wr32(ram, sp + 8, y);
                wr32(ram, rd32(ram, f + 0xF0C) + 0x4C,
                     ee::compare(f20, y) < 0 ? k1 : ee::div(y, f20));
                return y;
            };
            const auto hide = [&](u32 f, u32 y) {
                if (ee::compare(y, 0) <= 0 && !person_hidden(rd32(ram, f + 0xF0C))) // c.le.s f0, f21 with f21 = 0
                    wr32(ram, rd32(ram, f + 0xF0C) + 0x10, 0);
            };
            // With a helper: the last half of those to be posed are most of the way posed beside the others (second_motion.h), once the player's, whom
            // they look at, is. A pose goes by no other's.
            struct Later {
                u32 f, y, frame[4];
                bool posed;
            };
            constexpr s32 kMost = s32(PosesBeside::kMost);
            Later later[kMost];
            PosesBeside beside;
            // Where a blend's start works (pose_blend_start): the last one's stays there, so what a later fighter's left is put back after the others.
            constexpr u32 kBlendWork = 0x2D9020, kBlendWords = 8, kUnwritten = 0x7FC0DEAD;
            u32 blend[kBlendWords]; // theirs, or kUnwritten
            s32 own = count, player = -1; // those done here; the player's place among them
            if (count > 2 && count <= kMost && call == static_cast<decltype(call)>(hook_call) && people_may() && dispatch_unwatched()) {
                const u32 at = demo_pad_fighters(ram) - f;
                player = at < 0xF20u * u32(count) ? s32(at / 0xF20) : -1;
                bool is[kMost], apart = true;
                s32 all = 0, half = 0;
                for (s32 k = 0; k < count; k++)
                    all += is[k] = due(f + 0xF20 * u32(k));
                while (own > player + 1 && (half + 1) * 2 <= all) {
                    own--;
                    half += is[own], apart &= !is[own] || pose_goes_apart(ram, f + 0xF20 * u32(own));
                }
                if (half == 0 || !apart)
                    own = count;
                const u32 was = dispatch_sp();
                u32 before[kBlendWords];
                for (u32 k = 0; k < kBlendWords; k++)
                    before[k] = rd32(ram, kBlendWork + 4 * k), wr32(ram, kBlendWork + 4 * k, kUnwritten);
                dispatch_set_sp(sp - 0x190 - 0x110); // the frames of 0x25ABA0 and 0x25A5D0
                for (s32 k = own; k < count; k++) {
                    Later& it = later[k - own];
                    it.f = f + 0xF20 * u32(k), it.y = weigh(it.f), it.posed = is[k];
                    for (u32 i = 0; i < 4; i++)
                        it.frame[i] = rd32(ram, sp + 4 * i);
                    if (it.posed)
                        pose_begin(ram, hook_call_f, it.f), beside.f[beside.n++] = it.f;
                }
                dispatch_set_sp(was);
                for (u32 k = 0; k < kBlendWords; k++)
                    if ((blend[k] = rd32(ram, kBlendWork + 4 * k)) == kUnwritten)
                        wr32(ram, kBlendWork + 4 * k, before[k]);
                beside.still = s4;
            }
            for (s32 k = 0; k < own; k++, f += 0xF20) {
                if (beside.n && k == player + 1)
                    poses_beside_start(ram, beside, sp);
                const u32 y = weigh(f);
                gate(f);
                hide(f, y);
            }
            if (beside.n) {
                if (own == player + 1)
                    poses_beside_start(ram, beside, sp);
                poses_beside_over(ram);
                for (u32 k = 0; k < kBlendWords; k++)
                    if (blend[k] != kUnwritten)
                        wr32(ram, kBlendWork + 4 * k, blend[k]);
            }
            for (s32 k = 0; k < count - own; k++) {
                const Later& it = later[k];
                for (u32 i = 0; i < 4; i++)
                    wr32(ram, sp + 4 * i, it.frame[i]);
                if (it.posed) {
                    const u32 was = dispatch_sp();
                    dispatch_set_sp(sp - 0x190);
                    pose_end(ram, hook_call_f, it.f, s4, sp - 0x190);
                    dispatch_set_sp(was);
                }
                hide(it.f, it.y);
            }
        };
        if (sub == 0x13)
            demo_loop(k1000, k500);
        else if (count > 0)
            demo_loop(rd32(ram, 0x355E04), k1000);
        people_start(ram);
        return;
    }

    if (flow_get_357d5c(ram) == 8) {
        // block 3: the char-id switch on the transformed position (spec §5).
        u32 s3 = 0; // the fast flag: set by the two bnel pairs at the block head
        if (flow_get_357784(ram) != 0)
            s3 = 1;
        if (flow_get_1cc98fc(ram) != 0)
            s3 = 1;
        u32 f20 = 0;
        const u32 cam2 = camera_slot_ptr(0);
        u32 f = fighter_at(ram, 0);
        if (demo_bit(ram, 0x40, 0)) {
            const u32 in = rd32(ram, rd32(ram, rd32(ram, 0x2A9420) + 0xF08) + 0x18C) + 0x7C0;
            vec::vec_mat_to(ram, sp + 0x10, cam2, in);
            const u32 t = rd32(ram, sp + 0x18);
            if (ee::compare(f20, t) < 0)
                f20 = t;
        }
        if (demo_bit(ram, 0x40, 1)) {
            const u32 in = rd32(ram, rd32(ram, rd32(ram, 0x2A9424) + 0xF08) + 0x18C) + 0x7C0;
            vec::vec_mat_to(ram, sp + 0x10, cam2, in);
            const u32 t = rd32(ram, sp + 0x18);
            if (ee::compare(f20, t) < 0)
                f20 = t;
        }
        const u32 f21 =
            sdk::atan2f(rd32(ram, cam2 + 8) ^ 0x80000000u, rd32(ram, cam2) ^ 0x80000000u);
        for (s32 n = s32(fighter_count(ram)); n > 0; n--, f += 0xF20) {
            // The input vec lands at sp+0x20..0x2F and is copied to sp+0x10..0x1F (ld/sd pairs);
            // both are RAM writes the port must reproduce, then the transform runs in place.
            const u32 x = rd32(ram, f + 0x0), z = rd32(ram, f + 8);
            wr32(ram, sp + 0x20, x);
            wr32(ram, sp + 0x24, rd32(ram, 0x355E08));
            wr32(ram, sp + 0x28, z);
            wr32(ram, sp + 0x2C, k1);
            wr32(ram, sp + 0x10, x);
            wr32(ram, sp + 0x14, rd32(ram, 0x355E08));
            wr32(ram, sp + 0x18, z);
            wr32(ram, sp + 0x1C, k1);
            vec::vec_mat_to(ram, sp + 0x10, cam2, sp + 0x10);
            const u32 y = rd32(ram, sp + 0x18);
            const u32 slot = rd32(ram, f + 0xF0C);
            const u32 s0 = slot + 0x4C; // the addiu in the beqz's delay slot: both cases
            if (case_a(rd16(ram, f + 0x3E))) {
                const u32 w = *sdk::angle_wrap_pi(ram, ee::add(rd32(ram, slot + 0x54), f21));
                const u32 a = w & 0x7FFFFFFFu; // abs.s
                if (ee::compare(rd32(ram, 0x355E0C), a) < 0) {
                    wr32(ram, s0, k1);
                    gate(f);
                    continue;
                }
                if (ee::compare(y, k1200) < 0)
                    wr32(ram, s0, approach_clamp(0, s3, 0u, rd32(ram, s0), kRate0625));
                else
                    wr32(ram, s0,
                         ee::div(ee::sub(a, rd32(ram, 0x355E10)), rd32(ram, 0x355E14)));
                if (ee::compare(rd32(ram, s0), kEps) < 0) {
                    wr32(ram, slot + 0x48, 0);
                    wr32(ram, slot + 0x10, 0);
                    continue;
                }
                gate(f);
                continue;
            }
            // case B: the same weight slot, approached at the 0.125 rate (spec §5).
            if (ee::compare(ee::add(y, k800), f20) < 0) {
                const u32 r = approach_clamp(0, s3, 0u, rd32(ram, s0), kRate125);
                wr32(ram, s0, r); // the bc1f delay slot stores it either way
                if (ee::compare(r, kEps) < 0) {
                    wr32(ram, s0, 0);
                    wr32(ram, slot + 0x48, 0);
                    wr32(ram, slot + 0x10, 0);
                    continue;
                }
                gate(f);
                continue;
            }
            wr32(ram, s0, approach_clamp(0, s3, k1, rd32(ram, s0), kRate125));
            gate(f);
        }
        people_start(ram);
        return;
    }

    // block 4: the stage-table height ramp (spec §6).
    const u32 s5 = flow_get_357784(ram) != 0 || flow_get_1cc98fc(ram) != 0 ? 1u : 0u;
    u32 f20 = flow_get_357818(ram);
    const u32 f22 = flow_get_357814(ram);
    u32 f = fighter_at(ram, 0);
    const u32 cam = camera_slot_ptr(0);
    u32 f21 = 0;
    if (demo_bit(ram, 0x40, 0)) {
        const u32 in = rd32(ram, rd32(ram, rd32(ram, 0x2A9420) + 0xF08) + 0x18C) + 0x7C0;
        vec::vec_mat_to(ram, sp, cam, in);
        const u32 t = rd32(ram, sp + 8);
        if (ee::compare(f21, t) < 0)
            f21 = t;
    }
    if (demo_bit(ram, 0x40, 1)) {
        const u32 in = rd32(ram, rd32(ram, rd32(ram, 0x2A9424) + 0xF08) + 0x18C) + 0x7C0;
        vec::vec_mat_to(ram, sp, cam, in);
        const u32 t = rd32(ram, sp + 8);
        if (ee::compare(f21, t) < 0)
            f21 = t;
    }
    const s32 count = s32(fighter_count(ram));
    f20 = ee::add(ee::mul(f20, kQuarter), ee::mul(f22, kThreeQ)); // the blez delay slot runs anyway
    // With a helper the poses come first, then the weights: a pose doesn't go by another's weight, and the helper can begin sooner.
    const bool beside = people_may();
    for (s32 n = 0; beside && n < count; n++)
        gate(f + 0xF20 * u32(n));
    people_start(ram);
    const auto weigh = [=](u32 f) {
        const u32 slot = rd32(ram, f + 0xF0C); // $s0, the demo_active jal's delay slot
        const u32 h = rd32(ram, rd32(ram, slot + 0x28) + 0x50C);
        u32 f1;
        if (ee::compare(h, f21) < 0) {
            // s3 = slot+0x4C: the addiu is the bc1f's delay slot, so it runs on every path.
            // a0 = 0 likewise (the bc1f at 0x25BC1C's delay slot), on both approach calls.
            if (ee::compare(h, k4000) < 0)
                wr32(ram, slot + 0x4C,
                     approach_clamp(0, s5, 0u, rd32(ram, slot + 0x4C), kRate0625));
            else
                wr32(ram, slot + 0x4C,
                     approach_clamp(0, s5, kHalf, rd32(ram, slot + 0x4C), kRate0625));
            f1 = rd32(ram, slot + 0x4C);
        } else if (ee::compare(f20, h) < 0) {
            // The bc1f delay slot stores t either way and the fall-through then stores 0, so
            // slot+0x4C = max(t, 0); the bc1tl only clamps to 1.0 when 1.0 < weight.
            const u32 t = ee::sub(k1, ee::div(ee::sub(h, f20), ee::sub(f22, f20)));
            wr32(ram, slot + 0x4C, t);
            if (ee::compare(t, 0) < 0)
                wr32(ram, slot + 0x4C, 0);
            if (ee::compare(k1, rd32(ram, slot + 0x4C)) < 0)
                wr32(ram, slot + 0x4C, k1);
            f1 = rd32(ram, slot + 0x4C);
        } else {
            wr32(ram, slot + 0x4C, k1);
            f1 = k1;
        }
        if (ee::compare(f1, kEps) < 0)
            wr32(ram, slot + 0x10, 0);
    };
    if (!beside) {
        for (s32 n = count; n > 0; n--, f += 0xF20)
            gate(f), weigh(f);
        return;
    }
    // Each goes by a bone of this frame's, which the helper may still be placing. Until people_over nobody looks at the weights: Tekken Force's labels do, and it has left above.
    people_after([=] {
        for (s32 n = 0; n < count; n++)
            weigh(f + 0xF20 * u32(n));
    });
}

} // namespace t4r::fight
