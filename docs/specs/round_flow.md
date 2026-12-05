# Round flow and the round timer (J4)

How a fight moves from the round intro to the live round, the round end, the score and the next round or
the match result. Facts for porting the per-frame round state machine `fn @ 0x001BE1D0`, its state
handlers, the round-end bookkeeping, and the game-flow action routine `fn @ 0x00198DD0`.

Conventions as in `requirements.md`: **verified** = read in the raw disassembly (`build/re/disasm.s`) with
delay slots checked, or measured with the harness (command given); **inferred** = reasoned, not measured.
NTSC-U `SLUS_203.28` addresses. `P0`/`P1` are the fighter pointers at `0x2A9420`/`0x2A9424`; `G` is the
game block at `0x2A8BF8` (`G+0x00` = game mode, the word other specs call `u32@0x2A8BF8`). "A" and "B"
are the two fighters a handler is called with (`0x1BE1D0` passes P0, P1).

## 1. Globals (verified)

| Address | Type | Meaning |
|---|---|---|
| `0x357830` | s32 | **round state** (§2). Getter `0x1BB590` |
| `0x357834` | s32 | pending round state. Setter `0x1BB598(s)`; `0x1BB580` copies it to `0x357830` at the start of each tick |
| `0x356064` | s32 | **round timer**, frames left. Counts down in state 5 (§4) |
| `0x356100` | s32 | frames since the round state machine started counting (§2) |
| `0x35606C` | u32 | frame counter of the current round state (cleared by `0x198DD0`, §7) |
| `0x356074` | u32 | set to 1 when the round ends (§4) |
| `0x356078` | u32 | **rounds played** (incremented by `0x198DD0`) |
| `0x356080` | u32 | non-zero: the timer does not count down |
| `0x357838` | u32 | **round result flags** (§5) |
| `0x35783C` | u32 | set to 1 when a round ends by KO (§5) |
| `0x357840` | s32 | countdown to the winner's voice (§6) |
| `0x357828` | u32 | set/read by `0x1BB6C0`/`0x1BB6C8`; cleared when the human loses (§5.3) |
| `0x357D74` | u32 | **rounds to win** (getter `0x197B78`) |
| `0x357D78` | u32 | **round limit** (getter `0x197B98`, setter `0x197B88`) |
| `0x357D8C` | u32 | getter `0x197A48`; the round can end only while it is non-zero (§4) |
| `0x357D60` | u32 | getter `0x197AD8` (tie-break winner, §5.4) |
| `0x3580A0`, `0x3580AC` | u32 | `0x1A8F70()` = 1 if either is non-zero (the timer and `G+0x38` stand still) |
| `G+0x14`, `G+0x15`, `G+0x16` | u8 | intro flags (§3) |
| `G+0x08` | u8 | draw rule switch (§5.2) |
| `G+0x27` | u8 | player-count style byte: 1 and 2 have rules below |
| `G+0x28` | u8 | tie-break rule (§5.4) |
| `G+0x29` | u8 | the human player's side |
| `G+0x2C` | u8 | match result: 1 = A won, 2 = B won, 3 = decided by the tie-break (§5.3) |
| `G+0x2D` | u8 | match winner index (0 = A, 1 = B) |
| `G+0x2E` | u8 | match loser index |
| `G+0x30` | u32 | stage-of-mode counter (`== 6`, `>= 7` rules below) |
| `G+0x38` | u32 | frames fought in the round (counts in state 5) |

Fighter fields: `+0x6BC` s32 health, `+0x6C0` s32 maximum health, `+0x6C4` s32 health carried to the next
round (§5.5), `+0x6C8` u16 health percentage, `+0x8E` s16 rounds won, `+0x90` s16 round result mark
(1 won, −1 lost), `+0x3C` s16 side, `+0x3E` u16 pad port, `+0x19D` u8 input source (0 pad, 1 CPU),
`+0x272` u8, `+0x42` s16 character id.

## 2. The tick `fn @ 0x1BE1D0` (verified)

Called once per frame from `0x19A3E8` (the first phase of the fight update `0x19AA48`). With A = P0, B = P1:

1. `0x1BB580`: state = pending state.
2. If state ≥ 6, `u32@0x3580A0 == 0` (`0x1A8FB0`) and state is neither 0xF nor 0xE: `0x356100 += 1`.
3. `0x1BB5A8`: for each fighter, `+0x6C8 = (+0x6BC · 100) / +0x6C0` (signed 32-bit product and divide).
4. Dispatch on the state (`< 0x1F`, table `0x30B8F0`; other values do nothing):

