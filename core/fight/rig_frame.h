#pragma once

// The rig floor frame (J8.1): 0x193800 builds an orthonormal frame standing on the stage floor from
// three global points, hands it to the rig builder 0x18FD30 through its stack frame, and runs a
// bone copy table. Facts: docs/specs/rig_frame.md. Callees go through the hook by address
// (dispatch.h's hook_call_f), so ported ones run as their ports.

#include "base/bytes.h"
#include "fight/skeleton_steps.h"
#include "gs/mesh.h"
#include "platform/platform.h"

namespace t4r::fight {

// fn @ 0x193800(rig, f+0x660): rig_frame.md §1-4. sp is the frame base the original builds its
// 0xD0-byte frame at: the frame matrix at sp+0x00, its rigid inverse at sp+0x40. Returns false if
// a pointer in the state lies outside RAM (the hook declines; the original would trap).
bool rig_frame_step(std::span<u8> ram, u32 rig, u32 a1, u32 sp, StepCall call);

// The fighters' cloth (all that the builder and the copy table write) reaches nothing but the picture, so with a helper (Platform::helper) the
// motion step's two calls are worked out beside the game: they are gathered from cloth_gather to cloth_start and over at cloth_over, which
// waits. Only from fight_frame's cloth_may on: the entrances call the motion step too, and nobody waits there. fight_frame's end waits
// (cloth_done) unless it was said that somebody does later: the game, before the drawing of the cloth ends and before its next step's cloth.
// No helper, or calls that are not the table's: all at once, as the original.
// `read`: what the helper reads the cloth's model with once it is worked out (gs::MovingModel::read; the graphics are not this library's).
using ClothRead = void (*)(gs::MovingModel& to, ByteSpan ram, u32 at);
void cloth_later(ClothRead read);
void cloth_may();
void cloth_gather(StepCall call);
// Whether the fighter's cloth was gathered: then its sample for the replay (0x26AA50) is taken by the helper too, when the cloth is worked out.
bool cloth_record(std::span<u8> ram, u32 fighter);
void cloth_start(std::span<u8> ram);
void cloth_done();
void cloth_over();
bool cloth_going();
// The last frame's may go on into a step, up to the motion step's own cloth (cloth_older_over). A step that never gets there: cloth_older before
// it, and the wait after it.
void cloth_older();
void cloth_older_over();
// The model of the rig's cloth, read by the helper; null: it was not at it in this frame. After cloth_over, in the drawing.
gs::MovingModel* cloth_model(u32 rig);

} // namespace t4r::fight
