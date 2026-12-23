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
| `0x357834` | s32 | pending round state. Setter `0x1BB598(s)` (ported: `flow_set_pending_state`, diff test `flow_set_pending_state`); `0x1BB580` copies it to `0x357830` at the start of each tick (ported: `flow_state_sync`, diff test `flow_state_sync`) |
| `0x356064` | s32 | **round timer**, frames left. Counts down in state 5 (§4) |
| `0x356100` | s32 | frames since the round state machine started counting (§2; getter `0x1BE4A8`, ported: `round_frames`, diff test `round_frames`) |
| `0x35606C` | u32 | frame counter of the current round state (cleared by `0x198DD0`, §7) |
| `0x356074` | u32 | set to 1 when the round ends (§4) |
| `0x356078` | u32 | **rounds played** (incremented by `0x198DD0`) |
| `0x356080` | u32 | non-zero: the timer does not count down |
| `0x357838` | u32 | **round result flags** (§5); getter `0x1BE5C0` returns it masked with `0x1E` (ported: `flow_result_flags`, diff test `flow_result_flags`) |
| `0x35783C` | u32 | set to 1 when a round ends by KO (§5) |
| `0x357840` | s32 | countdown to the winner's voice (§6) |
| `0x357828` | u32 | set/read by `0x1BB6C0`/`0x1BB6C8` (the getter is ported: `round_human_lost`, diff test `round_human_lost`); cleared when the human loses (§5.3) |
| `0x357864` | u32 | snapshot of the meter counter `0x357860` (copy `0x1DE740`, getter `0x1DE760`, cleared with the counter by `0x1DE6A8`); the HUD routine `0x1EAFE8` draws a meter from it after a tie-break (inferred) (getter ported: `flow_get_357864`, diff test `flow_get_357864`) |
| `0x357384` | u32 | flag read by `0x248480`/`0x2484A0`, set by `0x248488`, cleared by `0x248490`/`0x2484A0` (meaning unknown; the clearer `0x248490` is ported: `flow_clear_357384`, diff test `flow_clear_357384`) |
| `0x357278` | u32 | set to 1 by `0x233328` (states 0x1D/0x1E, §7; meaning unknown; ported: `flow_set_357278_1`, diff test `flow_set_357278_1`) |
| `0x357330`/`0x357334` | u32 pair | set together by `0x23E908(a, b)` near the round states (meaning unknown; ported: `flow_set_357330_pair`, diff test `flow_set_357330_pair`) |
| `0x357338`/`0x35733C` | u32 pair | cleared together by `0x23F660()` (meaning unknown; ported: `flow_clear_357338_pair`, diff test `flow_clear_357338_pair`) |
| `0x357AFC` | u32 | flag set by `0x24F088`/`0x24F098`, read by `0x24F0A0`/`0x24F0B0`, cleared by `0x24F078` (meaning unknown; the clearer `0x24F078` is ported: `flow_clear_357afc`, diff test `flow_clear_357afc`) |
| `0x357D74` | u32 | **rounds to win** (getter `0x197B78`, ported: `flow_rounds_to_win`, diff test `flow_rounds_to_win`) |
| `0x357D78` | u32 | **round limit** (getter `0x197B98`, ported: `flow_round_limit`, diff test `flow_round_limit`; setter `0x197B88`) |
| `0x357D8C` | u32 | getter `0x197A48`; the round can end only while it is non-zero (§4) |
| `0x357D60` | u32 | getter `0x197AD8` (tie-break winner, §5.4) |
| `0x3580A0`, `0x3580AC` | u32 | `0x1A8F70()` = 1 if either is non-zero (the timer and `G+0x38` stand still); setter of `0x3580AC` is `0x1A8FE0` (ported: `flow_set_pause2`, diff test `flow_set_pause2`) |
| `0x3580A8` | u32 | pause reason word, written by the frame-spine step 1 (`0x1A9100`: 1 = P1 pad, 2 = P2 pad, 4 = `0x3580D0`); getter `0x1A8FC0` (ported: `flow_get_3580a8`, diff test `flow_get_3580a8`) |
| `0x3580E0` | u32 | pause flag: `0x1A9100` sets it to 1 when a pad pause fires and clears it while the demo byte `u8@0x2A8BFC` is 0; getter `0x1A90A0` (ported: `flow_get_3580e0`, diff test `flow_get_3580e0`) |
| `0x3580B0` | u32 | pause block word, cleared by the pause reset `0x1A8F30`, set by `0x1A90D8`/`0x1A90F0` (setter ported: `flow_set_3580b0`, diff test `flow_set_3580b0`); getter `0x1A90E0` (ported: `flow_get_3580b0`, diff test `flow_get_3580b0`) |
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
2. If state ≥ 6, `u32@0x3580A0 == 0` (`0x1A8FB0`, ported: `flow_get_3580a0`, diff test
   `flow_get_3580a0`) and state is neither 0xF nor 0xE: `0x356100 += 1`.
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

`0x1BC808(A, B)`: `u32@0x357D58 = 0` (`0x197A68(0)`; the setter is ported: `global_357D58_set`,
covered by the diff test `input_pad_accessors`), `0x35606C += 1`; when `A+0x272` or `B+0x272` is
non-zero: `0x356074 = 1`, pending state 6, `u32@0x357D48 = 0x14` (`0x197A18`, the sub-mode request;
ported: `flow_set_submode`, diff test `flow_set_submode`).

`0x1BB6D0()` (called from `0x1DEBC8`, the round start), with s0 = `P0+0x19D`, s1 = `P1+0x19D`:

- `G+0x14 = 1` when s0 = 1 and s1 = 0, else `G+0x14 = 0`.
- s0 = 1 and s1 = 0: action 2 if `G+0x16 ≠ 0`, else action 3.
- s0 = 1 and s1 = 1: action 2.
- otherwise: action 3 if `G+0x15 ≠ 0`, else action 2.

