#pragma once

// Shared runner for save-state differential tests: the original runs whole from a randomised save
// state (T4R_FIGHT_STATE, read at run time; skipped without one), then the port runs from the same
// snapshot through fight::dispatch, its unported callees as the originals, nested. All RAM below the
// stack is compared.

#include "harness.h"

#include <functional>
#include <vector>

namespace t4r::diff {

using StateSetup = std::function<std::vector<u32>(std::span<u8> ram, Rng& r)>;

// Runs `addr` as the original and as its port from the same randomised state, up to `iters` times.
void run_state(DiffContext& ctx, u32 addr, int iters, const StateSetup& setup);

// The same, for routines that also take float arguments: the setup returns the integer arguments
// (a0..) and the float ones (f12.., as bits).
struct StateArgs {
    std::vector<u32> ints, floats;
};
using StateSetupF = std::function<StateArgs(std::span<u8> ram, Rng& r)>;
void run_state_f(DiffContext& ctx, u32 addr, int iters, const StateSetupF& setup);

// Loads T4R_FIGHT_STATE into `state`; notes the skip and returns false without one.
bool load_fight_state(DiffContext& ctx, std::vector<u8>& state);

// Makes the port's unported callees run as the originals on `ee`, nested at the port's sp.
void use_nested_outside(Ee& ee);

// Routines that build a record on the stack and leave bytes of it unwritten: the tests zero their frame on entry.
inline constexpr u32 kStaleFrames[] = {
    0x1A4510, 0x1A5DA8, 0x1C1240, 0x1C27E8, 0x1F1628, 0x20CEA8, 0x238AA0, 0x23BA70, 0x23BFF8, 0x23EA40, 0x23F100, 0x240650,
    0x240F30, 0x241278, 0x241448, 0x241640, 0x241938, 0x241AD8, 0x241CA8, 0x242040, 0x24E268, 0x25BD38, 0x261460, 0x269180,
    0x269248, 0x269CE8};

} // namespace t4r::diff
