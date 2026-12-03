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
- `sceGsSyncPath(0,0)` near the tail waits for the GIF (drawing) to finish before the next frame.

## Top-level mode dispatch (verified structure)

`fn @ 0x001978A0()` returns the global mode word at `0x00357d38`. The loop `switch`es on it:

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
  pending mode `0x357d3c = mode` and pending sub `0x357d48 = sub`.
- `fn @ 0x001978D0` runs in the loop tail: if pending mode ≠ `0xe` (sentinel = no request), it
  swaps: `prev := current; current := pending; pending := 0xe`, then `fn @ 0x00205B48(new, old)`
  (transition notification). Same swap for the sub triple with sentinel `0x1f`.
- Getters: `fn @ 0x001978A0` current mode, `0x001978B0` pending mode, `0x001978C0` previous mode,
  `0x00197A28` current sub, `0x00197A38` pending sub.

**Mode 4 is the fight itself** (verified from the user's mid-fight save states, see below): the
screenshot shows live gameplay (throw in progress, round timer) and the state reads current = 4,
previous = 6. The earlier guess "4 = setup/select, 6/7 = fight" is wrong — 6/7 are the pre-fight
phases that hand over to 4.

## Mode 4 = sub-mode dispatch (verified)

`fn @ 0x001DEB40` (mode 4 handler): if the staging gate `fn @ 0x001DE0E8` returns 0 (no resource
load staging — it polls `fn @ 0x00215E78(1)` and runs load-completion callbacks), it dispatches
`table[sub](0x2a8bf8)` through the function-pointer table at `0x0030d320`, first for the **current**
sub-mode, then (while the handler returns nonzero) the **previous** one.

The live-fight sub is **13**; its handler is `fn @ 0x001DF968` — the function with "no direct
callers" (it is reached only through this table). It reads the two fighter object pointers from
`0x002a9420`/`0x002a9424` and is the per-frame fight tick.

## Save-state captures (user's PCSX2 states, game data — never committed)

| Capture | mode cur/pend/prev | sub cur/pend/prev | situation |
|---|---|---|---|
| mid_fight, mid_fight2 | 4 / 0xe / 6 | 13 / 0x1f / 9 | live fight (screenshot verified) |
| char2.p2s | 4 / 0xe / 0xb | 7 / 0x1f / 6 | mode 4, sub 7 |
| fight4.p2s | 8 / 0xe / 5 | 0 / 0x1f / 4 | transition |

## Harness: run the original fight tick against a real fight state (verified)

The diffharness now stubs the EE hardware register window `0x10000000..0x100FFFFF` as a black hole
(reads see the last written value; reset fills ones so ready/wait loops fall through). With the
mid-fight RAM (`--load mid_fight_mem.bin@0`), `--call 1DF968 i:0x2a8bf8` runs **1 127 582
instructions to clean return** and dirties ~21 000 words — both fighter objects (0x2a94f0,
0x2aa2d0), the stride-0x54 table at 0x2d5530, and more. This is the J4 differential: run the
original's tick on real state, dump RAM, require the port to match word for word.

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

## Next (J4)

- **The simulation is stateful, not a set of pure functions.** The per-frame subsystem calls read and
  write many globals (mode word, frame counter, per-player objects at `0x002a9420`, gp-relative
  state). There are few clean input→output routines to unit-test in isolation.
- **Porting/test strategy** (matches GT3-revisited): port the frame as a stateful unit and compare
  **whole-memory state after N frames** — run the original's frame function in `t4r_diffharness`
  (it already runs original routines) with a fixed initial state + input trace, dump RAM, and require
  the port to match byte-for-byte. This needs a fixed timestep (the RCNT0 pacing above) and an input
  trace; the frame counter is the tick index.
- **Unblocked (2026-12-03)**: the user's mid-fight save states (mode 4, sub 13) plus the harness MMIO
  stub make the frame-for-frame differential available **now** — see "Harness: run the original
  fight tick" above. The remaining D5 question is what to replay (attract demo vs save-state ticks);
  the save-state path already works.
- **Fighter state machine entry chain (verified structure, roles inferred):** `fn @ 0x00198DD0(action_id)`
  is a switch over ~30 action states (0–0x20+), called from ~10 per-state handlers (`fn @ 0x0019C1B0`,
  `fn @ 0x001AB240`, `fn @ 0x001BB6D0`, …) — the per-fighter action handler. `fn @ 0x001DF968` reads
  the two player object pointers from the table at `0x002a9420`/`0x002a9424` and has no direct
  callers (inferred: registered callback). The per-player main-loop calls `fn @ 0x00246DC8` /
  `fn @ 0x00247F80` are visual/effect managers (stride-0x54 table at `0x002d5530`, stride-0xf20
  render state at `0x01ce3220`), not the fight logic.
- First candidate routine to isolate once a reference exists: the action handler
  `fn @ 0x00198DD0` (state switch) or the input/command path (`fn @ 0x00196940` / `fn @ 0x0020DB98`).
