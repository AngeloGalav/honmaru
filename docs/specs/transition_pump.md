# Transition pump — fn @ 0x1A6270 (+ thunks 0x1B0C90, 0x1C2C18)

The post-contact transition step: for each of the two tracked fighters it applies the 0x76
transition-queue result (fn @ 0x1A1A90, transitions.md); when an entry queued it runs the move
setup, the record worker and the fighter movement, and then — for both the queued and the
"0x2400-class fired" outcomes — steps the root motion when the demo bit says so. No arguments,
no return value. The spine calls it after the contact phase when `0x1A8F70() == 0`
(`core/fight/motion.cpp`). 2401 live fallback hits. Facts from the raw disassembly (read
2026-12-18).

## 1. The original's order of operations

Frame 0x70. `s3 = 0x2A9420`; loop `i = 0..1` (`slti $s2, 0x2` at the bottom):

1. `f = u32@(0x2A9420 + 4i)`; `v = call 0x1A1A90(f, u32 f+0x60)` (the `a1` load is the call's
   delay slot, so `f+0x60` is read before the callee runs).
2. `v == 1` (an entry queued):
   - `call 0x1A25A8(f, u32 f+0x60)` — `f+0x60` re-read here, after the queue call;
   - `call 0x1C2C18(f)` — the record worker with flag 0;
   - `call 0x1B0C90(f′)` with `f′ = u32@(0x2A9420 + 4i)` re-loaded (the load is this call's
     delay slot, so it runs after the worker returns);
   - fall into step 3.
   `v == 2` (a 0x2400-class entry fired, nothing queued): go straight to step 3.
   Anything else (`v == 0` or `v > 2`): next `i`.
3. `call 0x215E60(0x40, i)` (`demo_bit`); when the result is non-zero,
   `call 0x1833D0(u32@(0x2A9420 + 4i))` — the slot is re-loaded again in that call's delay slot.

Every argument register is therefore read at the moment of its call (delay-slot semantics); the
slot pointer is re-read after each callee that could replace the fighter struct.

## 2. The thunks

| fn | frame | body |
| --- | --- | --- |
| `0x1B0C90` | 0x10 | tail-call `0x1AF168(a0)` (`fighter_movement`, a0 untouched) |
| `0x1C2C18` | 0x10 | tail-call `0x1C27E8(a0, 0)` (`record_scan_worker`, flag 0 in the jal delay slot) |

Both are ported as dispatch entries (not inlined into the pump) so the callee's frame is claimed
0x10 below the pump's, exactly like the original's — the record worker's parameter block and the
task chain depend on the absolute stack addresses (record_scan.md).

## 3. Port

`t4r::fight::transition_pump_76(std::span<u8>, TransitionCall)` in `core/fight/transitions.cpp`
(next to `transition_phase_positional`, fn @ 0x1A61F8, its positional sibling), dispatch entries
`P(0x1A6270, 0x70, none, …)`, `P(0x1B0C90, 0x10, none, …)`, `P(0x1C2C18, 0x10, none, …)`. All
callees are ported: `0x1A1A90` transition_queue_76, `0x1A25A8` move_setup, `0x1C27E8`
record_scan_worker, `0x1AF168` fighter_movement, `0x215E60` demo_bit, `0x1833D0`
root_motion_step; the pump calls them through the dispatcher like the original's jal's.