| State | Handler(A, B) |
|---|---|
| 0, 0x16, 0x17, 0x19, 0x1A | `0x1BC2A8` |
| 1 | `0x1BC4A0` |
| 2 | `0x1BC660` |
| 3 | `0x1BC808` (§3) |
| 4 | `0x1BC888` (intro, "ROUND n", "READY?", "FIGHT!") |
| 5 | `0x1BCB08` (**live round**, §4) |
| 6 | `0x1BCC10` (empty) then `0x1BCC18` |
| 7 | `0x1BCC18` (pending state 8) |
| 8 | `0x1BCC38` (round-end wait, then the next round or the match end) |
| 9 | `0x1BD038` |
| 0xA, 0x18, 0x1B | `0x1BD3F0` |
| 0xB | `0x1BD7B0` |
| 0xC | none |
| 0xD | `0x1BDAD8` |
| 0xE, 0xF | `0x1BDB80` |
| 0x10 | `0x1BDD78` |
| 0x11 | `0x1BDDB0` |
| 0x12 | `0x1BDE40` |
| 0x13 | `0x1BE018` |
| 0x14 | `0x1BE060` |
| 0x15 | `0x1BE100` |
| 0x1C | `0x1BD968` |
| 0x1D | `0x1BD900` then `0x1BD948` |
| 0x1E | `0x1BD948` |

5. Unless the main mode (`u32@0x357D38`, getter `0x1978A0`) is 6 or 7: `0x1BC090()`, then `0x1BB628()`
   (§6), then, when the state is not 0x15, `0x1EB758()`.

The handler reads its state from `0x357830`, which only changes at the next tick: a handler that sets the
pending state with `0x1BB598` keeps running this frame in the old state.

## 3. State 3 `fn @ 0x1BC808` and the round start `fn @ 0x1BB6D0` (verified)

`0x1BC808(A, B)`: `u32@0x357D58 = 0` (`0x197A68(0)`), `0x35606C += 1`; when `A+0x272` or `B+0x272` is
non-zero: `0x356074 = 1`, pending state 6, `u32@0x357D48 = 0x14` (`0x197A18`, the sub-mode request).

`0x1BB6D0()` (called from `0x1DEBC8`, the round start), with s0 = `P0+0x19D`, s1 = `P1+0x19D`:

- `G+0x14 = 1` when s0 = 1 and s1 = 0, else `G+0x14 = 0`.
- s0 = 1 and s1 = 0: action 2 if `G+0x16 ≠ 0`, else action 3.
- s0 = 1 and s1 = 1: action 2.
- otherwise: action 3 if `G+0x15 ≠ 0`, else action 2.

"Action n" is `0x198DD0(n)` (§7).

## 4. The live round, state 5 `fn @ 0x1BCB08` (verified)

1. If `u32@0x357D8C ≠ 0`: `0x35606C += 1`.
2. If `0x1A8F70() == 0`: if `0x356080 == 0`, **timer −= 1**; then `G+0x38 += 1`.
3. The round goes on (return) while A's health ≠ 0, B's health ≠ 0, the timer > 0, and either the mode is
   not 1 or `0x35606C < 0x709`.
4. Otherwise, if `u32@0x357D8C ≠ 0`: pending state 6, `0x356074 = 1`, then in order
   `0x1BBC70(A, B)` (result flags, §5.1), `0x1BBE70(A, B)` (score, §5.2), `0x1973E8(A, B)` (carried
   health, §5.5), `0x26ACA8()` (§5.6).

The timer can go below zero only by the frame in which the round ends; a KO and a time-out end the round
in the same frame they happen (inferred: health is applied earlier in the frame by the contact phase).

States 6 and 7, `0x1BCC18`: pending state 8.

## 5. The round end (verified)

### 5.1 Result flags `fn @ 0x1BBC70(A, B)`

Builds `flags` from 0, with hA/hB = the two healths:

1. Timer ≤ 0 and both alive: flags = 1 (**time-out**).
2. hA = hB = 0: flags |= 0x26 (**double KO**), go to 5.
3. Percentages `+0x6C8` equal and both alive: flags |= 0x20 (**draw**), go to 5.
4. The loser L = A if hB ≥ hA else B, the winner W = the other (taken from the P0/P1 table, `P[hB ≥ hA]`
   is W). If L's health ≠ 0 (time-out with a leader), go to 5. Otherwise (**KO**): flags |= 2,
   `0x35783C = 1`; W's percentage = 100: flags |= 8 (**perfect**); else W's percentage < 5 and
   (`W+0x3E == G+0x29` or `G+0x27 == 2`): flags |= 0x10 (**close win**). Then
   `0x222FE8(u32@0x357788, 0, 0, 0, 0x356078 % 3)` (outside the fight core).
5. `0x357838 = flags`. Return when the mode is 1, 0xA or 9, the main mode is 9, or the mode is 2 with
   `G+0x30 == 6` and the human-side fighter (P1 if `P0+0x19D ≠ 0`, else P0) has `+0x42 == 0xE`.
   Otherwise `0x224A48(0, table[code].word2, 1, 0x100)` with code = `0x1BB5E8()` and table = 12-byte rows
   at `0x30B998` (the announcer call).

`0x1BB5E8()` turns the flags into a code: bit 0 → 1, else bit 2 → 2, else bit 3 → 3, else bit 4 → 4,
else 0. (A double KO sets bit 1|2|5 and gives 2; a KO gives 0; a time-out gives 1.)

