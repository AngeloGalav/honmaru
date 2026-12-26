// The fighter animation state machine's pump and sampler (J8.1): fn @ 0x253440 and its apply
// 0x2538A0. The facts are in docs/specs/fighter_state.md; every step below follows the raw
// disassembly's order of operations. The cluster's six small members are ported in frame.cpp and
// called directly; the likely-branch chains of the pump's gates are reduced to the flat
// predicates the spec verifies one delay slot at a time.

#include "fight/fighter_state.h"

#include "base/ee_float.h"
#include "fight/body_pose.h"
#include "fight/dispatch.h"
#include "fight/frame.h"
#include "fight/keyframe.h"
#include "fight/motion.h"
#include "fight/moveset.h"
#include "fight/vec4.h"
#include "fight/yaw.h"

namespace t4r::fight {
namespace {

// Shared scratch (spec §0): the node arrays and the record buffers the original addresses flat.
constexpr u32 kResetFlag = 0x356088; // gp - 0x6AE8
constexpr u32 kNodesA = 0x1D40EA0;   // 22 nodes, stride 0x90
constexpr u32 kNodesB = 0x1D41B00;   // 22 nodes, stride 0x90
constexpr u32 kBufA = 0x2D9020;      // 23 records, stride 0x10
constexpr u32 kBufB = 0x2D9190;      // = kBufA + 0x170

// The one-buffer tail of 0x2538A0 (0x253A5C): sample rec into kBufA, scale it, rotate its root
// by the motion set's node matrix, write the root delta, the body and the node difference.
void apply_one(std::span<u8> ram, u32 f, u32 rec) {
    motion_sample_relevel(ram, rd32(ram, rec + 0x00), kBufA, f, rd32(ram, rec + 0x28) >> 31,
                          ee::from_int(s32(rd32(ram, f + 0xEA8))), hook_call_f);
    keyframe_scale(ram, kBufA, f);
    const u32 nodes = rd32(ram, rd32(ram, f + 0xF08) + 0x1A8);
    const u32 f4 = rd32(ram, kBufA + 0x10), f3 = rd32(ram, kBufA + 0x18); // both before the writes
    wr32(ram, kBufA + 0x10,
         ee::add(ee::mul(rd32(ram, nodes + 0x00), f4), ee::mul(rd32(ram, nodes + 0x08), f3)));
    wr32(ram, kBufA + 0x18,
         ee::add(ee::mul(rd32(ram, nodes + 0x20), f4), ee::mul(rd32(ram, nodes + 0x28), f3)));
    for (u32 i = 0; i < 3; i++)
        wr32(ram, f + 0xE7C + 4 * i,
             ee::sub(rd32(ram, f + 0xE60 + 4 * i), rd32(ram, kBufA + 0x10 + 4 * i)));
    body_write(ram, f, kBufA, kNodesA);
    const u32 dst = rd32(ram, rd32(ram, f + 0xF08) + 0x1AC);
    for (u32 i = 0; i < 22; i++)
        for (u32 j = 0; j < 4; j++)
            vec::sub4_to(ram, dst + i * 64 + j * 16, nodes + i * 64 + j * 16,
                         kNodesA + i * 0x90 + j * 16);
}

// The two-buffer tail of 0x2538A0 (0x253B98): sample rec into kBufB and [f+0xEA0] into kBufA,
// rotate kBufA's root by kBufB's quaternion matrix, write the delta, both bodies and the node
// difference. The matrix itself sat in the original's stack, above the compared RAM; the port
// keeps the four words it reads in a local (yaw.h, quat_matrix_words_to).
void apply_pair(std::span<u8> ram, u32 f, u32 rec) {
    motion_sample_relevel(ram, rd32(ram, rec + 0x00), kBufB, f, rd32(ram, rec + 0x28) >> 31,
                          ee::from_int(s32(rd32(ram, f + 0xEA4))), hook_call_f);
    keyframe_scale(ram, kBufB, f);
    const u32 rec2 = rd32(ram, f + 0xEA0);
    motion_sample_relevel(ram, rd32(ram, rec2 + 0x00), kBufA, f, rd32(ram, rec2 + 0x28) >> 31,
                          ee::from_int(s32(rd32(ram, f + 0xEA8))), hook_call_f);
    keyframe_scale(ram, kBufA, f);
    const u32 f21 = rd32(ram, kBufA + 0x10), f20 = rd32(ram, kBufA + 0x18);
    const u32 q[4] = {rd32(ram, kBufB + 0x30), rd32(ram, kBufB + 0x34), rd32(ram, kBufB + 0x38),
                      rd32(ram, kBufB + 0x3C)};
    u32 m[16] = {};
    quat_matrix_words_to(q, m);
    wr32(ram, kBufA + 0x10, ee::add(ee::mul(m[0], f21), ee::mul(m[2], f20)));
    wr32(ram, kBufA + 0x18, ee::add(ee::mul(m[8], f21), ee::mul(m[10], f20)));
    for (u32 i = 0; i < 3; i++)
        wr32(ram, f + 0xE7C + 4 * i,
             ee::sub(rd32(ram, kBufA + 0x10 + 4 * i), rd32(ram, kBufB + 0x10 + 4 * i)));
    body_write(ram, f, kBufB, kNodesA);
    body_write(ram, f, kBufA, kNodesB);
    const u32 dst = rd32(ram, rd32(ram, f + 0xF08) + 0x1AC);
    for (u32 i = 0; i < 22; i++)
        for (u32 j = 0; j < 4; j++)
            vec::sub4_to(ram, dst + i * 64 + j * 16, kNodesB + i * 0x90 + j * 16,
                         kNodesA + i * 0x90 + j * 16);
}

} // namespace

void anim_apply(std::span<u8> ram, u32 f) {
    const u32 st = rd32(ram, f + 0xE74);
    if (st == 2) {
        const u32 c4 = rd32(ram, f + 0xC4);
        if (c4 != 0) {
            const u32 e6c = rd32(ram, f + 0xE6C); // the bnel delay slot at 0x253960
            wr32(ram, f + 0xE9C, rd32(ram, f + 0xC0));
            wr32(ram, f + 0xEA4, rd8(ram, f + 0x17C) + e6c - 1);
            wr32(ram, f + 0xEA0, c4);
            wr32(ram, f + 0xEA8, rd8(ram, f + 0x17A) - 1);
            wr32(ram, f + 0xE8C, e6c);
            wr32(ram, f + 0xE90, rd32(ram, f + 0xE70));
            wr32(ram, f + 0xE94, 0);
            wr32(ram, f + 0xE98, 0);
        } else {
            wr32(ram, f + 0xE9C, rd32(ram, f + 0xC0));
            wr32(ram, f + 0xEA4, u32(s16(rd16(ram, f + 0x322)))); // the jal delay slot at 0x253980
            wr32(ram, f + 0xEA0, moveset_record(ram, f, rd16(ram, f + 0x328)));
            wr32(ram, f + 0xEA8, u32(flow_reaction_start_frame_thunk(ram, f)));
            wr32(ram, f + 0xE8C, rd32(ram, f + 0xE6C));
            wr32(ram, f + 0xE90, rd32(ram, f + 0xE70));
            wr32(ram, f + 0xE94, 0);
            wr32(ram, f + 0xE98, 0);
        }
    } else if (st == 1) {
        const u32 e6c = rd32(ram, f + 0xE6C), e70 = rd32(ram, f + 0xE70); // a3/t0, the beql slot
        wr32(ram, f + 0xE9C, rd32(ram, f + 0xE78));
        wr32(ram, f + 0xEA4, u32(s32(s16(rd16(ram, f + 0x96))) - 1));
        wr32(ram, f + 0xEA0, rd32(ram, f + 0xC0));
        wr32(ram, f + 0xEA8, u32(s32(s16(rd16(ram, f + 0x94))) - 1));
        wr32(ram, f + 0xE94, e6c - 1);
        wr32(ram, f + 0xE98, e70 - 0x1000);
        wr32(ram, f + 0xE8C, e6c);
        wr32(ram, f + 0xE90, e70);
    } else if (st == 3) {
        const u32 rec = rd32(ram, f + 0xC0);
        wr32(ram, f + 0xE98, 0); // the state-3 entry lands on this store (0x2539E4)
        wr32(ram, f + 0xE9C, rec);
        wr32(ram, f + 0xEA4, s16(rd16(ram, f + 0x14A)) > 0 ? rd8(ram, rec + 0x1C) : 0u);
        wr32(ram, f + 0xEA0, moveset_record(ram, f, rd16(ram, rec + 0x10)));
        wr32(ram, f + 0xE8C, rd32(ram, f + 0xE6C));
        wr32(ram, f + 0xE90, rd32(ram, f + 0xE70));
        wr32(ram, f + 0xEA8, 0);
        wr32(ram, f + 0xE94, 0);
    }
    // The tail guard at 0x253A34 reads the state again; nothing above changes it.
    if (st == 1)
        apply_one(ram, f, rd32(ram, f + 0xEA0));
    else if (st == 2 || st == 3)
        apply_pair(ram, f, rd32(ram, f + 0xE9C));
}

namespace {
// What the pump makes of the state, when there is no reset; what comes of it is fighter_state_apply.
void decide(std::span<u8> ram, u32 f) {
    const u32 rec = rd32(ram, f + 0xC0);
    wr8(ram, f + 0x26E, 0);
    u32 a1 = 0, s1 = 0;
    if ((rd32(ram, rec + 0x28) & 1) != 0 || rd8(ram, f + 0x173) != 0)
        a1 = 1;
    if ((rd32(ram, rec + 0x28) & 2) != 0 || rd8(ram, f + 0x330) != 0) {
        s1 = 1;
    } else if (rd8(ram, rec + 0x30) != 0 && s32(rd8(ram, rec + 0x31)) >= s16(rd16(ram, f + 0x94))) {
        s1 = 1;
    } else if (s16(rd16(ram, f + 0x15A)) != 0) {
        s1 = 1;
    } else if (rd8(ram, f + 0x261) != 0 && rd8(ram, f + 0x173) != 0) {
        s1 = 1;
    }
    if (rd8(ram, f + 0x257) != 0) {
        s1 = 1;
        a1 = 1;
    }
    // The state dispatch at 0x25352C. where: 0 = L5B0 (resolve via a1), 1 = L5B8 (try start),
    // 2 = L5CC (skip it), 3 = L5A8 (the running anim ends early when a new move is pending).
    int where;
    const s32 st = s32(rd32(ram, f + 0xE74));
    if (st == 1) {
        if (s32(rd32(ram, f + 0xE98)) <= 0) {
            wr32(ram, f + 0xE74, 0); // the sw in the blezl's delay slot
            where = 0;
        } else if (a1 == 0) {
            where = 1;
        } else {
            wr32(ram, f + 0xE74, 0); // the sw in the b's delay slot at 0x25356C
            where = 0;
        }
    } else if (st < 2) {
        where = 0;
    } else if (st == 2) {
        if (s32(rd32(ram, f + 0xE98)) < s32(rd32(ram, f + 0xE90)))
            where = 3;
        else {
            wr32(ram, f + 0xE74, 0);
            where = 0;
        }
    } else if (st == 3) {
        if (s32(rd32(ram, f + 0xE98)) < s32(rd32(ram, f + 0xE90)) && rd8(ram, f + 0x25F) == 0)
            where = 3;
        else {
            wr32(ram, f + 0xE74, 0);
            where = 0;
        }
    } else {
        where = 0;
    }
    if (where == 3) { // L5A8: the bnel clears the state when s1, and both ways land on L5B0
        if (s1 != 0)
            wr32(ram, f + 0xE74, 0);
        where = 0;
    }
    if (where == 0)
        where = (a1 != 0) ? 2 : 1; // L5B0
    if (where == 1 && fighter_arm_root_push(ram, f) != 0)
        return;
    // L5CC.
    const u32 st2 = rd32(ram, f + 0xE74);
    if (st2 == 1 || s1 != 0 || st2 == 2)
        return;
    if (fighter_set_e6c_e70_e74_window(ram, f) != 0)
        return;
    if (rd32(ram, f + 0xE74) != 0)
        return;
    fighter_set_e6c_e70_e74(ram, f);
}
} // namespace

void fighter_state_apply(std::span<u8> ram, u32 f) {
    if (rd8(ram, f + 0x26E) != 0)
        anim_apply(ram, f);
    else
        fighter_step_root_push(ram, f);
    copy_30f_e60_c0_e78(ram, f);
}

void fighter_state_pump(std::span<u8> ram, u32 f) {
    if (flow_paused(ram) != 0) // the jal 0x1A8F70
        return;
    if (rd32(ram, kResetFlag) != 0) {
        // The sw in the jal's delay slot runs before the callee, with v0 = flag − 1 from the
        // beqz's delay slot: the flag is a countdown, not the reset's return value.
        wr32(ram, kResetFlag, rd32(ram, kResetFlag) - 1);
        fighter_stage_motion_bones(ram, f);
    } else {
        decide(ram, f);
    }
    fighter_state_apply(ram, f);
}

PumpLeft fighter_state_pump_beside(std::span<u8> ram, u32 f) {
    if (flow_paused(ram) != 0)
        return PumpLeft::kNone;
    if (rd32(ram, kResetFlag) != 0)
        return PumpLeft::kAll;
    decide(ram, f);
    if (rd8(ram, f + 0x26E) != 0)
        return PumpLeft::kApply;
    fighter_state_apply(ram, f);
    return PumpLeft::kNone;
}

} // namespace t4r::fight
