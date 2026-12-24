#pragma once

// The port dispatcher (J8.1.3): the one table of ported routines, by the original's entry point, and
// the call path that runs a port where one exists and the "outside" otherwise. The engine's outside is
// its stand-ins (stubs); the diff tests' outside is the original in the interpreter, which is how
// the whole-frame test verifies every table entry in place (tools/diffharness/diff_frame.cpp).
//
// Calling convention, as the original's: integer arguments a0..a7, float arguments f12..f19; the
// result in v0 (integer, 32-bit or — `wide` — the full 64-bit register) or f0 (float bits). A few
// routines take their 5th and later arguments in t0..t3 instead (the O32 convention); those read
// them with Frame::targ. A port runs with a stack frame of its own, `frame` bytes below the
// caller's $sp, like the original; ports that need scratch memory or keep values at
// the original's stack offsets use [sp, sp + frame). Calls a port makes go out at its frame base.
//
// Adding a port: docs/dev/PORTING_CHECKLIST.md.

#include <initializer_list>
#include <span>

#include "base/bytes.h"

namespace t4r::fight {

struct Ret {
    u64 v0 = 0;       // integer result: the full 64-bit v0 (`integer` ports use its low 32, sign-extended
                      // by the caller as the FPU's own returns are; `wide` ports fill it exactly)
    u32 f0 = 0;
    bool declined = false; // the port does not handle this input: the caller runs the outside instead
};

// What a port receives.
struct Frame {
    std::span<u8> ram;
    const u32* a; // a0..a7
    const u32* f; // f12..f19 (bits)
    // t0..t7 of the caller. Some callers pass the 5th and later arguments in t0..t3 (the O32
    // convention the Namco compiler uses for a few routines). Null when the caller has no register
    // file to hand over (a port calling out through dispatch()), where targ() reads 0.
    const u32* t;
    u32 sp;       // the base of the port's stack frame (the original's $sp inside the routine)
    u32 arg(u32 i) const { return a[i]; }
    u32 farg(u32 i) const { return f[i]; }
    u32 targ(u32 i) const { return t ? t[i] : 0u; }
};

enum class Result : u8 { none, integer, real, wide }; // what the original returns: nothing, v0 (32-bit),
                                                     // f0 (float bits), or a full 64-bit v0

using PortFn = Ret (*)(Frame&);
struct Port {
    u32 addr;         // the original's entry point
    u32 frame;        // bytes of stack the port claims below the caller's sp (the original's frame size,
                      // more when the port needs scratch; 0 for leaves)
    Result result;
    PortFn fn;
    const char* name; // the port's C++ name, for reports
};

// The table (dispatch_table.cpp), sorted by address.
std::span<const Port> port_table();
const Port* find_port(u32 addr);

// The outside: routines without a port. sp is the caller's frame base; the call runs below it.
using OutsideFn = Ret (*)(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp);

// The dispatcher's state: the outside and the current stack pointer. One per thread; set it before
// the first dispatch (the engine once per fight frame, the tests per HLE entry).
void dispatch_set_outside(OutsideFn outside);
void dispatch_set_sp(u32 sp);
u32 dispatch_sp();
// Developer aid: the port at addr is passed over, so that its original runs.
void dispatch_skip(u32 addr);
// Developer aid: reports on stderr the innermost port that changed this word (0: none).
void dispatch_watch(std::span<u8> ram, u32 word);
bool dispatch_unwatched(); // neither of the two is on

// Call `addr` as the original's callers do: the port when the table has one (and it does not
// decline), else the outside. `t` is the caller's t0..t7, for the few routines whose 5th and later
// arguments arrive in t0..t3; a port forwards its own Frame::t.
Ret dispatch(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f = nullptr, u32 nf = 0,
             const u32 t[8] = nullptr);
// Run a table entry with its frame at `frame_base` (the test's HLE entry, where the interpreter's sp
// gives the base). Calls it makes go out at frame_base. `t` is the caller's t0..t7, or null.
Ret run_port(const Port& p, std::span<u8> ram, const u32 a[8], const u32 f[8], const u32 t[8], u32 frame_base);

// Whether the routine returns its result in f0 (ported or not). Used by the hook adapters below, whose
// hook signatures return one word. Extend the list in dispatch.cpp when a float callee shows up.
bool returns_float(u32 addr);

// Adapters with the hook signatures the ports use (RoundHooks, RigHooks, WallHooks, MovesetSetupHooks,
// FighterInitHooks: hook_call; HeadAimHooks, SkeletonHooks, MovementHooks: hook_call_f; FrameHooks:
// hook_call_from). They dispatch at the current sp and return f0 for float callees, else v0.
u32 hook_call(std::span<u8> ram, u32 addr, const u32* a, u32 n);
inline u32 hook_call(std::span<u8> ram, u32 addr, std::initializer_list<u32> a) {
    return hook_call(ram, addr, a.begin(), u32(a.size()));
}
u32 hook_call_f(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf);
u32 hook_call_from(std::span<u8> ram, u32 from, u32 addr, const u32* a, u32 n);

} // namespace t4r::fight
