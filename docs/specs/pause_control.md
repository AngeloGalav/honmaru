# Pause control driver — `fn_001A9100` (J8.1)

The frame-spine head's step 1 (`docs/specs/frame_spine.md` §3): the per-frame driver of the
pause control block at `0x3580A0`. No arguments, no used return (the caller `fn_0019A3E8`
overwrites `v0` right after the jal). Frame `0x90`. 207 insns, 2400 census hits.
Decoded from the raw words in `build/re/disasm.s` (Ghidra used as reading aid only).

## The control block (`0x3580A0`)

| Addr | +off | meaning (verified by this decode + `round_flow.md`) |
| --- | --- | --- |
| `0x3580A0` | 0x00 | pause master word — non-zero (with `0x3580AC`) freezes the timer (`0x1A8F70`) |
| `0x3580A4` | 0x04 | pause request bits — set elsewhere (`0x3580A4 |= 1`); this routine clears it and cancels the reason |
| `0x3580A8` | 0x08 | pause reason: 0 none, 1 P1 pad, 2 P2 pad, 4 replay request |
| `0x3580AC` | 0x0C | pause mirror written at the tail (cleared again unless `u32@0x35606C != 0`) |
| `0x3580B0` | 0x10 | previous reason (the tail copies `0x3580A8` here) |
| `0x3580B4` | 0x14 | 0xFF while paused, 0 on the unpause edge |
| `0x3580BC` | 0x1C | replay-pause sub-state (1 = replay pause active) |
| `0x3580C0` | 0x20 | cleared on every pause/unpause edge |
| `0x3580C4` | 0x24 | cleared on every pause/unpause edge |
| `0x3580C8` | 0x28 | 1 when the pause came with `s2 == 2` (replay request value 2) |
| `0x3580D0` | 0x30 | replay pause request — written by the replay director's apply chain (`A9050`), read and **cleared** here |
| `0x3580E0` | 0x40 | pause flag: cleared at entry, set to 1 on the unpause edge |

## Gates read

- `u8@0x2A8BFC` — the replay-active byte, the same one the replay director's apply chain writes
  (`docs/specs/replay_director.md` §4, the sb at `0x19C3CC`). 0 → the pad/table section is
  skipped entirely (but `0x3580E0 = 0`, `s2 = 0x3580D0` + clear, and the `0x3580A4` cancel still run).
- `u32@0x357D84` / `u32@0x357D88` — per-player pause-enable (`0x197BF0(0/1)`: pure getter
  `u32@(0x357D38 + i·4 + 0x4C)`). Gate the pad bits `s6 = (u32@0x356028 & 0x800) != 0` (P1) and
  `s5 = (u32@0x35602C & 0x800) != 0` (P2).
- `u32@(0x30A288 + flow_state·4)` — per-state pause-allow table (`flow_state` = `0x1BB590`,
  pure getter `u32@0x357830`). Zero → no new reason is set.
- `u32@0x35606C` — when 0, the tail clears the `0x3580AC` mirror.

## Flow (verified against the interpreter)

1. `0x3580E0 = 0` (the `0x1A914C` delay slot — always runs).
2. When `u8@0x2A8BFC != 0`: `s6`/`s5` per the enable words above; then when
   `table[flow_state] != 0 && 0x3580A8 == 0`: `0x3580A8 = s2 ? 4 : s5 ? 2 : s6 ? 1 : 0`
   (three conditional stores, later wins). `s2 = 0x3580D0` is read first and `0x3580D0 = 0`
   always runs (the `0x1A9198` delay slot).
3. Always: when `0x3580A8 == 0 && s2 == 2` → `0x3580A8 = 4`; then when `0x3580A4 != 0` →
   `0x3580A4 = 0`, `0x3580A8 = 0`.
4. Dispatch on the change:
   - `0x3580A8 == 0x3580B0` → tail (§7).
   - `0x3580A8 == 0` (unpause edge, §5).
   - else (new pause, §6).
5. Unpause edge (`0x1A937C`): `0x3580B4 = 0`; `0x3580E0 = 1`; sound `0x222F80(0x80, 0x3C, 0)`;
   `0x3580C4 = 0x3580C8 = 0x3580BC = 0`; clear `u32@0x2AE638` (`0x1AB230`); `0x3580C0 = 0`
   (delay slot); `u32@(0x1CC9610+4) = u32@(0x1CC9610+0xC) = 1` (`0x2155E8(i, 1)`: pure
   indexed store `u32@(0x1CC9610 + i·8 + 4) = a1`); when `u32@0x2A8BF8 == 8`:
   `u32@0x2B61F4 = 1` (`0x1D3F80`). Then tail.
6. New pause (`0x1A9248`): `0x3580B4 = 0xFF` (the `0x1A9260` delay slot — always).
   - `s2 == 2`: `0x3580BC = 0`; `0x3580C8 = 1`.
   - `s2 == 0`: `0x3580C8 = 0`; `0x3580BC = 0`.
   - else: `0x3580C8 = 0`; `0x1AC8F8` clears nine words (`0x2AF5A8`, `0x2AF260/4/8`,
     `0x2AF278/7C/80/84/8C`); `0x3580BC = 1` (the `0x1A9284` delay slot); `0x1AB230` clears
     `u32@0x2AE638`.
   Then, unless the pause is "quiet": when `u32@0x2A8BF8 != 9` and `flow_state ∉ {0x1C, 0xA}`:
   if `flow_state == 0x18` skip; else if `u32@0x2A8BF8 == 7 && u32@0x2AF140 != 0`
   (`0x1AD4B0`, pure getter) skip; else `u32@(0x1CC9610+4) = u32@(0x1CC9610+0xC) = 0`.
   Then `0x3580C0 = 0` (always); `0x3580C4 = 0` (always, the `0x1A9338` delay slot);
   sound `0x222F80(0x20, 0x3C, 0)` — it plays **unless** `u32@0x2A8BF8 == 8 && 0x3580C8 != 0`
   (the `a0=1` / `movn` gate at `0x1A932C..0x1A9340`), and then always with id `0x20`: the
   `0x1A9348` delay slot of the `0x1A9344` beqz overwrites `a0` on both paths; then when
   `s6 || s5`: `0x2248A0(8, 0, 0x100)`. Then tail.
