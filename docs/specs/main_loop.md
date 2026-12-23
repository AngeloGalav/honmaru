# Main loop and frame architecture (J4 research)

Status: **in progress**. Structure read from the program with Ghidra (facts recorded here, not
transcribed decompilation — rule 1). Entry `0x00180088` (ELF `e_entry`); main loop `fn @ 0x001969F8`.
Function roles are **inferred** unless marked verified. This is the top-level map the fight-core port
(J4) hangs off; it does not itself need rendering.

## Entry and startup

- ELF entry `0x00180088`: clears `.bss` (`0x00357780`..`0x01e3e804`), two syscalls, installs a
  handler (`fn @ 0x00286FC0` with a callback at `0x00180140`), `fn @ 0x00280620(0)`, `EI()` (enable
  interrupts), then calls `fn @ 0x001969F8` (the main loop) and never returns.
- `fn @ 0x001969F8` is `do { … } while(true)` — an infinite frame loop. No exit path.

## Frame pacing and counters (verified)

- Each iteration ends with a **busy-wait on the hardware counter**: `while (REG_RCNT0_COUNT < 0x724)`
  (0x724 = 1828) early in the loop, and after the GIF sync stores `REG_RCNT0_COUNT / 0x60` into a
  global timing word. This paces the loop and records a per-frame timing value.
- A **global frame counter** is incremented once per iteration — the simulation tick number. J4's
  frame-for-frame replay criterion keys off this.
- **`fn @ 0x197C90()`** (verified: two-instruction leaf; ported as `frame_counter`, diff test
  `frame_counter`) returns the global frame counter, the u32 at `0x356018`, in v0. Its callers in
  reach are `0x1EAF10` and `0x20E090`.
- A second free-running counter, the u32 at `0x356710`, is incremented by `fn @ 0x1E9E10` and read
  by `fn @ 0x1E9E20` (ported: `flow_get_356710`, diff test `flow_get_356710`). Callers mask its low
  bits for a frame phase (inferred from `0x1E9D18`, which tests `& 0x30`).
- `sceGsSyncPath(0,0)` near the tail waits for the GIF (drawing) to finish before the next frame.

## Top-level mode dispatch (verified structure)

`fn @ 0x001978A0()` returns the global mode word at `0x00357d38` (ported: `flow_mode`, diff test
`flow_mode`). The loop `switch`es on it:

| Mode | Handler | Role |
|---|---|---|
| 0 | `fn @ 0x00229C38` | boot / initial screen (requests 5) |
| 1 | `fn @ 0x001E0728` | title / attract |
| 2 | `fn @ 0x001E0AA0` | menu (requests 0xd) |
| 3 | `fn @ 0x001E1A20` | (menu sub-mode) |
| 4 | `fn @ 0x001DEB40` + `fn @ 0x0026BD88` | **fight / gameplay** (verified, see below) |
| 5 | `fn @ 0x001E1208` | (mode) |
| 6 | `fn @ 0x001E4A68` | pre-fight / stage intro — **requests mode 4** (verified: `fn @ 0x00197888(4)` at `0x001E4D18`) |
| 7 | `fn @ 0x001E6BA0` | fight variant / practice — **requests mode 4** (verified: `0x001E6DC8`) |
| 8 | (no case; `fn @ 0x00227BD8(0)` after switch) | transition |
| 9 | `fn @ 0x001EB908` | (mode) |
| 0xb | `fn @ 0x001FD6F0` | (mode; char2.p2s transitioned 0xb → 4) |
| 0xc | `fn @ 0x0026C178` | (mode) |
| 0xd | `fn @ 0x00213518` | (mode; allocator active) |

The mode word also gates the bump allocator (`fn @ 0x00213E70` only allocates in modes
4,6,7,9,0xb,0xd — verified earlier), so the fight modes are exactly the "game running" set.

## The mode word mechanism (verified)

