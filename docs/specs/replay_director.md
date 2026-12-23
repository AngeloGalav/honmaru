# Replay/record director — fn @ 0x19C1B0

Runs once per fight frame from `fn_0019A460` (the fight frame spine), immediately before the
camera director `0x216928`. **No arguments; the caller ignores `v0`.** Frame 0xA0 (register
saves only). Census: 2400 hits. Decoded from the raw words of `build/re/disasm.s`; Ghidra used
as a reading aid only.

## Globals

| addr | role |
| --- | --- |
| `0x3577C8` | mode: 0 normal, 1 record, 2 replay (input.md) |
| `0x3577C0` | record buffer pointer; `u32@(buf+0x1C)` = recorded frame counter |
| `0x3577D0/0x3577D4` | per-fighter current frame-data pointer (the §2 output) |
| `0x3577F0` | replay playback state (`0x1AA0C0`/`0x1A9FC0`/`0x1AA060` machine) |
| `0x3577F4` | playback countdown (decremented elsewhere; `0x1A9FC0` sets 8) |
| `0x2AC860` | replay stream exhausted flag |
| `0x2A9420/0x2A9424` | fighter pointers; fighter 1 = fighter 0 + `0xF20` |
| `0x35601C` | phase tick counter |
| `0x2A8BF8` | kind word |
| `0x356054` | tail gate word (`& 0x8F0`) |
| `0x357830` | tail state word |