7. Tail (`0x1A93DC`): `0x3580B0 = 0x3580A8`; `0x3580AC = 0x3580A8`; when `u32@0x35606C == 0`:
   `0x3580AC = 0`.

## Callees

Pure accessors — inlined by the port (each verified against the interpreter):
`0x197BF0` (getter `0x357D84/88`), `0x1A8FC0` (getter `0x3580A8`), `0x1A8FE0` (setter
`0x3580AC`), `0x1A90E0` (getter `0x3580B0`), `0x1A90F0` (setter `0x3580B0`), `0x1BB590`
(`flow_state`), `0x1AD4B0` (getter `0x2AF140`), `0x1AC8F8` (nine-word clear), `0x1AB230`
(clear `0x2AE638`), `0x2155E8` (indexed store), `0x1D3F80` (setter `0x2B61F4`).
Side-effecting, **ported** — called through the dispatcher hook: `0x222F80`
(`sound_70_gate_356efc`), `0x2248A0` (`sound_play`).

## Traps

- The delay slots make several stores unconditional: `0x3580E0 = 0` (entry), `0x3580D0 = 0`
  (after `s2` is read), `0x3580B4 = 0xFF` (pause edge), `0x3580C0 = 0` / `0x3580C4 = 0`
  (both edges), `0x3580BC = 1` (before `0x1AC8F8` runs), `0x3580C8 = 1` (s2==2 path),
  `0x3580C0 = 0` (before `0x1AB230` runs, unpause edge).
- The `0x1A923C` delay slot copies `0x3580A8` **before** `0x1A90E0` runs, so the compare is
  `0x3580A8 == 0x3580B0` (the callee's own value would be the same here, but the order is
  reproduced literally).
- `0x3580C8` is read for the sound gate *after* the s2 paths wrote it, and the gate only skips
  the sound — the `0x1A9348` delay slot forces the id to `0x20` on every playing path.
- The tail runs on every path (including the unpause edge and the pause edge).
- `0x2155E8`'s base is `0x1CC9610` (`lui 0x1CD; addiu -0x69F0`), stride 8, store at +4.

## Port and verification

`t4r::fight::pause_control(ram, call)` in `core/fight/pause_control.{h,cpp}`, dispatch entry
`P(0x1A9100, 0x90, none, …)`. Diff test `pause_control`
(`tools/diffharness/diff_pause_control.cpp`): the control block, the demo byte, the enable
words, the pad bits, the state table, `0x35606C`, `0x2AF140`, kind, and the sound gate word
are randomized; full-RAM restore between runs.

## A paused frame `0x1A9B60` (**verified**: `paused_frames`)

u32 `0x3580B8` counts two frames of opening. One page is open at a time: `0x3580BC` the list of moves, `0x3580C0` the controller setup,
`0x3580C4` a plain page (texts 0xE3, 0xE4), else the menu (`0x1BE5D0` and `0x26EB50` in practice). Start sets bit 1 of `0x3580A4`, which
ends the pause. `0x1A9450` moves among the lines: menu 1 for kind 9; 2 (no difficulty) in kinds 5, 6, 8 or when both sides are people; else 0.

## The page (**verified**: `pause_page`, `pause_page_keys`, `pause_page_plain`, `pause_page_draw`)

- Block `0x1E346B0`: +4 the layout (file 0x6B), +9 draw this frame, +0xD the line moved, +0xE the line, +0xF the last one, +0x10 the help
  said, +0x24 plain page, +0x28 controller setup, +0x30 opening, +0x3C the menu. The slide's matrices from `0x1E34700`, 0x40 each.
- `0x2702B0` opens it; `0x2729B0` slides it in for 17 frames (u32 `0x357690`) and returns 1 meanwhile; `0x2705E0` is its frame:
  `0x2707C0` the kind's colours (from `0x32D1D0`), `0x2708A0` the lines, or `0x271AA0` the controller setup; `0x2723C8` draws it. The
  setup and the plain page lie 448 and 896 above the screen, and are moved down by that.
- The setup: s8 `0x357C18 + p` the line; u32 `0x1E34670 + 0x20 p + 4 k` the attack of each button; `0x271348` changes it with left and
  right while the button is held. `0x1E2688` steps the menus at `0x2B9DF0` (0x18 bytes each); 2 on their last entry leaves.

## The list of moves `0x1AB240(fighter, other)` (**verified**: `move_list_frames`)

- `0x1AAFA0` gathers the moves from the move set (+0x154, 0x38 bytes each, +0x158 the count) by the s16 at +0x32: 0, 5, 6 always; 1 for
  Violet's file and character 18; 2 for the character without a move set of its own; 8 in practice, which adds its 3 recordings.
- u32 `0x2AE62C + 4 seat` the move picked. Up and down go by one, left and right by 4, or by 2 with a window for each player.
- `0x24BAA8` steps the window (layout2d.md): it scrolls a frame at a time, 4 frames a row or 1 when more than a row behind, prints name and
  command, and with L2 or R2 held how often each move hit (`0x1AB1F0`). `0x251300` and `0x1DC660` clip what is printed to it.