"Action n" is `0x198DD0(n)` (§7).

## 3a. Before the round: states 0, 1, 2 and the intro, state 4 (verified)

Shared pieces: the button mask m = `0x8F0` when the replay flag `u32@0x2AC868` (getter `0x19AAA8`,
ported: `flow_replay_mode`, diff test `flow_replay_mode`) is
set, else `0x800`. A fighter is **pad-driven** when `+0x4C == 0` and `+0x19D == 0`. Pad words:
`0x356028`/`0x35602C` (ports 0/1) and `0x356054`; `u32@0x357D84 + 4·port` enables a port (getter
`0x197BF0`, ported: `pad_active`; setter `0x197BD8`, ported: `pad_active_set`, diff test
`pad_active_set`). `0x1989C0(f)` ("move done") = 1 when `(s16)f+0x94 + 1 ≥ u8 (f+0xC0)->+0x1C` or `f+0x272 ≠ 0`.
`0x198A00(a, b)` is the pair test: 1 when either fighter's move is done (it checks b's frame count,
then a's, then the two `+0x272` flags, which for pure reads is exactly that); ported as
`round_move_done_any`, diff test `round_move_done_any`. `0x198950(a, b)` is the single test of **one**
fighter: b when the round-flow flag `u8@0x2A8C25` (`G+0x2D`) is set, a when clear (ported:
`round_move_done_pick`, diff test `round_move_done_pick`).
"Intro" below = action 4, pending state 4, `0x35606C += 1`, `0x224B78()`.

**States 0, 0x16, 0x17, 0x19, 0x1A, `0x1BC2A8(A, B)`:** `u32@0x357D58 = 0`, `0x35606C += 1`. It goes on
when `A+0x272` or `B+0x272` is set, or when (port 0 enabled and its word & m, or port 1 enabled and its
word & m) and `u32@0x357D8C ≠ 0`. Then by state: 0 → `0x222F80(−1, 0x78, 0)`, `u32@0x357D5C = 9`,
`0x233328()`, `u32@0x357780 = 0`, `0x202930()`, `G+0x1B = P0+0x19B`, `G+0x1C = P1+0x19B`, both
`+0x19B = 0`, `0x22A030(1)`, `0x250C78(0x2D, 0, 0, 0)`, `0x1E0578(0x2D)`, sub-mode request 0x16;
0x16/0x19 → pending 0x1D, `0x356074 = 1`, `G+0x2D = G+0x29`, `0x1BBC70(A, B)`, `0x222F80(−1, 0x3C, 0)`;
0x17/0x1A → action 4, pending 4, `u32@0x357D58 = 1`. In every case it ends with `0x224B78()`.

**State 1, `0x1BC4A0(A, B)`:** `G+0x15 = 1`, `0x35606C += 1`. Only while `u32@0x357D8C ≠ 0`, it goes on
when A's move is done; else when P0 is pad-driven and port 0's word & m; else (P0 not pad-driven) when
P1 is pad-driven and port 1's word & m; else when the replay flag is set and `0x356054 & m`. Then:
intro when `G+0x14 ≠ 0`, `B+0x19D > 1`, or `G+0x16 ≠ 0` with `B+0x19D == 0` or the mode 4; otherwise
action 3, pending 2, `0x224B78()`.

**State 2, `0x1BC660(A, B)`:** `G+0x16 = 1`, `0x35606C += 1`; return when `u32@0x357D8C == 0`. It goes on
when B's move is done; else P1 pad-driven and port 1's word & m; else P0 pad-driven, P1 not, and port 0's
word & m; else replay flag and `0x356054 & m`. Then: intro when `G+0x14 == 0`, `A+0x19D > 1`, or
`G+0x15 ≠ 0` with `A+0x19D == 0` or the mode 4; otherwise action 2, pending 1, `0x224B78()`.

**State 4, the intro, `0x1BC888(A, B)`:** with c = `0x35606C` (after `+= 1` when `u32@0x357D8C ≠ 0`):
unless the mode is 1 or 0xA or the main mode is 9: at c = 8 the round text (rounds played < round limit:
formatted by `0x2A2A00` into a stack buffer with the format at `0x30B890` and the rounds-played number,
measured by `0x22B330`, drawn by `0x1EFD20(0xE1, 0xBA, 0xA, 2, buffer, 0x1E, $f12 = 1.25)`; else
`0x1EFD20(0xAB, 0xBA, 0xA, 2, 0x30B8A0, 0x1E, 1.25)`), then `0x1EFD20(0xA4, 0xE4, 0xA, 3, 0x356130, 0x1E,
1.25)`; at c = 2 `0x2248A0(1, 0, 0x100)` and `0x224A48(0, rounds played + 0x101 or, on the last round,
0x10C, 1, 0x100)`; at c = 0x70 `0x1EFD20(0xA4, 0xC2, 7, 3, 0x356138, 0x1E, 2.0)`; at c = 0x78
`0x2248A0(0x10CA, 0, 0x100)` and, from the third round on (rounds played ≥ 2), `0x222FE8(u32@0x357788,
0, 1, 0, 0)`. Then in every mode: c ≥ 2 → `P0+0x6D0 = P1+0x6D0 = 1` (`0x199D08(1)`); c ≥ 0x97 →
`0x199C78(2)`, `0x2684F0(0x2DFBB8, 1)` unless the mode is 1 or 0xA, and pending state 5 (the round
starts). `fn 0x2684F0(p, v)` sets `u32@(p+0xF8)` to `v` when it is 0 and returns the old value
(ported: `flow_event_word_set_if_zero`, diff test `flow_event_word_set_if_zero`). The intro thus
lasts 0x97 = 151 frames.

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
   `0x222FE8(u32@0x357788, 0, 0, 0, 0x356078 % 3)` (outside the fight core; the getter of
   `u32@0x357788`, `0x19A330`, is ported: `flow_get_357788`, diff test `flow_get_357788`).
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