Fighter stream: `u32*(f+0xD80)` → `[0x0]` frame counter `cnt`, `[0x4]` frame index `idx`,
`[0x8]` frame count, `[0xC]` frame-entry array (u32 entries; the byte at `entry+2` is the
frame's counter). Captures carry real streams (mid_fight: counts 27/49, `idx = cnt = 0`).

## 1. Mode gate

`mode = u32@0x3577C8`:

- `mode != 2`: when `mode == 1`, `u32@(*u32@0x3577C0 + 0x1C)++` (the record counter). Go to §5.
- `mode == 2`, `u32@0x2AC860 != 0`: go to §3.
- `mode == 2`, flag 0: §2, then §3 when the flag became 1 (the check at `0x19C304`).

## 2. Replay frame loop — `0x19C208`

For `i = 0, 1`: `f = u32@0x2A9420 + i·0xF20`; `stream = *(f+0xD80)`; `base = stream[0xC]`;
`idx = stream[4]`; `cnt = stream[0]`. **Every exit stores `base + idx·4` at `0x3577D0 + i·4`**
(step 5 stores with the incremented `idx`); the stream's own fields are never written.

1. `A0E0() != 0 && A360() != f` → store, next fighter.
2. `C4A0() != 0 && *(f+0x4C) == 0 && lbu[f+0x19D] == 1` → store, next.
3. `A0E0() != 0` (second call) and `u32@0x35601C < 0x1F`: `A0E0() == 0` (third call) → store,
   next; `AD4B0(idx·4) == 0` → store, next.
4. `lbu[base + idx·4 + 2] != cnt + 1` → store, next.
5. `idx++`; when `idx >= stream[8]`: `u32@0x2AC860 = 1`; store.

## 3. Post-replay block — `0x19C310` (only when `u32@0x2AC860 != 0`)

1. `AA0C0()` (`u32@0x3577F0 == 2`) → `A9FC0()` (jal `0x250C78(8,0,0,0)`, `0x3577F0 = 3`,
   `0x3577F4 = 8`).
2. `u32@0x2A8BF8 == 7` and `A0E0() == 0`: `19BE08(0, 1)` (clears `0x2AC860`, writes
   `u32@0x3577C8 = a0` — can drop the game out of replay mode mid-frame), `AC478(0)`
   (`0x2AF21C = 1`, …).

## 4. Apply block — `0x19C35C`

`AA060()`: when `u32@0x3577F0 == 3 && s32(0x3577F4) <= 0` → jal `0x250CD8(8,0,0,0)`,
`u32@0x3577F0 = 0`, return 1; else 0. When 0 → §5. When 1: the chain below, then **return** —
the `b` at `0x19C400` jumps to the epilogue at `0x19C4FC`, so the tail (§5) does **not** run.

1. `9AC20()`.
2. `A0E0() != 0` → the chain below; **else `AA0D0(0)` only**.

The chain (each callee sees the **post-delay-slot** registers — see Traps):

```
v = A398(f0); v = 9A2E0(f0, v); v = A398(f1); v = 9A2E0(f1, v)
AD450(0)              # writes u32@0x2AF5B0 = 0
AC8F8(0); 98DD0(0x19)
u8@0x2A8BFC = 1       # the sb at 0x19C3CC, in-line
A9050(1)              # writes u32@0x3580D0 = 1
AD730(f0); AD730(f1); AEB38(f0); AEB38(f1)
AA0D0(0)              # writes u32@0x2AE618 = 0
```

`f0`/`f1` are re-read from `0x2A9420`/`0x2A9424` at each use point (the original reloads them
between the calls).

## 5. Tail — `0x19C420` (reached on every path except the apply chain)

1. `AABD8()` (the record/replay pump; does not read the caller's `a0`).
2. `DFFD0()` (`s8@0x3564B8`) == 0 → return.
3. `9AAA8()` (`u32@0x2AC868`) == 0 → return.
4. `u32@0x356054 & 0x8F0` == 0 → return.
5. `BB590()` (`u32@0x357830`, a pure getter) is called up to five times; return when a result
   equals 1, 2, 0xB, 0x17, 0x1A in that order.
6. `u32@0x35601C < 3` → return.
7. `9AAE8(0)` (`0x2AC868 = 0`); `DE050(0)`; `DFFD8(0)` (`0x3564B8 = 0`); `DFFE0()`;
   `v = DFFE8()` (`u8@0x357891`); `97888(v, v)` (`0x357D3C = v`, `0x357D48 = v`).

## Callees (all unported, hooked)

Ten of the callees are already ported (the hook dispatches to them); the rest run as original
code in the interpreter.

| addr | args | size | role |
| --- | --- | --- | --- |
| `0x1AA0E0` | () | 12 | **ported** `flow_get_2ae618` — getter `u32@0x2AE618` (replay-active word) |
| `0x1AA360` | () | 12 | getter `u32@0x2AE620` (replay fighter) |
| `0x1AC4A0` | () | 60 | 1 iff `u32@0x2AF1F8 == 0 && kind == 7 && u16@0x2AF228 == 2` |
| `0x1AD4B0` | (`idx·4`) | 12 | **ported** `flow_get_2af140` — getter `u32@0x2AF140` |
| `0x1AA0C0` | () | 16 | 1 iff `u32@0x3577F0 == 2` |
| `0x1A9FC0` | () | 60 | state 2→3, countdown 8, jal `0x250C78(8,0,0,0)` |
| `0x19BE08` | (0, 1) | 76 | **ported** `flow_set_3577c8_call_pair` — clears `0x2AC860`, `0x3577C8 = a0`, … |
| `0x1AC478` | (0) | 40 | **ported** `flow_set_2af21c_1_1ac478` — `0x2AF21C = 1`, … |
| `0x1AA060` | () | 76 | §4 gate (state 3 + countdown ≤ 0) |
| `0x19AC20` | () | 236 | reads `0x205CE8(0x71…)` into `0x3577BC…` |
| `0x1AA398` | (`f`) | 36 | `(u16[f+0x3E] & 1)·4 + 0x2AE624` (table slot pointer) |
| `0x19A2E0` | (`dst`, `src`) | 80 | copies `src+0x17C/0x180…` → `dst+0xEBC/0xEC0…`, `src` → `dst+0x54/0x58/0xB8` |
| `0x1AD450` | (0) | 12 | `u32@0x2AF5B0 = a0` |
| `0x1AC8F8` | (0) | 48 | clears `0x2AF260/0x2AF268/0x2AF264/0x2AF280/0x2AF5A8` |
| `0x198DD0` | (`0x19`) | 3668 | **ported** `round_action` (replay apply) |
| `0x1A9050` | (1) | 12 | `u32@0x3580D0 = a0` |
| `0x1AD730` | (`a0`) | 68 | reads `u16[a0+0x3E]` (char id) → `0x2AF5B4…` |
| `0x1AEB38` | (`f`) | 200 | **ported** `fighter_reset_3a8_pairs` — reads `lw f+0x4C`, … |
| `0x1AA0D0` | (0) | 12 | **ported** `flow_set_2ae618` — `u32@0x2AE618 = a0` |
| `0x1AABD8` | () | 756 | record/replay pump |
| `0x1DFFD0` | () | 8 | **ported** `flow_get_3564b8` — `s8@0x3564B8` |
| `0x19AAA8` | () | 12 | **ported** `flow_replay_mode` — `u32@0x2AC868` |
| `0x1BB590` | () | 8 | **ported** `flow_state` — `u32@0x357830` |
| `0x19AAE8` | (0) | 12 | `u32@0x2AC868 = a0` |
| `0x1DE050` | (0) | 148 | unknown |
| `0x1DFFD8` | (0) | 8 | `s8@0x3564B8 = a0` |
| `0x1DFFE0` | () | 8 | `u8@0x357890` |
| `0x1DFFE8` | () | 8 | `u8@0x357891` |
| `0x197888` | (`v`, `v`) | 20 | **ported** `flow_request_mode_sub` — `0x357D3C = a0`, `0x357D48 = a1` |

## Traps

- **Delay-slot argument chain (§4).** A callee sees the registers *after* its jal's delay slot
  ran, and each jal's delay slot sets its own `a0`: `A398#2` gets `f1` (the `0x19C39C` delay
  slot, not the `9A2E0` return), `AD450(0)`, `98DD0(0x19)`, `A9050(1)`, `AD730(f0)`,
  `AD730(f1)`, `AEB38(f0)`, `AEB38(f1)`, `AA0D0(0)` (the `0x19C3FC` delay slot — on both
  paths; the `lw a0, f0` at `0x19C380` is dead on the skip path). Passing the pre-delay-slot
  value instead (e.g. `AD730(1)`) traps on an unaligned `lhu 0x3E(1)` — test-verified.
- **The `0x19C260` beqz delay slot always runs `sll v1, idx, 2`**, so the `v1 = 1` set at
  `0x19C254` only feeds the branch test — all three early-store paths store `base + idx·4`.
- The tick load `0x19C280` is the `0x19C27C` beqz's delay slot (executes even when taken).
- `19BE08(0, 1)` clears the mode word `0x3577C8` — the §3 block can end replay mode mid-frame.
- `BB590` is a pure getter called up to 5 times (same value each time) — reproduced literally.
- The store at `0x19C2F0` runs exactly once per fighter iteration on every path.
- The caller ignores `v0`; the port returns nothing.

## Port and verification

`t4r::fight::replay_director(ram, call)` in `core/fight/replay_director.{h,cpp}`, dispatch entry
`P(0x19C1B0, 0xA0, none, …)`. All callees are unported and go through the hook. Diff test
`replay_director` (`tools/diffharness/diff_replay_director.cpp`): the mode word, record
pointer, playback state/countdown, exhausted flag, gate words (`0x356054`, `0x3564B8`,
`0x2AC868`, `0x357830`), tick, kind, the §2 getter globals (`0x2AE618`, `0x2AE620`,
`0x2AF1F8`, `0x2AF140`, `0x2AF228`) and the fighter stream/`+0x4C`/`+0x19D` fields are
randomized; the hook callees run as original code in the interpreter (`call_nested`); the full
RAM (stack included) is restored between the two runs.

**Mutants (20, practice_mode):** 19 killed — `mode==1→0`, rec counter `+0x1C→+0x18`, drop
`kDone=1`, `idx >=→>`, `cnt+1→cnt`, stride `0xF20→0xF00`, stream `+0xC→+8`, drop `A9FC0`,
gate `0x8F0→0x8E0`, drop `0xB` from the `BB590` list, tick `<3→<4`, drop the `0x2A8BFC` sb,
`98DD0 0x19→1`, `lbu f+0x19D ==1→==0`, frame slot `+i·4→0`, apply chain falling into the tail,
`idx+=1→+=2`, `AD730#1 f0→f1`, `A398#2 f1→f0`, drop tail `DFFD8`. The one survivor, **drop tail
`DFFD8`**, is masked: in every tail-firing fuzzed state the following `DE050(0)` also clears
`0x3564B8` (`sb $zero, -0x66B8($gp)` at `0x1E00AC`, inside `fn_001E0018` in `DE050`'s call
graph), verified by probe over all tail-firing iterations. The port keeps the call — the
original executes it and `DE050`'s clear is not statically provable.

Two real bugs surfaced while diffing: the apply chain **returns** (the `b` at `0x19C400` skips
the tail), and the pre-existing port `scene_mark_via_1bc` (`0x193A90`, reached through
`round_action`) was missing the delay-slot dereference — it wrote at the `node+0x1C` slot
instead of through the pointer stored there (its old test copied RAM *after* the original ran,
so the check was vacuous; fixed to copy before).