Three words at `0x357d38/3c/40` and a parallel **sub-mode** triple at `0x357d44/48/4c`:

- `fn @ 0x00197888(mode, sub)` (callers: menu, mode 6/7 handlers, fighter handlers, …) writes
  pending mode `0x357d3c = mode` and pending sub `0x357d48 = sub` (ported: `flow_request_mode_sub`,
  diff test `flow_request_mode_sub`).
- `fn @ 0x001978D0` runs in the loop tail: if pending mode ≠ `0xe` (sentinel = no request), it
  swaps: `prev := current; current := pending; pending := 0xe`, then `fn @ 0x00205B48(new, old)`
  (transition notification). Same swap for the sub triple with sentinel `0x1f`.
- Getters: `fn @ 0x001978A0` current mode, `0x001978B0` pending mode, `0x001978C0` previous mode,
  `0x00197A28` current sub (ported: `flow_submode`, diff test `flow_submode`), `0x00197A38` pending sub.

**Mode 4 is the fight itself** (verified from the user's mid-fight save states, see below): the
screenshot shows live gameplay (throw in progress, round timer) and the state reads current = 4,
previous = 6. The earlier guess "4 = setup/select, 6/7 = fight" is wrong — 6/7 are the pre-fight
phases that hand over to 4.

## Mode 4 = sub-mode dispatch (verified)

`fn @ 0x001DEB40` (mode 4 handler): if the staging gate `fn @ 0x001DE0E8` returns 0 (no resource
load staging — it polls `fn @ 0x00215E78(1)` — that routine returns 1 when `u32@0x3579E4 & mask ≠ 0`,
ported: `flow_test_3579e4`, diff test `flow_test_3579e4` — and runs load-completion callbacks), it calls
`table[sub](0x2a8bf8)` through the function-pointer table at `0x0030d320`, first for the **current**
sub-mode (getter `0x197A28`), then, while the handler returns nonzero, for the **pending** one (getter
`0x197A38`). (Corrected 2026-12-03: the earlier text said "previous".)

Table entries read from the save (verified): 0 `0x1DECA0`, 1 `0x1DED90`, 2 `0x1DEFE8`, 3 `0x1DF1E8`,
4 `0x1DF248`, 5 `0x1DF2B0`, 6 `0x1DF540`, 7 `0x1DF620`, 8 `0x1DF720`, 9 `0x1DF7B8`, 10 `0x1DF830`,
11 `0x1DF920`, **12 `0x1DF968`**, **13 `0x1DFE80`**, 14 `0x1E00D8`, 15 `0x1E0128`, 16 `0x1E03E8`, 17
`0x1E0430`, 18 `0x1E0220`, 19 `0x1E02B0`. Handler 0's callee `0x23A2E0` walks a zero-terminated word
list at `0x645240`, the address returned by `fn 0x205F60` (ported: `block_645240_ptr`, diff test
`block_645240_ptr`; the list's meaning is unknown).

- **The live-fight sub is 13, handler `fn @ 0x001DFE80`** (corrected 2026-12-03 — the previous entry
  named `0x1DF968`, which is entry **12**). It calls **`fn @ 0x0019AA48`, the per-frame fight update**
  (`0x19A3E8`, `0x19A460`, `0x19A790`, `0x19A7B0`; returns a game-flow state from `0x1BB590`), and once
  that state exceeds 0x1c dispatches on `*(0x2a8bf8)` to the round-end handlers. Verified: in a whole-frame
  replay both fighters' motion clocks step by one frame, and hits, damage and reactions happen inside
  `0x19AA48` (`docs/specs/frame_data.md`).
- Sub 12, `fn @ 0x001DF968`, picks a game-flow action through `fn @ 0x00198DD0` (round start / outcome
  cases keyed on `0x2a8bf8`, `0x2a8c28` and the fighters' +0x19d/+0x42) and then requests sub 13
  (`fn @ 0x00197A18(0xd)`). Called on the mid-fight state it **resets** the fighters (positions, clocks
  to 1) and nothing advances afterwards — it is not the frame tick.

## Save-state captures (user's PCSX2 states, game data — never committed)

| Capture | mode cur/pend/prev | sub cur/pend/prev | situation |
|---|---|---|---|
| mid_fight, mid_fight2 | 4 / 0xe / 6 | 13 / 0x1f / 9 | live fight (screenshot verified) |
| char2.p2s | 4 / 0xe / 0xb | 7 / 0x1f / 6 | mode 4, sub 7 |
| fight4.p2s | 8 / 0xe / 5 | 0 / 0x1f / 4 | transition |

## Harness: one whole game frame from a save state (verified)

The diffharness runs **one full main-loop iteration** from the save state's EE RAM plus scratchpad
(recipe and stub list in `docs/dev/DIFF_HARNESS.md`): `--call 1969F8 --stop 196EEC --syscall-nop` with
the pre-loop inits, the vblank wait and the GS/IOP-bound calls stubbed — ~118 M instructions, < 1 s.
Chaining `--dump`/`--load` advances the fight frame by frame: the global frame counter `0x356018` and both
fighters' clocks (fighter+0xac) step by exactly one per iteration (verified on mid_fight and mid_fight2,
40–80 frames). Pad input is injected with `--stub 221540=<p0>,<p1>`. This is the J4 differential
reference: the same frame run in the port must leave the same fighter state.

(The 2026-12-03 entry that ran `--call 1DF968` alone ran the sub-12 round routine, not the tick; see above.)

## Input path (verified)

- `fn @ 0x00221540(player)` returns the **raw pad word** for that port (`u16` at `0x1cc9c90 + 0x14·port`,
  filled by the pad-state machine `fn @ 0x002211C0`). Layout = libpad data bytes 2–3 with the button byte
  low: high byte `0x1000` up, `0x2000` right, `0x4000` down, `0x8000` left (plus select/L3/R3/start below);
  low byte `0x01` L2, `0x02` R2, `0x04` L1, `0x08` R1, `0x10` △, `0x20` ○, `0x40` ×, `0x80` □. Verified by
  injection: □ starts LP, △ RP, × LK.
- `fn @ 0x00197800` (main loop, after the RCNT0 wait) maps it per player with `fn @ 0x00197590`: each raw
  bit `i` ORs the u16 at `table + 2i`, table `0x2a8f70 + 0x20·player` (config word `gp−0x6b64` = 0) or
  `0x2a8fb0 + 0x20·player` (identity mapping in the save); up+down and left+right are cancelled; held bits
  go to `0x356040 + 4·player`, newly pressed bits to `0x356048 + 4·player`.
- `fn @ 0x00220B00` is the **rumble** output (actuator data to libpad), not input.

## Frame pacing and vsync (verified)

`fn @ 0x0022A250` installs `fn @ 0x0022A178` with `AddIntcHandler(2, …)` — INTC cause 2, **VBLANK start**.
The handler resets RCNT0, flips the display buffer state and clears the byte `0x1ccafb7`. The loop sets
that byte (`fn @ 0x0022A128`, at `0x196A40`) and spins on it (`fn @ 0x0022A140`, at `0x196A50`) at the
top of every iteration, so **each iteration starts at a vblank and runs the fight update once**: one
fighter update per displayed field when the frame fits in a field; a long frame waits for the next vblank
(slowdown, no catch-up update). The later `RCNT0 < 0x724` spin is a minimum delay after vblank.

## Per-frame subsystem sequence (addresses verified, roles inferred)

In loop order (abridged to the recurring calls; each is a subsystem tick):

1. `fn @ 0x00286E60`, `fn @ 0x0022A0E8(2)`, `fn @ 0x002323A0`, `fn @ 0x0022A128`, `fn @ 0x00286EA8`,
   `fn @ 0x0022A140`, `fn @ 0x0022A0E8(1)`, `fn @ 0x002324C8(0)`, `fn @ 0x0022A578`,
   `fn @ 0x002325F8(1)`, `fn @ 0x00256B40` — early per-frame housekeeping (inferred: timers, DMA,
   sub-system latches).
2. Resource staging: `fn @ 0x00215E78(2)` (poll a load), `fn @ 0x001FF888(slot,0/1)` (the CHRTK4
   load paths seen in `docs/formats/chrtk4.md`), `fn @ 0x00244648` per player.
3. `fn @ 0x00196940`, `fn @ 0x0020DB98` — (inferred: input sampling / command recognition).
4. Per-player loop (`iVar5 < 2`): `fn @ 0x00246DC8`, `fn @ 0x00247F80` — (inferred: per-fighter
   update: state machine, motion advance).
5. `fn @ 0x00248498`, `fn @ 0x00249A68`, `fn @ 0x001FEFE0`, `fn @ 0x0022B6A0`, `fn @ 0x00250988`,
   `fn @ 0x0027FDE8` — (inferred: collision/hit resolution, camera, effects).
6. `fn @ 0x002512B8`, `fn @ 0x001DCA28`, `fn @ 0x00250DA8`, `fn @ 0x00251030`, `fn @ 0x00269090`,
   `fn @ 0x002684A8(0x2dfbb8)`, `fn @ 0x002329E0` — (inferred: presentation prep, sound).
7. frame counter `++`; `fn @ 0x001EF428`, `fn @ 0x001EF7D0`, `fn @ 0x001FEA50`.
8. RCNT0 wait; `fn @ 0x002211C0`, `fn @ 0x00197800` (per-player `fn @ 0x00197590`/`fn @ 0x00197668`),
   `fn @ 0x00220B00`, `fn @ 0x001E9E10`.
9. `fn @ 0x00202948`, `fn @ 0x00202638`, `fn @ 0x00203E00` (the character-request dispatcher seen in
   `docs/formats/chrtk4.md`).
10. **mode switch** (table above).
11. tail: `fn @ 0x001DE5B8`, `fn @ 0x00213930(0)`, `fn @ 0x002315F8`, `fn @ 0x001EF4D0`,
    `fn @ 0x001EFFA8`, `fn @ 0x0022CAA0`, `fn @ 0x00233768`, `fn @ 0x001978D0`, `fn @ 0x00215648`,
    `fn @ 0x002157D8`, `fn @ 0x0020A1E0`, `fn @ 0x001FFA70`, `fn @ 0x00280620(0)`, `fn @ 0x00228D90`,
    `fn @ 0x00222958`, `fn @ 0x00223EB8`, `fn @ 0x00214CB8`, `fn @ 0x00231730`, `fn @ 0x0022E040`,
    `fn @ 0x00232A60`; `sceGsSyncPath(0,0)`; timing store.
  `fn @ 0x002157D8` maintains the word `0x356C10` (cleared at `0x21580C`, written at `0x215CCC` /
  `0x215CEC`), read back by `fn @ 0x00215590` (ported: `flow_get_356c10`, diff test
  `flow_get_356c10`; meaning unknown).

## The steps a port needs (J8.5)

`main_loop_frame` (`core/fight/main_loop.cpp`) is one pass without the hardware and the drawing. **Verified** by `main_loop_frames`: the original's own loop from
`0x1969F8`, those steps left out on both sides (`kLeftOut`), 60 passes from each of the 26 captures with 0 mismatches. Excluded: libkernl's timer words
(`0x3011A8`, `0x1E3B280` on), set up in the first pass, and the menus' backdrop video reader (`0x1CCAA80` to `0x1CCAA94`), which waits for the decoder.

Order: `0x250DA8`, `0x251030`, `0x269090`, the film's step `0x2684A8`, the frame counter `0x356018`, `0x1EF7D0`, `0x1FEA50`, the film's turn `0x268458`, `0x269078`, the
pads, `0x1E9E10`, `0x201908` (parts bit 0x200), the files `0x202948`, `0x202638`, `0x203E00`, the mode's handler (and `0x26BD88` in mode 4), then `0x1DE5B8` (held
buttons back to the title), `0x1EFFA8`, `0x240228` (bit 8), `0x22CAA0`, the effects' nodes `0x233768`, the change of mode `0x1978D0`, `0x215648`, `0x2157D8`, `0x20A1E0`,
`0x223EB8` and the change of buffers `0x214CB8`.

- **The live parts, `0x3579E0`**, made again each pass by `0x2157D8` from the mode, its state and the fight's flags: a bit a part of the game that runs (`0x215E50`,
  `0x215E60`). `0x40 << i` fighter i's motion and pose, `0x1000 << i`, `0x200000 << i`, `0x2000000 << i` more of the same fighter, 8 the stage, 0x200 its scene.
  A fight has `0x7604AF8`. Without this step the fighters take input and never move: the original does the same on such a RAM.