### 5.7 State 8, after the round, `0x1BCC38(A, B)`

With t = `0x356100`: modes 1 and 0xA call `0x250C78(0xC, 0, 0, 0)` at t = 0x6E; other modes call
`0x1BB7B0()` (the result text) at t = 2 unless the main mode is 9. Nothing more while t < 0x78. Then modes
1/0xA request sub-mode 0x14 and stop. Otherwise: k = 4, except when `u32@0x357598 ≠ 0` (address
getter `0x267458`, ported: `flow_addr_357598`, diff test `flow_addr_357598`) and the result
flags & 0x1E: then k = 2 when `u32@0x3575A4 ≠ 0` (address getter `0x267488`, ported:
`flow_addr_3575a4`, diff test `flow_addr_3575a4`) and the match is over (`0x1BE540`), else k = 4 if
`u32@0x3575A4 ≠ 0`, else 2. `0x2694B0(A, B)` (ported: `flow_set_1d84080_pair` — records each
fighter's `+0x2DE`, `+0xEDC`, `+0xEE0`, `+0xEE2` into the 2 × 0xC-byte array at `0x1D84080`),
`0x2684F0(0x2DFBB8, k)`, pending state 9,
`u32@0x357844 = 1`; without the replay flag `0x19B490(rounds played)`. When the match is over and the
replay flag is clear: with `G+0x27 == 2`, mode 3 → `0x1E8E28(G)`, mode 0 → `0x1E8A48(G)`; mode 6 →
`0x1E9970(G)`.

`0x1BE540(A, B)` (match over) = rounds played ≥ round limit, or A or B has ≥ R rounds won (the s16 counts
compared unsigned).

### 5.8 Round-end handler, sub-mode 13 entry 0, `fn @ 0x1E8B08(G)` — ported

`flow_round_end_entry0` (diff test `flow_round_end_entry0`). With file = `flow_player_file(u8 G+0x29)`
and id = `file_char_id(file)` (both computed before the switch), by `u8 G+0x27`:

- 0 or > 2: request sub-mode 0xE (`0x197A18`).
- 2: request sub-mode 1.
- 1 (the player match):
  - Winner `u8 G+0x2D` ≠ `u8 G+0x29` (the player lost): `0x1EAB28(id)` (mod-19 counter),
    `u32 G+0x3C = u32 G+0x38`, disable the loser's pad `0x197BD8(u8 G+0x2E, 0)`, sub-mode 0x12.
  - Else (the player won): `u32 G+0x40 += u32 G+0x38`, `u32 G+0x3C = u32 G+0x38 = 0`,
    `u32 G+0x30 += 1`; while `u32 G+0x30 < u8 G+0x24` request sub-mode 1 (next round). On the last
    round: unlock the character `0x1EC1A0(file)`, `0x1EAB28(id)`, disable the winner's pad
    (`u8 G+0x2D`), clear the round intro flag (`0x197A68(0)`) and request mode 9 sub 0 (`0x197888(9, 0)`).

## 5a. After the round: states 9 to 0x1E (verified)

Extra pieces: the **pad fighter** = P1 when `P0+0x19D ≠ 0`, else P0. The **side word** (base, single) =
with A CPU-driven, `u32@(base + 4·(B+0x3E & 1))`; else with B CPU-driven, `u32@(base + 4·(A+0x3E & 1))`;
else `u32@single`. The save flag is `u32@0x357848`, the memory-card byte `u8@0x1CD58C1` (getter
`0x231730`), the block pointer `u32@0x357468` (getter `0x25C020`). `0x19C890` (once per match, not in
replay mode, while `0x357798 == 0`): `0x35779C = (0x356024 & 0x100) ? 1 : 0`, `0x3577A0 = 0x357828`,
`0x357828 = 0`, `0x357798 = 1` (the getter of `0x357798`, `0x19C8F8`, is ported:
`round_prompt_shown`, diff test `round_prompt_shown`). `0x19ABB0`: `0x357828 = 0x3577A0`. The save line: w =
`0x22C2B0(6, 0x30B8B0)`, `0x22BAF8(0x30B8C8, 6, 7, 0x140 − w/2 (toward zero), 0x167, 0x30B8B0)`.

**`0x1BB840(A, B)`, the result text:** `0x356104 = 1`, `0x356108 = 5`. Both `+0x90 == −1` (draw):
`0x2A2A00(0x361000, 0x356110)`, `0x2248A0(0x10D2, 0, 0x100)`, `0x356108 = 0xD`. Otherwise w = 1 if
`(s16)A+0x90 ≤ 0` else 0. `G+0x27 == 1`: w == `G+0x29` → `0x2A2A00(0x361000, 0x356118)`,
`0x2248A0(0x10C6, …)`, `0x356108 = 5`; else `0x2A2A00(0x361000, 0x30B808)`, `0x2248A0(0x10C7, …)`,
`0x356108 = 6`. Else: `0x356104 = 2`, name = `0x1E2E80(P[w]+0x48)`, `0x2A2A00(0x361000, 0x356120, name)`,
`0x2A2A00(0x361020, 0x356128)`, `0x356108 = 5`, v = `0x1E2FF8(P[w]+0x48)`, `0x2248A0(1, 0, 0x100)`,
`0x224A48(0, 0x1E2C90(v), 1, 0x100)`, `0x357840 = 0x1E2CA8(v)` (the voice countdown of §6).

**`0x1988C8(f)`, the next round's health:** in replay mode `0x19B2A0(f)`; else `f+0x6BC` = max, or, when
`G+0x09 ≠ 0` and the carried health c = `f+0x6C4` is non-zero and ≤ max, c. Then `0x1B4090(f)`,
`f+0x6C8 = 0`.

**State 9, `0x1BD038(A, B)`:** `0x35606C += 1`, `0x3560F0 = 0`, `0x357D58 = 0`.

- While the replay plays (`u32@0x2DFBBC` is `0x2DFC44` or `0x2DFC84`): if `0x357844 ≠ 0`, the replay
  start: `0x21F3E0(0x2CA540, A, B, u32@0x357D5C)`, `0x21E890(0x2CA540, 6, A, B, 0, 0)`, `0x233548()`,
  `0x357844 = 0`, `0x26AC00()`, `0x1A8710()`, `0x1BA508()`, `0x3560F0 = 0`, `0x1BAEB0()`,
  `0x2695B0(A, B)`, `0x1BAF18()`, `0x247FF0()`, `0x246E50()`. Then, with the timer hold clear, the match
  over, `0x1EC490() ≠ 0` and `0x357D8C ≠ 0`: side word (0x356020, 0x356050) has 0x100 but not 0x800 →
  `0x19C890()`; then, when `0x357798 == 0` and not in replay mode, the save line. Then when
  `0x356100 % 60 ≥ 0x15` and `0x357D8C ≠ 0`: `0x22BAF8(0x30B8D8, 2, 0x15, (s16)B+0x90 < 1 ? 0x1CA : 0x14,
  0x18E)`. Then `u32@(skeleton + 0x1F0) = 1`, skeleton = `B+0xF08` when `(s16)B+0x90 ≤ 0`, else `A+0xF08`.
  Then, when side word (0x356028, 0x356054) & m and `0x357844 == 0`: `0x2684F0(0x2DFBB8, 4)`.
- Otherwise: `0x269520(A, B)`, `0x20D420(0x2DFEC0)` (whose callee `0x269E08(base, off)` returns the
  byte at `base+off+8`; ported: `byte_at_plus8`, diff test `byte_at_plus8`), `0x233548()`,
  `0x356100 = 0x78`, `0x1BB840(A, B)`
  unless the main mode is 9. Match not over: `0x1988C8(A)`, `0x1988C8(B)`, pending 0xB, then `0x1BD008`
  = `0x199C78(0)`, pending 0xB, action 6. Match over: pending 0xA, then `0x1BCEA8` = `0x199C78(0)`;
  when the match is over (again): `0x222F80(−1, 0x78, 0)`; then pending 0x18 and action 0x1D when
  `G+0x30 == 7`, mode 2, a pad-driven fighter has `+0x42 == 0xE`, and a fighter with `+0x42 == 0xE` has
  more rounds than the other; else pending 0xA and action 7.

**States 0xA, 0x18, 0x1B, `0x1BD3F0(A, B)`:** `0x35606C += 1`; at `0x356100 == 0x82` `0x1BB9F0(A, B)`.
With the timer hold clear, the match over and `0x1EC490() ≠ 0`: unless the save flag is set, and only
while `0x357D8C ≠ 0`, the `0x19C890` rule above and the save line (when `0x357798 == 0`, not replay mode,
save flag still 0). Then, if the save flag is 0: `u32@0x357E18 = 0x2257E0(P0, P1)` (`0x19B260`;
the stub ignores its arguments and returns `u32@0x357A10`; getter ported: `flow_get_357a10`, diff
test `flow_get_357a10`),
and, only when `0x357798 ≠ 0`, `0x19C900()` and save flag = 1. Then a key test: port 0 enabled with
`0x356028 & 0x800`, `0x357D8C ≠ 0` and no card, or the same for port 1: `0x224B78()` and go on. Otherwise
go on when (states 0x18/0x1B) `A+0x272` or `B+0x272`, (others) the move of the match winner (B if
`G+0x2D ≠ 0`, else A) is done, or `0x356100 ≥ 0x177`; else return. Going on: save flag and card → pending
0x1C, `0x3580D0 = 2`, `0x357D90 = 0`, `G+0x04 = 0`, `0x356100 = 0`, `0x35606C += 1`; else (save flag →
`0x19ABB0()`) pending 0x1D. Then, unless the match is over outside replay mode: `s8@0x3564B8 ≠ 0` →
`0x1DE050()`, `0x3564B8 = 0`, `G+0x04 = 1`, `0x357D3C = s8@0x357890`, `0x357D48 = s8@0x357891`; else
sub-mode request 0xC. (The getter of `0x3564B8`, `0x1DFFD0`, is ported: `flow_get_3564b8`, diff test
`flow_get_3564b8`.)

**State 0xB, `0x1BD7B0(A, B)`:** `0x35606C += 1`; at `0x356100 == 0x82` `0x1BB9F0(A, B)`. Goes on when
`0x357D8C ≠ 0` and (port 0 enabled and `0x356028 & m`, or replay flag and `0x356054 & m`), or `0x357D8C ≠
0` and port 1 enabled and `0x35602C & m`, or either fighter's move is done, or `0x356100 ≥ 0x177`. Then
pending 0x1D and, unless the match is over, sub-mode request 0xC.

**State 0xD, `0x1BDAD8`:** `0x35606C += 1`, `0x357D58 = 0`; when the pad fighter's move is done or
`u32@(0x356028 + 4·f+0x3E) & 0x800`: action 0x17, pending 0xE, `0x224B78()`.

**States 0xE, 0xF, `0x1BDB80`:** while `0x357D8C ≠ 0`, `0x35606C += 1` and at c = 8: v = `0x1E2FF8(pad
fighter+0x48)`, `0x2248A0(1, 0, 0x100)`, `0x224A48(0, 0x1E2C90(v), 1, 0x100)`, `0x1EFD20(0xA4, 0xBA, 0xA,
3, 0x356130, 0x1E, 1.25)`; c = 0x8E: `0x1EFD20(0xA4, 0xC2, 7, 3, 0x356138, 0x1E, 2.0)`; c = 0x96:
`0x2248A0(0x10CA, 0, 0x100)`, pending 0xF. Then if `0x1D3F90() == 0`: `0x357844 = 0`, return. Else
`0x356100 += 1`; f = `0x357844`; f == 0 → `G+0x04 = 0`. When `0x356100 ≥ 0xB` and the pad fighter's
`(s16)+0x9C == 1`: `0x3580D0 = 2`, `0x222EF0(0x2A, 1)` if `0x357844 == 0`, f = `0x357844 = 1`. With f ≠ 0
and `0x24EC90() ≠ 0`: `0x215410(0)`; pad fighter's port word (`0x356028 + 4·+0x3E`) & 0x800 → `G+0x04 =
1`, `0x19A338(−1)`, `0x3580A4 |= 1`; else `0x357844 = 0`.

**State 0x10, `0x1BDD78`:** `0x35606C += 1` while `0x357D8C ≠ 0`; `0x1AD968()`. The attract-mode
block word `u32@0x2AF5AC` (getter `0x1AD440`, ported: `flow_get_2af5ac`, diff test
`flow_get_2af5ac`) is cleared by the attract setup and read by `0x1AD968`.

**State 0x11, `0x1BDDB0`:** `0x35606C += 1`; on port 0 or 1 enabled with `& 0x800`, or `0x35606C ≥ 0xF1`:
`0x224B78()`, action 0x12, pending 0x12.

**State 0x12, `0x1BDE40(A, B)`** (the mode with the block): `0x25C068` sets `block+0x7A8` = the pad
fighter, `block+0x1754` = the other, and returns the pad fighter F; O = `block+0x1754`. `0x35606C += 1`
while `0x357D8C ≠ 0`. Unless `0x1A8F70()` or `u32@(block+0x1DB4) ≠ 0`: timer −= 1, `G+0x38 += 1`. F dead or
timer ≤ 0: pending 0x13, `0x356074 = 1`, `0x356100 = 0`, `0x1BBC70(A, B)`, flags &= ~0x38, announcer
(§5.1 call), then `F+0x3C ≠ 0` → `G+0x2E = 1, G+0x2C = 1, G+0x2D = 0`, else `G+0x2D = 1, G+0x2C = 2,
G+0x2E = 0`. Else O dead: `0x356100 = 0`, `0x263DE8()`, pending 0x14, `0x1BBC70(A, B)`, the same bytes
keyed on `F+0x3C ≠ 1`, then the announcer.

**State 0x13, `0x1BE018`:** `0x1BB7B0()` at `0x356100 == 2`; at ≥ 0xB4 pending 0x1D, `0x357D58 = 0`.

**State 0x14, `0x1BE060`:** `0x1BB7B0()` at `0x356100 == 2`; only when `u32@0x2DDF20 == 0x19`:
`G+0x30 < 3` → pending 0x1D; else c = `0x1E5070(G+0x29)`, s = `0x1E2FA0(c)`, `0x1EC3B0(c)`,
`0x357D58 = 0`, `0x1EAB28(s)`, action 0x14, `0x263338()`.

**State 0x15, `0x1BE100(A, B)`:** only when `u32@0x1D83E28 == 9`: both `+0x19D` toggled (0 ↔ 1, any
non-zero → 0), `0x1DE050()`, `0x1DDE90()`, F = `0x25C068()`, id = `(s16)F+0x48`, s = `0x1E2FA0(id)`,
k = `block+0x1780`, v = `0x1EA650(id, k)`; v ≥ 0 → `0x1EA788(4, id, k, v)` and
`0x1FBA10(4, s, F+0x3C)`; then `0x1FDAC8()`.

**State 0x1C, `0x1BD968(A, B)`,** the fade: with t = `0x356100`: card present or t < 0x1E →
`0x251848(0, 0, 0, $f12 = min(float(t)·64/30, 64))`, `0x2516C0()`, `0x357840 = t`. Else with d = t −
`0x357840`: d < 0x1E → `0x251848(0, 0, 0, min(float(d)·64/30 + 64, 128))`, `0x2516C0()`; else
`0x251848(0, 0, 0, 128)`, `0x2516C0()`, `G+0x04 = 1`, `0x3580A4 |= 1`, `0x19ABB0()`, `0x1BD900`,
`0x357840 = −1`. (PS2 single precision: multiply, divide, add, compare.)

**State 0x1D:** `0x1BD900` = `0x233328()`, `0x1DDDE8()`, `0x1EFCE8()`, `0x1FAB38()`, pending 0x1E,
`0x224BD0()`; then `0x1BD948` = `0x233328()`. **State 0x1E:** `0x233328()`.

## 6. The winner voice countdown `fn @ 0x1BB628` (verified)

If `0x357840 > 0` and the state is not 0x1C: `0x357840 −= 1`; when it reaches 0, unless (mode 2,
`G+0x30 == 6` and the human-side fighter has `+0x42 == 0xE`), `0x2248A0(0x10C8, 0, 0x100)` (sound).

## 7. Game-flow actions `0x198DD0(action)` (verified)

Called with an action 0..0x21 by the round states, `0x19C1B0` (replay), `0x1AB240` and the sub-mode
handlers. It sets up a round phase once (counters, timer, both fighters, camera, sound); it is not per frame.
A = P0 and B = P1 as read on entry. Two jump tables drive it: `0x309D40` (34 entries, the counters) and
`0x309E60` (34 entries, the fighter resets); a third, `0x309DD0`, and the one at `0x309CF0` lead to the
same code for every entry (shown below as plain calls). `0x197CC0` always returns 0 (ported:
`gate_zero`, diff test `gate_zero`).

**Helpers.** `0x199C78(v)`: `+0x6D0 = v` on A, on B and on the first `u32@0x3560E0` fighters of the roster
(`0x1B9E08(0)`, stride 0xF20); v = 0 also clears `+0x6D4` on A and B. `0x19B030(x, y)`: i = `0x3577B8`,
`0x3577B8 = i + 1`, slot = `0x357DC0 + 4·(i rem 31)`, `slot+0x1CC = x`, `slot+0x248 = y`. `0x1BF2A8(f)`:
`f+0x534 = 100.0`, the eight 16-byte points at `f+0x4B4` take the three position words `f+0xE00..E08`,
`0x35784C = 0`.

**Order:**

1. Replay mode → `0x19B068()`; else v = `0x20E090()` and, unless the action is 9, `0x19B030(v,
   u32@0x3569D8)`. Then `0x19BE08(0, 0)`, `0x2AE618 = 0` (setter `0x1AA0D0`, ported:
   `flow_set_2ae618`, diff test `flow_set_2ae618`), `0x1AA0F0(0)` (setter ported:
   `flow_set_2ae61c`, diff test `flow_set_2ae61c`), `0x35601C = 0`, `0x1D3F10()` (clears
   `u32@0x2B61EC`/`0x2B61F4`; ported: `flow_clear_2b61ec_pair`, diff test
   `flow_clear_2b61ec_pair`; meaning unknown),
   `0x1AA9F0()`.
2. By action (n = `0x356078`, the rounds played):
   - 0, 1, 0x1D, 0x20: `0x1BB3A0(act)`, `0x199C78(2)`.
   - 5: `0x1A72B8()`, then as 4. 4: n += 1; replay mode → `0x19B908(n)`, `0x19BC88()`, `0x19BE08(2, n)`;
     else `0x19BE08(1, n)`; then the **timer part**.
   - 6: `0x1A72E8(0)`, then as 7. 7: `0x1A72E8(1)`. 8, 0xA, 0x13, and any action ≥ 0x22: nothing.
   - 0xF, 0x10, 0x21: timer = `0x1DDE30(u32@0x357D70)`, `0x356074 = 0`, `0x199C78(act == 0x10 ? 0 : 2)`,
     `0x1BB3A0(act)`, n += 1, `0x19BE08(act == 0x21 ? 1 : 2, n)`.
   - 0x15: `0x199C78(2)`, `0x20F8A0()`.
   - Every other action below 0x22: the **timer part**: n += 1 for 0x12, 0x17–0x19; timer `0x356064` =
     `u32@0x357E08` in replay mode, else `0x1DDE30(u32@0x357D70)`; `0x356074 = 0`; `0x199C78(2)` for
     0x12, 0x14, 0x17–0x19, else `0x199C78(0)`; `0x1BB3A0(act)`; then 0x17 → `0x1A8F30()`; 0x18 →
     `0x357D58 = 0` unless the pad fighter's `+0x42 == 0x12`.
3. `0x35606C = 0`, `0x356070 = 0`, `0x357784 = 1`. Actions 1 and 0xD: B alone, 0 and 0xC: A alone —
   `0x182430(f)`, `0x253420(f)`, `0x1BF2A8(f)`, `0x253400(f)`. Others: for both fighter slots (P0, P0 +
   0xF20) `0x182430`, `0x253400`, `0x1BF2A8`, `0x1A7180(f, 1)`, then `0x2533A8()`, `0x233548()`,
   `0x20D3F8()`. Then `0x216528()` (clears `u32@0x3579F0`/`0x3579F4`; ported:
   `flow_clear_3579f0_pair`, diff test `flow_clear_3579f0_pair`; meaning unknown), `0x25DBE8()` for
   0x11/0x12, `0x1A74C0(act)`, `0x1A1530()`.
4. The fighter resets `R(f, o)` = `0x199E08(f, o, act)`. "pair(A first)" = R(A, B), R(B, A), `A+0x19B = 0`,
   `B+0x19B = 1`; "pair(B first)" = R(B, A), R(A, B), `A+0x19B = 1`, `B+0x19B = 0`. Then `0x1BA508()`
   unless noted.
   - 0, 0xC: R(A, B), `A+0x19B = 1`, no `0x1BA508`. 1, 0xD: R(B, A), `B+0x19B = 1`, no `0x1BA508`.
   - 2: pair(B first). 3: pair(A first). 7, 0xE: pair(A first) when `G+0x2D ≠ 0`. 8: the same on `G+0x2E`.
   - 0x15: as 8, then `0x1BA508()`, `0x25CED8()`, `0x25FAC8(5)` (no second `0x1BA508`).
   - 0x14: R(B, A), R(A, B), both `+0x19D` become 1 if 0 else 0, `A+0x19B` = 1 if the new `A+0x19D` is 0.
   - 0x16: pair(A first) when `A+0x19D ≠ 0`. 0x1A: pair(A first) when `(s16)A+0x40 ≠ 9`. 0x1B: … `≠ 0xE`.
     0x1E: … `== 9`.
   - 0x1C, 0x1D (k = 0xE) and 0x1F, 0x20 (k = 0xD): `(s16)A+0x40 == k` → R(B, A), R(A, B); else R(A, B),
     R(B, A); then `A+0x19B = 1`, `B+0x19B = 1`.
   - 0xF, 0x21: `0x1A54A0(A, B)`, `0x1A54A0(B, A)`; for A then B: a = `u16 f+0x7C`, `f+0x7E = a`, x =
     float(s16 a) (the `rem 0xFFFF` changes nothing), x = (x + x)·π / 65535, `f+0xE = a`, x > π → x − 2π,
     else x < −π → x + 2π, `f+0x20 = x` (single precision, π = `0x40490FDB`). Then R(B, A), R(A, B);
     F = A if `A+0x19D == 1` else B: `F+0xE += u16@0x2AE60C`, `F+0x7E += u16@0x2AE60C`; `0x1AA198(pad
     fighter)`.
   - Every other action (and ≥ 0x22): R(B, A), R(A, B).
5. `0x197DA8(1)` (ported: `round_set_357780`, diff test `round_set_357780`). Actions 0/1 (f = A for 0, B for 1, o the other): `0x1A25A8(f, o)`, `0x225658(f)`,
   `0x182430(f)`, `0x216810(2)`. `0x225658(f)` (ported: `fighter_set_ef4_clear_ef8_f00_f04`, diff test
   `fighter_set_ef4_clear_ef8_f00_f04`) clears `u32 f+0xEF8/f+0xF00/f+0xF04` and sets `u32 f+0xEF4`
   to 8 when `u32 f+0x44` ∈ {5, 7, 8, 0xA, 0x15}, to 2 when it is 0x13, else 0 (meaning unknown). Others: `0x1A4DE0()`, `0x1A6990()`, `0x1A6988(1)`, `0x1A8A78(A, B, act)`
   for 7 and 8, `0x1A8320()`, `0x2598F8()`, for both slots `0x182430(f)`, `0x1A7180(f, 1)`; replay playing
   (`0x2DFBBC` = `0x2DFC44`/`0x2DFC84`) → `0x198130(1)` else `0x197EE0(1)`; `0x216810(0)` for 0xF, 0x18,
   0x19, else `0x216810(2)`; `0x216928(A, B)`, `0x21E890(0x2CA540, 7, A, B, act, 0)`, `0x216BB8()`,
   `0x1BA7A0()`, `0x25B330(1)`, `0x225898(A, B, 1, n)`, `0x222408()` (clears
   `u32@0x1CC9CB4/0x1CC9CB8`; ported: `flow_clear_1cc9cb4_pair`, diff test
   `flow_clear_1cc9cb4_pair`; meaning unknown), `0x225658(A)`, `0x225658(B)`,
   `0x1C3920()`, `0x1BAE60()`, `0x18CAF8(1)` for 0xF.
6. Unless the main mode is 6: for both slots `0x18DE48((s16)f+0x3C, 1)`, `0x193A90(f+0xF08, 1)`; then
   `0x247DE8(A, B)`, `0x247ED8(A, B)`, `0x246CD8(A, B)`. 0x11 → `0x25DCA0()`. 0x12 → `0x25DCA0()` and,
   when `u32@0x357D5C == 0xD`, `0x25CED8()`, `0x18CAF8(1)`. 0x18 → `0x1AC5B0()`. Last `0x1AC738()`
   (ported: `flow_call_1ac228_pair`, diff test `flow_call_1ac228_pair`: when `u32@0x2A8BF8 == 7`
   it calls `0x1AC228(u32@0x2A9420, u32@0x2AF250)` and then `0x1AC228(u32@0x2A9424,
   u32@0x2AF250)`; `0x1AC228(a, k)` jumps through `0x30A3D0` to call `0x1D36B8(a, k', n)` for
   `k < 5` — `0x1D36B8` reads `u16@(a+0x3E)`, the fighter's model index, so this looks like a
   per-fighter resource release; meaning unverified),
   `0x1B4108()` (clears `u32@0x3577FC/0x357800/0x357804/0x357808`, the recorder counters of
   frame_data.md; ported: `flow_clear_3577fc_quad`, diff test `flow_clear_3577fc_quad`).

**`0x1BA508()`, the extra-fighter reset** (the replay start of state 9 and the round actions that end
with it; ported: `round_extra_fighters_reset`, diff test `round_extra_fighters_reset`): `u32@0x3560F0 = 0`,
`0x20E168(0x2C7E08)` (ported: `obj_load_rig_list`). With r = `0x20CAB8(1)` (ported: `flow_get_1b33b08`),
s = r ? `u32@(r+0x4C)` : 0 and the n = `(s32)u32@0x3560E0` extra fighters `f = 0x1B9E08(0) + k·0xF20`
(ported: `fighter_at`), for each k < n (n re-read before every repeat) with entry `e = s + 0x70k`: the
fighter reset `0x199E08(f, u32@0x2A9420, 4)`; `0x25B078(f, k, u32@(e+0x68))` (ported:
`fighter_reset_rig_matrices`); the entry kind `u32@(e+0x68)` 0 → `0x25B148(f, u32@(e+0x6C))`
(`flow_demo_record_setup`), 1 → append f to the rig list `0x2C7E08` (`0x20E1E8`, ported:
`rig_list_append`) and, only there, when `0x197A98()` = `u32@0x357D5C` equals the kind or `0xB`,
`f+0xDB0/0xDB4/0xDB8 = f32@0x355068` (read once, before the loop) — the kind-0 and other-kind paths jump
straight to the reacquire. Then (all kinds) `0x197EC0(f)` (`input_reacquire`);
`0x25A080(f)` (`fighter_reset_rig_quaternions`). Then `0x199D28(2)` (`fighter_extra_set_6d0`), and the
epilogue stores the return 1 back to `u32@0x3560F0` (the gate word cleared on entry); returns 1.

**`0x199E08(f, o, act)`, the fighter reset:**

1. `f+0x60 = f+0x68 = o`; s = `u16 f+0x3E`. `0x1A4CD0`: `f+0x20C = f+0x210 = 0x356060 = 1000.0`
   (ported: `flow_set_1000_triple`, diff test `flow_set_1000_triple`).
   `0x1B0E78`: `f+0xEB8 = f+0xEBA = 0` (16-bit), `f+0xEB4 = 1.0`, `f+0x2D2 = 0x2A2538() rem 60` (signed).
2. act 0xF → `0x1A7228(f)`, else `0x1A7180(f, 0xA)`. `0x1B2208(f, act)`. `0x1B1188(f, 1)` for act 2, 3,
   4, 0x12, 0x16, 0x18, else `0x1B1188(f, 0)`.
3. r = `0x2A2538()`. Saved now: the position words `f+0xE00`, `f+0xE08`, the yaws `f+0xE`, `f+0x7E`.
   `f+0x2D0 = 0`, `f+0x2E2 = r` (16-bit), `f+0xB8 = f+0x5C = f+0x58 = u32 f+0x54`.
4. `0x1B2378(f, 1)`, `0x19B0D8(f, act)`, `0x19E700(f)`; `0x19F200(f)` when `f+0x19D == 0` and act is not
   4, 5 or 0x10; `0x1A16F8(f, o)` (act 0xF: between `0x2AE618 = 1` and `= 0`); `0x19E700(f)`.
5. The saved x goes to `f+0x0`, `f+0x14`, `f+0xE00`, z to `f+0x8`, `f+0x1C`, `f+0xE08`. The saved yaws go
   back when act is 7, 8 or 0x15, or `1 ≤ f+0x4C ≤ 7`. `0x1A7F58(f)`. `f+0xDA8` = s ? 100 : −100.
6. `0x199D88`: `f+0x650/658/654 = 0`, `f+0x630` and the six 16-byte slots at `f+0x5B0` = the 16 bytes at
   `f+0xE00`, `f+0x6B0/6B8/6B4 = 0`, `0x1BF2A8(f)`, `0x1BF2F0`: `f+0x538..540` = position (ported:
   `copy_e00_to_538`, diff test `copy_e00_to_538`).
7. `f+0x4C == 0` → `0x1988C8(f)`; else `f+0x6BC = f+0x6C0 = 0x500000`.
8. Clears: bytes 0x172, 0x173, 0x175, 0x176, 0x179, 0x17E, 0x180, 0x181, 0x183, 0x184, 0x186, 0x191;
   `f+0x148 = −1`; halves 0x15A, 0x158; for act 2, 3, 4, 0x16, 0x17, 0x18 also halves 0x2DE, 0x90, 0x92;
   then half 0x2C6, halves 0x2AC–0x2B0, 0x2BC–0x2CE, 0x2D6–0x2E0, 0x2E4, 0x2E6, 0x27E, 0x286, 0x288, 0x28A,
   0x298, 0x29A; bytes 0x26F, 0x270, 0x271–0x276, 0x27C, 0x27D, 0x25A, 0x25B, 0x256, 0x257, 0x264, 0x261,
   0x26C, 0x26D, 0x265, 0x277–0x279, 0x27B, 0x198, 0x199, 0x19C, 0x1A0; words 0x2EC, 0x2F0, 0x2FC, 0x300,
   0x314, 0xE7C–0xE94 (step 4, not 0xE90); `f+0x19B = 1`.
9. `0x1A59E0`: bytes 0x254, 0x255, 0x258, 0x259 = 0; two 0x30-byte hit slots at `f+0x544`: word 0 = f,
   halves 0x24/0x26 and bytes 0x28–0x2F = 0 (ported: `fighter_reset_hit_slots`, diff test
   `fighter_reset_hit_slots`). `f+0x5A4 = f+0x544`. `0x1AEB38(f)`. `0x1B0CB0`: `f+0x630` =
   the 16 bytes at `f+0xE00`, `f+0x674/678/67C` = `f+0x0/4/8` (ported: `fighter_copy_e00_630_pos_674`,
   diff test `fighter_copy_e00_630_pos_674`). `0x1B9478`: `f+0x292 = 0`, `f+0x208 = 0`,
   bytes 0x280–0x285 and 0x277 = 0.
10. `f+0x1A1 = 1`; then with `f+0x19D == 1`: `f+0x1A1` = (`G == 7`, `u32@0x2AF1F8 == 0` and `u32@0x2AF248`
    is 5 or 10) (`0x1AC3F8`); with `f+0x19D == 4` or act 0x15: `f+0x1A1 = 0`.

## 8. Status

- Ported: `0x1BB580`, `0x1BB5A8`, `0x1BB5E8`, `0x1BB628`, `0x1BB6D0`, `0x1BC808`, `0x1BCB08`, `0x1BCC18`,
  `0x1BBC70`, `0x1BBE70`, `0x1BBB28`, `0x1BBC08`, `0x1973E8` (with `0x1972C0`, `0x197328`), `0x26ACA8`,
  `0x1F0F50`, the tick `0x1BE1D0` (part 1); `0x1BC2A8`, `0x1BC4A0`, `0x1BC660`, `0x1BC888`, `0x1BCC38`,
  `0x1BE540`, `0x1989C0`, `0x199D08` (part 2). In `core/fight/round.cpp`; diff tests `fight_round_tick`,
  `fight_round_end`, `fight_round_states`.
- Part 3: every state handler 9–0x1E, `0x1BB840`, `0x1988C8`, `0x19C890`, `0x19ABB0`, `0x19B260`,
  `0x25C068`; diff test `fight_round_later`. The text helpers `0x1BB7B0`/`0x1BB9F0` stay outside calls.
- Part 4: `0x198DD0`, `0x199E08`, `0x199C78` and their small leaves (`0x19B030`, `0x1BF2A8`, `0x1BF2F0`,
  `0x199D88`, `0x1A4CD0`, `0x1B0E78`, `0x1A59E0`, `0x1B0CB0`, `0x1B9478`, `0x1AC3F8`, the getters), in
  `core/fight/round_actions.cpp`; diff test `fight_round_action`, and every round test now runs them
  instead of a stub. Job 7 is complete: the round flow runs ported code down to the presentation, camera,
  sound and per-fighter subsystems, which stay outside calls.