### 5.2 Score `fn @ 0x1BBE70(A, B)`

With R = rounds to win (`0x357D74`):

- **Draw** (flags & 0x20): round limit −= 1 (`0x197B88(0x197B98() − 1)`). Leader S = the fighter with more
  rounds won; on equal rounds, S = B if `0x1BBC08()` ≠ 0, else A. O = the other. Both `+0x8E += 1`, both
  `+0x90 = −1`.
  - `G+0x08` (u8 at `0x2A8C00`) ≠ 0: if S has ≥ R and O < R, `S+0x90 = 1`. Then `0x1F0F50(S+0x3C)`,
    `0x1F0F50(O+0x3C)`.
  - `G+0x08 == 0`: if S ≥ R, `S+0x90 = 1`. If O ≥ R: `O+0x8E −= 1` and only `0x1F0F50(S+0x3C)`;
    else `0x1F0F50(O+0x3C)` then `0x1F0F50(S+0x3C)`.
- **Not a draw**: the fighter with more health wins: its `+0x90 = 1`, `+0x8E += 1`, the other's
  `+0x90 = −1`, then `0x1F0F50(winner+0x3C)`. Equal health: nothing.
- Then, if rounds played ≥ the round limit, or A or B has ≥ R rounds: `0x1BBB28(A, B)` (§5.3).

`0x1F0F50(side)`: `u32@(0x392E70 + 0x1C·(side & 1) + 0xC) = 1` (a HUD flag).

### 5.3 Match result `fn @ 0x1BBB28(A, B)`

- A has more rounds: result 1, winner 0, loser 1. B has more: result 2, winner 1, loser 0. Equal:
  winner = `0x1BBC08()`, loser = winner ^ 1, result 3.
- `G+0x2C = result`, `G+0x2E = loser`, `G+0x2D = winner` (bytes, in that order).
- If `G+0x27 == 1`: when winner ≠ `G+0x29`, `0x1BB6C0(0)`; and when winner == `G+0x29` and
  `G+0x30 ≥ 7`, `0x1BB6C0(0)`.

### 5.4 Tie-break `fn @ 0x1BBC08`

By `G+0x28` (u8 at `0x2A8C20`): 1 → 1; 3 → `u32@0x357D60`; anything else → 0.

### 5.5 Carried health `fn @ 0x1973E8(A, B)`

For A (index 0) then B (index 1), by the mode: 4 → `0x1972C0(G, f, i)`; 6 → `0x197328(G, f, i)`; any other
value → `f+0x6C4 = f+0x6BC`.

- `0x1972C0`: if i == `G+0x2D` (the match winner index) and health > 0:
  k = (health · 8) / max (unsigned), clamped to 7; `+0x6C4 = health + (max >> 8, arithmetic) · T4[k]`, at
  most max (signed compare); T4 = 8 words at `0x309CA8`. Otherwise `+0x6C4 = health`.
- `0x197328`: if i == `G+0x2D`, i == `G+0x29` and health > 0: k from `G+0x38` (frames fought): < 300 → 0,
  < 600 → 1, < 900 → 2, < 1200 → 3, < 1500 → 4, < 1800 → 5, ≤ 0x833 → 6, else 7; then the same formula
  with T6 = 8 words at `0x309CC8`. Otherwise `+0x6C4 = health`.

### 5.6 `fn @ 0x26ACA8`

Mode 6: `u32@0x3575DC = G+0x38` and `u32@0x3575D8 += G+0x38`.

## 6. The winner voice countdown `fn @ 0x1BB628` (verified)

If `0x357840 > 0` and the state is not 0x1C: `0x357840 −= 1`; when it reaches 0, unless (mode 2,
`G+0x30 == 6` and the human-side fighter has `+0x42 == 0xE`), `0x2248A0(0x10C8, 0, 0x100)` (sound).

## 7. Game-flow actions `fn @ 0x00198DD0(action)` (structure verified; port pending)

Called with an action id 0..0x21 from the round handlers, `0x19C1B0` (replay), `0x1AB240` and the sub-mode
handlers. Not per-frame: it sets up a round phase (counters, timer, camera, sound, fighter states via
`0x199E08`). Its full description is the next section to write (J4 job 7, part 2).

## 8. Status

- Ported (part 1): `0x1BB580`, `0x1BB5A8`, `0x1BB5E8`, `0x1BB628`, `0x1BB6D0`, `0x1BC808`, `0x1BCB08`,
  `0x1BCC18`, `0x1BBC70`, `0x1BBE70`, `0x1BBB28`, `0x1BBC08`, `0x1973E8` (with `0x1972C0`, `0x197328`),
  `0x26ACA8`, `0x1F0F50`, in `src/fight/round.cpp`; diff test `fight_round_*`.
- To do: the other state handlers and the tick, then `0x198DD0` and `0x199E08`.