- `0x233768` runs the effects' nodes (`hit_sparks.md` section 6): ends those marked, gives up some when the last pass was slow (`0x356000`), down to 90.

## Next (J4)

- **The simulation is stateful, not a set of pure functions.** The per-frame subsystem calls read and
  write many globals (mode word, frame counter, per-player objects at `0x002a9420`, gp-relative
  state). There are few clean input→output routines to unit-test in isolation.
- **Porting/test strategy** (matches GT3-revisited): port the frame as a stateful unit and compare
  **whole-memory state after N frames** — run the original's frame function in `t4r_diffharness`
  (it already runs original routines) with a fixed initial state + input trace, dump RAM, and require
  the port to match byte-for-byte. This needs a fixed timestep (the RCNT0 pacing above) and an input
  trace; the frame counter is the tick index.
- **Unblocked (2026-12-03)**: the user's mid-fight save states (mode 4, sub 13) plus the whole-frame
  harness make the frame-for-frame differential available **now** — see "Harness: one whole game frame"
  above. The remaining D5 question is what to replay (attract demo vs save-state ticks with injected
  input); the save-state path already works.
- **Fighter state machine entry chain (verified structure, roles inferred):** `fn @ 0x00198DD0(action_id)`
  is a switch over ~30 game-flow action states (0–0x20+), called from ~10 per-state handlers (`fn @ 0x0019C1B0`,
  `fn @ 0x001AB240`, `fn @ 0x001BB6D0`, …) — a game-flow switch (round phases), not per-fighter
  logic; the per-fighter update is `fn @ 0x0019AA48` (above). `fn @ 0x001DF968` reads
  the two player object pointers from the table at `0x002a9420`/`0x002a9424` and has no direct
  callers (it is sub-mode table entry 12, verified). The per-player main-loop calls `fn @ 0x00246DC8` /
  `fn @ 0x00247F80` are visual/effect managers (stride-0x54 table at `0x002d5530`, stride-0xf20
  render state at `0x01ce3220`), not the fight logic.
- First candidate routines to isolate: the fight update's leaves in `docs/specs/frame_data.md` (hit-level
  test, hit-condition walk `0x1A4298`, damage `0x1A4858`) and the input mapper `0x197590`.
  `fn @ 0x00196940` is **not** input: it is the draw pass (display lists, `0x181EF0`, `0x182040`,
  `0x1823E0`), gated by `0x215E50(8)` (inferred from its callees, which build GS packets in the scratchpad; the
  whole-frame replay stubs them). `fn @ 0x215E50(mask)` returns 1 when `u32@0x3579E0 & mask ≠ 0`
  (ported: `flow_test_3579e0`, diff test `flow_test_3579e0`; the sibling bit test `0x215E60` is in
  frame_data.md).
