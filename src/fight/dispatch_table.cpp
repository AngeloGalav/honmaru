// The port table (fight/dispatch.h): every ported routine the original's code calls by address, with
// the adapter from the original's registers to the port. Keep it sorted by address (the
// fight_dispatch_table test checks it). Every entry here runs in place of the original inside the
// whole-frame test fight_frame_spine, so an entry is verified once that test passes with it.
// Adding a port: docs/dev/PORTING_CHECKLIST.md.

#include <array>
#include "fight/dispatch.h"

#include "disc/lz.h"
#include "fight/ai.h"
#include "fight/bones.h"
#include "fight/body.h"
#include "fight/body_pose.h"
#include "fight/camera_director.h"
#include "fight/camera_focus.h"
#include "fight/camera_focus_weight.h"
#include "fight/camera_height.h"
#include "fight/camera_record.h"
#include "fight/camera_render.h"
#include "fight/camera_shot_helpers.h"
#include "fight/camera_shot_select.h"
#include "fight/camera_shot_record.h"
#include "fight/camera_view.h"
#include "fight/conditions.h"
#include "fight/demo.h"
#include "fight/dist_update.h"
#include "fight/damage.h"
#include "fight/effects.h"
#include "fight/facing.h"
#include "fight/fighters.h"
#include "fight/follow.h"
#include "fight/frame.h"
#include "fight/fighter_init.h"
#include "fight/headaim.h"
#include "fight/hitbox.h"
#include "fight/hitconfirm.h"
#include "fight/hurtbox.h"
#include "fight/hittest.h"
#include "fight/input.h"
#include "fight/keyframe.h"
#include "fight/move_setup.h"
#include "fight/moveset.h"
#include "fight/moveset_setup.h"
#include "fight/contact.h"
#include "fight/motion.h"
#include "fight/pose_drivers.h"
#include "fight/push.h"
#include "fight/skeleton_steps.h"
#include "fight/chains.h"
#include "fight/cpu_ai.h"
#include "fight/fighter_state.h"
#include "fight/record_scan.h"
#include "fight/replay_director.h"
#include "fight/pause_control.h"
#include "fight/replay_progress_pump.h"
#include "fight/fighter_sweep.h"
#include "fight/round_loss_pause.h"
#include "fight/status_flag_scan.h"
#include "fight/record_slot_pump.h"
#include "fight/hud_fill.h"
#include "fight/hud_text.h"
#include "fight/juggle_wall_tick.h"
#include "fight/front_push.h"
#include "fight/select_draw.h"
#include "fight/front_setup.h"
#include "fight/loader.h"
#include "fight/mode_switch.h"
#include "fight/menu_setup.h"
#include "fight/main_menu.h"
#include "fight/options_menu.h"
#include "fight/select_input.h"
#include "fight/stage_fade.h"
#include "fight/layout2d.h"
#include "fight/printer.h"
#include "fight/movement.h"
#include "fight/opponent.h"
#include "fight/pickup.h"
#include "fight/pose.h"
#include "fight/reaction.h"
#include "fight/rig.h"
#include "fight/rig_frame.h"
#include "fight/rig_builder.h"
#include "fight/requirements.h"
#include "fight/round.h"
#include "fight/vec4.h"
#include "fight/setup.h"
#include "fight/skeleton.h"
#include "fight/speed.h"
#include "fight/stage.h"
#include "fight/tracking.h"
#include "fight/transitions.h"
#include "fight/view.h"
#include "fight/yaw.h"
#include "sdk/acos.h"
#include "sdk/asin.h"
#include "sdk/atan2.h"
#include "sdk/cvt.h"
#include "sdk/fmod.h"
#include "sdk/modf.h"
#include "sdk/rand.h"
#include "sdk/sqrt.h"
#include "sdk/trig.h"
#include "sdk/vu0.h"

namespace t4r::fight {

namespace {

Ret I(s32 v) { return Ret{u32(v), 0, false}; }
Ret I(u32 v) { return Ret{v, 0, false}; }
Ret W(u64 v) { return Ret{v, 0, false}; } // a wide (full 64-bit v0) result
Ret F(u32 bits) { return Ret{0, bits, false}; }
constexpr Ret kVoid{};
constexpr Ret kDecline{0, 0, true};

// 0x1C3E60: the AI core. Its data-driven pointer calls (prob AI+0xAC/0xB0, cancel AI+0xB4) go out
// through the dispatcher; its candidate arrays use the 0x200 bytes above its 0x150-byte call frame.
Ret ai_core(Frame& c) {
    const u32 ai = rd32(c.ram, 0x356178), self = rd32(c.ram, 0x35617C), core = rd32(c.ram, 0x356180);
    std::span<u8> ram = c.ram;
    auto out = [ram](u32 ptr, u32 arg) { return s32(dispatch(ram, ptr, &arg, 1).v0); };
    return I(ai_core_1c3e60(
        ram, ai, self, core, c.sp + 0x150, req_condition_pass, [out](u32 a, u32 p) { return out(p, a); },
        [out](u32 en, u32 p) { return out(p, en); }));
}

// 0x1D2860 / 0x1D2958: the probability-gated callbacks on the AI block's 0xAC / 0xB0 slot. Same
// wiring as ai_core's prob callback: the pointer call goes out through the dispatcher.
static Ret ai_prob(Frame& c, u32 slot) {
    const u32 ai = rd32(c.ram, 0x356178), self = rd32(c.ram, 0x35617C);
    std::span<u8> ram = c.ram;
    auto out = [ram](u32 ptr, u32 arg) { return s32(dispatch(ram, ptr, &arg, 1).v0); };
    return I(ai_prob_callback(ram, ai, self, slot, [out](u32 a, u32 p) { return out(p, a); }));
}
// 0x236808(obj; f12) and 0x2367E8(obj, m*): 0x236018 with the object's own matrix, or with its own fade.
Ret layout_draw_own_matrix(Frame& c) {
    const u32 a[2] = {c.arg(0), c.arg(0) + 0x10};
    hook_call_f(c.ram, 0x236018, a, 2, c.f, 1);
    return kVoid;
}
Ret layout_draw_own_fade(Frame& c) {
    const u32 f = rd32(c.ram, c.arg(0) + 0x5C);
    hook_call_f(c.ram, 0x236018, c.a, 2, &f, 1);
    return kVoid;
}

Ret ai_prob_ac(Frame& c) { return ai_prob(c, 0xAC); }
Ret ai_prob_b0(Frame& c) { return ai_prob(c, 0xB0); }

// 0x1952B0(scene, query): only the circle query (type 2) is ported.
Ret circle_query(Frame& c) {
    const u32 q = c.arg(1);
    if (rd32(c.ram, q + 0x70) != 2)
        return kDecline;
    const u32 t[4] = {rd32(c.ram, q + 0x30), rd32(c.ram, q + 0x34), rd32(c.ram, q + 0x38), rd32(c.ram, q + 0x3C)};
    scene_circle_query(c.ram, c.arg(0), t, rd32(c.ram, q + 0x40));
    return kVoid;
}

// The wall push's broad-phase hook call carries the query inline as {scene, centre x, centre z,
// radius}; the original (0x1B8450) builds the centre as {x, 0, z, 1.0}. Everything else goes
// through the table.
u32 wall_hook_call(std::span<u8> ram, u32 addr, const u32* a, u32 n) {
    if (addr == 0x1952B0) {
        const u32 t[4] = {a[1], 0, a[2], 0x3F800000u};
        scene_circle_query(ram, a[0], t, a[3]);
        return 0;
    }
    return hook_call(ram, addr, a, n);
}

// The requirement effects' hooks (0x1C1240): each runs the original's callee at its entry point.
// The two out-vector hooks use a scratch slot in the port's frame: the original reads and writes
// a buffer on its stack, the port's is a C++ local.
u32 effect_scratch() { return dispatch_sp() + 0x80; }

void effect_scene_point(std::span<u8> ram, u32 id, u32 out[4]) {
    const u32 buf = effect_scratch();
    const u32 args[2] = {buf, id}; // the original's order is (out, id)
    dispatch(ram, 0x1A89C8, args, 2);
    for (u32 i = 0; i < 4; i++)
        out[i] = rd32(ram, buf + 4 * i);
}

void effect_transform(std::span<u8> ram, u32 matrix, u32 vec[4]) {
    const u32 buf = effect_scratch();
    for (u32 i = 0; i < 4; i++)
        wr32(ram, buf + 4 * i, vec[i]);
    const u32 args[2] = {matrix, buf};
    dispatch(ram, 0x255B38, args, 2);
    for (u32 i = 0; i < 4; i++)
        vec[i] = rd32(ram, buf + 4 * i);
}

const EffectHooks kEffectDispatchHooks{
    [](std::span<u8> r, u32 a) { const u32 x[1] = {a}; dispatch(r, 0x216538, x, 1); },
    [](std::span<u8> r, u32 a) { const u32 x[1] = {a}; dispatch(r, 0x216570, x, 1); },
    [](std::span<u8> r, s32 p, u32 pos) { const u32 x[2] = {u32(p), pos}; dispatch(r, 0x241AD8, x, 2); },
    [](std::span<u8> r, s32 p, u32 pos, s32 a) {
        const u32 x[3] = {u32(p), pos, a};
        dispatch(r, 0x241CA8, x, 3);
    },
    [](std::span<u8> r, s32 p, u32 k) { const u32 x[2] = {u32(p), k}; dispatch(r, 0x220F38, x, 2); },
    [](std::span<u8> r, u32 k, u32 s) { const u32 x[2] = {k, s}; dispatch(r, 0x23C178, x, 2); },
    [](std::span<u8> r, u32 k, u32 s) { const u32 x[2] = {k, s}; dispatch(r, 0x23BFF8, x, 2); },
    effect_scene_point,
    [](std::span<u8> r, u32 f, u32 p, u32 k) { const u32 x[3] = {f, p, k}; dispatch(r, 0x1A8110, x, 3); },
    [](std::span<u8> r, u32 a, u32 b, u32 c) { const u32 x[3] = {a, b, c}; dispatch(r, 0x1FEE60, x, 3); },
    [](std::span<u8> r, u32 a, u32 b, u32 c, u32 d) {
        const u32 x[4] = {a, b, c, d};
        dispatch(r, 0x1FEED8, x, 4);
    },
    [](std::span<u8> r, u32 l, u32 k, u32 f, u32 g, u32 p, s32 a) {
        const u32 x[6] = {l, k, f, g, p, u32(a)};
        dispatch(r, 0x21E890, x, 6);
    },
    [](std::span<u8> r, u32 f, u32 k, u32 p) { const u32 x[3] = {f, k, p}; dispatch(r, 0x226BE8, x, 3); },
    [](std::span<u8> r, u32 f, u32 p, u32 a, u32 b) {
        const u32 x[4] = {f, p, a, b};
        dispatch(r, 0x224A48, x, 4);
    },
    [](std::span<u8> r, u32 m, u32 a) { const u32 x[2] = {m, a}; dispatch(r, 0x193A90, x, 2); },
    effect_transform,
    [](std::span<u8> r, u32 f, u32 rec) { const u32 x[2] = {f, rec}; dispatch(r, 0x1B2438, x, 2); },
};

// The move-setup step's hooks (0x1A25A8): each runs the original's callee at its entry point,
// with the original's argument registers (the frame argument is the port's own scratch, not a
// register argument; the yaw and follow callees take their t in f12).
const MoveSetupHooks kMoveSetupHooks{
    [](std::span<u8> r, u32 f, u32) { const u32 x[1] = {f}; return hook_call(r, 0x1B9E50, x, 1); },
    [](std::span<u8> r, u32 f) { const u32 x[1] = {f}; dispatch(r, 0x1B3D18, x, 1); },
    [](std::span<u8> r, u32 f, u32 o) { const u32 x[2] = {f, o}; dispatch(r, 0x1A54A0, x, 2); },
    [](std::span<u8> r, u32 f, u32 rec) { const u32 x[2] = {f, rec}; dispatch(r, 0x1B2438, x, 2); },
    [](std::span<u8> r, u32 f, u32 src, u32 t, u32) {
        const u32 x[2] = {f, src};
        const u32 fv[1] = {t};
        return hook_call_f(r, 0x1A0D40, x, 2, fv, 1);
    },
    [](std::span<u8> r, u32 f, u32 src, u32 flag, u32 t, u32) {
        const u32 x[3] = {f, src, flag};
        const u32 fv[1] = {t};
        dispatch(r, 0x1A0DE0, x, 3, fv, 1);
    },
    [](std::span<u8> r, u32 f, u32 o, u32 flag, u32) {
        const u32 x[3] = {f, o, flag};
        dispatch(r, 0x1A1188, x, 3);
    },
    [](std::span<u8> r, u32 f) { const u32 x[1] = {f}; dispatch(r, 0x1B1550, x, 1); },
    [](std::span<u8> r, u32 f) { const u32 x[1] = {f}; dispatch(r, 0x1B1048, x, 1); },
    [](ByteSpan r, u32 p) {
        const u32 x[1] = {p};
        return hook_call(std::span<u8>(const_cast<u8*>(r.data()), r.size()), 0x189D18, x, 1);
    },
};

#define P(addr, frame, res, name, body) {addr, frame, Result::res, [](Frame& c) -> Ret { body }, name}

u32 stage_pass1_hook(std::span<u8> ram, u32 centre, u32 radius) {
    const u32 a[1] = {centre}, f[1] = {radius};
    return hook_call_f(ram, 0x257C20, a, 1, f, 1);
}

const Port kTable[] = {
    P(0x180498, 0xE0, integer, "camera_view_record_build",
      return I(camera_view_record_build(c.ram, c.arg(0), c.sp));),
    P(0x181108, 0x1B0, none, "stage_object_update",
      stage_object_update(c.ram, c.arg(0), s32(c.arg(1)), StageFadeHooks{stage_pass1_hook}); return kVoid;),
    P(0x1827F8, 0, integer, "opponent_context_ptr", return I(s32(opponent_context_ptr(c.ram, c.arg(0))));),
    P(0x182820, 0, none, "speed_smooth", speed_smooth(c.ram, c.arg(0)); return kVoid;),
    P(0x182A28, 0, none, "rig_compose_world_22",
      rig_compose_world_22(c.ram, c.arg(1)); return kVoid;),
    P(0x182B08, 0x60, none, "world_matrices", world_matrices(c.ram, c.arg(0), hook_call_f); return kVoid;),
    P(0x182CC8, 0, none, "keyframe_scale", keyframe_scale(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    // The first argument (character id) is unused; the port inlines the euler matrices.
    P(0x182D28, 0, none, "body_write",
      body_write(c.ram, c.arg(1), c.arg(2), c.arg(3)); return kVoid;),
    P(0x183170, 0x110, none, "skeleton_eval", skeleton_eval(c.ram, c.arg(0), c.sp, hook_call_f); return kVoid;),
    P(0x1833D0, 0xC0, none, "root_motion_step", root_motion_step(c.ram, c.arg(0), c.sp, hook_call_f); return kVoid;),
    P(0x183AD0, 0, integer, "fighter_reset_1b0_quats",
      return I(s32(fighter_reset_1b0_quats(c.ram, c.arg(0))));),
    P(0x183B88, 0xB0, none, "extra_nodes", extra_nodes(c.ram, c.arg(0), hook_call_f); return kVoid;),
    P(0x183F18, 0, integer, "flow_clear_30_records",
      return I(s32(flow_clear_30_records(c.ram, c.arg(0))));),
    P(0x184028, 0xE0, none, "hand_quats", hand_quats(c.ram, c.arg(0), c.arg(1), hook_call_f); return kVoid;),
    P(0x1842F8, 0xE0, none, "hands", hands(c.ram, c.arg(0), c.sp, hook_call_f); return kVoid;),
    P(0x1844D8, 0, real, "quat_yaw", return F(quat_yaw(c.ram, c.arg(0)));),
    P(0x184508, 0, none, "keyframe_row_decode",
      keyframe_row_decode(c.ram, c.arg(0), c.arg(1), s32(c.arg(2)), s32(c.arg(3))); return kVoid;),
    P(0x1847D0, 0, none, "keyframe_sample",
      keyframe_sample(c.ram, c.arg(0), c.arg(1), c.arg(2), c.farg(0)); return kVoid;),
    P(0x184D30, 0x120, none, "motion_sample",
      motion_sample(c.ram, c.arg(0), c.arg(1), c.arg(2), c.farg(0), c.sp, hook_call_f); return kVoid;),
    P(0x185168, 0x150, integer, "motion_relevel",
      return I(motion_relevel(c.ram, c.arg(0), c.arg(1), c.sp, hook_call_f));),
    P(0x1852E0, 0x30, integer, "motion_sample_relevel",
      return I(motion_sample_relevel(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.farg(0), hook_call_f));),
    P(0x185320, 0x50, integer, "motion_frame_values",
      return I(motion_frame_values(c.ram, c.arg(0), c.arg(1), c.arg(2), s32(c.arg(3)), s32(c.arg(4 + 0))));),
    P(0x185650, 0, integer, "bank_entry_u16",
      return I(s32(bank_entry_u16(c.ram, c.arg(0), c.arg(1))));),
    P(0x1856B8, 0x130, integer, "motion_decode",
      return I(motion_decode(c.ram, c.arg(0), c.arg(1), s32(c.arg(2)), c.farg(0), c.sp, hook_call_f));),
    P(0x1866B0, 0, integer, "body_state_50_addr",
      return I(s32(body_state_50_addr(c.arg(0), c.arg(1))));),
    P(0x1866D8, 0, none, "flow_reset_feet_set_gates",
      flow_reset_feet_set_gates(c.ram, c.arg(0)); return kVoid;),
    P(0x186BC8, 0, integer, "near_floor_gained", return I(s32(near_floor_gained(c.ram, c.arg(0))));),
    P(0x186BE8, 0, integer, "near_floor_mask", return I(s32(near_floor_mask(c.ram, c.arg(0))));),
    P(0x186C08, 0, integer, "near_ceiling_gained", return I(s32(near_ceiling_gained(c.ram, c.arg(0))));),
    P(0x186C28, 0, integer, "near_ceiling_mask", return I(s32(near_ceiling_mask(c.ram, c.arg(0))));),
    P(0x186C48, 0, integer, "near_ceiling_lost", return I(s32(near_ceiling_lost(c.ram, c.arg(0))));),
    P(0x186C68, 0, integer, "flow_addr_1ce6da0", return I(s32(flow_addr_1ce6da0(c.arg(0))));),
    P(0x186C88, 0, integer, "flow_addr_1ce6630_step",
      return I(s32(flow_addr_1ce6630_step(c.arg(0), c.arg(1))));),
    P(0x186CB8, 0, none, "body_target_to_x_frame",
      body_target_to_x_frame(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x186D78, 0, none, "body_two_bone_ik",
      body_two_bone_ik(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4), c.farg(0), c.farg(1)); return kVoid;),
    P(0x1873B8, 0, integer, "body_bone_step",
      return I(s32(body_bone_step(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4), c.arg(5), c.farg(0))));),
    // The port takes the original's frame for the vectors it passes by address.
    P(0x187808, 0x390, none, "body_collision",
      body_collision(c.ram, c.arg(0), c.sp, SkeletonHooks{hook_call_f}); return kVoid;),
    P(0x1896E0, 0, wide, "body_step_history_shift",
      return W(body_step_history_shift(c.ram, c.arg(0)));),
    P(0x189D18, 0, real, "stage_floor_height", return F(stage_floor_height(c.ram, c.arg(0)));),
    P(0x18A228, 0, real, "stage_layer_max_height", return F(stage_layer_max_height(c.ram, c.arg(0), c.arg(1)));),
    P(0x18A750, 0, real, "stage_layer_min_height", return F(stage_layer_min_height(c.ram, c.arg(0), c.arg(1)));),
    P(0x18AC68, 0, real, "stage_object_height",
      return F(stage_object_height(c.ram, c.arg(0), c.arg(1), c.arg(2)));),
    P(0x18B260, 0xB0, integer, "head_aim_set_bone",
      return I(s32(head_aim_set_bone(c.ram, c.arg(0), c.arg(1), c.farg(0), c.farg(1), c.sp)));),
    P(0x18B320, 0xB0, integer, "head_aim_set_bone2",
      return I(s32(head_aim_set_bone2(c.ram, c.arg(0), c.arg(1), c.farg(0), c.farg(1), c.sp)));),
    // The head aim keeps a track flag in its stack frame between frames: it runs at the original's frame.
    P(0x18B5E8, 0x270, none, "head_aim", head_aim(c.ram, c.arg(0), c.sp, HeadAimHooks{hook_call_f}); return kVoid;),
    P(0x18D3A0, 0x30, none, "camera_render_setup", camera_render_setup(c.ram, hook_call_f); return kVoid;),
    // Pointers outside main RAM (the original 0x18E1E0 works in the scratchpad, 0x70000000) run as
    // the original.
    P(0x18D9E0, 0, none, "euler_matrix", {
        if (c.arg(0) >= c.ram.size() || c.arg(1) >= c.ram.size())
            return kDecline;
        euler_matrix(c.ram, c.arg(0), c.arg(1), vu0_vf9());
        return kVoid;
    }),
    P(0x18DB50, 0, none, "euler_matrix_zyx", euler_matrix_zyx(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x18DCC0, 0, none, "rot_z", rot_z(c.ram, c.arg(0), c.farg(0)); return kVoid;),
    P(0x18DD88, 0, none, "vec::mat_mul_row3_to",
      vec::mat_mul_row3_to(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x18DE08, 0, none, "vec::vec_mat3_to",
      vec::vec_mat3_to(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x18DE48, 0, none, "flow_clear_357ac8_set_357ad0",
      flow_clear_357ac8_set_357ad0(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    // W outside main RAM (the original 0x18E1E0's scratchpad block) runs as the original.
    P(0x18DE68, 0x70, none, "chain_limits", {
        if (c.arg(1) >= c.ram.size())
            return kDecline;
        chain_limits(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), hook_call_f);
        return kVoid;
    }),
    P(0x18E1E0, kChainFrame, none, "chains",
      chains(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.sp, hook_call_f); return kVoid;),
    P(0x18FD20, 0, integer, "scene_node_mark", return I(s32(scene_node_mark(c.ram, c.arg(0), c.arg(1))));),
    P(0x18FD30, 0x50, none, "rig_builder", {
        rig_builder(c.ram, c.arg(0), c.arg(1));
        return kVoid;
    }),
    P(0x193800, 0xD0, none, "rig_frame", {
        if (!rig_frame_step(c.ram, c.arg(0), c.arg(1), c.sp, hook_call_f))
            return kDecline;
        return kVoid;
    }),
    // The node pointer at +0x1BC, or the mark pointer at +(node)0x1C it leads to, can be a
    // scratchpad address (0x70000000): those accesses live in the interpreter's scratch, outside
    // main RAM, so such calls run as the original.
    P(0x193A90, 0, integer, "scene_mark_via_1bc", {
        const u32 node = rd32(c.ram, phys(c.arg(0)) + 0x1BC);
        if (phys(node) >= c.ram.size() ||
            (node != 0 && phys(rd32(c.ram, phys(node) + 0x1C)) >= c.ram.size()))
            return kDecline;
        return I(s32(scene_mark_via_1bc(c.ram, c.arg(0), c.arg(1))));
    }),
    P(0x193F50, 0, integer, "grid_cell_test",
      return I(s32(grid_cell_test(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3))));),
    P(0x194FD8, 0, integer, "scene_add_if_5c_bit",
      return I(s32(scene_add_if_5c_bit(c.ram, c.arg(0))));),
    P(0x1950F8, 0, integer, "scene_add_if_5c_bit_word",
      return I(s32(scene_add_if_5c_bit_word(c.ram, c.arg(0), c.arg(1))));),
    P(0x1951C8, 0, integer, "scene_loose_objects",
      return I(s32(scene_loose_objects(c.ram, c.arg(0), c.arg(1))));),
    {0x1952B0, 0, Result::none, circle_query, "scene_circle_query"},
    P(0x196F60, 0x20, none, "request_mode",
      request_mode(c.ram, hook_call_f, c.arg(0)); return kVoid;),
    P(0x196F98, 0, integer, "res_record_row", return I(s32(res_record_row(c.ram, c.arg(0), c.arg(1))));),
    P(0x197160, 0x40, integer, "res_issue", return I(s32(res_issue(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x1973E8, 0, none, "round_carry_health", round_carry_health(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x197550, 0, none, "set_35600c", set_35600c(c.ram, c.arg(0)); return kVoid;),
    P(0x197558, 0, integer, "flow_get_35600c", return I(s32(rd32(c.ram, 0x35600C)));),
    P(0x197660, 0, none, "set_356010",
      wr32(c.ram, 0x356010, c.arg(0)); return kVoid;),
    P(0x197888, 0, none, "flow_request_mode_sub",
      flow_request_mode_sub(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1978A0, 0, integer, "flow_mode", return I(s32(flow_mode(c.ram)));),
    P(0x1978D0, 0x50, none, "mode_switch",
      mode_switch(c.ram, hook_call_f); return kVoid;),
    P(0x197A18, 0, none, "flow_set_submode", flow_set_submode(c.ram, c.arg(0)); return kVoid;),
    P(0x197A28, 0, integer, "flow_submode", return I(s32(flow_submode(c.ram)));),
    P(0x197A48, 0, integer, "pad_active_p2", return I(pad_active_p2(c.ram));),
    P(0x197A58, 0, none, "flow_set_play", flow_set_play(c.ram, c.arg(0)); return kVoid;),
    P(0x197A68, 0, none, "global_357D58_set", global_357D58_set(c.ram, c.arg(0)); return kVoid;),
    P(0x197A78, 0, integer, "global_357D58_get", return I(s32(global_357D58_get(c.ram)));),
    P(0x197A88, 0, none, "flow_set_357d5c", wr32(c.ram, 0x357D5C, c.arg(0)); return kVoid;),
    P(0x197A98, 0, integer, "flow_get_357d5c", return I(s32(flow_get_357d5c(c.ram)));),
    P(0x197AD8, 0, integer, "flow_get_357d60", return I(s32(flow_get_357d60(c.ram)));),
    P(0x197AF8, 0, integer, "flow_get_357d64", return I(s32(rd32(c.ram, 0x357D64)));),
    P(0x197B08, 0, none, "set_357d68",
      wr32(c.ram, 0x357D68, c.arg(0)); return kVoid;),
    P(0x197B18, 0, integer, "flow_get_357d68", return I(s32(flow_get_357d68(c.ram)));),
    P(0x197B38, 0, integer, "flow_get_357d6c", return I(s32(flow_get_357d6c(c.ram)));),
    P(0x197B78, 0, integer, "flow_rounds_to_win", return I(s32(flow_rounds_to_win(c.ram)));),
    P(0x197B98, 0, integer, "flow_round_limit", return I(s32(flow_round_limit(c.ram)));),
    P(0x197BA8, 0, none, "flow_set_357d7c", wr32(c.ram, 0x357D7C + 4 * c.arg(0), c.arg(1)); return kVoid;),
    P(0x197BD8, 0, none, "pad_active_set", pad_active_set(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x197BF0, 0, integer, "pad_active", return I(s32(pad_active(c.ram, c.arg(0))));),
    P(0x197C90, 0, integer, "frame_counter", return I(s32(frame_counter(c.ram)));),
    P(0x197CC0, 0, integer, "gate_zero", return I(s32(gate_zero()));),
    P(0x197CC8, 0, integer, "namco_lz_decompress_ram",
      return I(s32(namco_lz_decompress_ram(c.ram, c.arg(0), c.arg(1))));),
    P(0x197DA8, 0, none, "round_set_357780", round_set_357780(c.ram, c.arg(0)); return kVoid;),
    P(0x197DB8, 0, integer, "flow_get_357784", return I(s32(flow_get_357784(c.ram)));),
    P(0x197DD0, 0x10, none, "input_fighter_tick", input_fighter_tick(c.ram, c.arg(0), hook_call); return kVoid;),
    P(0x197E18, 0x40, none, "input_fighters_tick", input_fighters_tick(c.ram, hook_call); return kVoid;),
    P(0x197EC0, 0, none, "input_reacquire_thunk",
      input_reacquire(c.ram, c.arg(0)); return kVoid;), // fn @ 0x197EC0: tail thunk to 0x19E700
    P(0x197EE0, 0xA0, none, "fighters_motion_tick", fighters_motion_tick(c.ram, c.arg(0), hook_call_f); return kVoid;),
    P(0x1988C8, 0, none, "round_next_health", round_next_health(c.ram, c.arg(0)); return kVoid;),
    P(0x198950, 0, integer, "round_move_done_pick",
      return I(s32(round_move_done_pick(c.ram, c.arg(0), c.arg(1))));),
    P(0x1989C0, 0, integer, "round_move_done", return I(s32(round_move_done(c.ram, c.arg(0))));),
    P(0x198A00, 0, integer, "round_move_done_any",
      return I(s32(round_move_done_any(c.ram, c.arg(0), c.arg(1))));),
    P(0x198DD0, 0xA0, none, "round_action", // frame 0xA0: the original's addiu (its hook callees run below it)
      round_action(c.ram, c.arg(0), RoundHooks{hook_call}); return kVoid;),
    P(0x199C78, 0, none, "round_set_6d0", round_set_6d0(c.ram, c.arg(0)); return kVoid;),
    P(0x199D08, 0, none, "fighters_set_6d0", fighters_set_6d0(c.ram, c.arg(0)); return kVoid;),
    P(0x199D28, 0, none, "fighter_extra_set_6d0",
      fighter_extra_set_6d0(c.ram, c.arg(0)); return kVoid;),
    P(0x199D88, 0, none, "fighter_reset_e00_copies",
      fighter_reset_e00_copies(c.ram, c.arg(0)); return kVoid;),
    P(0x199E08, 0, none, "round_fighter_reset",
      round_fighter_reset(c.ram, c.arg(0), c.arg(1), c.arg(2), RoundHooks{hook_call}); return kVoid;),
    P(0x19A330, 0, integer, "flow_get_357788", return I(s32(flow_get_357788(c.ram)));),
    P(0x19AAA8, 0, integer, "flow_replay_mode", return I(s32(flow_replay_mode(c.ram)));),
    P(0x19B030, 0, none, "flow_ring_357dc0_pair",
      flow_ring_357dc0_pair(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x19B0D8, 0, integer, "input_sync_round_reset",
      return I(s32(input_sync_round_reset(c.ram, c.arg(0), c.arg(1))));),
    P(0x19B260, 0, integer, "flow_sync_357e18", return I(s32(flow_sync_357e18(c.ram)));),
    P(0x19B2A0, 0, none, "round_replay_health", round_replay_health(c.ram, c.arg(0)); return kVoid;),
    P(0x19BE08, 0, none, "flow_set_3577c8_call_pair",
      flow_set_3577c8_call_pair(c.ram, c.arg(0), c.arg(1),
          [](std::span<u8> ram, u32 addr, const u32* a, u32 n) {
              return u32(dispatch(ram, addr, a, n).v0);
          });
      return kVoid;),
    P(0x19BEB8, 0, integer, "store_u16_flag_u8",
      return I(s32(store_u16_flag_u8(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x19BED0, 0, integer, "flow_record_push_19bed0",
      return I(s32(flow_record_push_19bed0(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x19BF80, 0, integer, "flow_record_run_push_19bf80",
      return I(s32(flow_record_run_push_19bf80(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x19C1B0, 0xA0, none, "replay_director", replay_director(c.ram, hook_call); return kVoid;),
    P(0x19C8F8, 0, integer, "round_prompt_shown", return I(s32(round_prompt_shown(c.ram)));),
    P(0x19D838, 0, none, "input_rings_clear", input_rings_clear(c.ram, c.arg(0)); return kVoid;),
    P(0x19D8D8, 0, integer, "input_history_record",
      return I(s32(input_history_record(c.ram, c.arg(0))));),
    P(0x19DA48, 0x80, none, "input_command_match",
      input_command_match(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3)); return kVoid;),
    P(0x19DD08, 0, integer, "command_match", return I(s32(command_match(c.ram, c.arg(0), c.arg(1))));),
    P(0x19E700, 0, none, "input_reacquire", input_reacquire(c.ram, c.arg(0)); return kVoid;),
    // The original's second argument (side) is unused by the routine.
    P(0x19F200, 0x80, none, "input_live_tick", input_live_tick(c.ram, c.arg(0), c.sp, hook_call); return kVoid;),
    P(0x19FA08, 0, none, "moveset_setup",
      moveset_setup(c.ram, c.arg(0), c.arg(2), c.arg(3), c.arg(4),
                    MovesetSetupHooks{hook_call}); return kVoid;),
    P(0x1A0250, 0, integer, "moveset_record", return I(moveset_record(c.ram, c.arg(0), c.arg(1)));),
    // 0x1A0308(fighter, id).
    P(0x1A0308, 0, integer, "moveset_record_alt", return I(moveset_record_alt(c.ram, c.arg(0), c.arg(1)));),
    // 0x1A0360(fighter, i) reads the header at fighter+0x54 itself; the port takes the header.
    P(0x1A0360, 0, integer, "moveset_indirect",
      return I(moveset_indirect(c.ram, rd32(c.ram, c.arg(0) + 0x54), c.arg(1)));),
    P(0x1A0378, 0, integer, "char_clamp", return I(char_clamp(s16(c.arg(0))));),
    P(0x1A03B0, 0, integer, "move_id_is_562c_562e",
      return I(move_id_is_562c_562e(c.ram, c.arg(0)) ? 1 : 0);),
    // The hooks dispatch at the originals' 0x1B5088 (requirement eval) and 0x1C1240 (effect pair).
    P(0x1A0448, 0, none, "transition_effects",
      transition_effects(c.ram, c.arg(0), c.arg(1),
                         TransitionHooks{
                             [](std::span<u8> ram, u32 req, u32 a, u32 b) -> bool {
                                 const u32 args[3] = {req, a, b};
                                 return dispatch(ram, 0x1B5088, args, 3).v0 != 0;
                             },
                             [](std::span<u8> ram, u32 req, u32 f, u32 phase) {
                                 const u32 args[3] = {req, f, phase};
                                 dispatch(ram, 0x1C1240, args, 3);
                             }});
      return kVoid;),
    // The positional sibling of the walk (requirements.md §5); same inline hooks as 0x1A0448.
    P(0x1A06F0, 0, integer, "transition_walk_positional",
      return I(s32(transition_walk_positional(
          c.ram, c.arg(0), s32(c.arg(1)), c.arg(2), c.arg(3),
          TransitionHooks{
              [](std::span<u8> ram, u32 req, u32 a, u32 b) -> bool {
                  const u32 args[3] = {req, a, b};
                  return dispatch(ram, 0x1B5088, args, 3).v0 != 0;
              },
              [](std::span<u8> ram, u32 req, u32 f, u32 phase) {
                  const u32 args[3] = {req, f, phase};
                  dispatch(ram, 0x1C1240, args, 3);
              }})));),
    P(0x1A0840, 0, integer, "transition_walk_76",
      return I(s32(transition_walk_76(
          c.ram, c.arg(0), s32(c.arg(1)), c.arg(2), c.arg(3),
          TransitionHooks{
              [](std::span<u8> ram, u32 req, u32 a, u32 b) -> bool {
                  const u32 args[3] = {req, a, b};
                  return dispatch(ram, 0x1B5088, args, 3).v0 != 0;
              },
              [](std::span<u8> ram, u32 req, u32 f, u32 phase) {
                  const u32 args[3] = {req, f, phase};
                  dispatch(ram, 0x1C1240, args, 3);
              }})));),
    P(0x1A0A10, 0, integer, "flow_reaction_start_frame",
      return I(s32(flow_reaction_start_frame(c.ram, c.arg(0))));),
    P(0x1A0B28, 0, integer, "queued_in_window",
      return I(queued_in_window(c.ram, c.arg(0)) ? 1 : 0);),
    P(0x1A0B68, 0, integer, "reaction_class", return I(reaction_class(c.ram, c.arg(0), u16(c.arg(1))));),
    P(0x1A0D40, 0x1B0, real, "reaction_yaw",
      return F(reaction_yaw(c.ram, c.arg(0), c.arg(1), c.farg(0), c.sp));),
    P(0x1A0DE0, 0xF0, none, "reaction_follow",
      reaction_follow(c.ram, c.arg(0), c.arg(1), c.arg(2), c.farg(0), c.sp); return kVoid;),
    P(0x1A14F8, 0, none, "move_speed_scale_set", move_speed_scale_set(c.ram, c.arg(0)); return kVoid;),
    P(0x1A1530, 0, none, "move_speed_scale_reset", move_speed_scale_reset(c.ram); return kVoid;),
    P(0x1A1558, 0, real, "move_speed_scale_f", return F(move_speed_scale_f(c.ram));),
    P(0x1A1570, 0x80, integer, "keyframe_sample_rotate",
      return I(s32(keyframe_sample_rotate(c.ram, c.arg(0), c.arg(1), c.arg(2), c.farg(0), c.sp)));),
    P(0x1A18C8, 0, none, "reaction_whiff", reaction_whiff(c.ram, c.arg(0)); return kVoid;),
    // The positional queue sibling of 0x1A1BF8; same inline hooks as 0x1A0448.
    P(0x1A1948, 0, none, "transition_queue_positional",
      transition_queue_positional(
          c.ram, c.arg(0), c.arg(1),
          TransitionHooks{
              [](std::span<u8> ram, u32 req, u32 a, u32 b) -> bool {
                  const u32 args[3] = {req, a, b};
                  return dispatch(ram, 0x1B5088, args, 3).v0 != 0;
              },
              [](std::span<u8> ram, u32 req, u32 f, u32 phase) {
                  const u32 args[3] = {req, f, phase};
                  dispatch(ram, 0x1C1240, args, 3);
              }});
      return kVoid;),
    P(0x1A1A90, 0, integer, "transition_queue_76",
      return I(s32(transition_queue_76(
          c.ram, c.arg(0), c.arg(1),
          TransitionHooks{
              [](std::span<u8> ram, u32 req, u32 a, u32 b) -> bool {
                  const u32 args[3] = {req, a, b};
                  return dispatch(ram, 0x1B5088, args, 3).v0 != 0;
              },
              [](std::span<u8> ram, u32 req, u32 f, u32 phase) {
                  const u32 args[3] = {req, f, phase};
                  dispatch(ram, 0x1C1240, args, 3);
              }})));),
    // The frame doubles as the port's 0x60 scratch for the callees, as the original's stack did.
    P(0x1A25A8, 0x60, none, "move_setup",
      move_setup(c.ram, c.arg(0), c.arg(1), c.sp, kMoveSetupHooks); return kVoid;),
    // The requirement callback dispatches at the original's 0x1B5088.
    P(0x1A4278, 0, integer, "flow_reaction_start_frame_thunk",
      return I(s32(flow_reaction_start_frame_thunk(c.ram, c.arg(0))));),
    P(0x1A4298, 0, integer, "move_hit_condition",
      return I(move_hit_condition(c.ram, c.arg(0), c.arg(1), c.arg(2),
                                  [](std::span<u8> ram, u32 req, u32 atk, u32 def) -> bool {
                                      const u32 args[3] = {req, atk, def};
                                      return dispatch(ram, 0x1B5088, args, 3).v0 != 0;
                                  }));),
    // The eval callback dispatches at the original's 0x1B5088.
    P(0x1A4460, 0, integer, "req_list_all",
      return I(req_list_all(c.ram, c.arg(0), c.arg(1), c.arg(2),
                            [](std::span<u8> ram, u32 req, u32 a, u32 b) -> bool {
                                const u32 args[3] = {req, a, b};
                                return dispatch(ram, 0x1B5088, args, 3).v0 != 0;
                            }));),
    P(0x1A4500, 0, integer, "sext16", return I(sext16(c.arg(0)));),
    P(0x1A4510, 0xC0, none, "hit_effects",
      hit_effects(c.ram, c.arg(0), c.arg(1), c.arg(2), c.sp, hook_call_f); return kVoid;),
    P(0x1A46C0, 0, integer, "damage_health_adjust",
      return I(damage_health_adjust(c.ram, c.arg(0)));),
    P(0x1A4738, 0, integer, "flow_classify_hit_slot",
      return I(s32(flow_classify_hit_slot(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x1A4858, 0, none, "hit_apply_damage",
      hit_apply_damage(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1A4AA8, 0, integer, "fighter_pick_better_hit_slot",
      return I(s32(fighter_pick_better_hit_slot(c.ram, c.arg(0))));),
    P(0x1A4BD0, 0, none, "fighter_store_slot_damage",
      fighter_store_slot_damage(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1A4C18, 0, none, "setup_clear_104", setup_clear_104(c.ram, c.arg(0)); return kVoid;),
    P(0x1A4C48, 0, none, "fighter_push_list_104",
      fighter_push_list_104(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1A4C90, 0, integer, "fighter_in_list_104",
      return I(fighter_in_list_104(c.ram, c.arg(0), c.arg(1)));),
    P(0x1A4CD0, 0, none, "flow_set_1000_triple", flow_set_1000_triple(c.ram, c.arg(0)); return kVoid;),
    P(0x1A4CE8, 0x30, integer, "flow_fighter_distance",
      return I(flow_fighter_distance(c.ram, FlowDistanceHooks{hook_call_f}));),
    // The per-frame distance pass: distance globals, arena midpoint, far-fighter snap and the
    // per-fighter distance fields. Facts: docs/specs/dist_update.md.
    P(0x1A4DE0, 0, none, "dist_update", {
        if (!dist_update(c.ram))
            return kDecline;
        return kVoid;
    }),
    P(0x1A54A0, 0, none, "facing_update", facing_update(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1A5720, 0, none, "fighters_clear_25c_25e", fighters_clear_25c_25e(c.ram); return kVoid;),
    P(0x1A57E0, 0x30, none, "body_push", body_push(c.ram, c.sp, hook_call_f); return kVoid;),
    P(0x1A59E0, 0, none, "fighter_reset_hit_slots",
      fighter_reset_hit_slots(c.ram, c.arg(0)); return kVoid;),
    P(0x1A5A48, 0, none, "hit_confirm", hit_confirm(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1A5DA8, 0xD0, none, "fighter_damage", fighter_damage(c.ram, c.arg(0), c.sp, hook_call_f); return kVoid;),
    P(0x1A61D8, 0, none, "fighter_clear_hit_bytes",
      fighter_clear_hit_bytes(c.ram, c.arg(0)); return kVoid;),
    // The positional queue phase (frame_spine.md §5 step 5); same inline hooks as 0x1A0448.
    P(0x1A61F8, 0, none, "transition_phase_positional",
      transition_phase_positional(
          c.ram,
          TransitionHooks{
              [](std::span<u8> ram, u32 req, u32 a, u32 b) -> bool {
                  const u32 args[3] = {req, a, b};
                  return dispatch(ram, 0x1B5088, args, 3).v0 != 0;
              },
              [](std::span<u8> ram, u32 req, u32 f, u32 phase) {
                  const u32 args[3] = {req, f, phase};
                  dispatch(ram, 0x1C1240, args, 3);
              }});
      return kVoid;),
    // The 0x76 transition pump for the two tracked fighters. Facts: docs/specs/transition_pump.md.
    P(0x1A6270, 0x70, none, "transition_pump_76",
      transition_pump_76(c.ram, hook_call_f); return kVoid;),
    P(0x1A67B0, 0, none, "transition_phase",
      transition_phase(c.ram, TransitionHooks{
                         [](std::span<u8> ram, u32 req, u32 a, u32 b) -> bool {
                             const u32 args[3] = {req, a, b};
                             return dispatch(ram, 0x1B5088, args, 3).v0 != 0;
                         },
                         [](std::span<u8> ram, u32 req, u32 f, u32 phase) {
                             const u32 args[3] = {req, f, phase};
                             dispatch(ram, 0x1C1240, args, 3);
                         }});
      return kVoid;),
    P(0x1A6988, 0, none, "pickup_skip_set", pickup_skip_set(c.ram, c.arg(0)); return kVoid;),
    // step is the move-setup step 0x1A25A8, queue the transition queue 0x1A1BF8, hit_req the
    // requirement evaluator 0x1B5088; the originals build their own stack frames, so the port's
    // frame scratch is unused by the adapters.
    P(0x1A6990, 0x200, none, "pickup_phase",
      pickup_phase(c.ram, c.sp, PickupHooks{
          [](std::span<u8> ram, u32 f, u32 o, u32) {
              const u32 args[2] = {f, o};
              dispatch(ram, 0x1A25A8, args, 2);
          },
          [](std::span<u8> ram, u32 f, u32 o) {
              const u32 args[2] = {f, o};
              dispatch(ram, 0x1A1BF8, args, 2);
          },
          [](std::span<u8> ram, u32 req, u32 a, u32 b) -> bool {
              const u32 args[3] = {req, a, b};
              return dispatch(ram, 0x1B5088, args, 3).v0 != 0;
          }});
      return kVoid;),
    P(0x1A6B90, 0, none, "flow_reset_hit_slots_all",
      flow_reset_hit_slots_all(c.ram); return kVoid;),
    P(0x1A6C18, 0, none, "flow_clear_hit_bytes_all",
      flow_clear_hit_bytes_all(c.ram); return kVoid;),
    P(0x1A6CA0, 0x50, none, "contact_damage", contact_damage(c.ram, hook_call_f); return kVoid;),
    P(0x1A6DC0, 0xA0, none, "contact_hit_tests", contact_hit_tests(c.ram, hook_call_f); return kVoid;),
    P(0x1A7060, 0, integer, "fighter_ec4_timer_tick",
      return I(s32(fighter_ec4_timer_tick(c.ram, c.arg(0))));),
    P(0x1A7180, 0, none, "fighter_set_ec4_ed2_if_not_state3",
      fighter_set_ec4_ed2_if_not_state3(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1A71E0, 0, none, "fighter_clear_ec4_set_ed0_ed2",
      fighter_clear_ec4_set_ed0_ed2(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1A7200, 0, none, "fighter_set3_ec4_set_ed0_ed2",
      fighter_set3_ec4_set_ed0_ed2(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1A7270, 0, integer, "flow_get_3577e0", return I(s32(flow_get_3577e0(c.ram)));),
    P(0x1A8F70, 0, integer, "flow_paused", return I(s32(flow_paused(c.ram)));),
    P(0x1A8FB0, 0, integer, "flow_get_3580a0", return I(s32(flow_get_3580a0(c.ram)));),
    P(0x1A8FC0, 0, integer, "flow_get_3580a8", return I(s32(flow_get_3580a8(c.ram)));),
    P(0x1A8FE0, 0, none, "flow_set_pause2", flow_set_pause2(c.ram, c.arg(0)); return kVoid;),
    P(0x1A90A0, 0, integer, "flow_get_3580e0", return I(s32(flow_get_3580e0(c.ram)));),
    P(0x1A90E0, 0, integer, "flow_get_3580b0", return I(s32(flow_get_3580b0(c.ram)));),
    P(0x1A90F0, 0, none, "flow_set_3580b0", flow_set_3580b0(c.ram, c.arg(0)); return kVoid;),
    P(0x1A9100, 0x90, none, "pause_control", // frame 0x90: the original's
      if (rd8(c.ram, 0x2A8BFC) != 0 && // the state table read could run off the end of RAM
          u64(0x30A288) + u64(rd32(c.ram, 0x357830)) * 4 + 4 > c.ram.size())
          return kDecline;
      pause_control(c.ram, hook_call); return kVoid;),
    P(0x1A9ED0, 0x10, none, "replay_progress_pump", replay_progress_pump(c.ram, hook_call); return kVoid;),
    P(0x1A9F40, 0, integer, "flow_dec_3577f4_if_3577f0_1_or_3",
      return I(flow_dec_3577f4_if_3577f0_1_or_3(c.ram));),
    P(0x1AA008, 0, integer, "flow_3577f0_gate_call_250cd8",
      return I(s32(flow_3577f0_gate_call_250cd8(
          c.ram, [](std::span<u8> ram, u32 addr, const u32* a, u32 n) {
              return u32(dispatch(ram, addr, a, n).v0);
          })));),
    P(0x1AA0D0, 0, none, "flow_set_2ae618", flow_set_2ae618(c.ram, c.arg(0)); return kVoid;),
    P(0x1AA0E0, 0, integer, "flow_get_2ae618", return I(s32(flow_get_2ae618(c.ram)));),
    P(0x1AA0F0, 0, none, "flow_set_2ae61c", flow_set_2ae61c(c.ram, c.arg(0)); return kVoid;),
    P(0x1AA100, 0, integer, "flow_get_2ae61c", return I(s32(flow_get_2ae61c(c.ram)));),
    P(0x1AA9F0, 0, none, "pose_slot_timers_clear", pose_slot_timers_clear(c.ram); return kVoid;),
    P(0x1AAA40, 0x10, none, "pose_timers_reset",
      pose_timers_reset(c.ram, hook_call_f); return kVoid;),
    P(0x1AAED0, 0x40, none, "players_names_reset",
      players_names_reset(c.ram, hook_call_f, c.arg(0)); return kVoid;),
    P(0x1AC0C0, 0, integer, "char_model_index", return I(char_model_index(c.ram, c.arg(0)));),
    P(0x1AC100, 0, wide, "flow_move_request", return W(flow_move_request(c.ram, c.arg(0)));),
    P(0x1AC2D8, 0, integer, "flow_get_2af1f8", return I(s32(flow_get_2af1f8(c.ram)));),
    P(0x1AC2E8, 0, integer, "flow_get_2af248", return I(s32(flow_get_2af248(c.ram)));),
    P(0x1AC2F8, 0, integer, "flow_counter_gate",
      return I(s32(flow_counter_gate(c.ram, c.arg(0))));),
    P(0x1AC398, 0, integer, "flow_get_2af218", return I(s32(flow_get_2af218(c.ram)));),
    P(0x1AC3F8, 0, integer, "mode7_state_flag", return I(s32(mode7_state_flag(c.ram)));),
    P(0x1AC448, 0, integer, "mode7_flag", return I(mode7_flag(c.ram) ? 1 : 0);),
    P(0x1AC478, 0, none, "flow_set_2af21c_1_1ac478",
      flow_set_2af21c_1_1ac478(c.ram, c.arg(0)); return kVoid;),
    P(0x1AC580, 0, none, "fight_2af20c_reset",
      fight_2af20c_reset(c.ram); return kVoid;),
    P(0x1AC738, 0, integer, "flow_call_1ac228_pair",
      return I(s32(flow_call_1ac228_pair(
          c.ram, [](std::span<u8> ram, u32 addr, const u32* a, u32 n) {
              return u32(dispatch(ram, addr, a, n).v0);
          })));),
    P(0x1AD440, 0, integer, "flow_get_2af5ac", return I(s32(flow_get_2af5ac(c.ram)));),
    P(0x1AD460, 0, integer, "flow_get_2af5b0", return I(s32(flow_get_2af5b0(c.ram)));),
    P(0x1AD4B0, 0, integer, "flow_get_2af140", return I(s32(flow_get_2af140(c.ram)));),
    P(0x1AD788, 0, integer, "flow_wall_gate_2ae618_2af140",
      return I(s32(flow_wall_gate_2ae618_2af140(c.ram)));),
    P(0x1AD8F0, 0, integer, "ai_state_pair_hit",
      return I(s32(ai_state_pair_hit(c.ram, c.arg(0), c.arg(1))));),
    P(0x1AE4A0, 0, none, "flow_phase7_end_pose", flow_phase7_end_pose(c.ram); return kVoid;),
    P(0x1AEB38, 0, none, "fighter_reset_3a8_pairs",
      fighter_reset_3a8_pairs(c.ram, c.arg(0)); return kVoid;),
    P(0x1AEC50, 0x50, none, "fighter_sweep", fighter_sweep(c.ram, hook_call); return kVoid;),
    P(0x1AECD8, 0, integer, "turn_clamp", return I(turn_clamp(s32(c.arg(0)), s32(c.arg(1))));),
    P(0x1AED10, 0, integer, "turn_overshoot",
      return I(turn_overshoot(s32(c.arg(0)), s32(c.arg(1)), s32(c.arg(2))));),
    P(0x1AED68, 0, integer, "track_back_angle", return I(track_back_angle(c.ram, c.arg(0)));),
    P(0x1AEDD0, 0, integer, "turn_toward", return I(turn_toward(s32(c.arg(0)), s32(c.arg(1)), s32(c.arg(2))));),
    P(0x1AEE98, 0, integer, "track_start", return I(s32(track_start(c.ram, c.arg(0), c.arg(1))));),
    P(0x1AEF40, 0, none, "track_step",
      track_step(c.ram, c.arg(0), s32(c.arg(1)), s32(c.arg(2)), c.arg(3)); return kVoid;),
    P(0x1AF090, 0, none, "move_state_flag", move_state_flag(c.ram, c.arg(0)); return kVoid;),
    P(0x1AF0F8, 0, real, "height_correction", return F(height_correction(c.ram, c.arg(0)));),
    P(0x1AF168, 0xF0, none, "fighter_movement",
      fighter_movement(c.ram, c.arg(0), MovementHooks{hook_call_f}); return kVoid;),
    P(0x1B0C00, 0x50, none, "fighter_step", fighter_step(c.ram, hook_call_f); return kVoid;),
    // The 0x10-frame thunk of fighter_movement (0x1AF168): its own entry so the callee's frame
    // lands at the original's absolute stack address (docs/specs/transition_pump.md §2).
    P(0x1B0C90, 0x10, none, "fighter_movement_thunk", {
        const u32 x[1] = {c.arg(0)};
        hook_call_f(c.ram, 0x1AF168, x, 1, nullptr, 0);
        return kVoid;
    }),
    P(0x1B0CB0, 0, none, "fighter_copy_e00_630_pos_674",
      fighter_copy_e00_630_pos_674(c.ram, c.arg(0)); return kVoid;),
    P(0x1B0CD8, 0, none, "fighter_pos_delta_640",
      fighter_pos_delta_640(c.ram, c.arg(0)); return kVoid;),
    P(0x1B0D10, 0, none, "obj_diff_33c_348_to_680",
      obj_diff_33c_348_to_680(c.ram, c.arg(0)); return kVoid;),
    P(0x1B0D48, 0, none, "copy_680_to_68c", copy_680_to_68c(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1B0D68, 0, none, "flow_pos_delta_all", flow_pos_delta_all(c.ram); return kVoid;),
    P(0x1B0DF0, 0, none, "flow_diff_33c_348_all", flow_diff_33c_348_all(c.ram); return kVoid;),
    P(0x1B0E78, 0, none, "fighter_reset_2d2_rand",
      fighter_reset_2d2_rand(c.ram, c.arg(0)); return kVoid;),
    P(0x1B0EC0, 0, integer, "speed_mode_countdown",
      return I(s32(speed_mode_countdown(c.ram, c.arg(0))));),
    P(0x1B1048, 0x20, none, "speed_mode_schedule", speed_mode_schedule(c.ram, c.arg(0)); return kVoid;),
    P(0x1B1188, 0, integer, "fighter_clear_edc_ee0_ee2",
      return I(s32(fighter_clear_edc_ee0_ee2(c.ram, c.arg(0), c.arg(1))));),
    P(0x1B11E0, 0, none, "secondary_anim_step", secondary_anim_step(c.ram, c.arg(0)); return kVoid;),
    P(0x1B1AC0, 0, real, "flow_lorenz_step", return F(flow_lorenz_step(c.ram, c.arg(0)));),
    P(0x1B1B50, 0, integer, "flow_lorenz_history_tick",
      return I(s32(flow_lorenz_history_tick(c.ram, c.arg(0))));),
    P(0x1B1C78, 0x40, none, "flow_line_dist_quad",
      flow_line_dist_quad(c.ram, c.arg(0), c.arg(1), c.arg(2), FlowDistanceHooks{hook_call_f});
      return kVoid;),
    P(0x1B20B0, 0, integer, "flow_tick_lorenz_records",
      return I(s32(flow_tick_lorenz_records(c.ram)));),
    P(0x1B2118, 0xB0, none, "flow_stage_lines_quad",
      flow_stage_lines_quad(c.ram, c.arg(0), c.farg(0), c.farg(1), c.farg(2), c.sp,
                            FlowDistanceHooks{hook_call_f});
      return kVoid;),
    P(0x1B2208, 0, integer, "fighter_set_670_act",
      return I(s32(fighter_set_670_act(c.ram, c.arg(0), c.arg(1))));),
    P(0x1B2348, 0, integer, "char_model_record", return I(s32(char_model_record(c.ram, c.arg(0))));),
    P(0x1B2378, 0, none, "pose_ring_reset", pose_ring_reset(c.ram, c.arg(0)); return kVoid;),
    P(0x1B23B0, 0, integer, "blend_check",
      return I(s32(blend_check(c.ram, c.arg(0), c.arg(1), s32(c.arg(2)))));),
    P(0x1B2438, 0x100, none, "pose_eval", pose_eval(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1B2B40, 0, none, "demo_throw_link", demo_throw_link(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1B3DE0, 0, none, "fighter_copy_140_to_144_if_demo",
      fighter_copy_140_to_144_if_demo(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1B3F80, 0, integer, "ai_self_scripted_1b3f80", return I(ai_self_scripted_1b3f80(c.ram, c.arg(0)));),
    P(0x1B4040, 0, none, "demo_hit_event", demo_hit_event(c.ram); return kVoid;),
    P(0x1B4090, 0, none, "flow_demo_health_reset",
      flow_demo_health_reset(c.ram, c.arg(0)); return kVoid;),
    P(0x1B4108, 0, none, "flow_clear_3577fc_quad", flow_clear_3577fc_quad(c.ram); return kVoid;),
    // The shift of the scratch point at arg(2) ({x, y, z} floats; y untouched) by the
    // body-collision offset entry for (u16 f+0x3E, kind(id)) — the bone_adjust helper.
    P(0x1B4210, 0, none, "bone_adjust", {
        u32 px = rd32(c.ram, c.arg(2));
        u32 pz = rd32(c.ram, c.arg(2) + 8);
        bone_adjust(c.ram, c.arg(0), c.arg(1), px, pz);
        wr32(c.ram, c.arg(2), px);
        wr32(c.ram, c.arg(2) + 8, pz);
        return kVoid;
    }),
    P(0x1B4340, 0, none, "hitbox_build", hitbox_build(c.ram, c.arg(0)); return kVoid;),
    P(0x1B4538, 0, none, "hurtbox_build", hurtbox_build(c.ram, c.arg(0)); return kVoid;),
    P(0x1B4B40, 0, none, "flow_hitbox_build_all", flow_hitbox_build_all(c.ram); return kVoid;),
    P(0x1B4BC8, 0, none, "flow_hurtbox_build_all", flow_hurtbox_build_all(c.ram); return kVoid;),
    P(0x1B4C50, 0, none, "flow_set_look_ahead",
      flow_set_look_ahead(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1B4C60, 0, integer, "bone_group_match",
      return I(s32(bone_group_match(c.ram, c.arg(0), u16(c.arg(1)))));),
    // The original takes the entry in a2.
    P(0x1B4EC0, 0, integer, "move_group_has",
      return I(move_group_has(c.ram, c.arg(0), u16(c.arg(1)), u16(c.arg(2))) ? 1 : 0);),
    P(0x1B4F38, 0, integer, "req_list_positional", return I(req_list_positional(c.ram, c.arg(2)));),
    P(0x1B4FC8, 0, integer, "req_list_has", return I(req_list_has(c.ram, c.arg(0), u16(c.arg(1))));),
    P(0x1B5088, 0xA0, integer, "req_condition",
      return I(req_condition(c.ram, c.arg(0), c.arg(1), c.arg(2)));),
    P(0x1B74F8, 0, integer, "quad_inside",
      return I(s32(quad_inside(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x1B7678, 0, none, "body_plane_intersect",
      body_plane_intersect(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4 + 0)); return kVoid;),
    P(0x1B7BB0, 0, integer, "wall_segment_push",
      return I(s32(wall_segment_push(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3))));),
    P(0x1B8798, 0, none, "body_wall_push",
      body_wall_push(c.ram, c.arg(0), WallHooks{wall_hook_call}); return kVoid;),
    P(0x1B8C18, 0, none, "body_layer5_clamp",
      body_layer5_clamp(c.ram, c.arg(0),
          [](std::span<u8> ram, u32 addr, const u32* a, u32 n) {
              return u32(dispatch(ram, addr, a, n).v0);
          });
      return kVoid;),
    P(0x1B8C88, 0, none, "body_apply_wall_push", body_apply_wall_push(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1B9398, 0, none, "body_layer_clamp", body_layer_clamp(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1B9478, 0, none, "fighter_clear_wall_hits",
      fighter_clear_wall_hits(c.ram, c.arg(0)); return kVoid;),
    P(0x1B94E8, 0xB0, none, "attachment_triggers", attachment_triggers(c.ram, c.sp, hook_call_f); return kVoid;),
    P(0x1B9DF8, 0, integer, "fighter_count", return I(s32(fighter_count(c.ram)));),
    P(0x1B9E08, 0, integer, "fighter_at", return I(s32(fighter_at(c.ram, c.arg(0))));),
    P(0x1B9E48, 0, none, "flow_set_3560f0", flow_set_3560f0(c.ram, c.arg(0)); return kVoid;),
    P(0x1B9E50, 0x50, integer, "fighter_view_probe",
      return I(fighter_view_probe(c.ram, c.arg(0), c.sp));),
    P(0x1BA050, 0, integer, "fighter_count_refresh", return I(s32(fighter_count_refresh(c.ram)));),
    // The frame covers the original's 0x1320, which includes the 0xF20 moveset scratch.
    P(0x1BA088, 0x1320, none, "fighter_objects",
      fighter_objects(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.sp,
                      FighterInitHooks{hook_call}); return kVoid;),
    P(0x1BA508, 0, integer, "round_extra_fighters_reset",
      return I(s32(round_extra_fighters_reset(c.ram, RoundHooks{hook_call})));),
    P(0x1BA7A0, 0xC0, none, "camera_focus_update",
      if (!camera_focus_update(c.ram, c.sp))
          return kDecline;
      return kVoid;),
    P(0x1BAE50, 0, real, "flow_get_357814", return F(flow_get_357814(c.ram));),
    P(0x1BAE58, 0, real, "flow_get_357818", return F(flow_get_357818(c.ram));),
    P(0x1BAE60, 0, none, "fighter_extra_pos_copy", fighter_extra_pos_copy(c.ram); return kVoid;),
    P(0x1BB4A8, 0, integer, "flow_gate_one", return I(s32(flow_gate_one(c.ram)));),
    P(0x1BB580, 0, integer, "flow_state_sync", return I(s32(flow_state_sync(c.ram)));),
    P(0x1BB590, 0, integer, "flow_state", return I(s32(flow_state(c.ram)));),
    P(0x1BB598, 0, none, "flow_set_pending_state", flow_set_pending_state(c.ram, c.arg(0)); return kVoid;),
    P(0x1BB5A8, 0, none, "round_health_percent", round_health_percent(c.ram); return kVoid;),
    P(0x1BB5E8, 0, integer, "round_result_code", return I(s32(round_result_code(c.ram)));),
    P(0x1BB6C8, 0, integer, "round_human_lost", return I(s32(round_human_lost(c.ram)));),
    P(0x1BB9F0, 0, none, "flow_announce_result", flow_announce_result(c.ram); return kVoid;),
    P(0x1BBB28, 0, none, "round_match_result", round_match_result(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1BBC08, 0, integer, "round_tie_break", return I(s32(round_tie_break(c.ram)));),
    P(0x1BBE70, 0, none, "round_score", round_score(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1BC090, 0x70, none, "round_loss_pause", round_loss_pause(c.ram, hook_call); return kVoid;),
    P(0x1BC808, 0, none, "round_state3", round_state3(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1BCB08, 0, none, "round_live",
      round_live(c.ram, c.arg(0), c.arg(1), RoundHooks{hook_call}); return kVoid;),
    P(0x1BD008, 0, none, "round_reset_action6",
      round_reset_action6(c.ram, RoundHooks{hook_call}); return kVoid;),
    P(0x1BD900, 0, none, "flow_state_1d_body", flow_state_1d_body(c.ram); return kVoid;),
    P(0x1BD948, 0, integer, "flow_set_357278_1_thunk",
      return I(s32(flow_set_357278_1_thunk(c.ram)));),
    // The round state machine tick (round_flow.md §2); outside calls dispatch as usual.
    P(0x1BE1D0, 0, none, "round_tick", round_tick(c.ram, RoundHooks{hook_call}); return kVoid;),
    P(0x1BE4A8, 0, integer, "round_frames", return I(s32(round_frames(c.ram)));),
    P(0x1BE4B0, 0, integer, "flow_result_flag_bit",
      return I(s32(flow_result_flag_bit(c.ram, c.arg(0))));),
    P(0x1BE528, 0, none, "clear_2a8c0f_11",
      c.ram[0x2A8C0F] = c.ram[0x2A8C10] = c.ram[0x2A8C11] = 0; return kVoid;),
    P(0x1BE540, 0, integer, "round_match_over", return I(s32(round_match_over(c.ram, c.arg(0), c.arg(1))));),
    P(0x1BE5C0, 0, integer, "flow_result_flags", return I(s32(flow_result_flags(c.ram)));),
    P(0x1BF2A8, 0, none, "copy_e00_to_4b4_points",
      copy_e00_to_4b4_points(c.ram, c.arg(0)); return kVoid;),
    P(0x1BF2F0, 0, none, "copy_e00_to_538", copy_e00_to_538(c.ram, c.arg(0)); return kVoid;),
    P(0x1BF318, 0x1A0, none, "body_push_solve", body_push_solve(c.ram, c.arg(0), c.arg(1), c.sp); return kVoid;),
    P(0x1BFB28, 0, none, "flow_copy_e00_538_all", flow_copy_e00_538_all(c.ram); return kVoid;),
    P(0x1C0FB0, 0, integer, "hit_test", return I(hit_test(c.ram, c.arg(0), c.arg(1), c.arg(2)));),
    P(0x1C1128, 0, integer, "hit_test_s16",
      return I(s32(hit_test_s16(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x1C1150, 0, none, "fighter_fill_29c_neg1",
      fighter_fill_29c_neg1(c.ram, c.arg(0)); return kVoid;),
    // The frame covers the original's 0xA0; the out-vector hooks scratch at +0x80.
    P(0x1C1240, 0xA0, none, "req_effect",
      req_effect(c.ram, c.arg(0), c.arg(1), c.arg(2), kEffectDispatchHooks); return kVoid;),
    P(0x1C27E8, 0x90, none, "record_scan_worker",
      record_scan_worker(c.ram, c.arg(0), c.arg(1), c.sp, hook_call_f); return kVoid;),
    P(0x1C2B08, 0x60, none, "record_scan_pump",
      record_scan_pump(c.ram, c.arg(0), hook_call_f); return kVoid;),
    // The 0x10-frame thunk of record_scan_worker with flag 0 (docs/specs/transition_pump.md §2).
    // (No brace-init commas here: the P macro would read them as argument separators.)
    P(0x1C2C18, 0x10, none, "record_scan_worker0_thunk", {
        u32 x[2] = {c.arg(0)};
        x[1] = 0;
        hook_call_f(c.ram, 0x1C27E8, x, 2, nullptr, 0);
        return kVoid;
    }),
    P(0x1C2C78, 0, integer, "ai_queue_hit_8022_1c2c78",
      return I(s32(ai_queue_hit_8022_1c2c78(c.ram, c.arg(0))));),
    // The original loads the AI block from the global 0x356178 and returns it in v0.
    P(0x1C3458, 0, integer, "ai_set_timer_44",
      return I(ai_set_timer_44(c.ram, rd32(c.ram, 0x356178), s32(c.arg(0))));),
    P(0x1C3940, 0, integer, "ai_frame_input",
      return I(s32(ai_frame_input(c.ram, c.arg(0), c.arg(1), c.arg(2),
                                  AiCoreCallHooks{hook_call})));),
    P(0x1C3A08, 0, integer, "ai_frame_input_thunk",
      return I(s32(ai_frame_input(c.ram, c.arg(0), c.arg(1), c.arg(2),
                                  AiCoreCallHooks{hook_call})));),
    {0x1C3E60, 0x350, Result::integer, ai_core, "ai_core_1c3e60"},
    P(0x1C557C, 0, integer, "leaf_zero", return I(s32(leaf_zero()));),
    P(0x1CA2D0, 0, integer, "leaf_one", return I(s32(leaf_one()));),
    P(0x1CA478, 0, integer, "ai_scan_10f_test", return I(s32(ai_scan_10f_test(c.ram, c.arg(0))));),
    P(0x1CAEF8, 0, integer, "ai_scan_1400_test", return I(s32(ai_scan_1400_test(c.ram, c.arg(0))));),
    // The original reads AI from 0x356178 and self from 0x35617C (inside its callees).
    P(0x1CB720, 0, integer, "ai_queue_pick",
      return I(ai_queue_pick(c.ram, rd32(c.ram, 0x356178), rd32(c.ram, 0x35617C)));),
    {0x1D2860, 0x20, Result::integer, ai_prob_ac, "ai_prob_callback_1d2860"},
    {0x1D2958, 0x20, Result::integer, ai_prob_b0, "ai_prob_callback_1d2958"},
    P(0x1D3DD8, 0, integer, "leaf_minus_one", return I(s32(leaf_minus_one()));),
    P(0x1D3DE0, 0, integer, "leaf_minus_one", return I(s32(leaf_minus_one()));),
    P(0x1D3DE8, 0, integer, "flow_find_30c950",
      return I(s32(flow_find_30c950(c.ram, c.arg(0), c.arg(1))));),
    P(0x1D3F10, 0, none, "flow_clear_2b61ec_pair", flow_clear_2b61ec_pair(c.ram); return kVoid;),
    P(0x1D4450, 0, real, "sdk::sin_poly", return F(sdk::sin_poly(c.farg(0)));),
    P(0x1D4498, 0, real, "sdk::sin_poly_fold", return F(sdk::sin_poly_fold(c.farg(0)));),
    P(0x1D44E8, 0, real, "sdk::cos_poly", return F(sdk::cos_poly(c.farg(0)));),
    P(0x1D4520, 0, real, "sdk::rand_float_0_to_1", return F(sdk::rand_float_0_to_1(c.ram));),
    P(0x1D4690, 0, real, "vec::len3", return F(vec::len3(c.ram, c.arg(0)));),
    P(0x1D49F8, 0, integer, "steps_to_one_halve_up", return I(steps_to_one_halve_up(c.arg(0)));),
    P(0x1D4CF8, 0, none, "vec::add4_to", vec::add4_to(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1D4D18, 0, none, "vec::add3_to", vec::add3_to(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1D4D38, 0, none, "vec::sub4_to", vec::sub4_to(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1D4D58, 0, none, "vec::sub3_to", vec::sub3_to(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1D4D78, 0, none, "vec::mul4_to", vec::mul4_to(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1D4D98, 0, none, "vec::mul3_to", vec::mul3_to(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1D4DB8, 0, none, "sdk::quad_scale",
      sdk::quad_scale(c.ram, c.arg(0), c.arg(1), c.farg(0)); return kVoid;),
    P(0x1D4DD8, 0, none, "sdk::quad_scale3",
      sdk::quad_scale3(c.ram, c.arg(0), c.arg(1), c.farg(0)); return kVoid;),
    P(0x1D4DF8, 0, none, "vec::div_w_to",
      vec::div_w_to(c.ram, c.arg(0), c.arg(1), c.farg(0)); return kVoid;),
    P(0x1D4E90, 0, integer, "vec::normalize3_to",
      return I(vec::normalize3_to(c.ram, c.arg(0), c.arg(1)));),
    P(0x1D4ED8, 0, none, "vec::lerp4_to",
      vec::lerp4_to(c.ram, c.arg(0), c.arg(1), c.arg(2), c.farg(0)); return kVoid;),
    P(0x1D4F58, 0, none, "vec::cross_vu_to", vec::cross_vu_to(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1D4F78, 0, real, "vec::dot3",
      return F(vec::dot3(vec::load(c.ram, c.arg(0)), vec::load(c.ram, c.arg(1))));),
    P(0x1D5750, 0, none, "vec::vec_mat_to",
      vec::vec_mat_to(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    // vf9 keeps row 1 of the first matrix (lqc2 $vf9, 0x10($a1)), read before the product is stored.
    P(0x1D57C0, 0, none, "vec::mat_mul_to", {
        const vec::V4 r1 = vec::load(c.ram, (c.arg(1) + 0x10) & ~15u);
        vec::mat_mul_to(c.ram, c.arg(0), c.arg(1), c.arg(2));
        for (u32 l = 0; l < 4; l++)
            vu0_vf9()[l] = r1.v[l];
        return kVoid;
    }),
    P(0x1D58A8, 0, none, "vec::transpose_to", vec::transpose_to(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1D58F0, 0, none, "vec::rigid_inverse_to",
      vec::rigid_inverse_to(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1D5958, 0, none, "vec::copy_add_row3_to",
      vec::copy_add_row3_to(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1D5990, 0, none, "vec::copy_m", vec::copy_m(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1D59D8, 0, none, "vec::identity_to", vec::identity_to(c.ram, c.arg(0)); return kVoid;),
    P(0x1D5A20, 0x30, none, "mat_rot_zyx_to", mat_rot_zyx_to(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1D5BF0, 0, none, "sdk::rot_x_compose",
      sdk::rot_x_compose(c.ram, c.arg(0), c.arg(1), c.farg(0)); return kVoid;),
    P(0x1D5C60, 0, none, "sdk::rot_y_compose",
      sdk::rot_y_compose(c.ram, c.arg(0), c.arg(1), c.farg(0)); return kVoid;),
    P(0x1D5CD0, 0, none, "sdk::rot_z_compose",
      sdk::rot_z_compose(c.ram, c.arg(0), c.arg(1), c.farg(0)); return kVoid;),
    P(0x1D5D40, 0, none, "mat_project_one", mat_project_to(c.ram, c.arg(0), c.arg(1), c.arg(2), 1, c.arg(3) != 0); return kVoid;),
    P(0x1D5D90, 0, none, "mat_project_to",
      mat_project_to(c.ram, c.arg(0), c.arg(1), c.arg(2), s32(c.arg(3)), c.arg(4) != 0); return kVoid;),
    P(0x1D5DF0, 0, none, "flow_lookat_matrix",
      flow_lookat_matrix(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3)); return kVoid;),
    P(0x1D5EE0, 0, real, "obj_init_floats_40",
      return F(obj_init_floats_40(c.ram, c.arg(0), rd32(c.ram, c.sp), c.f));),
    P(0x1D61A8, 0, none, "zero_64", zero_64(c.ram, c.arg(0)); return kVoid;),
    P(0x1D6668, 0, none, "flow_mat_euler_build",
      flow_mat_euler_build(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1D68C0, 0, none, "sdk::rot_y_write", sdk::rot_y_write(c.ram, c.arg(0), c.farg(0)); return kVoid;),
    P(0x1D6918, 0, none, "sdk::rot_y_transpose_write",
      sdk::rot_y_transpose_write(c.ram, c.arg(0), c.farg(0)); return kVoid;),
    P(0x1D6A08, 0, none, "mat_scale_rows3", mat_scale_rows3(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1D6BD8, 0, none, "layout_proj_rows", layout_proj_rows(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1D6C10, 0, none, "mat_row3_through", mat_row3_through(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1DC5A0, 0, integer, "text_icon_width", return I(text_icon_width(c.ram, c.arg(0)));),
    P(0x1DCC00, 0, none, "obj_pack_all", obj_pack_all(c.ram, c.arg(0)); return kVoid;),
    P(0x1DDDE8, 0, none, "round_clear_19b_pair_set_357780",
      round_clear_19b_pair_set_357780(c.ram); return kVoid;),
    P(0x1DE1D0, 0, integer, "flow_clear_357870_slot",
      return I(s32(flow_clear_357870_slot(c.ram, c.arg(0))));),
    P(0x1DE450, 0, integer, "flow_enable_port",
      return I(s32(flow_enable_port(c.ram, c.arg(0), c.arg(1))));),
    P(0x1DE760, 0, integer, "flow_get_357864", return I(s32(flow_get_357864(c.ram)));),
    P(0x1DFFD0, 0, integer, "flow_get_3564b8", return I(flow_get_3564b8(c.ram));),
    P(0x1DFFF0, 0, integer, "hud_story_flag", return I(s32(hud_story_flag(c.ram)));),
    P(0x1E05E0, 0x30, integer, "pads_present", return I(pads_present(c.ram, hook_call_f));),
    P(0x1E0630, 0x20, integer, "preload_advance",
      return I(preload_advance(c.ram, hook_call_f, c.arg(0)));),
    P(0x1E0680, 0, none, "preload_end",
      return kVoid;),
    P(0x1E0688, 0, none, "preload_start",
      preload_start(c.ram, c.arg(0)); return kVoid;),
    P(0x1E0690, 0x10, none, "preload_frame",
      preload_frame(c.ram, hook_call_f); return kVoid;),
    P(0x1E0968, 0x90, integer, "menu_build_entries",
      return I(menu_build_entries(c.ram, hook_call_f, c.arg(0)));),
    P(0x1E0A60, 0, integer, "menu_entries", wr32(c.ram, c.arg(0), rd32(c.ram, 0x357894)); return I(0x36C150u);),
    P(0x1E0A90, 0, integer, "menu_cursor", return I(rd32(c.ram, 0x36C288));),
    P(0x1E0AA0, 0x60, none, "main_menu_frame", main_menu_frame(c.ram, hook_call_f); return kVoid;),
    P(0x1E1468, 0x40, none, "options_rows", options_rows(c.ram, hook_call_f, c.arg(0)); return kVoid;),
    P(0x1E15D0, 0x50, none, "options_defaults", options_defaults(c.ram, hook_call_f, c.arg(0)); return kVoid;),
    P(0x1E1680, 0x30, integer, "options_slider", return I(s32(options_slider(c.ram, hook_call_f, c.arg(1), s32(c.arg(2)))));),
    P(0x1E1710, 0x40, integer, "options_choice", return I(s32(options_choice(c.ram, hook_call_f, c.arg(1), s32(c.arg(2)))));),
    P(0x1E17B0, 0x50, none, "options_navigate", options_navigate(c.ram, hook_call_f, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1E1A20, 0x90, none, "options_frame", options_frame(c.ram, hook_call_f); return kVoid;),
    P(0x1E2050, 0, integer, "options_block_ptr", return I(s32(options_block_ptr()));),
    P(0x1E2138, 0x40, none, "first_boot_choose",
      first_boot_choose(c.ram, hook_call_f, c.arg(0)); return kVoid;),
    P(0x1E21A0, 0, integer, "first_boot_pending",
      return I(c.ram[0x36C2EE] == 0);),
    P(0x1E2208, 0, integer, "force_card_checked",
      return I(c.ram[0x36C2EF]);),
    P(0x1E2218, 0, none, "force_card_set_checked",
      c.ram[0x36C2EF] = 1; return kVoid;),
    P(0x1E2228, 0, integer, "menu_notice_pending",
      return I(c.ram[0x36C2F0]);),
    P(0x1E2238, 0, none, "menu_notice_clear",
      c.ram[0x36C2F0] = 0; return kVoid;),
    P(0x1E2248, 0, integer, "flow_get_36c2f1", return I(s32(flow_get_36c2f1(c.ram)));),
    P(0x1E22A0, 0, none, "select_set_cell_byte", c.ram[0x36C2EB + c.arg(0)] = u8(c.arg(1)); return kVoid;),
    P(0x1E2930, 0, integer, "options_pad_page_b", return I(s32(rd32(c.ram, 0x30D858 + 4 * c.arg(1) + 8 * c.arg(0))));),
    P(0x1E2950, 0, integer, "options_pad_page_a", return I(s32(rd32(c.ram, 0x30D868 + 4 * c.arg(1) + 8 * c.arg(0))));),
    P(0x1E2B30, 0x60, none, "options_pads_reset",
      options_pads_reset(c.ram, hook_call_f); return kVoid;),
    P(0x1E2C80, 0, integer, "select_check_never", return I(0);),
    P(0x1E2C88, 0, integer, "select_check_always", return I(1);),
    P(0x1E2C90, 0, integer, "select_voice_id", return I(s32(rd16(c.ram, 0x30ED80 + 8 * c.arg(0))));),
    P(0x1E2DA0, 0x10, integer, "select_entry_call", return I(s32(select_entry_call(c.ram, c.a, c.sp, hook_call_f)));),
    P(0x1E2DD8, 0, integer, "select_slot_unlocked", return I(s32((rd32(c.ram, 0x35789C) >> (c.arg(0) & 31)) & 1));),
    P(0x1E2E60, 0, integer, "file_id_10", return I(s32(file_id_10(c.ram, c.arg(0))));),
    P(0x1E2F10, 0, integer, "select_costume_count", return I(s32(s16(rd16(c.ram, 0x2BA626 + 0xC * c.arg(0)))));),
    P(0x1E2F50, 0, integer, "select_table_word", return I(s32(select_table_word(c.ram, c.arg(0), c.arg(1))));),
    P(0x1E2F80, 0, integer, "select_entry_bit", return I(s32(s16(rd16(c.ram, 0x30E100 + 0x1C * c.arg(0) + 2))));),
    P(0x1E2FA0, 0, integer, "file_char_id", return I(file_char_id(ByteSpan(c.ram), c.arg(0)));),
    P(0x1E2FC0, 0, integer, "select_entry_by_id", return I(s32(select_entry_by_id(c.ram, c.arg(0))));),
    P(0x1E2FF8, 0, integer, "file_entry_word4", return I(s32(file_entry_word4(c.ram, c.arg(0))));),
    P(0x1E30B8, 0, integer, "select_cell", return I(s32(0x30F078 + 6 * c.arg(0)));),
    P(0x1E30D8, 0, none, "select_tail_empty", return kVoid;),
    P(0x1E3140, 0x70, integer, "select_stage_step", return I(s32(select_stage_step(c.ram, hook_call_f, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x1E34A0, 0x20, none, "select_set_fighter", select_set_fighter(c.ram, hook_call_f, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1E34F8, 0x50, none, "select_stream", select_stream(c.ram, hook_call_f, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1E3618, 0x40, none, "select_stage_list", select_stage_list(c.ram, hook_call_f, c.arg(0)); return kVoid;),
    P(0x1E36B8, 0x80, none, "select_preload", select_preload(c.ram, hook_call_f, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1E3810, 0, none, "select_take_state", c.ram[c.arg(0) + 0x20] = c.ram[c.arg(0) + 0x21]; return kVoid;),
    P(0x1E3820, 0, none, "select_reset_countdown", wr32(c.ram, c.arg(0) + 8, 0x708); return kVoid;),
    P(0x1E3830, 0, integer, "select_countdown_low", return I(s32(rd32(c.ram, c.arg(0) + 8)) < 0x3C ? 1 : 0);),
    P(0x1E3840, 0, none, "select_one_pick", wr32(c.ram, c.arg(0) + 0x38, 0); wr32(c.ram, c.arg(0) + 0x34, 1); return kVoid;),
    P(0x1E3850, 0x40, none, "select_one_pick_handicap", wr32(c.ram, c.arg(0) + 0x38, 0); wr32(c.ram, c.arg(0) + 0x34, 1); wr32(c.ram, c.arg(0) + 0x60, rd16(c.ram, 0x2A8C3E + 4 * c.arg(1))); return kVoid;),
    P(0x1E38A0, 0, none, "select_team_picks", wr32(c.ram, c.arg(0) + 0x38, 0); wr32(c.ram, c.arg(0) + 0x34, c.ram[0x2A8C6D + 13 * c.arg(1)]); for (u32 i = 0; i < 8; i++) wr32(c.ram, c.arg(0) + 0x40 + 4 * i, 0xFFFFFFFFu); return kVoid;),
    P(0x1E38F8, 0, integer, "select_cursor_slot", return I(s32(rd32(c.ram, c.arg(0)) == 8 ? rd32(c.ram, c.arg(0) + 4) : rd16(c.ram, 0x30F078 + 6 * rd32(c.ram, c.arg(0)))));),
    P(0x1E3928, 0x30, none, "select_move_cursor", select_move_cursor(c.ram, hook_call_f, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1E3A28, 0x30, none, "select_pick_count", select_pick_count(c.ram, hook_call_f, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1E3AB0, 0x30, none, "select_handicap", select_handicap(c.ram, hook_call_f, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1E3B48, 0x20, none, "select_record_pick", select_record_pick(c.ram, hook_call_f, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1E3BA8, 0x20, integer, "select_take_back", return I(s32(select_take_back(c.ram, hook_call_f, c.arg(0))));),
    P(0x1E3C28, 0x30, none, "select_set_partner_file", if (hook_call_f(c.ram, 0x197BF0, std::array<u32, 1>{u32(s32(s8(c.ram[c.arg(0) + 0x23])))}.data(), 1, nullptr, 0) == 0) wr32(c.ram, c.arg(0) + 0x10, c.arg(1)); return kVoid;),
    P(0x1E3C68, 0, none, "select_state_bytes", select_state_bytes(c.ram, c.arg(0)); return kVoid;),
    P(0x1E3CA8, 0xB0, integer, "select_decide", return I(s32(select_decide(c.ram, hook_call_f, c.arg(0), c.arg(1), c.arg(2), c.arg(3))));),
    P(0x1E4070, 0x90, integer, "select_player_step", return I(s32(select_player_step(c.ram, hook_call_f, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x1E4680, 0x80, integer, "select_players_frame", return I(s32(select_players_frame(c.ram, hook_call_f, c.arg(0), c.arg(1))));),
    P(0x1E47A0, 0x70, none, "select_setup_players", select_setup_players(c.ram, hook_call_f, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1E48A0, 0xA0, none, "select_finish", select_finish(c.ram, hook_call_f, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1E4A68, 0x40, none, "select_mode_frame", select_mode_frame(c.ram, hook_call_f); return kVoid;),
    P(0x1E4D98, 0x40, integer, "select_next_costume", return I(s32(select_next_costume(c.ram, hook_call_f, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x1E4FB0, 0x20, none, "select_set_8c", wr32(c.ram, 0x36C410 + 0x8C, c.arg(0)); return kVoid;),
    P(0x1E4FD8, 0, integer, "select_players", return I(0x36C340);),
    P(0x1E4FE8, 0, integer, "select_record", return I(0x36C410);),
    P(0x1E4FF8, 0x20, integer, "select_port_absent", return I(s32(((rd32(c.ram, 0x36C410 + 4) >> (c.arg(0) & 31)) ^ 1) & 1));),
    P(0x1E5030, 0x30, integer, "select_port_status", return I(s32((((rd32(c.ram, 0x36C410 + 4) >> (c.arg(0) & 31)) ^ 1) & 1) | (rd32(c.ram, 0x357D84 + 4 * c.arg(0)) << 1)));),
    P(0x1E5070, 0, integer, "flow_player_file", return I(s32(flow_player_file(c.ram, c.arg(0))));),
    P(0x1E50A0, 0, none, "select_set_3578a0", wr32(c.ram, 0x3578A0 + 4 * c.arg(0), c.arg(1)); return kVoid;),
    P(0x1E50B8, 0, none, "select_set_3578a8", wr32(c.ram, 0x3578A8 + 4 * c.arg(0), c.arg(1)); return kVoid;),
    P(0x1E50D0, 0x10, integer, "select_rec_80", return I(s32(rd32(c.ram, 0x36C410 + 0x80)));),
    P(0x1E50F0, 0x40, integer, "select_stage_pick", return I(s32(select_stage_pick(c.ram, hook_call_f)));),
    P(0x1E51A0, 0x10, integer, "select_rec_88", return I(s32(rd32(c.ram, 0x36C410 + 0x88)));),
    P(0x1E51C0, 0x10, integer, "select_rec_14", return I(0x36C410 + 0x14);),
    P(0x1E51E0, 0x10, integer, "select_rec_10", return I(s32(rd32(c.ram, 0x36C410 + 0x10)));),
    P(0x1E5200, 0x10, integer, "select_rec_98", return I(s32(rd32(c.ram, 0x36C410 + 0x98)));),
    P(0x1E5220, 0x10, integer, "select_rec_94", return I(s32(rd32(c.ram, 0x36C410 + 0x94)));),
    P(0x1E7AF8, 0x40, integer, "select_ladder_pair", return I(s32(select_ladder_pair(c.ram, hook_call_f, c.arg(0), c.arg(1))));),
    P(0x1E8870, 0, none, "flow_clear_3578b4", flow_clear_3578b4(c.ram); return kVoid;),
    P(0x1E8930, 0, integer, "flow_get_3578b4_if", return I(flow_get_3578b4_if(c.ram, c.arg(0)));),
    P(0x1E8B08, 0, none, "flow_round_end_entry0",
      flow_round_end_entry0(c.ram, c.arg(0), [](std::span<u8> ram, u32 addr, const u32*, u32) {
          return u32(dispatch(ram, addr, nullptr, 0).v0);
      });
      return kVoid;),
    P(0x1E9AE0, 0x160, none, "hud_credit_line",
      hud_credit_line(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4), c.sp, hook_call_f); return kVoid;),
    P(0x1E9B80, 0x50, none, "hud_credit",
      hud_credit(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), hook_call_f); return kVoid;),
    P(0x1E9C30, 0, none, "flow_frames_to_time",
      flow_frames_to_time(c.ram, c.arg(0)); return kVoid;),
    P(0x1E9C98, 0x150, none, "hud_table_line",
      hud_table_line(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4), c.sp, hook_call_f); return kVoid;),
    P(0x1E9D18, 0x50, none, "hud_coin_prompt",
      hud_coin_prompt(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), hook_call_f); return kVoid;),
    P(0x1E9E20, 0, integer, "flow_get_356710", return I(s32(flow_get_356710(c.ram)));),
    P(0x1E9E60, 0x10, integer, "select_stage_unlock", return I(s32(hook_call_f(c.ram, rd32(c.ram, 0x2BC398 + 12 * c.arg(0)), nullptr, 0, nullptr, 0)));),
    P(0x1E9E98, 0, integer, "stage_always", return I(1);),
    P(0x1E9EA0, 0, integer, "stage_never", return I(0);),
    P(0x1E9EE8, 0, integer, "select_table_2bc390", return I(s32(rd32(c.ram, 0x2BC390 + 12 * c.arg(0))));),
    P(0x1EAA48, 0, none, "flow_bump_36ee5c",
      flow_bump_36ee5c(c.ram, c.arg(0), c.arg(1), [](std::span<u8> ram, u32 addr, const u32*, u32) {
          return u32(dispatch(ram, addr, nullptr, 0).v0);
      });
      return kVoid;),
    P(0x1EAB28, 0, none, "flow_bump_36ee5c_mod19",
      flow_bump_36ee5c_mod19(c.ram, c.arg(0), [](std::span<u8> ram, u32 addr, const u32*, u32) {
          return u32(dispatch(ram, addr, nullptr, 0).v0);
      });
      return kVoid;),
    P(0x1EADD8, 0x40, none, "hud_timeout_pct", hud_timeout_pct(c.ram, c.sp, hook_call_f); return kVoid;),
    P(0x1EAEA0, 0x50, none, "hud_label",
      hud_label(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), hook_call_f); return kVoid;),
    P(0x1EAF10, 0x60, none, "hud_stage_time",
      hud_stage_time(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.sp, hook_call_f); return kVoid;),
    P(0x1EAFE8, 0, integer, "flow_meter_tiebreak_draw",
      return I(s32(flow_meter_tiebreak_draw(c.ram, HudDrawHooks{hook_call})));),
    P(0x1EB068, 0x150, none, "hud_wins", hud_wins(c.ram, c.arg(0), c.arg(1), c.arg(2), c.sp, hook_call_f); return kVoid;),
    P(0x1EB130, 0x10, none, "hud_rank", hud_rank(c.ram, c.arg(0), c.arg(1), c.arg(2), hook_call_f); return kVoid;),
    P(0x1EB188, 0x30, none, "hud_top_case",
      hud_top_case(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), hook_call_f); return kVoid;),
    P(0x1EB328, 0, integer, "flow_hud_kind",
      return I(s32(flow_hud_kind(c.ram, c.arg(0), c.arg(1))));),
    P(0x1EB400, 0x20, integer, "hud_code_kind4", return I(s32(hud_code_kind4(c.ram, c.arg(0), c.arg(1), hook_call_f)));),
    P(0x1EB498, 0x10, integer, "hud_code_kind5", return I(s32(hud_code_kind5(c.ram, c.arg(0), c.arg(1), hook_call_f)));),
    P(0x1EB4D8, 0x20, integer, "hud_code_kind6", return I(s32(hud_code_kind6(c.ram, c.arg(0), c.arg(1), hook_call_f)));),
    P(0x1EB560, 0, integer, "hud_code_kind9", return I(s32(hud_code_kind9(c.ram, c.arg(0), c.arg(1))));),
    P(0x1EB578, 0, integer, "hud_code_kind8", return I(s32(hud_code_kind8(c.ram, c.arg(0), c.arg(1))));),
    P(0x1EB590, 0, integer, "hud_code_kind2", return I(s32(hud_code_kind2(c.ram, c.arg(0), c.arg(1))));),
    P(0x1EB5A8, 0x50, none, "hud_top_line", hud_top_line(c.ram, c.arg(0), hook_call_f); return kVoid;),
    P(0x1EB758, 0x30, none, "hud_driver", hud_driver(c.ram, hook_call_f); return kVoid;),
    P(0x1EC070, 0, integer, "flow_or_u8_set_1cd58c3",
      return I(s32(flow_or_u8_set_1cd58c3(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x1EC0A0, 0, integer, "unlock_bit", return I(s32(unlock_bit(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x1EC0B8, 0, integer, "flow_or_bit_u64_set_1cd58c3",
      return I(s32(flow_or_bit_u64_set_1cd58c3(c.ram, c.arg(0), c.arg(1))));),
    P(0x1EC100, 0, none, "unlock_entries_apply",
      unlock_entries_apply(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1EC1A0, 0, integer, "options_unlock_char",
      return I(s32(options_unlock_char(c.ram, c.arg(0))));),
    P(0x1EC350, 0x40, integer, "select_entry_unlocked", return I(s32(select_entry_unlocked(c.ram, c.arg(0), hook_call_f)));),
    P(0x1EC490, 0, integer, "options_theater_flag", return I(s32(options_theater_flag(c.ram)));),
    P(0x1EC558, 0x10, integer, "all_unlocked_9",
      return I((rd32(c.ram, hook_call_f(c.ram, 0x1E2050, nullptr, 0, nullptr, 0) + 0x50) & 0x1FF) == 0x1FF);),
    P(0x1EC678, 0, integer, "text_lead_table_byte", return I(s32(text_lead_table_byte(c.ram, c.arg(0))));),
    P(0x1EE290, 0, integer, "magic_tim2_clt2", return I(magic_tim2_clt2(c.ram, c.arg(0)));),
    P(0x1EE2C8, 0, integer, "leaf_identity", return I(s32(leaf_identity(c.arg(0))));),
    P(0x1EE2D0, 0, integer, "obj_addr_walk_if_6_gt_i",
      return I(s32(obj_addr_walk_if_6_gt_i(c.ram, c.arg(0), c.arg(1))));),
    P(0x1EE460, 0, integer, "obj_addr_sum_if_11_gt_i",
      return I(s32(obj_addr_sum_if_11_gt_i(c.ram, c.arg(0), c.arg(1))));),
    P(0x1EE4C8, 0, integer, "obj_addr_if_4_set", return I(s32(obj_addr_if_4_set(c.ram, c.arg(0))));),
    P(0x1EE4F0, 0, integer, "obj_word_by_index_or_8",
      return I(s32(obj_word_by_index_or_8(c.ram, c.arg(0), c.arg(1))));),
    P(0x1EE550, 0, none, "obj_pair_set_if_11_ge2",
      obj_pair_set_if_11_ge2(c.ram, c.arg(0), u64(s64(s32(c.arg(1)))), u64(s64(s32(c.arg(2)))),
                             c.arg(3));
      return kVoid;),
    P(0x1EE580, 0, wide, "obj_pack_descriptor",
      return W(obj_pack_descriptor(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4 + 0),
                                   c.arg(4 + 1), c.arg(4 + 2)));),
    P(0x1EE6B0, 0, wide, "obj_flag_pack_11",
      return W(obj_flag_pack_11(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4), c.arg(5),
                                c.arg(6)));),
    P(0x1EE708, 0, wide, "obj_pack_blocks",
      return W(obj_pack_blocks(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4 + 0)));),
    P(0x1EEF98, 0, integer, "ceil_log2_u32", return I(s32(ceil_log2_u32(c.arg(0))));),
    P(0x1EEFD0, 0, integer, "obj_size_blocks64", return I(s32(obj_size_blocks64(c.arg(0), c.arg(1))));),
    P(0x1EF000, 0, integer, "obj_swizzle_tail_offset",
      return I(s32(obj_swizzle_tail_offset(c.arg(0), c.arg(1), c.arg(2))));),
    P(0x1EF128, 0, none, "flow_clear_356888", flow_clear_356888(c.ram); return kVoid;),
    P(0x1EF298, 0, wide, "obj_pack_descriptor_table",
      return W(obj_pack_descriptor_table(c.ram));),
    P(0x1EF420, 0, none, "flow_set_35688c", flow_set_35688c(c.ram, c.arg(0)); return kVoid;),
    P(0x1EF7F0, 0xD0, none, "glyph_packet",
      glyph_packet(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4), c.arg(5), c.farg(0), c.farg(1), c.sp,
                   hook_call_f);
      return kVoid;),
    P(0x1EFBB0, 0xC0, none, "select_timer_digits",
      select_timer_digits(c.ram, c.arg(0), c.arg(1), s32(c.arg(2)), c.farg(0), c.farg(1), hook_call_f); return kVoid;),
    P(0x1EFCE8, 0, none, "flow_clear_392730_heads",
      flow_clear_392730_heads(c.ram); return kVoid;),
    P(0x1EFD20, 0, integer, "flow_announce_text",
      return I(s32(flow_announce_text(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4 + 0),
                                      c.arg(4 + 1), c.farg(0))));),
    P(0x1F0258, 0x10, none, "title_request",
      title_request(c.ram, hook_call_f); return kVoid;),
    P(0x1F02A0, 0x10, integer, "title_loaded",
      const u32 slot = 0x4C; return I(hook_call_f(c.ram, 0x201A88, &slot, 1, nullptr, 0));),
    P(0x1F0340, 0x10, none, "front_release_layouts",
      front_release_layouts(c.ram, hook_call_f); return kVoid;),
    P(0x1F0468, 0x90, none, "hud_sprite_push",
      hud_sprite_push(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4), c.arg(5), c.arg(6),
                      c.farg(0), hook_call_f); return kVoid;),
    P(0x1F0538, 0x60, none, "hud_quad_push",
      hud_quad_push(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.farg(0), hook_call_f); return kVoid;),
    P(0x1F0700, 0xB0, none, "hud_timer_digits",
      hud_timer_digits(c.ram, c.arg(0), c.arg(1), c.arg(2), s32(c.arg(3)), hook_call_f); return kVoid;),
    P(0x1F0940, 0xB0, integer, "hud_digits",
      return I(s32(hud_digits(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), hook_call_f)));),
    P(0x1F0A80, 0x90, none, "hud_plate_push",
      hud_plate_push(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4), c.arg(5), c.arg(6),
                     c.farg(0), hook_call_f); return kVoid;),
    P(0x1F0B50, 0xC0, none, "hud_pips_rest", hud_pips_rest(c.ram, c.arg(0), c.arg(1), hook_call_f); return kVoid;),
    P(0x1F0F50, 0, none, "hud_pip_flag", hud_pip_flag(c.ram, c.arg(0)); return kVoid;),
    P(0x1F0F78, 0xA0, none, "hud_pips", hud_pips(c.ram, hook_call_f); return kVoid;),
    P(0x1F1260, 0, none, "hud_trail_start", hud_trail_start(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x1F13E8, 0x70, none, "hud_trail_draw", hud_trail_draw(c.ram, hook_call_f); return kVoid;),
    P(0x1F1628, 0x130, none, "hud_fill", hud_fill(c.ram, c.sp, hook_call_f); return kVoid;),
    P(0x1F2100, 0x40, integer, "hud_win_counter",
      return I(s32(hud_win_counter(c.ram, c.arg(0), c.arg(1), c.arg(2), hook_call_f)));),
    P(0x1F21B8, 0x10, none, "select_seen_update", select_seen_update(c.ram); return kVoid;),
    P(0x1F22A8, 0, none, "select_seen_clear", select_seen_clear(c.ram); return kVoid;),
    P(0x1F22B0, 0, integer, "select_seen", return I(s32(select_seen(c.ram, c.arg(0))));),
    P(0x1F2360, 0x90, none, "front_sprite7b_push",
      front_sprite7b_push(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4), c.arg(5), c.arg(6), c.farg(0),
                          hook_call_f); return kVoid;),
    P(0x1F2430, 0x90, none, "front_sprite_push",
      front_sprite_push(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4), c.arg(5), c.arg(6), c.farg(0),
                        hook_call_f); return kVoid;),
    P(0x1F2500, 0x90, none, "front_quad_push",
      front_quad_push(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.farg(0), c.farg(1), c.farg(2), c.sp,
                      hook_call_f); return kVoid;),
    P(0x1F2830, 0x90, none, "front_quad83_push",
      front_quad83_push(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.farg(0), c.farg(1), c.farg(2), c.sp,
                        hook_call_f); return kVoid;),
    P(0x1F2B60, 0x90, none, "front_grid_quad_push",
      front_grid_quad_push(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.farg(0), c.farg(1), c.farg(2), c.sp,
                           hook_call_f); return kVoid;),
    P(0x1F2E70, 0x80, none, "front_quad80_push",
      front_quad80_push(c.ram, c.arg(0), c.arg(1), c.arg(2), c.farg(0), c.farg(1), c.farg(2), c.sp, hook_call_f);
      return kVoid;),
    P(0x1F3170, 0x80, none, "front_quad89_push",
      front_quad89_push(c.ram, c.arg(0), c.arg(1), c.arg(2), c.farg(0), c.farg(1), c.farg(2), c.sp, hook_call_f);
      return kVoid;),
    P(0x1F3470, 0x90, none, "front_quad89_uv_push",
      front_quad89_uv_push(c.ram, c.arg(0), c.arg(1), c.arg(2), c.farg(0), c.farg(1), c.farg(2), c.farg(3),
                           c.farg(4), c.sp, hook_call_f);
      return kVoid;),
    P(0x1F3970, 0x40, none, "select_bar", select_bar(c.ram, hook_call_f); return kVoid;),
    P(0x1F3AF0, 0x20, none, "select_portrait_quad",
      select_portrait_quad(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.farg(0), c.sp, hook_call_f);
      return kVoid;),
    P(0x1F3BE8, 0x10, none, "select_frame_tile",
      select_frame_tile(c.ram, c.arg(0), c.arg(1), c.farg(0), c.sp, hook_call_f); return kVoid;),
    P(0x1F3C28, 0x160, none, "select_panels", select_panels(c.ram, c.arg(0), c.arg(1), c.sp, hook_call_f); return kVoid;),
    P(0x1F42C8, 0x1A0, none, "select_grid", select_grid(c.ram, c.arg(0), c.arg(1), c.sp, hook_call_f); return kVoid;),
    P(0x1F4888, 0x230, none, "select_cursors", select_cursors(c.ram, c.arg(0), c.arg(1), c.sp, hook_call_f); return kVoid;),
    P(0x1F4DA8, 0x160, none, "select_name_plate",
      select_name_plate(c.ram, c.arg(0), c.arg(1), s32(c.arg(2)), s32(c.arg(3)), c.farg(0), c.sp, hook_call_f);
      return kVoid;),
    P(0x1F5228, 0xE0, none, "select_name_plates", select_name_plates(c.ram, c.arg(0), c.arg(1), hook_call_f); return kVoid;),
    P(0x1F57C8, 0x40, none, "select_headers", select_headers(c.ram, hook_call_f); return kVoid;),
    P(0x1F5B30, 0x180, none, "select_stage_panel", select_stage_panel(c.ram, c.arg(0), c.arg(1), c.sp, hook_call_f); return kVoid;),
    P(0x1F6800, 0x50, none, "select_timer", select_timer(c.ram, s32(c.arg(0)), hook_call_f); return kVoid;),
    P(0x1F6A40, 0x40, none, "select_level_fade", select_level_fade(c.ram, hook_call_f); return kVoid;),
    P(0x1F7288, 0x40, none, "select_draw", select_draw(c.ram, c.arg(0), c.arg(1), c.arg(2), hook_call_f); return kVoid;),
    P(0x1F7A50, 0x10, integer, "select_flag_52", return I(s32(select_flag_52(c.ram, hook_call_f)));),
    P(0x1FA710, 0, none, "flow_push_record_3568fc",
      flow_push_record_3568fc(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4), c.arg(5),
                              c.arg(6), c.farg(0)); return kVoid;),
    P(0x1FA858, 0, integer, "flow_39ae40_fade_tick",
      return I(s32(flow_39ae40_fade_tick(c.ram)));),
    P(0x1FAB38, 0, none, "flow_set_1cc9060_58_clear_357afc_3568fc",
      flow_set_1cc9060_58_clear_357afc_3568fc(c.ram); return kVoid;),
    P(0x1FBB58, 0, integer, "glyph_index_310430", return I(glyph_index_310430(c.ram, s32(s8(c.arg(0)))));),
    P(0x1FE3C8, 0x10, none, "video_request",
      video_request(c.ram, hook_call_f); return kVoid;),
    P(0x1FE498, 0x10, integer, "video_loaded",
      return I(video_loaded(c.ram, hook_call_f));),
    P(0x1FEA00, 0, none, "select_set_39b118", wr32(c.ram, 0x39B118, c.arg(0)); return kVoid;),
    P(0x1FEA10, 0, none, "select_set_39b11c", wr32(c.ram, 0x39B11C, c.arg(0)); return kVoid;),
    P(0x1FEA20, 0x10, none, "select_set_level", select_set_level(c.ram, c.farg(0), hook_call_f); return kVoid;),
    P(0x1FECD0, 0, none, "flow_fill_39b128_records",
      flow_fill_39b128_records(c.ram, c.arg(0)); return kVoid;),
    P(0x1FEF68, 0, integer, "rig_1b348d0_addr", return I(s32(rig_1b348d0_addr(c.ram, c.arg(0))));),
    P(0x1FF368, 0, none, "obj_list_130_fixup",
      obj_list_130_fixup(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1FF3C0, 0, none, "obj_lists130_fixup_all",
      obj_lists130_fixup_all(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x1FF438, 0, none, "rig_block9", rig_block9(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x2000A0, 0, integer, "record_block", return I(record_block(c.ram, c.arg(0), c.arg(1), c.arg(2)));),
    P(0x2000F8, 0, none, "rig_create",
      rig_create(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), RigHooks{hook_call}); return kVoid;),
    P(0x2001A0, 0, integer, "flow_s8_2c0988", return I(s32(flow_s8_2c0988(c.ram, c.arg(0))));),
    P(0x2001C8, 0, integer, "flow_s8_2c0989", return I(s32(flow_s8_2c0989(c.ram, c.arg(0))));),
    P(0x2001F0, 0, none, "rig_textures", rig_textures(c.ram, c.arg(0), c.arg(1), RigHooks{hook_call}); return kVoid;),
    P(0x200298, 0, none, "rig_build", rig_build(c.ram, c.arg(0), c.arg(1), RigHooks{hook_call}); return kVoid;),
    P(0x200D58, 0, none, "table_310ab0_normalize",
      table_310ab0_normalize(c.ram, c.arg(0), c.farg(0), c.farg(1), c.farg(2)); return kVoid;),
    P(0x200ED8, 0, none, "block_2c67f0_normalize", block_2c67f0_normalize(c.ram); return kVoid;),
    // The port writes the transformed point into the original's stack scratch.
    P(0x201130, 0x20, integer, "view_point_test", return I(view_point_test(c.ram, c.arg(0), c.arg(1), c.sp));),
    P(0x201338, 0, integer, "obj_init_scan_201338",
      return I(obj_init_scan_201338(c.ram, c.arg(0), c.arg(1)));),
    P(0x2019A0, 0, none, "res_slot_reset", res_slot_reset(c.ram, c.arg(0)); return kVoid;),
    P(0x2019C8, 0, none, "res_mark_empty", res_mark_empty(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x2019F8, 0x30, none, "res_cancel", res_cancel(c.ram, hook_call_f, c.arg(0)); return kVoid;),
    P(0x201A88, 0, integer, "slot_1c_eq3", return I(s32(slot_1c_eq3(c.ram, c.arg(0))));),
    P(0x201AB0, 0, none, "res_set_loaded", res_set_loaded(c.ram, c.arg(0)); return kVoid;),
    P(0x201AD0, 0, none, "res_request", res_request(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3)); return kVoid;),
    P(0x201B68, 0, integer, "slot_48_zero_1c_in_3_4",
      return I(s32(slot_48_zero_1c_in_3_4(c.ram, c.arg(0))));),
    P(0x201BA0, 0, integer, "slots_all_48_zero_1c_in_3_4",
      return I(s32(slots_all_48_zero_1c_in_3_4(c.ram)));),
    P(0x201BE8, 0x30, none, "res_release_slot", res_release_slot(c.ram, hook_call_f, c.arg(0), c.arg(1)); return kVoid;),
    P(0x201CF8, 0x30, none, "res_release", res_release(c.ram, hook_call_f, c.arg(0), c.arg(1)); return kVoid;),
    P(0x201D48, 0x30, none, "res_release_all", res_release_all(c.ram, hook_call_f); return kVoid;),
    P(0x201D98, 0x60, integer, "res_deps_ready", return I(s32(res_deps_ready(c.ram, hook_call_f, c.arg(0))));),
    P(0x201E38, 0, none, "slot_set_10_30_and_1c_20_3",
      slot_set_10_30_and_1c_20_3(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x201E68, 0x50, integer, "res_deps_loaded", return I(s32(res_deps_loaded(c.ram, c.arg(0))));),
    P(0x201EF0, 0, integer, "copy_14_10_34_30_set_1c_20_3",
      return I(s32(copy_14_10_34_30_set_1c_20_3(c.ram, c.arg(0))));),
    P(0x201F18, 0x40, integer, "res_list_loaded", return I(s32(res_list_loaded(c.ram, c.arg(0), c.arg(1))));),
    P(0x201F88, 0x40, none, "res_list_release", res_list_release(c.ram, hook_call_f, c.arg(0), c.arg(1)); return kVoid;),
    P(0x202000, 0x40, none, "res_list_mark_empty", res_list_mark_empty(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x202060, 0x40, none, "res_list_call_215528", res_list_call_215528(c.ram, hook_call_f, c.arg(0), c.arg(1)); return kVoid;),
    P(0x2020C0, 0x40, integer, "res_list_settled", return I(s32(res_list_settled(c.ram, c.arg(0), c.arg(1))));),
    P(0x202130, 0x70, none, "res_list_request",
      res_list_request(c.ram, hook_call_f, c.arg(0), c.arg(1), c.arg(2), c.arg(3)); return kVoid;),
    P(0x202208, 0, integer, "flow_setup_once_39b230",
      return I(s32(flow_setup_once_39b230(c.ram, c.arg(0))));),
    P(0x202400, 0x10, none, "flag_partner_slots",
      flag_partner_slots(c.ram, hook_call_f); return kVoid;),
    P(0x2024A0, 0x20, none, "flag_fighter_slots",
      flag_fighter_slots(c.ram, hook_call_f, c.arg(0)); return kVoid;),
    P(0x202620, 0, none, "clear_3569a0",
      wr32(c.ram, 0x3569A0 + 4 * c.arg(0), 0); return kVoid;),
    P(0x202728, 0, integer, "flow_get_35796c", return I(s32(flow_get_35796c(c.ram)));),
    P(0x2028B8, 0x10, none, "flag_stage_slots",
      flag_stage_slots(c.ram, hook_call_f); return kVoid;),
    P(0x202940, 0, none, "clear_3569a8",
      wr32(c.ram, 0x3569A8, 0); return kVoid;),
    P(0x202B28, 0x30, none, "flag_fighter_extras",
      flag_fighter_extras(c.ram, hook_call_f); return kVoid;),
    P(0x202CE8, 0, integer, "record_block_locate",
      return I(s32(record_block_locate(c.ram, c.arg(0), c.arg(1))));),
    P(0x202D78, 0x60, none, "res_loaded_hook",
      if (!res_loaded_hook(c.ram, hook_call_f, c.arg(0), c.sp)) return kDecline; return kVoid;),
    P(0x203978, 0x30, none, "res_reloaded_hook", res_reloaded_hook(c.ram, hook_call_f, c.arg(0), c.sp); return kVoid;),
    P(0x203A50, 0, none, "res_init", res_init(c.ram); return kVoid;),
    P(0x203E00, 0x460, none, "res_service", res_service(c.ram, hook_call_f); return kVoid;),
    P(0x204388, 0x50, integer, "area_fighter",
      return I(area_fighter(c.ram, c.arg(0), c.arg(1), c.arg(2)));),
    P(0x204480, 0x30, integer, "area_partner",
      return I(area_partner(c.ram, c.arg(0), c.arg(1)));),
    P(0x204510, 0x40, integer, "area_stage",
      return I(area_stage(c.ram, c.arg(0), c.arg(1)));),
    P(0x2045F0, 0x30, integer, "area_3",
      return I(area_3(c.ram, c.arg(0), c.arg(1)));),
    P(0x204698, 0x30, integer, "area_5",
      return I(area_5(c.ram, c.arg(0)));),
    P(0x2046F0, 0, none, "buffers_clear",
      buffers_clear(c.ram, c.arg(0)); return kVoid;),
    P(0x204738, 0x40, none, "release_fighters",
      release_fighters(c.ram, hook_call_f, c.sp); return kVoid;),
    P(0x2047A8, 0x30, none, "release_partners",
      release_partners(c.ram, hook_call_f, c.sp); return kVoid;),
    P(0x2047F8, 0x10, none, "release_slot_6e",
      release_slot_6e(c.ram, hook_call_f); return kVoid;),
    P(0x204818, 0x30, none, "release_stage",
      release_stage(c.ram, hook_call_f, c.sp); return kVoid;),
    P(0x204868, 0x20, none, "release_area3",
      release_area3(c.ram, hook_call_f, c.sp); return kVoid;),
    P(0x2048A8, 0x20, none, "release_area5",
      release_area5(c.ram, hook_call_f, c.sp); return kVoid;),
    P(0x2048E0, 0x10, none, "release_front",
      release_front(c.ram, hook_call_f); return kVoid;),
    P(0x204930, 0x10, none, "release_keep_fighters",
      release_keep_fighters(c.ram, hook_call_f); return kVoid;),
    P(0x204D08, 0x30, none, "buffers_front",
      buffers_front(c.ram, c.arg(0)); return kVoid;),
    P(0x204E28, 0, none, "buffers_select",
      buffers_select(c.ram, c.arg(0)); return kVoid;),
    P(0x2050C0, 0x10, none, "buffers_front_enter",
      buffers_front_enter(c.ram, hook_call_f); return kVoid;),
    P(0x205390, 0x10, none, "buffers_select_enter",
      buffers_select_enter(c.ram); return kVoid;),
    P(0x205B48, 0x10, none, "mode_resources",
      if (!mode_resources(c.ram, hook_call_f, c.arg(0), c.arg(1))) return kDecline; return kVoid;),
    P(0x205C10, 0x30, integer, "res_read_cap", return I(s32(res_read_cap(c.ram, hook_call_f, c.arg(0))));),
    P(0x205CD0, 0, none, "buffer_table_set", buffer_table_set(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x205CE8, 0, integer, "buffer_table_get", return I(s32(buffer_table_get(c.ram, c.arg(0))));),
    P(0x205DE8, 0, integer, "ext_block_ptr", return I(s32(ext_block_ptr()));),
    P(0x205DF8, 0, integer, "block_5cb000_ptr", return I(s32(block_5cb000_ptr()));),
    P(0x205E08, 0, integer, "block_5cd940_ptr", return I(s32(block_5cd940_ptr()));),
    P(0x205F60, 0, integer, "block_645240_ptr", return I(s32(block_645240_ptr()));),
    P(0x205FA0, 0, integer, "staging_buffer_ptr", return I(s32(staging_buffer_ptr(c.arg(0))));),
    P(0x205FC0, 0, integer, "block_71e300_at",
      return I(0x71E300 + c.arg(0));),
    P(0x205FD0, 0, integer, "moveset_decompress",
      return I(s32(moveset_decompress(c.ram, c.arg(0), c.arg(1))));),
    P(0x2062E0, 0, integer, "block_1b21640_ptr", return I(s32(block_1b21640_ptr()));),
    P(0x206310, 0, none, "sort_records_by_48", sort_records_by_48(c.ram, c.arg(0)); return kVoid;),
    P(0x2065A0, 0, none, "circle_list_link",
      circle_list_link(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x2065B0, 0, integer, "table_7f8_contains_key",
      return I(s32(table_7f8_contains_key(c.ram, c.arg(0), c.arg(1))));),
    P(0x206618, 0, integer, "circle_list_add",
      return I(s32(circle_list_add(c.ram, c.arg(0), c.arg(1))));),
    P(0x206688, 0, integer, "circle_list_add_word",
      return I(s32(circle_list_add_word(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x206790, 0, integer, "find_first_failing_record",
      return I(s32(find_first_failing_record(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3),
                                             c.arg(4), RecordPredHooks{hook_call})));),
    P(0x206810, 0, none, "obj_0c_records_3c_absolute",
      obj_0c_records_3c_absolute(c.ram, c.arg(0)); return kVoid;),
    P(0x206860, 0, integer, "obj_0c_records_3c_absolute_once",
      return I(obj_0c_records_3c_absolute_once(c.ram, c.arg(0)));),
    P(0x206960, 0, none, "copy_float3", copy_float3(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x206A78, 0, none, "obj_lerp_quad_w0",
      obj_lerp_quad_w0(c.ram, c.arg(0), c.arg(1), c.arg(2), c.farg(0)); return kVoid;),
    P(0x206AD8, 0, real, "progress_ratio",
      return F(progress_ratio(c.farg(0), c.farg(1), c.farg(2)));),
    P(0x206B40, 0, integer, "move_2f_in_1_to_3", return I(s32(move_2f_in_1_to_3(c.arg(0))));),
    P(0x207550, 0, none, "flow_set_357978_36_207550",
      flow_set_357978_36_207550(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x2075F8, 0, none, "flow_dec_357978_if_p2_pad",
      flow_dec_357978_if_p2_pad(c.ram); return kVoid;),
    P(0x207630, 0x40, none, "flow_blend_dir_to_state",
      flow_blend_dir_to_state(c.ram, c.arg(0), c.arg(1), c.sp); return kVoid;),
    P(0x207B80, 0x110, none, "end_pose_apply",
      end_pose_apply(c.ram, c.arg(0), c.arg(1), hook_call); return kVoid;),
    P(0x209170, 0, none, "leaf_noop", return kVoid;),
    P(0x209178, 0, none, "view_record_build", view_record_build(c.ram, c.arg(0)); return kVoid;),
    // Two ctl blocks: the routine's own frame plus the nested obj_chain_build's.
    P(0x209260, 0xB0, integer, "obj_chain_build_pair",
      return I(s32(obj_chain_build_pair(c.ram, c.arg(0), c.arg(1), c.arg(2), c.sp)));),
    P(0x209300, 0xB0, integer, "obj_chain_build_pair_to",
      return I(s32(obj_chain_build_pair_to(c.ram, c.arg(0), c.arg(1), c.arg(2), c.sp)));),
    P(0x209788, 0, none, "self_rel_table_relocate",
      self_rel_table_relocate(c.ram, c.arg(0)); return kVoid;),
    P(0x209828, 0, integer, "self_rel_table_relocate_once",
      return I(s32(self_rel_table_relocate_once(c.ram, c.arg(0))));),
    P(0x209E38, 0, integer, "scene_root_object", return I(s32(scene_root_object(c.ram, c.arg(0))));),
    P(0x209E58, 0, integer, "scene_holder_object", return I(s32(scene_holder_object(c.ram, c.arg(0))));),
    P(0x20AAC0, 0, none, "obj_list_set_5d_1d", obj_list_set_5d_1d(c.ram, c.arg(0)); return kVoid;),
    P(0x20ABE0, 0, none, "obj_list_find_60_set_58",
      obj_list_find_60_set_58(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x20AC28, 0, integer, "obj_list_collect_mats_20ac28",
      return I(s32(obj_list_collect_mats_20ac28(c.ram, c.arg(0))));),
    P(0x20ACD0, 0, none, "obj_list_60_collect_8",
      obj_list_60_collect_8(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3)); return kVoid;),
    P(0x20AD70, 0, integer, "obj_list_items_collect_type3",
      return I(s32(obj_list_items_collect_type3(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x20AE10, 0, wide, "obj_list_stage_items_20ae10",
      return W(obj_list_stage_items_20ae10(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3)));),
    P(0x20AEC8, 0, none, "obj_list_collect_sort_apply",
      obj_list_collect_sort_apply(c.ram); return kVoid;),
    P(0x20AFD8, 0, none, "obj_list_0c_append",
      obj_list_0c_append(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x20B160, 0, none, "player_set_moveset",
      player_set_moveset(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x20B1C8, 0, integer, "flow_set_moveset_25_slot_1f",
      return I(s32(flow_set_moveset_25_slot_1f(c.ram)));),
    P(0x20B730, 0, integer, "flow_get_1b33ae0", return I(s32(flow_get_1b33ae0(c.ram)));),
    P(0x20C318, 0, integer, "obj_chain_flush_records",
      return I(s32(obj_chain_flush_records(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x20C488, 0, integer, "obj_chain_flush_end",
      return I(s32(obj_chain_flush_end(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    // The ctl block lives on the original's stack frame.
    P(0x20C4E0, 0x50, integer, "obj_chain_build",
      return I(s32(obj_chain_build(c.ram, c.arg(0), c.arg(1), c.arg(2), c.sp)));),
    P(0x20C570, 0x50, integer, "obj_chain_build_swap",
      return I(s32(obj_chain_build_swap(c.ram, c.arg(0), c.arg(1), c.arg(2), c.sp)));),
    P(0x20C6A8, 0, integer, "obj_resolve_self_rel_34_64",
      return I(s32(obj_resolve_self_rel_34_64(c.ram, c.arg(0))));),
    P(0x20C958, 0, integer, "obj_collect_type3_68",
      return I(s32(obj_collect_type3_68(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x20CAB8, 0, integer, "flow_get_1b33b08", return I(s32(flow_get_1b33b08(c.ram, c.arg(0))));),
    P(0x20CB60, 0, integer, "arr20_alloc_clear_20cb60",
      return I(arr20_alloc_clear_20cb60(c.ram, c.arg(0), c.arg(1)));),
    P(0x20CBB0, 0, none, "arr20_clear_10", arr20_clear_10(c.ram, c.arg(0)); return kVoid;),
    P(0x20CBE8, 0, integer, "flow_setup_1b33b20", return I(flow_setup_1b33b20(c.ram));),
    P(0x20D3F8, 0, integer, "flow_set_1b348c8_1", return I(s32(flow_set_1b348c8_1(c.ram)));),
    P(0x20D660, 0, integer, "block_2c7a34_ptr", return I(s32(block_2c7a34_ptr()));),
    P(0x20D670, 0, integer, "block_2c7a40_ptr", return I(s32(block_2c7a40_ptr()));),
    P(0x20D680, 0, integer, "flow_get_3579a8_if7", return I(s32(flow_get_3579a8_if7(c.ram)));),
    P(0x20D850, 0, none, "flow_set_3579a0_pack",
      flow_set_3579a0_pack(c.ram, c.arg(0)); return kVoid;),
    P(0x20DDB0, 0, none, "flow_clear_3579a8_pair_set_flags",
      flow_clear_3579a8_pair_set_flags(c.ram); return kVoid;),
    P(0x20E038, 0, integer, "sdk::rand_pick", return I(sdk::rand_pick(c.ram, s32(c.arg(0))));),
    P(0x20E090, 0, integer, "rand_seed_from_counters",
      return I(rand_seed_from_counters(c.ram, 0xFFFFFFFFu, [](std::span<u8> ram, u32 addr, const u32* a, u32 n) {
          return u32(dispatch(ram, addr, a, n).v0);
      }));),
    P(0x20E100, 0, none, "obj_list_copy_50", obj_list_copy_50(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x20E168, 0, none, "obj_load_rig_list", obj_load_rig_list(c.ram, c.arg(0)); return kVoid;),
    P(0x20E1E8, 0, none, "rig_list_append", rig_list_append(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x20E3E8, 0, none, "obj_set_byte_in_rig_slots",
      obj_set_byte_in_rig_slots(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x20E4B0, 0, integer, "flow_get_3579b4", return I(s32(flow_get_3579b4(c.ram)));),
    P(0x20E4D8, 0, integer, "block_1b349d0_ptr", return I(s32(block_1b349d0_ptr()));),
    P(0x20E4E8, 0, integer, "block_1b348d0_ptr", return I(s32(block_1b348d0_ptr()));),
    // The pair builders keep their ctl block on the original's stack frame.
    P(0x20E518, 0xB0, integer, "flow_build_block_lists",
      return I(s32(flow_build_block_lists(c.ram, c.arg(0), c.sp)));),
    P(0x20E610, 0, none, "flow_alloc_1b348d0_3",
      flow_alloc_1b348d0_3(c.ram); return kVoid;),
    P(0x20E670, 0, none, "vec::copy4_after_dead_sub",
      vec::copy4_after_dead_sub(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x20E6B8, 0, none, "flow_mat_mul_inv_copy",
      flow_mat_mul_inv_copy(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x20E720, 0x50, wide, "obj_xform_inverse_20e720",
      return W(obj_xform_inverse_20e720(c.ram, c.arg(0), c.arg(1), c.arg(2), c.sp));),
    P(0x20E7D8, 0, none, "obj_50_bit7_set", obj_50_bit7_set(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x20E808, 0, none, "obj_50_bit11_set", obj_50_bit11_set(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x20E838, 0, none, "obj_50_bit1_set", obj_50_bit1_set(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x20E868, 0, none, "obj_50_bit8_set_f2",
      obj_50_bit8_set_f2(c.ram, c.arg(0), c.arg(1), c.farg(0), c.farg(1)); return kVoid;),
    P(0x20E8A0, 0, none, "obj_50_bit9_set_f2",
      obj_50_bit9_set_f2(c.ram, c.arg(0), c.arg(1), c.farg(0), c.farg(1)); return kVoid;),
    P(0x20E8D8, 0, none, "obj_50_bit4_set_f4",
      obj_50_bit4_set_f4(c.ram, c.arg(0), c.arg(1), c.farg(0), c.farg(1), c.farg(2), c.farg(3));
      return kVoid;),
    P(0x20E918, 0, none, "obj_50_bit5_set_f2",
      obj_50_bit5_set_f2(c.ram, c.arg(0), c.arg(1), c.farg(0), c.farg(1)); return kVoid;),
    P(0x20E950, 0, none, "obj_xform_record_build",
      obj_xform_record_build(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x20E9E8, 0, none, "flow_set_3569e8_gate_356c10",
      flow_set_3569e8_gate_356c10(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x20F908, 0, integer, "block_1b348e0_ptr", return I(s32(block_1b348e0_ptr()));),
    P(0x2106F8, 0, none, "leaf_noop", return kVoid;),
    P(0x2119B0, 0, integer, "flow_get_1b34d64", return I(flow_get_1b34d64(c.ram));),
    P(0x213C30, 0x10, none, "menu_request_sounds",
      menu_request_sounds(c.ram, hook_call_f); return kVoid;),
    P(0x213C58, 0x10, integer, "menu_sounds_loaded",
      return I(menu_sounds_loaded(c.ram, hook_call_f));),
    P(0x213C78, 0x10, none, "menu_release_sounds",
      menu_release_sounds(c.ram, hook_call_f); return kVoid;),
    P(0x213E08, 0, none, "flow_copy_1b3d6c0_0_8",
      flow_copy_1b3d6c0_0_8(c.ram, c.arg(0)); return kVoid;),
    P(0x213E70, 0, integer, "heap_alloc",
      return I(s32(heap_alloc(c.ram, c.arg(0), c.arg(1), c.arg(3))));),
    P(0x213F40, 0, integer, "flow_set_1b3d6c0_4",
      return I(s32(flow_set_1b3d6c0_4(c.ram, c.arg(0), c.arg(1))));),
    P(0x213F60, 0, none, "area_set",
      area_set(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x213F80, 0, integer, "flow_get_3579d8", return I(s32(flow_get_3579d8(c.ram)));),
    P(0x213F88, 0, integer, "scene_ptr", return I(s32(scene_ptr()));),
    P(0x214290, 0, none, "managed_buffer_table_clear",
      managed_buffer_table_clear(c.ram); return kVoid;),
    P(0x2142D0, 0, integer, "managed_buffer_base", return I(managed_buffer_base(c.ram, c.arg(0)));),
    P(0x214308, 0, integer, "flow_get_1b3d7a8", return I(s32(flow_get_1b3d7a8(c.ram, c.arg(0))));),
    P(0x214320, 0, integer, "clut_base", return I(clut_base(c.ram, c.arg(0)));),
    P(0x214340, 0, none, "flow_set_1b3d7a8_pages",
      flow_set_1b3d7a8_pages(c.ram, c.arg(0)); return kVoid;),
    P(0x2143A0, 0, none, "flow_init_1b3d7a8_14", flow_init_1b3d7a8_14(c.ram); return kVoid;),
    P(0x214428, 0, none, "flow_init_1b3d7a8_3",
      flow_init_1b3d7a8_3(c.ram, 0x11B, 0x1A7); return kVoid;),
    P(0x214460, 0, none, "flow_init_1b3d7a8_c4",
      flow_init_1b3d7a8_c4(c.ram); return kVoid;),
    P(0x2144C8, 0, none, "flow_init_1b3d7a8_3",
      flow_init_1b3d7a8_3(c.ram, 0x1DB, 0x1FB); return kVoid;),
    P(0x214508, 0, none, "flow_init_1b3d7a8_e4",
      flow_init_1b3d7a8_e4(c.ram); return kVoid;),
    P(0x214548, 0x20, none, "picture_memory_layout",
      picture_memory_layout(c.ram, hook_call_f, c.arg(0)); return kVoid;),
    P(0x214610, 0x10, none, "picture_memory_by_mode",
      picture_memory_by_mode(c.ram, hook_call_f, c.arg(0)); return kVoid;),
    P(0x214958, 0x30, none, "req_init", req_init(c.ram, hook_call_f); return kVoid;),
    P(0x214A70, 0, integer, "req_issue",
      return I(s32(req_issue(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4))));),
    P(0x214B50, 0, none, "req_free", req_free(c.ram, c.arg(0)); return kVoid;),
    P(0x214BA8, 0x10, none, "req_cancel", req_cancel(c.ram, hook_call_f, c.arg(0)); return kVoid;),
    P(0x214CB8, 0xA0, none, "req_pump", req_pump(c.ram, hook_call_f); return kVoid;),
    P(0x2152E0, 0, integer, "req_poll", return I(s32(req_poll(c.ram, c.arg(0))));),
    P(0x215358, 0, integer, "req_size", return I(s32(req_size(c.ram, c.arg(0))));),
    P(0x2154F0, 0, integer, "flow_test_1cc9420", return I(s32(flow_test_1cc9420(c.ram, c.arg(0))));),
    P(0x215510, 0, none, "flow_set_1cc9420", flow_set_1cc9420(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x215528, 0, none, "flow_set_1cc9060_1", flow_set_1cc9060_1(c.ram, c.arg(0)); return kVoid;),
    P(0x215548, 0, none, "set_356bfc",
      wr32(c.ram, 0x356BFC, 1); return kVoid;),
    P(0x215558, 0, none, "set_356c00",
      wr32(c.ram, 0x356C00, 1); return kVoid;),
    P(0x215568, 0, none, "set_3579e8",
      wr32(c.ram, 0x3579E8 + 4 * c.arg(0), 1); return kVoid;),
    P(0x215580, 0, none, "flow_set_1cc9254", flow_set_1cc9254(c.ram, c.arg(0)); return kVoid;),
    P(0x215590, 0, integer, "flow_get_356c10", return I(s32(flow_get_356c10(c.ram)));),
    P(0x2155B0, 0, none, "flow_set_1cc9248", flow_set_1cc9248(c.ram, c.arg(0)); return kVoid;),
    P(0x2155C0, 0, integer, "collision_off_addr", return I(s32(collision_off_addr()));),
    P(0x2155D0, 0, integer, "collision_off", return I(s32(collision_off(c.ram)));),
    P(0x2155E0, 0, none, "flow_set_356c08", flow_set_356c08(c.ram, c.arg(0)); return kVoid;),
    P(0x215628, 0, integer, "flow_set_356c0c_1", return I(s32(flow_set_356c0c_1(c.ram)));),
    P(0x215638, 0, integer, "flow_addr_356c18", return I(s32(flow_addr_356c18()));),
    P(0x215E50, 0, integer, "flow_test_3579e0", return I(s32(flow_test_3579e0(c.ram, c.arg(0))));),
    P(0x215E60, 0, integer, "demo_bit", return I(demo_bit(c.ram, c.arg(0), s32(c.arg(1))) ? 1 : 0);),
    P(0x215E78, 0, integer, "flow_test_3579e4", return I(s32(flow_test_3579e4(c.ram, c.arg(0))));),
    P(0x215E88, 0x70, none, "camera_lookat_fov",
      camera_lookat_fov(c.ram, c.sp, c.arg(0), c.arg(1), c.arg(2), c.farg(0)); return kVoid;),
    P(0x2162A8, 0, none, "flow_angle16_rot_matrix",
      flow_angle16_rot_matrix(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x2163A8, 0xE0, none, "flow_rot_offset_xyz",
      flow_rot_offset_xyz(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4 + 0), c.arg(4 + 1),
                          c.farg(0), c.sp); return kVoid;),
    P(0x2164F0, 0, integer, "fighter_set_19e_19f_flags",
      return I(fighter_set_19e_19f_flags(c.ram, c.arg(0), c.arg(1)));),
    P(0x216528, 0, none, "flow_clear_3579f0_pair", flow_clear_3579f0_pair(c.ram); return kVoid;),
    P(0x216538, 0, none, "flow_sound_request", flow_sound_request(c.ram, c.arg(0)); return kVoid;),
    P(0x2165A8, 0, none, "flow_advance_3579f0_pair",
      flow_advance_3579f0_pair(c.ram); return kVoid;),
    P(0x216640, 0, integer, "camera_slot_ptr", return I(s32(camera_slot_ptr(c.arg(0))));),
    P(0x216658, 0, integer, "camera_slot_focal_ptr", return I(s32(camera_slot_focal_ptr(c.arg(0))));),
    P(0x216670, 0, integer, "camera_slot_80_ptr", return I(s32(camera_slot_80_ptr(c.arg(0))));),
    P(0x216688, 0, real, "camera_result_float", return F(camera_result_float(c.ram, c.arg(0)));),
    P(0x2166C0, 0, none, "camera_slot_10_copy", camera_slot_10_copy(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x2166E0, 0, none, "camera_slot_660_copy", camera_slot_660_copy(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x216718, 0, none, "camera_slot_640_copy", camera_slot_640_copy(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x216738, 0, none, "camera_slot_670_copy", camera_slot_670_copy(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x216768, 0, real, "flow_get_1cc9620_34", return F(flow_get_1cc9620_34(c.ram, c.arg(0)));),
    P(0x216788, 0, real, "flow_get_1cc9620_64", return F(flow_get_1cc9620_64(c.ram, c.arg(0)));),
    P(0x2167A8, 0, none, "flow_set_1cc9660_pair_word_f",
      flow_set_1cc9660_pair_word_f(c.ram, c.arg(0), c.arg(1), c.arg(2), c.farg(0)); return kVoid;),
    P(0x2167D0, 0, none, "flow_set_f_1cc969c",
      flow_set_f_1cc969c(c.ram, c.farg(0)); return kVoid;),
    P(0x2167E0, 0, integer, "flow_addr_1cc969c", return I(s32(flow_addr_1cc969c()));),
    P(0x2167F0, 0, none, "flow_set_f_1cc96a0",
      flow_set_f_1cc96a0(c.ram, c.farg(0)); return kVoid;),
    P(0x216800, 0, integer, "flow_addr_1cc96a0", return I(s32(flow_addr_1cc96a0()));),
    P(0x216810, 0, none, "flow_set_1cc9620", flow_set_1cc9620(c.ram, c.arg(0)); return kVoid;),
    P(0x216820, 0, integer, "flow_get_1cc9620", return I(s32(flow_get_1cc9620(c.ram)));),
    P(0x216830, 0, integer, "flow_submode_13_or_1cc9620_lt4",
      return I(flow_submode_13_or_1cc9620_lt4(c.ram, [](std::span<u8> ram, u32 addr, const u32*, u32) {
          return u32(dispatch(ram, addr, nullptr, 0).v0);
      }));),
    P(0x216928, 0x90, none, "camera_director",
      camera_director(c.ram, c.arg(0), c.arg(1), c.sp, hook_call); return kVoid;),
    P(0x216BB8, 0xF0, integer, "camera_view_build",
      return I(s32(camera_view_build(c.ram, c.sp, hook_call_f)));),
    P(0x216FA0, 0, integer, "flow_set_1cc98fc_1", return I(s32(flow_set_1cc98fc_1(c.ram)));),
    P(0x216FB0, 0, integer, "flow_set_1cc9900_5", return I(s32(flow_set_1cc9900_5(c.ram)));),
    P(0x216FC0, 0, none, "flow_clear_1cc98fc", flow_clear_1cc98fc(c.ram); return kVoid;),
    P(0x216FD0, 0, none, "flow_clear_1cc9900", flow_clear_1cc9900(c.ram); return kVoid;),
    P(0x216FE0, 0, integer, "flow_get_1cc98fc", return I(s32(flow_get_1cc98fc(c.ram)));),
    P(0x216FF0, 0, integer, "flow_get_1cc9900", return I(s32(flow_get_1cc9900(c.ram)));),
    P(0x217000, 0, none, "flow_set_1cc98c0_quads_f",
      flow_set_1cc98c0_quads_f(c.ram, c.arg(0), c.arg(1), c.farg(0)); return kVoid;),
    P(0x217020, 0, none, "flow_copy_1cc98c0", flow_copy_1cc98c0(c.ram, c.arg(0)); return kVoid;),
    P(0x217038, 0, none, "flow_copy_1cc98d0", flow_copy_1cc98d0(c.ram, c.arg(0)); return kVoid;),
    P(0x217050, 0, real, "flow_get_f_1cc98e0", return F(flow_get_f_1cc98e0(c.ram));),
    P(0x2172E0, 0x1C0, none, "camera_shot_select",
      camera_shot_select(c.ram, c.arg(0), c.arg(1), c.arg(2), c.sp, hook_call); return kVoid;),
    P(0x2184E8, 0, integer, "copy_38_3c_from_14c_swap",
      return I(copy_38_3c_from_14c_swap(c.ram, c.arg(0), c.arg(1), c.arg(2)));),
    P(0x218518, 0, integer, "obj_sign_pair_14c",
      return I(s32(obj_sign_pair_14c(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x218580, 0, integer, "obj_adjacent_pair_14c",
      return I(s32(obj_adjacent_pair_14c(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x2185D0, 0, real, "stage_max_height_floor_1_4",
      return F(stage_max_height_floor_1_4(c.ram, c.arg(0)));),
    P(0x218670, 0, real, "stage_min_height_56",
      return F(stage_min_height_56(c.ram, c.arg(0)));),
    P(0x2186E8, 0, none, "flow_reset_block_2186e8",
      flow_reset_block_2186e8(c.ram, c.arg(0)); return kVoid;),
    P(0x21CA58, 0, real, "flow_dist_3d",
      return F(flow_dist_3d(
          c.ram, c.arg(1), c.arg(2), [](std::span<u8> ram, u32 addr, const u32* a, u32 n) {
              return u32(dispatch(ram, addr, a, n).v0);
          })); ),
    P(0x21CB00, 0, real, "flow_dist_dy",
      return F(flow_dist_dy(
          c.ram, c.arg(1), c.arg(2), [](std::span<u8> ram, u32 addr, const u32* a, u32 n) {
              return u32(dispatch(ram, addr, a, n).v0);
          })); ),
    P(0x21CB58, 0, real, "flow_dist_xz",
      return F(flow_dist_xz(
          c.ram, c.arg(1), c.arg(2), [](std::span<u8> ram, u32 addr, const u32* a, u32 n) {
              return u32(dispatch(ram, addr, a, n).v0);
          })); ),
    P(0x21CBC8, 0, real, "ease_sin_lerp", return F(ease_sin_lerp(c.farg(0), c.farg(1), c.farg(2)));),
    P(0x21CC70, 0, real, "flow_sin_lerp",
      return F(flow_sin_lerp(c.ram, c.farg(0), c.farg(1), c.farg(2)));),
    P(0x21CCD0, 0, none, "flow_bernstein9_to",
      flow_bernstein9_to(c.ram, c.arg(1), c.farg(0)); return kVoid;),
    P(0x21CDA8, 0, real, "dot10_f32",
      return F(dot10_f32(c.ram, c.arg(1), c.arg(2)));),
    P(0x21CE48, 0, real, "flow_curve_lookup",
      return F(flow_curve_lookup(c.ram, c.arg(1), c.arg(2), c.arg(3), c.farg(0)));),
    P(0x21CFD8, 0x80, integer, "flow_box_floor_test",
      return I(s32(flow_box_floor_test(c.ram, c.arg(0), c.arg(1), c.arg(2), c.sp)));),
    P(0x21D3D8, 0, integer, "obj_flag_xor_eq_21d3d8",
      return I(s32(obj_flag_xor_eq_21d3d8(c.ram, c.arg(1), c.arg(2))));),
    P(0x21D428, 0, integer, "obj_flag_xor_eq_21d428",
      return I(s32(obj_flag_xor_eq_21d428(c.ram, c.arg(1), c.arg(2), c.arg(3))));),
    P(0x21D528, 0, none, "bone_world_pos_copy",
      bone_world_pos_copy(c.ram, c.arg(1), c.arg(2), c.arg(3)); return kVoid;),
    P(0x21D548, 0, integer, "flow_cam_record_write",
      return I(s32(flow_cam_record_write(c.ram, c.arg(0), c.arg(1))));),
    P(0x21D6C8, 0, integer, "flow_cam_record_min_1008",
      return I(s32(flow_cam_record_min_1008(c.ram, c.arg(0), c.arg(1))));),
    P(0x21D770, 0, none, "flow_copy16_by_3c",
      flow_copy16_by_3c(c.ram, c.arg(1), c.arg(0), c.arg(2)); return kVoid;),
    P(0x21D788, 0x40, integer, "flow_cam_floor_by_side",
      return I(s32(flow_cam_floor_by_side(c.ram, c.arg(0), c.arg(1), c.sp, hook_call)));),
    P(0x21D850, 0, real, "flow_f32_by_3c",
      return F(flow_f32_by_3c(c.ram, c.arg(0), c.arg(1)));),
    P(0x21D868, 0, none, "flow_set_38_dist_3d",
      flow_set_38_dist_3d(
          c.ram, c.arg(0), c.arg(1), c.arg(2),
          [](std::span<u8> ram, u32 addr, const u32* a, u32 n) {
              return u32(dispatch(ram, addr, a, n).v0);
          });
      return kVoid;),
    P(0x21D8D0, 0, none, "flow_set_3c_dist_xz",
      flow_set_3c_dist_xz(
          c.ram, c.arg(0), c.arg(1), c.arg(2),
          [](std::span<u8> ram, u32 addr, const u32* a, u32 n) {
              return u32(dispatch(ram, addr, a, n).v0);
          });
      return kVoid;),
    P(0x21D938, 0, none, "flow_set_40_abs_dy",
      flow_set_40_abs_dy(
          c.ram, c.arg(0), c.arg(1), c.arg(2),
          [](std::span<u8> ram, u32 addr, const u32* a, u32 n) {
              return u32(dispatch(ram, addr, a, n).v0);
          });
      return kVoid;),
    P(0x21D9A0, 0, integer, "atan2_turn_16",
      return I(s32(atan2_turn_16(c.ram, c.farg(0), c.farg(1))));),
    P(0x21D9E0, 0xA0, real, "camera_shot_blend",
      return F(camera_shot_blend(c.ram, c.sp, c.arg(1), c.arg(2), c.arg(3), c.arg(4 + 0),
                                 c.arg(4 + 1), c.arg(4 + 2), c.arg(4 + 3), c.farg(0), c.farg(1),
                                 c.farg(2), hook_call));),
    P(0x21DDA8, 0x30, none, "camera_quad_clamp",
      camera_quad_clamp(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x21E040, 0, none, "flow_copy_pair_and_clamp_968",
      flow_copy_pair_and_clamp_968(c.ram, c.arg(1), c.arg(2), c.arg(4 + 0), c.arg(4 + 1), c.arg(4 + 2),
                                   c.arg(4 + 3));
      return kVoid;),
    P(0x21E170, 0, none, "flow_lerp_pair_by_dist",
      flow_lerp_pair_by_dist(
          c.ram, c.arg(1), c.arg(2), c.arg(3), c.arg(4 + 0), c.arg(4 + 1), c.arg(4 + 2),
          [](std::span<u8> ram, u32 addr, const u32* a, u32 n) {
              return u32(dispatch(ram, addr, a, n).v0);
          });
      return kVoid;),
    P(0x21E280, 0, none, "flow_midpoint_pair",
      flow_midpoint_pair(c.ram, c.arg(1), c.arg(2), c.arg(3), c.arg(4 + 0), c.arg(4 + 1));
      return kVoid;),
    P(0x21E310, 0x140, real, "camera_shot_distance",
      return F(camera_shot_distance(c.ram, c.sp, c.arg(1), c.arg(2), c.arg(3), c.arg(4 + 0),
                                    c.farg(0)));),
    P(0x21E630, 0, none, "flow_reset_block_group",
      flow_reset_block_group(c.ram, c.arg(0)); return kVoid;),
    P(0x21E678, 0x90, none, "camera_shot_record",
      camera_shot_record(c.ram, c.arg(0), c.arg(1), c.arg(2), hook_call); return kVoid;),
    P(0x21F500, 0, none, "obj_store_0_call_218460_gate",
      obj_store_0_call_218460_gate(c.ram, c.arg(0), c.arg(1),
          [](std::span<u8> ram, u32 addr, const u32* a, u32 n) {
              return u32(dispatch(ram, addr, a, n).v0);
          });
      return kVoid;),
    P(0x220560, 0, none, "record_kind_slot_set",
      record_kind_slot_set(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x220600, 0, integer, "flow_port_is_player",
      return I(s32(flow_port_is_player(c.ram, c.arg(0))));),
    P(0x2206C8, 0, none, "flow_record_kind_for_players",
      flow_record_kind_for_players(c.ram, s32(c.arg(0)), c.arg(1)); return kVoid;),
    P(0x220BA0, 0, integer, "flow_record_fighter_flag_kinds",
      return I(s32(flow_record_fighter_flag_kinds(c.ram, c.arg(0), s32(c.arg(1)))));),
    P(0x220D00, 0, none, "status_flag_scan", status_flag_scan(c.ram); return kVoid;),
    P(0x220EF0, 0, none, "flow_record_all_players",
      flow_record_all_players(c.ram, c.arg(0)); return kVoid;),
    P(0x220F38, 0, none, "flow_record_kinds_by_case",
      flow_record_kinds_by_case(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x221580, 0, integer, "pad_record_word_if_30",
      return I(pad_record_word_if_30(c.ram, s32(c.arg(0))));),
    P(0x2215C0, 0x50, none, "flow_project_2215c0",
      flow_project_2215c0(c.ram, c.arg(0), c.arg(1), c.sp); return kVoid;),
    P(0x221938, 0x40, real, "flow_dist_point_line",
      return F(flow_dist_point_line(c.ram, c.arg(0), c.arg(1), c.arg(2), c.sp));),
    P(0x222408, 0, none, "flow_clear_1cc9cb4_pair", flow_clear_1cc9cb4_pair(c.ram); return kVoid;),
    P(0x222420, 0x30, none, "record_slot_pump",
      record_slot_pump(c.ram, c.arg(0), c.arg(1), hook_call); return kVoid;),
    P(0x2224E8, 0x80, none, "sound_channels_fade_line_dist",
      sound_channels_fade_line_dist(c.ram, c.arg(0), c.sp); return kVoid;),
    P(0x2225F8, 0, none, "sound_channels_queue_at",
      sound_channels_queue_at(c.ram, c.arg(0)); return kVoid;),
    P(0x222D48, 0, none, "sound_cmd_emit_3",
      sound_cmd_emit_3(c.ram, 0x40, c.arg(0), c.arg(1), c.arg(2), c.arg(3)); return kVoid;),
    P(0x222D90, 0, none, "sound_cmd_emit_3",
      sound_cmd_emit_3(c.ram, 0x50, c.arg(0), c.arg(1), c.arg(2), c.arg(3)); return kVoid;),
    P(0x222E50, 0, none, "sound_cmd_emit_s16_2",
      sound_cmd_emit_s16_2(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x222F80, 0, none, "sound_70_gate_356efc",
      sound_70_gate_356efc(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x222FE8, 0, integer, "sound_announce_select",
      return I(s32(sound_announce_select(c.ram, c.arg(0), c.arg(2), c.arg(3), c.arg(4))));),
    P(0x223C88, 0, integer, "sound_channel_find_free", return I(sound_channel_find_free(c.ram));),
    P(0x223CF0, 0, integer, "sound_channel_index_10",
      return I(sound_channel_index_10(c.ram));),
    P(0x223D48, 0, integer, "sound_channel_index",
      return I(s32(sound_channel_index(c.ram, c.arg(0))));),
    P(0x223D90, 0, integer, "sound_channel_query",
      return I(sound_channel_query(c.ram, c.arg(0), c.arg(1)));),
    P(0x224038, 0, integer, "flow_rand_u16_row", return I(s32(flow_rand_u16_row(c.ram, c.arg(1))));),
    P(0x2240B8, 0, integer, "flow_rand_u16_pick",
      return I(s32(flow_rand_u16_pick(c.ram, c.arg(1), c.arg(2))));),
    P(0x224120, 0, integer, "pass_lt_280", return I(s32(pass_lt_280(c.arg(0))));),
    P(0x224140, 0xC0, integer, "sound_request_queue",
      return I(sound_request_queue(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.farg(0), c.farg(1),
                                   c.arg(4 + 0), c.arg(4 + 1)));),
    P(0x224508, 0, none, "sound_channels_free",
      sound_channels_free(c.ram, c.arg(0)); return kVoid;),
    P(0x2245F8, 0, none, "sound_channels_queue_id",
      sound_channels_queue_id(c.ram, c.arg(0), c.farg(0), c.farg(1)); return kVoid;),
    P(0x2246E8, 0, none, "sound_channels_queue_scaled",
      sound_channels_queue_scaled(c.ram, c.arg(0), c.farg(0), c.farg(1)); return kVoid;),
    P(0x224758, 0x80, integer, "sound_request",
      return I(sound_request(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.farg(0), c.farg(1)));),
    P(0x2248A0, 0x10, integer, "sound_play", return I(sound_play(c.ram, c.arg(0), c.arg(1), c.arg(2)));),
    P(0x2249E0, 0, integer, "sound_cmd_kind", return I(s32(sound_cmd_kind(c.ram, c.arg(0))));),
    P(0x224A48, 0, integer, "sound_voice_trigger",
      return I(sound_voice_trigger(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3)));),
    P(0x224BA8, 0, none, "sound_channels_free_8_9",
      sound_channels_free_8_9(c.ram); return kVoid;),
    P(0x224BD0, 0, none, "sound_channels_free_batch",
      sound_channels_free_batch(c.ram); return kVoid;),
    P(0x224E28, 0, none, "flow_record_1cca868",
      flow_record_1cca868(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x224EF8, 0, none, "flow_record_1cca468",
      flow_record_1cca468(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x225108, 0, integer, "flow_eq_0_1_3", return I(s32(flow_eq_0_1_3(c.ram, c.arg(0))));),
    P(0x2251D8, 0, none, "flow_set_f_2cc7ac", flow_set_f_2cc7ac(c.ram, c.farg(0)); return kVoid;),
    P(0x225530, 0, integer, "fighter_bone_code",
      return I(s32(fighter_bone_code(c.ram, c.arg(0), c.arg(1))));),
    P(0x225658, 0, none, "fighter_set_ef4_clear_ef8_f00_f04",
      fighter_set_ef4_clear_ef8_f00_f04(c.ram, c.arg(0)); return kVoid;),
    P(0x2257E0, 0, integer, "flow_get_357a10", return I(s32(flow_get_357a10(c.ram)));),
    P(0x225818, 0, none, "flow_efc_pad_set",
      flow_efc_pad_set(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x225898, 0, none, "flow_record_round_result",
      flow_record_round_result(c.ram, c.arg(0), c.arg(1), c.arg(2), s32(c.arg(3)));
      return kVoid;),
    P(0x2259D0, 0xC0, none, "anim_cmd_step",
      anim_cmd_step(c.ram, c.arg(0), c.arg(1), c.arg(2), hook_call); return kVoid;),
    P(0x226338, 0, none, "flow_clear_1cca948_pair", flow_clear_1cca948_pair(c.ram); return kVoid;),
    P(0x226370, 0x80, integer, "reaction_step",
      return I(s32(reaction_step(c.ram, c.arg(0), c.arg(1), hook_call)));),
    P(0x226DE0, 0, integer, "flow_addr_31cc00", return I(s32(flow_addr_31cc00(c.arg(0))));),
    P(0x226E10, 0, integer, "flow_addr_31d1e4", return I(s32(flow_addr_31d1e4(c.arg(0), c.arg(1))));),
    P(0x22A020, 0, integer, "frame_counter_1ccaf9c", return I(rd32(c.ram, 0x1CCAF9C));),
    P(0x22A030, 0, none, "set_1ccafa4",
      wr32(c.ram, 0x1CCAFA4, c.arg(0)); return kVoid;),
    P(0x22A980, 0, none, "set_1ccafb6", set_1ccafb6(c.ram, c.arg(0)); return kVoid;),
    P(0x22AFD0, 0, integer, "text_dec_bcd", return I(s32(text_dec_bcd(c.ram, c.arg(0))));),
    P(0x22B078, 0, integer, "text_append_sjis",
      return I(s32(text_append_sjis(c.ram, c.arg(0), c.arg(1))));),
    P(0x22B120, 0, integer, "text_tag_cmp", return I(text_tag_cmp(c.ram, c.arg(0), c.arg(1)));),
    P(0x22B1C0, 0, integer, "text_copy_sjis",
      return I(s32(text_copy_sjis(c.ram, c.arg(0), c.arg(1))));),
    P(0x22B258, 0, integer, "text_copy_n", return I(s32(text_copy_n(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x22B330, 0, integer, "text_byte_len", return I(text_byte_len(c.ram, c.arg(0)));),
    P(0x22B4F8, 0, integer, "text_hex_digit_count", return I(s32(text_hex_digit_count(c.arg(0))));),
    P(0x22B528, 0, integer, "text_frac_digits", return I(text_frac_digits(c.arg(0)));),
    P(0x22B5D0, 0x10, integer, "pair_sort", return I(s32(pair_sort(c.ram, c.arg(0), s32(c.arg(1)), c.arg(2))));),
    P(0x22B6C0, 0, integer, "text_builder_reset", return I(s32(text_builder_reset(c.ram, c.arg(0))));),
    P(0x22B6D0, 0, integer, "text_builder_flush",
      return I(s32(text_builder_flush(c.ram, c.arg(0))));),
    P(0x22B750, 0, integer, "text_builder_put_byte",
      return I(s32(text_builder_put_byte(c.ram, c.arg(0), c.arg(1))));),
    P(0x22B768, 0, integer, "text_builder_flush_set_7",
      return I(s32(text_builder_flush_set_7(c.ram, c.arg(0), c.arg(1))));),
    P(0x22B7A0, 0, integer, "text_builder_flush_set_font",
      return I(s32(text_builder_flush_set_font(c.ram, c.arg(0), c.arg(1))));),
    P(0x22B7F0, 0, integer, "text_builder_flush_set_4",
      return I(s32(text_builder_flush_set_4(c.ram, c.arg(0), c.arg(1))));),
    P(0x22B828, 0, integer, "text_builder_flush_set_x",
      return I(s32(text_builder_flush_set_x(c.ram, c.arg(0), c.arg(1))));),
    P(0x22B860, 0, integer, "text_builder_flush_set_y",
      return I(s32(text_builder_flush_set_y(c.ram, c.arg(0), c.arg(1))));),
    P(0x22B898, 0, integer, "text_builder_flush_set_8",
      return I(s32(text_builder_flush_set_8(c.ram, c.arg(0), c.arg(1))));),
    P(0x22B8D0, 0x70, none, "text_put_number", text_put_number(c.ram, c.arg(0), c.arg(1), hook_call_f); return kVoid;),
    P(0x22BA58, 0x60, none, "text_put_fraction", text_put_fraction(c.ram, c.arg(0), c.arg(1), hook_call_f); return kVoid;),
    // The varargs save area and the record builder live in the original's 0x260-byte frame.
    P(0x22BAF8, 0x260, none, "text_printf", text_printf(c.ram, c.arg(0), c.a, c.sp, hook_call_f); return kVoid;),
    P(0x22C180, 0, wide, "float_to_fixed", return W(float_to_fixed(c.farg(0)));),
    P(0x22C210, 0, integer, "text_font_desc_addr", return I(s32(text_font_desc_addr(c.arg(0))));),
    P(0x22C228, 0, integer, "text_char_advance",
      return I(text_char_advance(c.ram, c.arg(0), c.arg(1)));),
    P(0x22C280, 0, integer, "text_glyph_y_offset",
      return I(s32(text_glyph_y_offset(c.ram, c.arg(0), c.arg(1))));),
    P(0x22C2B0, 0, integer, "text_run_width",
      return I(s32(text_run_width(c.ram, c.arg(0), c.arg(1))));),
    P(0x22C370, 0, integer, "text_record_str_addr", return I(s32(text_record_str_addr(c.ram, c.arg(0))));),
    P(0x22C380, 0, integer, "flow_357a54_diff_sh1", return I(s32(flow_357a54_diff_sh1(c.ram, c.arg(0))));),
    P(0x22C3A8, 0, integer, "text_record_str_copy",
      return I(s32(text_record_str_copy(c.ram, c.arg(0))));),
    P(0x22C3D0, 0, integer, "text_record_build",
      return I(s32(text_record_build(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4),
                                     c.arg(5), c.arg(6), c.arg(7))));),
    P(0x22C488, 0, integer, "text_font_desc_copy",
      return I(s32(text_font_desc_copy(c.ram, c.arg(0), c.arg(1))));),
    P(0x22C798, 0, integer, "text_queue_rewind", return I(s32(text_queue_rewind(c.ram, c.arg(0))));),
    P(0x22C7A8, 0, integer, "text_queue_terminate", return I(s32(text_queue_terminate(c.ram, c.arg(0))));),
    P(0x231730, 0, integer, "text_busy_byte", return I(s32(c.ram[0x1CD58C1]));),
    P(0x231AE8, 0, integer, "flow_set_1cd58c3_1", return I(s32(flow_set_1cd58c3_1(c.ram)));),
    // The scratchpad bump allocator: it writes only the scratchpad header (outside main RAM,
    // unread by the ported flow) and returns the block base; the hook word at scratch+0x38 is
    // never set in any flow the engine runs. Facts: docs/specs/scratch_alloc.md.
    P(0x2320E0, 0, integer, "scratch_alloc", return I(0x70000050);),
    P(0x2332E8, 0, none, "flow_clear_node_pool", flow_clear_node_pool(c.ram); return kVoid;),
    P(0x233328, 0, integer, "flow_set_357278_1", return I(s32(flow_set_357278_1(c.ram)));),
    P(0x233510, 0, integer, "flow_calc_356000_gaps", return I(flow_calc_356000_gaps(c.ram));),
    P(0x233548, 0, none, "flow_reset_node_alloc", flow_reset_node_alloc(c.ram); return kVoid;),
    P(0x233620, 0, integer, "flow_node_alloc_1cd7b60",
      return I(s32(flow_node_alloc_1cd7b60(c.ram, c.arg(0))));),
    P(0x233690, 0, integer, "flow_request_357a68",
      return I(s32(flow_request_357a68(c.ram, c.arg(0), c.arg(1))));),
    P(0x233968, 0xB0, integer, "obj_record_flush_build",
      return I(s32(obj_record_flush_build(c.ram, c.arg(0), c.arg(1), c.arg(2), c.sp)));),
    P(0x233CE0, 0x80, integer, "obj_record_list_build",
      return I(s32(obj_record_list_build(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.sp)));),
    P(0x233DA8, 0, integer, "flow_match_233da8",
      return I(s32(flow_match_233da8(c.ram, c.arg(0), c.arg(1))));),
    P(0x234130, 0, integer, "obj_set_50_8000_tail",
      return I(s32(obj_set_50_8000_tail(c.ram, c.arg(0))));),
    P(0x2346B0, 0, none, "block20_init", block20_init(c.ram, c.arg(0)); return kVoid;),
    P(0x2346E8, 0, integer, "text_box_init", return I(text_box_init(c.ram, c.arg(0), c.a + 1));),
    P(0x234710, 0x200, none, "text_box_print",
      text_box_print(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.sp, hook_call_f); return kVoid;),
    P(0x234928, 0, integer, "block20_array_resize_234928",
      return I(s32(block20_array_resize_234928(c.ram, c.arg(0), c.arg(1))));),
    P(0x2349D8, 0, integer, "byte_class_31faa0", return I(byte_class_31faa0(c.ram, c.arg(0)));),
    P(0x234A90, 0, integer, "text_copy_lead_run",
      return I(s32(text_copy_lead_run(c.ram, c.arg(1), c.arg(2))));),
    P(0x235218, 0, integer, "flow_text_count_stats",
      return I(s32(flow_text_count_stats(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3))));),
    P(0x235488, 0, integer, "flow_text_spacing_div",
      return I(s32(flow_text_spacing_div(c.ram, c.arg(0), c.arg(1))));),
    P(0x235610, 0x40, none, "layout_camera", layout_camera(c.ram, c.arg(0), c.arg(1), hook_call_f); return kVoid;),
    P(0x2356F0, 0x40, none, "layout_object_matrices", layout_object_matrices(c.ram, c.arg(0), hook_call_f); return kVoid;),
    P(0x235810, 0, none, "mat_init_flip_yz",
      mat_init_flip_yz(c.ram, c.arg(0), c.farg(0)); return kVoid;),
    P(0x235850, 0x50, none, "layout_relocate", layout_relocate(c.ram, hook_call_f, c.arg(0), c.arg(1)); return kVoid;),
    P(0x2358F8, 0, integer, "obj_find_by_54",
      return I(s32(obj_find_by_54(c.ram, c.arg(0), c.arg(1))));),
    P(0x235930, 0, integer, "obj_find_slot_by_54",
      return I(s32(obj_find_slot_by_54(c.ram, c.arg(0), c.arg(1))));),
    P(0x235968, 0, none, "layout_set_fade", layout_set_fade(c.ram, c.arg(0), c.farg(0)); return kVoid;),
    P(0x2359A0, 0x30, none, "layout_draw_list", layout_draw_list(c.ram, c.arg(0), hook_call_f); return kVoid;),
    P(0x236018, 0x440, none, "layout_draw",
      return layout_draw(c.ram, c.arg(0), c.arg(1), c.farg(0), hook_call_f) ? kVoid : kDecline;),
    P(0x2367C8, 0x10, none, "layout_draw_with",
      hook_call_f(c.ram, 0x236018, c.a, 2, c.f, 1); return kVoid;),
    P(0x2367E8, 0x10, none, "layout_draw_own_fade", return layout_draw_own_fade(c);),
    P(0x236808, 0x10, none, "layout_draw_own_matrix", return layout_draw_own_matrix(c);),
    P(0x236848, 0, integer, "flow_walk_link_236848",
      return I(s32(flow_walk_link_236848(c.ram, c.arg(0), c.arg(1))));),
    P(0x2368E8, 0, none, "layout_set_colour", layout_set_colour(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x236980, 0x60, none, "layout_set_rgb", layout_set_rgb(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x236CD8, 0, integer, "flow_tag_entries_3180b",
      return I(s32(flow_tag_entries_3180b(c.ram, c.arg(0))));),
    P(0x236D98, 0, integer, "set_if_unset_14", return I(s32(set_if_unset_14(c.ram, c.arg(0), c.arg(1))));),
    P(0x236EB8, 0x10, none, "layout_draw_visible", layout_draw_visible(c.ram, c.arg(0), hook_call_f); return kVoid;),
    P(0x236EE8, 0x70, none, "layout_object_build",
      layout_object_build(c.ram, hook_call_f, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x239508, 0, integer, "flow_get_31fb88", return I(s32(flow_get_31fb88(c.ram, c.arg(0))));),
    P(0x23A2A8, 0, none, "obj_clear_32_at_840", obj_clear_32_at_840(c.ram, c.arg(0)); return kVoid;),
    P(0x23A2E0, 0x70, integer, "block_645240_list_build",
      return I(s32(block_645240_list_build(c.ram, c.sp)));),
    P(0x23A3E0, 0x10, integer, "block_list_relocate_build",
      return I(s32(block_list_relocate_build(c.ram, c.arg(0), c.sp)));),
    P(0x23A4C0, 0, none, "rec48_1cdb1b0_clear9", rec48_1cdb1b0_clear9(c.ram, s32(c.arg(0)));
      return kVoid;),
    P(0x23A708, 0, none, "flow_clear_flagged_records_1cdafa0",
      flow_clear_flagged_records_1cdafa0(c.ram); return kVoid;),
    P(0x23E908, 0, none, "flow_set_357330_pair",
      flow_set_357330_pair(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x23E918, 0, none, "flow_view_build_357330",
      flow_view_build_357330(c.ram); return kVoid;),
    P(0x23F530, 0, integer, "fighter_record_31fc40",
      return I(s32(fighter_record_31fc40(c.ram, c.arg(0))));),
    P(0x23F580, 0, integer, "flow_addr_320180", return I(s32(flow_addr_320180(c.arg(0))));),
    P(0x23F660, 0, none, "flow_clear_357338_pair", flow_clear_357338_pair(c.ram); return kVoid;),
    P(0x242040, 0x160, integer, "juggle_wall_tick",
      return I(s32(juggle_wall_tick(c.ram, c.sp, hook_call)));),
    P(0x2433C0, 0, integer, "flow_request_2409f0", return I(s32(flow_request_2409f0(c.ram)));),
    P(0x2433E8, 0x70, integer, "block_2d3630_reset_tick",
      return I(s32(block_2d3630_reset_tick(c.ram,
          [](std::span<u8> ram, u32 addr, const u32* a, u32 n) {
              return u32(dispatch(ram, addr, a, n).v0);
          })));),
    P(0x243568, 0x70, integer, "block_2d3c50_reset_tick",
      return I(s32(block_2d3c50_reset_tick(c.ram,
          [](std::span<u8> ram, u32 addr, const u32* a, u32 n) {
              return u32(dispatch(ram, addr, a, n).v0);
          })));),
    P(0x2436E8, 0x10, integer, "obj_call_30_gate_20",
      return I(s32(obj_call_30_gate_20(c.ram, c.arg(0),
          [](std::span<u8> ram, u32 addr, const u32* a, u32 n) {
              return u32(dispatch(ram, addr, a, n).v0);
          })));),
    P(0x243728, 0, none, "rig_block9_update", rig_block9_update(c.ram, c.arg(0)); return kVoid;),
    P(0x243B48, 0, none, "rig_extra_bind_one",
      rig_extra_bind_one(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x243B80, 0, none, "rig_extras_bind", rig_extras_bind(c.ram, c.arg(0)); return kVoid;),
    P(0x243BE8, 0, integer, "rig_block9_bind_records",
      return I(s32(rig_block9_bind_records(c.ram, c.arg(0))));),
    P(0x243C18, 0, none, "rig_extras_split", rig_extras_split(c.ram, c.arg(0)); return kVoid;),
    // The original takes (rig, unused, slot).
    P(0x243CA8, 0, none, "rig_extras_alloc",
      rig_extras_alloc(c.ram, c.arg(0), c.arg(2), RigHooks{hook_call}); return kVoid;),
    P(0x243D00, 0, none, "rig_extra_param_init",
      rig_extra_param_init(c.ram, c.arg(0), u16(c.arg(1))); return kVoid;),
    P(0x243D48, 0, integer, "rig_extra_param_find_or_add",
      return I(s32(rig_extra_param_find_or_add(c.ram, c.arg(0), c.arg(1))));),
    P(0x244F00, 0, integer, "record_key_resolve_list",
      return I(s32(record_key_resolve_list(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x244F98, 0, none, "flow_recip_58_after_adds",
      flow_recip_58_after_adds(c.ram, c.arg(0)); return kVoid;),
    P(0x245058, 0, integer, "model_record_resolve_ptrs",
      return I(s32(model_record_resolve_ptrs(c.ram, c.arg(0))));),
    P(0x245100, 0, none, "rec40_init_from_355a30",
      rec40_init_from_355a30(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x2451A0, 0, integer, "rec40_array_claim",
      return I(s32(rec40_array_claim(c.ram, c.arg(0), c.arg(1))));),
    P(0x245428, 0, none, "obj_60_record_addr",
      obj_60_record_addr(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x245470, 0, none, "obj_60_record_addr",
      obj_60_record_addr(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x2454B8, 0, integer, "flow_catmull_rom_weights",
      return I(s32(flow_catmull_rom_weights(c.ram, c.arg(0), c.arg(1), s32(c.arg(2)))));),
    P(0x245610, 0, integer, "flow_build_1ce0470_table",
      flow_build_1ce0470_table(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(4 + 0), c.arg(3));
      return I(0);),
    P(0x246E90, 0, integer, "flow_set_2d5530_1c_1",
      return I(s32(flow_set_2d5530_1c_1(c.ram, c.arg(0))));),
    P(0x246ED8, 0, none, "flow_init_rec",
      flow_init_rec(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x247020, 0, none, "flow_track_rec_state",
      flow_track_rec_state(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x247DE8, 0, none, "flow_init_rec_pair",
      flow_init_rec_pair(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x247E70, 0, none, "flow_init_fighter_rec",
      flow_init_fighter_rec(c.ram, c.arg(0)); return kVoid;),
    P(0x247ED8, 0, none, "flow_track_rec_pair",
      flow_track_rec_pair(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x247F48, 0, none, "flow_track_fighter_rec",
      flow_track_fighter_rec(c.ram, c.arg(0)); return kVoid;),
    P(0x248030, 0, integer, "flow_set_1ce3220_c_1",
      return I(s32(flow_set_1ce3220_c_1(c.ram, c.arg(0))));),
    P(0x248098, 0, integer, "rec_is_42eq4_or_40eq120004",
      return I(s32(rec_is_42eq4_or_40eq120004(c.ram, c.arg(0))));),
    P(0x2480C8, 0x20, none, "layout_build_camera", layout_build_camera(c.ram, hook_call_f, c.sp); return kVoid;),
    P(0x248160, 0, integer, "layout_view_ptr", return I(kLayoutView);),
    P(0x248170, 0, integer, "layout_proj_ptr", return I(kLayoutProj);),
    P(0x2481F8, 0x30, real, "menu_pulse", return F(menu_pulse(c.ram, c.arg(0), hook_call_f));),
    P(0x248298, 0x50, none, "layout_record_build", layout_record_build(c.ram, hook_call_f, c.arg(0), c.arg(1)); return kVoid;),
    P(0x248490, 0, none, "flow_clear_357384", flow_clear_357384(c.ram); return kVoid;),
    P(0x248750, 0, none, "nop_248750", return kVoid;),
    P(0x248758, 0, integer, "menu_text_reveal", return I(s32(menu_text_reveal(c.ram, c.arg(0), c.arg(1))));),
    P(0x2495B8, 0, none, "block_2d6c18_setup", block_2d6c18_setup(c.ram, c.arg(0)); return kVoid;),
    P(0x249E08, 0, none, "quad40_set_word1_f", quad40_set_word1_f(c.ram, c.arg(0), c.farg(0)); return kVoid;),
    P(0x249E28, 0, integer, "obj_add_f32_14_pair",
      return I(s32(obj_add_f32_14_pair(c.ram, c.arg(0), c.farg(0))));),
    P(0x24A690, 0x10, none, "player_name_reset",
      player_name_reset(c.ram, hook_call_f, c.arg(0), c.arg(1)); return kVoid;),
    P(0x24CA18, 0x70, none, "menu_palette", menu_palette(c.ram, hook_call_f); return kVoid;),
    P(0x24CC60, 0x40, none, "menu_frame", menu_frame(c.ram, c.farg(0), hook_call_f); return kVoid;),
    P(0x24CD40, 0x60, none, "options_panel", options_panel(c.ram, hook_call_f, c.farg(0), c.arg(0), c.arg(1)); return kVoid;),
    P(0x24CDD8, 0, none, "set_3573d8_6",
      wr32(c.ram, 0x3573D8, 6); return kVoid;),
    P(0x24CDE8, 0xC0, integer, "menu_panels",
      return I(menu_panels(c.ram, c.arg(0), c.arg(1), c.farg(0), c.sp, hook_call_f));),
    P(0x24CF90, 0x20, none, "options_panel_matrix_6",
      options_panel_matrix(c.ram, hook_call_f, 6, c.arg(0)); return kVoid;),
    P(0x24CFD0, 0x20, none, "options_panel_matrix_3",
      options_panel_matrix(c.ram, hook_call_f, 3, c.arg(0)); return kVoid;),
    P(0x24D010, 0x20, none, "options_panel_matrix_4",
      options_panel_matrix(c.ram, hook_call_f, 4, c.arg(0)); return kVoid;),
    P(0x24D050, 0x20, none, "options_panel_matrix_2",
      options_panel_matrix(c.ram, hook_call_f, 2, c.arg(0)); return kVoid;),
    P(0x24F078, 0, none, "flow_clear_357afc", flow_clear_357afc(c.ram); return kVoid;),
    P(0x24F080, 0, none, "set_357afc",
      wr32(c.ram, 0x357AFC, 1); return kVoid;),
    P(0x24F0C0, 0, integer, "plate_index", return I(s32(plate_index(c.ram, c.arg(0))));),
    P(0x24F0D8, 0, integer, "front_tab_329f34", return I(s32(rd32(c.ram, 0x329F34 + 16 * c.arg(0))));),
    P(0x24F0F0, 0, integer, "front_tab_329f38", return I(s32(rd32(c.ram, 0x329F38 + 16 * c.arg(0))));),
    P(0x24F108, 0, integer, "front_tab_329f3c", return I(s32(rd32(c.ram, 0x329F3C + 16 * c.arg(0))));),
    P(0x24F120, 0, integer, "front_tab_32a0c0", return I(s32(0x32A0C0 + 3 * (c.arg(0) < 0x1C ? c.arg(0) : 0x1Bu)));),
    P(0x24F148, 0, real, "select_wrap_x", return F(select_wrap_x(c.ram, c.farg(0)));),
    P(0x250C38, 0x10, none, "clear_1ce6610", clear_1ce6610(c.ram, hook_call_f); return kVoid;),
    P(0x250C78, 0, none, "front_fade_start",
      front_fade_start(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3)); return kVoid;),
    P(0x250CD8, 0, none, "front_fade_in",
      front_fade_in(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3)); return kVoid;),
    P(0x250D40, 0, none, "front_fade_hold",
      front_fade_hold(c.ram, c.farg(0), c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x251088, 0, integer, "flow_get_1d40e80", return I(s32(flow_get_1d40e80(c.ram, c.arg(0))));),
    P(0x2510A8, 0, none, "flow_set_1d40e80_if_lt",
      flow_set_1d40e80_if_lt(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x2515B8, 0, none, "zero3_set_one_f", zero3_set_one_f(c.ram, c.arg(0)); return kVoid;),
    P(0x251690, 0, none, "clear_2d8790", clear_2d8790(c.ram); return kVoid;),
    P(0x2518B0, 0, none, "vec::vec_mat_rigid_inverse_to",
      vec::vec_mat_rigid_inverse_to(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x251940, 0x20, real, "angle_wrap_pi", {
        const auto r = sdk::angle_wrap_pi(c.ram, c.farg(0));
        return r ? F(*r) : kDecline;
    }),
    P(0x2519A0, 0x60, none, "vec_basis_2519a0",
      vec_basis_2519a0(c.ram, c.arg(0), c.arg(1), c.sp); return kVoid;),
    P(0x251D00, 0x50, none, "vec_basis_251d00",
      vec_basis_251d00(c.ram, c.arg(0), c.arg(1), c.arg(2), c.sp); return kVoid;),
    P(0x251DA0, 0x50, none, "vec_basis_251da0",
      vec_basis_251da0(c.ram, c.arg(0), c.arg(1), c.arg(2), c.sp); return kVoid;),
    P(0x251E30, 0x230, none, "limb_solve", limb_solve(c.ram, c.arg(1), c.sp, hook_call_f); return kVoid;),
    P(0x252B88, 0, none, "quat_axis", quat_axis(c.ram, c.arg(0), c.arg(1), c.farg(0)); return kVoid;),
    P(0x252C28, 0, none, "quat_matrix", quat_matrix(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x252D38, 0, none, "quat_slerp",
      quat_slerp(c.ram, c.arg(0), c.arg(1), c.arg(2), c.farg(0)); return kVoid;),
    P(0x252F28, 0, wide, "vec::quat_mul_to",
      vec::quat_mul_to(c.ram, c.arg(0), c.arg(1), c.arg(2)); return W(rd64(c.ram, c.arg(0)));),
    P(0x252FE0, 0, none, "quat_from_matrix",
      quat_from_matrix(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x2532C8, 0, integer, "copy_30f_e60_c0_e78",
      return I(s32(copy_30f_e60_c0_e78(c.ram, c.arg(0))));),
    P(0x2532F0, 0, none, "fighter_stage_motion_bones",
      fighter_stage_motion_bones(c.ram, c.arg(0)); return kVoid;),
    P(0x2533A8, 0, none, "fighters_stage_bones_20_356088",
      fighters_stage_bones_20_356088(c.ram); return kVoid;),
    P(0x253400, 0, none, "fighter_stage_bones_20_356088",
      fighter_stage_bones_20_356088(c.ram, c.arg(0)); return kVoid;),
    P(0x253440, 0, none, "fighter_state_pump",
      fighter_state_pump(c.ram, c.arg(0)); return kVoid;),
    P(0x253650, 0, integer, "fighter_arm_root_push",
      return I(s32(fighter_arm_root_push(c.ram, c.arg(0))));),
    P(0x253728, 0, integer, "fighter_set_e6c_e70_e74_window",
      return I(s32(fighter_set_e6c_e70_e74_window(c.ram, c.arg(0))));),
    P(0x253840, 0, integer, "fighter_set_e6c_e70_e74",
      return I(s32(fighter_set_e6c_e70_e74(c.ram, c.arg(0))));),
    P(0x2538A0, 0, none, "anim_apply", anim_apply(c.ram, c.arg(0)); return kVoid;),
    P(0x253D50, 0, none, "fighter_step_root_push",
      fighter_step_root_push(c.ram, c.arg(0)); return kVoid;),
    P(0x253F38, 0, integer, "motion_sample_ptr", return I(s32(motion_sample_ptr(c.arg(0))));),
    P(0x253FD0, 0, integer, "scene_transform_addr", return I(s32(scene_transform_addr(c.ram, c.arg(0))));),
    P(0x253FF0, 0x500, integer, "cpu_ai_tick",
      return I(s32(cpu_ai_tick(c.ram, c.arg(0), c.arg(1), c.arg(2), c.sp)));),
    P(0x254EB0, 0, integer, "ai_speed_state", return I(s32(ai_speed_state(c.ram, c.arg(0), c.arg(1))));),
    P(0x254F30, 0, integer, "or_f0_and_set_one", return I(s32(or_f0_and_set_one(c.ram, c.arg(0), c.arg(1))));),
    P(0x255DE0, 0, integer, "copy_30f_e60_c0_e78",
      return I(s32(copy_30f_e60_c0_e78(c.ram, c.arg(0))));),
    P(0x255E08, 0, none, "fighter_clear_root_push",
      fighter_clear_root_push(c.ram, c.arg(0)); return kVoid;),
    P(0x2560C8, 0, integer, "fighter_arm_root_push",  // byte-identical twin of 0x253650
      return I(s32(fighter_arm_root_push(c.ram, c.arg(0))));),
    P(0x2561A0, 0, integer, "fighter_set_e6c_e70_e74_window",  // byte-identical twin of 0x253728
      return I(s32(fighter_set_e6c_e70_e74_window(c.ram, c.arg(0))));),
    P(0x2562B8, 0, integer, "fighter_set_e6c_e70_e74",
      return I(s32(fighter_set_e6c_e70_e74(c.ram, c.arg(0))));),
    P(0x256600, 0, none, "fighter_step_root_push",  // byte-identical twin of 0x253D50
      fighter_step_root_push(c.ram, c.arg(0)); return kVoid;),
    P(0x2566D8, 0, integer, "flow_set_357434_1", return I(s32(flow_set_357434_1(c.ram)));),
    // obj_chain_build writes the ctl block into the original's stack scratch.
    P(0x2569C0, 0xA0, integer, "flow_build_1d42af0_table",
      return I(s32(flow_build_1d42af0_table(c.ram, c.arg(0), c.sp)));),
    P(0x256D38, 0, integer, "flow_get_1d42af0_12_gate",
      return I(s32(flow_get_1d42af0_12_gate(c.ram, c.arg(0))));),
    P(0x257140, 0, integer, "flow_addr_2dafe4", return I(s32(flow_addr_2dafe4(c.arg(0))));),
    P(0x257158, 0, none, "flow_init_2dae30_pair", flow_init_2dae30_pair(c.ram); return kVoid;),
    P(0x257D48, 0, integer, "record_block_checked",
      return I(s32(record_block_checked(c.ram, c.arg(0), c.arg(1))));),
    P(0x257D70, 0, integer, "deref_u32", return I(s32(deref_u32(c.ram, c.arg(0))));),
    P(0x257D78, 0, integer, "record_block_size", return I(s32(record_block_size(c.ram, c.arg(0), c.arg(1))));),
    P(0x2586A8, 0x110, none, "costume_nodes", costume_nodes(c.ram, c.arg(0), c.sp, hook_call_f); return kVoid;),
    P(0x258D50, 0, none, "rig_compose_extras_tail",
      rig_compose_extras_tail(c.ram, c.arg(0)); return kVoid;),
    P(0x258DB0, 0xA0, none, "camera_projection",
      camera_projection(c.ram, c.sp, c.farg(0), c.farg(1), c.farg(2), c.farg(3), c.farg(4),
                        c.farg(5), c.farg(6));
      return kVoid;),
    P(0x2598E8, 0, none, "flow_clear_357460_pair", flow_clear_357460_pair(c.ram); return kVoid;),
    P(0x259C88, 0, none, "table_357bf8_sample",
      table_357bf8_sample(c.ram, c.arg(0), c.arg(1), c.arg(2), c.farg(0)); return kVoid;),
    P(0x259E00, 0, none, "fighter_place",
      fighter_place(c.ram, c.arg(0), c.arg(1), FighterInitHooks{hook_call}); return kVoid;),
    P(0x25A080, 0, none, "fighter_reset_rig_quaternions",
      fighter_reset_rig_quaternions(c.ram, c.arg(0)); return kVoid;),
    P(0x25B078, 0, none, "fighter_reset_rig_matrices",
      fighter_reset_rig_matrices(c.ram, c.arg(0), c.arg(2)); return kVoid;),
    P(0x25B148, 0, none, "flow_demo_record_setup",
      flow_demo_record_setup(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x25B280, 0, none, "fighters_reset_rig_matrices",
      fighters_reset_rig_matrices(c.ram); return kVoid;),
    P(0x25B2E0, 0, real, "approach_clamp",
      return F(approach_clamp(c.arg(0), c.arg(1), c.farg(0), c.farg(1), c.farg(2)));),
    P(0x25B330, 0xD0, none, "camera_focus_weight",
      camera_focus_weight(c.ram, c.sp, hook_call); return kVoid;),
    P(0x25BEA8, 0, none, "self_rel_lists_relocate",
      self_rel_lists_relocate(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x25BF40, 0, none, "self_rel_relocate_walk",
      self_rel_relocate_walk(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x25BFD0, 0, none, "self_rel_relocate_pair",
      self_rel_relocate_pair(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x25C028, 0, integer, "demo_active", return I(demo_active(c.ram) ? 1 : 0);),
    P(0x25C068, 0, integer, "demo_pad_fighters", return I(demo_pad_fighters(c.ram));),
    P(0x25C0C0, 0, integer, "fighter_list_base", return I(s32(fighter_list_base(c.ram)));),
    P(0x25C0F0, 0, integer, "demo_fighter", return I(s32(demo_fighter(c.ram, c.arg(0))));),
    P(0x25C5A0, 0, integer, "demo_replay_gate", return I(demo_replay_gate(c.ram));),
    P(0x25DAB0, 0, none, "flow_set_357468_8_flag",
      flow_set_357468_8_flag(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x25DAD8, 0, integer, "self_rel_pair_finalize",
      return I(s32(self_rel_pair_finalize(c.ram, c.arg(0), c.arg(1))));),
    P(0x2623B8, 0, none, "flow_set_f_2dd7c4", flow_set_f_2dd7c4(c.ram, c.farg(0)); return kVoid;),
    P(0x2623C8, 0, none, "block_2dcdd0_find4", block_2dcdd0_find4(c.ram, c.arg(0)); return kVoid;),
    P(0x262470, 0, none, "block_2dcdd0_find1_demo",
      block_2dcdd0_find1_demo(c.ram, c.arg(0)); return kVoid;),
    P(0x2632B0, 0, integer, "flow_test_1d83e28", return I(flow_test_1d83e28(c.ram));),
    P(0x266908, 0, none, "flow_fill_1d83e90", flow_fill_1d83e90(c.ram, c.arg(0)); return kVoid;),
    P(0x267458, 0, integer, "flow_addr_357598", return I(s32(flow_addr_357598()));),
    P(0x267488, 0, integer, "flow_addr_3575a4", return I(s32(flow_addr_3575a4()));),
    P(0x267498, 0, integer, "store_u16_u32_u16",
      return I(s32(store_u16_u32_u16(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3))));),
    P(0x2674B0, 0x20, none, "film_track_init",
      film_track_init(c.ram, hook_call_f, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x2674E0, 0, integer, "obj_48_advance_wrap",
      return I(s32(obj_48_advance_wrap(c.ram, c.arg(0), c.arg(1))));),
    P(0x267530, 0, integer, "flow_u32_by_0", return I(s32(flow_u32_by_0(c.ram, c.arg(0), c.arg(1))));),
    P(0x267548, 0, integer, "flow_record_place_by_0",
      return I(s32(flow_record_place_by_0(c.ram, c.arg(0), c.arg(1))));),
    P(0x267608, 0, integer, "flow_record_copy_by_0",
      return I(s32(flow_record_copy_by_0(c.ram, c.arg(0), c.arg(1))));),
    P(0x267690, 0x60, none, "film_init",
      film_init(c.ram, hook_call_f, c.arg(0), c.arg(1), s32(c.arg(2)), c.arg(3), s32(c.arg(4))); return kVoid;),
    P(0x267730, 0, integer, "add_scale64_mod_slot", return I(s32(add_scale64_mod_slot(c.ram, c.arg(0))));),
    P(0x2677B8, 0, integer, "add_scale64_mod_prev_slot",
      return I(s32(add_scale64_mod_prev_slot(c.ram, c.arg(0))));),
    P(0x267988, 0x10, none, "film_stop_enter",
      film_stop_enter(c.ram, hook_call_f, c.arg(0), c.arg(1)); return kVoid;),
    P(0x268400, 0x10, none, "film_object_init",
      film_object_init(c.ram, hook_call_f, c.arg(0), c.arg(1)); return kVoid;),
    P(0x2684F0, 0, integer, "flow_event_word_set_if_zero",
      return I(s32(flow_event_word_set_if_zero(c.ram, c.arg(0), c.arg(1))));),
    P(0x2686A0, 0x20, none, "film_object_stop",
      film_object_stop(c.ram, hook_call_f, c.arg(0)); return kVoid;),
    P(0x268C20, 0, none, "film_object_clear_marks",
      film_object_clear_marks(c.ram, c.arg(0)); return kVoid;),
    P(0x268C80, 0, none, "film_clear_marks",
      film_clear_marks(c.ram, c.arg(0)); return kVoid;),
    P(0x268CB0, 0, integer, "add_scale64_mod", return I(s32(add_scale64_mod(c.ram, c.arg(0), c.arg(1))));),
    P(0x268CD8, 0, none, "film_track_clear",
      film_track_clear(c.ram, c.arg(0)); return kVoid;),
    P(0x268D08, 0x20, none, "film_track_rewind",
      film_track_rewind(c.ram, c.arg(0)); return kVoid;),
    P(0x268D30, 0, none, "film_track_set",
      film_track_set(c.ram, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x268FB8, 0, integer, "flow_record_copy_by_0_thunk",
      return I(s32(flow_record_copy_by_0_thunk(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x268FD8, 0, integer, "flow_record_place_by_0_thunk",
      return I(s32(flow_record_place_by_0_thunk(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x269248, 0x70, none, "flow_round_message",
      flow_round_message(c.ram, c.arg(0), c.arg(1), c.sp, RoundCloseHooks{hook_call});
      return kVoid;),
    P(0x2693F0, 0x80, none, "flow_round_close_2693f0",
      flow_round_close_2693f0(c.ram, c.arg(0), c.arg(1), c.sp,
                              RoundCloseHooks{hook_call}); return kVoid;),
    P(0x2694B0, 0, none, "flow_set_1d84080_pair",
      flow_set_1d84080_pair(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x269520, 0, none, "flow_restore_1d84080_pair",
      flow_restore_1d84080_pair(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x2695A8, 0, integer, "leaf_one", return I(s32(leaf_one()));),
    P(0x269760, 0, integer, "flow_copy_two_field_records",
      return I(s32(flow_copy_two_field_records(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x269878, 0, integer, "flow_apply_two_field_records",
      return I(s32(flow_apply_two_field_records(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x269998, 0, integer, "obj_push_record20",
      return I(s32(obj_push_record20(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.farg(0),
                                     c.farg(1))));),
    P(0x269E08, 0, integer, "byte_at_plus8", return I(s32(byte_at_plus8(c.ram, c.arg(0), c.arg(1))));),
    P(0x269E18, 0, integer, "half_float_encode",
      return I(s32(half_float_encode(c.ram, c.arg(0), c.farg(0))));),
    P(0x269E78, 0, real, "half_float_decode", return F(half_float_decode(c.ram, c.arg(0)));),
    P(0x269EB8, 0, none, "half_float_encode4",
      half_float_encode4(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x269F20, 0, none, "half_float_decode4",
      half_float_decode4(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x269F80, 0, none, "bone_halfquat_matrices",
      bone_halfquat_matrices(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x26A018, 0x70, none, "bone_matrices_to_halfquats",
      bone_matrices_to_halfquats(c.ram, c.arg(0), c.arg(1), c.sp); return kVoid;),
    P(0x26A0B0, 0x40, integer, "mat_to_halfquat_rec",
      return I(s32(mat_to_halfquat_rec(c.ram, c.arg(0), c.arg(1), c.sp)));),
    P(0x26A120, 0, none, "mat_from_halfquat_rec",
      mat_from_halfquat_rec(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x26A198, 0, none, "fighter_root_mat_from_records",
      fighter_root_mat_from_records(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x26A1C8, 0x10, integer, "fighter_root_mat_to_records",
      return I(s32(fighter_root_mat_to_records(c.ram, c.arg(0), c.arg(1), c.sp)));),
    P(0x26A8C8, 0, integer, "round_message_record_fill",
      return I(s32(round_message_record_fill(c.ram, c.arg(0), c.arg(1))));),
    P(0x26A9C0, 0, none, "half_float_record_fill",
      half_float_record_fill(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x26AA50, 0, none, "flow_record_sample_write",
      flow_record_sample_write(c.ram, c.arg(0)); return kVoid;),
    P(0x26AC88, 0, none, "flow_clear_2e0750", flow_clear_2e0750(c.ram); return kVoid;),
    P(0x26AC98, 0, integer, "flow_get_2e0750", return I(s32(flow_get_2e0750(c.ram)));),
    P(0x26ACA8, 0, none, "round_time_totals", round_time_totals(c.ram); return kVoid;),
    P(0x26B648, 0, integer, "obj_tag_52_six_keys",
      return I(s32(obj_tag_52_six_keys(c.ram, c.arg(0))));),
    P(0x26C8B8, 0, integer, "obj_bbd_add10_48", return I(s32(obj_bbd_add10_48(c.ram, c.arg(0))));),
    P(0x26D640, 0, integer, "slot_107_eq3", return I(s32(slot_107_eq3(c.ram)));),
    P(0x26F468, 0, integer, "flow_set_2e0f60_pair_tag_54_7",
      return I(s32(flow_set_2e0f60_pair_tag_54_7(c.ram, c.arg(0), c.arg(1))));),
    P(0x26FF80, 0, none, "set_357680",
      wr32(c.ram, 0x357680 + 4 * c.arg(0), c.arg(1)); return kVoid;),
    P(0x270088, 0, none, "force_panel_side",
      wr32(c.ram, 0x1E346D8, c.arg(0) ^ 1); wr32(c.ram, 0x1E346D4, c.arg(0)); return kVoid;),
    P(0x2700C0, 0xd0, none, "options_take_matrices",
      options_take_matrices(c.ram, hook_call_f, c.arg(0), c.arg(1), c.arg(2), c.arg(3)); return kVoid;),
    P(0x2702A0, 0, none, "force_panel_show",
      c.ram[0x1E346B9] = u8(c.arg(0)); return kVoid;),
    P(0x270518, 0, integer, "flow_progress_357c34",
      return I(s32(flow_progress_357c34(c.ram, s32(c.arg(0)))));),
    P(0x272908, 0, none, "flow_set_1e346b0_pair_clear_52",
      flow_set_1e346b0_pair_clear_52(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x272988, 0, none, "force_panel_set_30",
      wr32(c.ram, c.arg(1) + 0x30, c.arg(0)); return kVoid;),
    P(0x272990, 0x10, none, "force_panel_start",
      wr32(c.ram, 0x1E346E0, c.arg(0)); return kVoid;),
    P(0x272EF0, 0x80, none, "options_slide", options_slide(c.ram, hook_call_f, c.farg(0), c.farg(1), c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4), c.arg(5)); return kVoid;),
    P(0x273220, 0x60, none, "options_grow", options_grow(c.ram, hook_call_f, c.farg(0), c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(4), c.arg(5)); return kVoid;),
    P(0x273780, 0, none, "options_set_sub", wr32(c.ram, 0x3576AC, c.arg(0)); return kVoid;),
    P(0x273788, 0, integer, "options_sub", return I(s32(rd32(c.ram, 0x3576AC)));),
    P(0x273790, 0x40, none, "options_reveal", options_reveal(c.ram, hook_call_f, c.arg(0), c.arg(1), c.arg(2)); return kVoid;),
    P(0x273858, 0x20, none, "options_page0_reset", options_page0_reset(c.ram, hook_call_f); return kVoid;),
    P(0x2738F0, 0, none, "options_row0", options_set_row(c.ram, 0x1E34C2D, c.arg(0) & 0xFF); return kVoid;),
    P(0x273920, 0, none, "options_draw0", c.ram[0x1E34C29] = u8(c.arg(0)); return kVoid;),
    P(0x273930, 0, none, "flow_set_1e34c20_pair_clear_52",
      flow_set_1e34c20_pair_clear_52(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x273998, 0x4A0, none, "options_page0_update", options_page0_update(c.ram, hook_call_f, c.sp); return kVoid;),
    P(0x273C98, 0x90, none, "options_page0_draw", options_page0_draw(c.ram, hook_call_f); return kVoid;),
    P(0x273E30, 0, none, "options_set_357c3c", wr32(c.ram, 0x357C3C, c.arg(0)); return kVoid;),
    P(0x273E38, 0, none, "options_set_357c38", wr32(c.ram, 0x357C38, c.arg(0)); return kVoid;),
    P(0x273EE0, 0x20, none, "options_page1_reset",
      options_page_reset(c.ram, hook_call_f, 0x65, 0x1E34C70); return kVoid;),
    P(0x273F70, 0, none, "options_row1", options_set_row(c.ram, 0x1E34C7D, c.arg(0) & 0xFF); return kVoid;),
    P(0x273FB0, 0, none, "flow_set_1e34c70_pair",
      flow_set_1e34c70_pair(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x274CD8, 0x20, none, "options_page2_reset",
      options_page_reset(c.ram, hook_call_f, 0x66, 0x1E34CC0); return kVoid;),
    P(0x274D68, 0, none, "options_row2", options_set_row(c.ram, 0x1E34CCD, c.arg(0) & 0xFF); return kVoid;),
    P(0x274DA8, 0, none, "flow_set_1e34cc0_pair_clear_52",
      flow_set_1e34cc0_pair_clear_52(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x2756B8, 0x20, none, "options_page4_reset",
      options_page4_reset(c.ram, hook_call_f); return kVoid;),
    P(0x275998, 0, none, "flow_set_1e34d10_pair",
      flow_set_1e34d10_pair(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x276418, 0x60, none, "options_page3_reset",
      options_page3_reset(c.ram, hook_call_f); return kVoid;),
    P(0x276658, 0, integer, "flow_set_1e34d60_pair_clear_52",
      return I(s32(flow_set_1e34d60_pair_clear_52(c.ram, c.arg(0), c.arg(1))));),
    P(0x277550, 0x20, none, "options_page5_reset",
      options_page_reset(c.ram, hook_call_f, 0x69, 0x1E34DB0); return kVoid;),
    P(0x2775E0, 0, none, "options_row6", options_set_row(c.ram, 0x1E34DBD, c.arg(0) & 0xFF); return kVoid;),
    P(0x277620, 0, none, "flow_set_1e34db0_pair_clear_52",
      flow_set_1e34db0_pair_clear_52(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x277D98, 0x30, none, "options_page6_reset",
      options_page6_reset(c.ram, hook_call_f); return kVoid;),
    P(0x277F10, 0, none, "options_page6_lists", options_page6_lists(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x278118, 0, none, "options_show_records", options_show_records(c.ram, c.arg(0) & 0xFFFF); return kVoid;),
    P(0x278160, 0x10, none, "options_show_records_", options_show_records(c.ram, c.arg(0) & 0xFFFF); return kVoid;),
    P(0x279130, 0x20, none, "options_reset_pages", options_reset_pages(c.ram, hook_call_f); return kVoid;),
    P(0x2791B0, 0x30, integer, "options_entrance", return I(s32(options_entrance(c.ram, hook_call_f, c.arg(0))));),
    P(0x27C550, 0xB0, none, "menu_preview", menu_preview(c.ram, c.arg(0), c.sp, hook_call_f); return kVoid;),
    P(0x27CD50, 0x70, none, "menu_panels_init",
      menu_panels_init(c.ram, hook_call_f, c.sp); return kVoid;),
    P(0x27CE18, 0, none, "menu_timers_init",
      menu_timers_init(c.ram); return kVoid;),
    P(0x27CE50, 0, integer, "menu_counters_done", return I(menu_counters_done(c.ram));),
    P(0x27CE88, 0x10, none, "menu_show_first_boot",
      menu_show_first_boot(c.ram, hook_call_f); return kVoid;),
    P(0x27CEC8, 0x30, none, "menu_show_list",
      menu_show_list(c.ram, hook_call_f, c.sp); return kVoid;),
    P(0x27CF38, 0x10, none, "menu_show_notice",
      menu_show_notice(c.ram, hook_call_f); return kVoid;),
    P(0x27CF70, 0, none, "clear_357724", clear_357724(c.ram); return kVoid;),
    P(0x27CF78, 0, none, "menu_notice_open",
      menu_notice_open(c.ram); return kVoid;),
    P(0x27CFD0, 0, integer, "menu_notice_read",
      return I(rd32(c.ram, 0x1E374EC));),
    P(0x27CFE0, 0, none, "menu_notice_close",
      menu_notice_close(c.ram); return kVoid;),
    P(0x27D310, 0x500, none, "menu_main", menu_main(c.ram, c.sp, hook_call_f); return kVoid;),
    P(0x27D7B0, 0x10, none, "menu_request_layout", menu_request_layout(c.ram, hook_call_f); return kVoid;),
    P(0x27D7E0, 0x10, integer, "menu_layout_loaded",
      const u32 slot = 99; return I(hook_call_f(c.ram, 0x201A88, &slot, 1, nullptr, 0));),
    P(0x27D800, 0x10, none, "menu_block_reset", menu_block_reset(c.ram, hook_call_f); return kVoid;),
    P(0x27D830, 0, none, "flow_set_1e375e0_pair",
      flow_set_1e375e0_pair(c.ram, c.arg(0), c.arg(1), 0x63); return kVoid;),
    P(0x27D888, 0x10, none, "menu_block_hide",
      wr32(c.ram, hook_call_f(c.ram, 0x27FBB0, nullptr, 0, nullptr, 0) + 0xC, 1); return kVoid;),
    P(0x27DC28, 0x10, none, "force_request_layout",
      force_request_layout(c.ram, hook_call_f); return kVoid;),
    P(0x27DC68, 0x10, integer, "force_layout_loaded",
      return I(force_layout_loaded(c.ram, hook_call_f));),
    P(0x27DCA0, 0x10, none, "options_request_hub", options_request_hub(c.ram, hook_call_f); return kVoid;),
    P(0x27DCD0, 0x10, integer, "options_hub_loaded",
      const u32 slot = 100; return I(hook_call_f(c.ram, 0x201A88, &slot, 1, nullptr, 0));),
    P(0x27DCF0, 0x10, none, "options_request_pages", options_request_pages(c.ram, hook_call_f); return kVoid;),
    P(0x27DDB0, 0x20, integer, "options_pages_loaded", return I(options_pages_loaded(c.ram, hook_call_f) ? 1 : 0);),
    P(0x27DF50, 0, none, "flow_set_1e375e0_pair_6c",
      flow_set_1e375e0_pair(c.ram, c.arg(0), c.arg(1), 0x6C); return kVoid;),
    P(0x27FBB0, 0, integer, "block_1e375e0_ptr", return I(s32(block_1e375e0_ptr()));),
    P(0x27FBC0, 0, integer, "layout_find", return I(layout_find(c.ram, c.arg(0), c.arg(1)));),
    P(0x27FC10, 0x10, none, "layout_draw_id", layout_draw_id(c.ram, c.arg(0), c.arg(1), hook_call_f); return kVoid;),
    P(0x291CB0, 0, none, "store_v_v_0", store_v_v_0(c.ram, c.arg(0), c.arg(1)); return kVoid;),
    P(0x291CC0, 0, integer, "obj_align16_bump_count",
      return I(s32(obj_align16_bump_count(c.ram, c.arg(0))));),
    P(0x291D18, 0, integer, "range_count_16", return I(s32(range_count_16(c.ram, c.arg(0))));),
    P(0x291D30, 0, integer, "obj_push_record16",
      return I(s32(obj_push_record16(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3))));),
    P(0x291DA8, 0, integer, "obj_push_record16_3000",
      return I(s32(obj_push_record16_3000(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3),
                                          c.arg(4), c.arg(5))));),
    P(0x291E40, 0, integer, "obj_push_record16_7000",
      return I(s32(obj_push_record16_7000(c.ram, c.arg(0), c.arg(1), c.arg(2), c.arg(3))));),
    P(0x291EB8, 0, integer, "cursor_add_words", return I(s32(cursor_add_words(c.ram, c.arg(0), c.arg(1))));),
    P(0x291EE8, 0, integer, "obj_record16_patch_last",
      return I(s32(obj_record16_patch_last(c.ram, c.arg(0))));),
    P(0x2976E0, 0, real, "sdk::atanf", return F(sdk::atanf(c.farg(0)));),
    P(0x297988, 0, real, "sdk::cosf", return F(sdk::cosf(c.farg(0)));),
    // modff(x, &iptr): the fraction in f0, the integer part stored at a0.
    P(0x297A70, 0, real, "sdk::fabsf", return F(sdk::fabsf(c.farg(0)));),
    P(0x297A90, 0, real, "sdk::modff",
      const auto m = sdk::modff(c.farg(0)); wr32(c.ram, c.arg(0), m.second); return F(m.first);),
    P(0x297B30, 0, real, "sdk::sinf", return F(sdk::sinf(c.farg(0)));),
    P(0x297C20, 0, real, "sdk::tanf", return F(sdk::tanf(c.farg(0)));),
    P(0x297CA8, 0, real, "sdk::acosf_errno", return F(sdk::acosf_errno(c.ram, c.farg(0)));),
    P(0x297DA8, 0, real, "sdk::asinf_errno", return F(sdk::asinf_errno(c.ram, c.farg(0)));),
    P(0x297EA8, 0, real, "sdk::atan2f", return F(sdk::atan2f(c.farg(0), c.farg(1)));),
    P(0x297FD0, 0x80, real, "fmodf", {
        const auto r = sdk::fmodf(c.ram, c.farg(0), c.farg(1));
        return r ? F(*r) : kDecline;
    }),
    P(0x298CE0, 0, real, "fmodf_raw", return F(sdk::fmodf_raw(c.ram, c.farg(0), c.farg(1)));),
    P(0x298F30, 0, integer, "sdk::rem_pio2f",
      const sdk::RemPio2 q = sdk::rem_pio2f(c.farg(0));
      wr32(c.ram, c.arg(0), q.r); wr32(c.ram, c.arg(0) + 4, q.c); return I(u32(q.n));),
    P(0x299310, 0, real, "sdk::ieee754_sqrtf", return F(sdk::ieee754_sqrtf(c.farg(0)));),
    P(0x29A290, 0, integer, "sdk::libm_error_handler",
      return I(s32(sdk::libm_error_handler(c.ram, c.arg(0))));),
    P(0x29A3A0, 0, integer, "sdk::is_nanf", return I(s32(sdk::is_nanf(c.farg(0))));),
    P(0x29D220, 0, wide, "sdk::double_recompose_rounded",
      return W(sdk::double_recompose_rounded(c.ram, c.arg(0), c.arg(2)));),
    P(0x29D350, 0, integer, "sdk::double_decompose",
      return I(s32(sdk::double_decompose(c.ram, c.arg(0), c.arg(1))));),
    P(0x29DB00, 0, integer, "sdk::double_compare",
      return I(s32(sdk::double_compare(c.ram, c.arg(0), c.arg(1))));),
    P(0x29E670, 0, real, "sdk::float_recompose_rounded",
      return F(sdk::float_recompose_rounded(c.ram, c.arg(0)));),
    P(0x29E780, 0, integer, "sdk::float_decompose",
      return I(s32(sdk::float_decompose(c.ram, c.arg(0), c.arg(1))));),
    P(0x29F110, 0, integer, "sdk::fptoui_sat", return I(s32(sdk::fptoui_sat(c.farg(0))));),
    P(0x29F1E0, 0, real, "sdk::float_recompose_rounded_regs",
      return F(sdk::float_recompose_rounded_regs(c.arg(0), c.arg(1), s32(c.arg(2)), c.arg(3)));),
    P(0x29F210, 0, wide, "sdk::float_to_double", return W(sdk::float_to_double(c.farg(0)));),
    P(0x2A1868, 0, integer, "sdk::errno_location", return I(s32(sdk::errno_location(c.ram)));),
    P(0x2A2314, 0, integer, "mem_copy",
      return I(s32(mem_copy(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x2A23C4, 0, integer, "mem_set",
      return I(s32(mem_set(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
    P(0x2A2528, 0, none, "sdk::rand_lcg_seed", sdk::rand_lcg_seed(c.ram, c.arg(0)); return kVoid;),
    P(0x2A2538, 0, integer, "sdk::rand_lcg", return I(sdk::rand_lcg(c.ram));),
    P(0x2A6D30, 0, integer, "block_3548b8_ptr", return I(s32(block_3548b8_ptr()));),
    P(0x2A6D70, 0, integer, "block_3548b8_ptr", return I(s32(block_3548b8_ptr()));),
    P(0x2A6EE8, 0, integer, "byte_nonzero_or_neg1",
      return I(byte_nonzero_or_neg1(c.ram, c.arg(2), c.arg(3)));),
    P(0x2A7004, 0, integer, "mem_move",
      return I(s32(mem_move(c.ram, c.arg(0), c.arg(1), c.arg(2))));),
};

#undef P

} // namespace

std::span<const Port> port_table() { return kTable; }

} // namespace t4r::fight
