# Move transitions — queueing the next move each frame (J4)

How a fighter decides which move comes next. Each frame, the contact phase **queues** at most one move per
fighter (`fighter+0x334` and friends). The next frame's movement phase **picks it up** and makes it the
current move (`fighter+0xc0`). This file covers the queueing chain and the pickup gate. The requirement lists
and the per-entry walk are in `requirements.md`. Vocabulary follows `frame_data.md`.

All facts come from reading the raw disassembly (`build/re/disasm.s`), with every branch target computed and
the delay slots taken into account. **Verified** means read at the addresses given. **Replay** means it was also
observed in a whole-frame replay (method: `frame_data.md` "How it was measured"; runs listed in §10).
**Inferred** marks meanings that are guessed from use.

Field names used below:

| Field | Meaning |
|---|---|
| `+0x94` (s16) | current frame of the current move (starts at 1) |
| `+0xc0` / `+0xbc` | current move record (stride 0x34, `frame_data.md`) / the record the motion plays |
| `+0x54` / `+0xb8` | own moveset header / **context header**: the header the fighter's moves are looked up in (an attacker's header while the fighter is in a reaction) |
| `+0x58` | header used while walking a transition list (sub-lists `+0x10c`, command sequences `+0x12c`, `requirements.md` §1/§4) |
| `+0x5c` | snapshot of `+0xb8`, taken at the start of the queue step (§2) |
| `+0x60` / `+0x68` | opponent pointers (`+0x68` = the stored opponent of `frame_data.md` "Facing") |
| `+0x14a` (s16) | **clock direction**: > 0 forward, < 0 backward (§7) |
| `+0x148` (s16) | **hold counter** (§7) |
| queue: `+0x328` (u16) | queued move id |
| queue: `+0x334` (ptr) | queued move record (non-zero = something is queued) |
| queue: `+0x322` (s16) | **switch frame**: the frame of the *current* move at which the queued move takes over (§6) |
| queue: `+0x324` (u16) | reaction class of the transition (`fn @ 0x1A0B68`), its `& 0x3c00` picks the start-frame rule (§6) |
| queue: `+0x330..+0x333` (u8) | bits 14, 15, 16, 17 of the entry's `+0x0c` flags |
| queue: `+0x32a` (u16) | 1 = the target id is in the fighter's own moveset (pickup sets `+0xb8 = +0x54`) |
| queue: `+0x178` (u8) | **kind** of the queued move: 1 reaction, 2 fired entry, 3 look-ahead, 4 end of move (§4) |
| `+0x199` (u8) | bit 30 of the current record's `+0x28` flags, latched by kinds 3 and 4 |
| `+0x278` / `+0x279` (u8) | walk flags, cleared on every entry of `0x1A1BF8` (§4) |

## 1. Call graph and place in the frame (verified, `build/re/callgraph.tsv`)

The chain runs top-down from the queue step to the list walk:

```
contact phase fn 0x19A7B0 ─ fn 0x1A67B0 ─┐
fn 0x199C28 ─────────────── fn 0x1A6918 ─┴─ fn 0x1A6348 (per fighter) ─ fn 0x1A1BF8 ─ fn 0x1A04C0
fn 0x199E08 ─────────────── fn 0x1A16F8 (fighter setup) ─────────────────── fn 0x1A1BF8
movement phase fn 0x19A460 ─ fn 0x1A6990 ─ fn 0x1A25A8 (pickup, next frame)
```

- `fn @ 0x1A04C0` has one caller, `0x1A1BF8`, which calls it twice: the main walk (`0x1A1C58`) and the
  look-ahead walk (`0x1A1F5C`).
- `fn @ 0x1A1BF8` is called from `0x1A16F8` (once) and from `0x1A6348` (five sites: `0x1A650C`, `0x1A65B8`,
  `0x1A6678`, `0x1A66BC`, `0x1A66D4`).
- `fn @ 0x1A6348` is called by `0x1A67B0` (the contact phase, last group, `frame_data.md` "Where in the
  frame") and by `0x1A6918` (called from `0x199C28`, whose only caller is `0x1FD1E0`; when that runs is not
  traced).
- `fn @ 0x1A16F8` is called from `0x199E08` (callers `0x198DD0`, `0x19A248`, `0x1BA508`: the fighter state
  machine entry of `main_loop.md`; **inferred**: putting a fighter into its first move).

So a move fired in frame N's contact phase becomes the current move in frame N+1's movement phase. **Replay:**
a press at frame 8 is queued at the end of frame 8, and frame 9 shows the new record at `+0x94 = 1` (run `cr2`).

## 2. The drivers — `fn @ 0x1A67B0()` and `fn @ 0x1A6918()` (verified)

`0x1A67B0`:

1. `n` = fighter count (`fn @ 0x1B9DF8`). `P0 = u32@0x2A9420`, `P1 = u32@0x2A9424`. Roster fighter `i` =
   `fn @ 0x1B9E08(i)`, which is `u32@0x2A9420 + (i+2)·4`, stride 0xf20.
2. Special mode: if `u32@0x2DFBBC` is `0x2DFC44` or `0x2DFC84` (the same test as `fn @ 0x1847D0` in
   `move_setup.md`), skip to step 5.
3. Snapshots, for P0, P1 and then each roster fighter: `+0x96 = +0x94`. Then, for the same fighters in the same
   order: `+0x5c = +0xb8`. All snapshots are taken before any fighter is processed. As a result, a defender
   that adopts its attacker's `+0x5c` (§3 step 2) gets the attacker's header **as it was at the start of the
   step**, whichever fighter goes first.
4. If `u32@0x35601C & 1` (the frame counter is odd): `0x1A6348(P0)` then `0x1A6348(P1)`. Otherwise P1
   first. The order alternates every frame.
5. `0x1A6348(roster[i])` for `i = 0 .. n−1`.

`0x1A6918` does only steps 3 and 5 for the roster, one fighter at a time: `+0x96 = +0x94`,
`+0x5c = +0xb8`, then `0x1A6348`. It skips P0/P1 and has no ordering rule.

## 3. Per fighter — `fn @ 0x1A6348(F)` (verified, `0x1A6348..0x1A67AC`)

One argument. `hdr0` = `F+0xb8` at entry.

1. `F+0x26d = F+0x26c`, then `F+0x26c = 0`. That field is set by effects 0x22..0x24, `requirements.md` §5.1,
   so it lasts one frame.
2. **Hit taken** (`F+0x254 ≠ 0`; **inferred**: set when a hit on F was registered this frame):
   - `A = u32(u32(F+0x5a4) + 0)`, which is the attacker (**inferred**). Then `facing_update(F, A)`
     (`fn @ 0x1A54A0`).
   - Header: if `F+0x255 ≠ 0`, `F+0xb8` = `+0x54` of P0 when `P0+0x19d == 0` (pad-driven), else of P1.
     Otherwise `F+0xb8 = A+0x5c` (the attacker's snapshot, §2).
   - Switch on `u8 A+0x180`:
     - 1: `F+0xb8 = hdr0` again, no reaction.
     - 0: react.
     - 2: react unless `F+0x261 ≠ 0` or `F+0xc8 & 4`.
     - Any other value: nothing, and the header stays changed.
   - React: `reaction_pick(F, A)` (`fn @ 0x1A21D0`, `frame_data.md`), which queues kind 1. Then
     `F+0x140 = A+0x140` (pose pointer), `F+0x178 = 1`, and `F+0x180 = 1` when `(s16)F+0x14c > 0`.
     **Replay:** kind-1 queues have `+0x322` = the current frame (runs `g0`, `blk`, `cr2`).
3. Opponent `O = F+0x68` when `fn @ 0x25C028()` is non-zero (mode 9 with sub-state 4, `move_setup.md`),
   else `O = F+0x60`. Then `facing_update(F, O)`.
4. If `F+0x334 ≠ 0` (a reaction was just queued), go to step 7.
5. **Transition walk.** Which branch runs depends on `fn @ 0x25C028()`; call its result `M`.
   - `M == 0`, or `M ≠ 0` without the conditions below: `F+0xb8 = hdr0`, then `0x1A1BF8(F, O)` (site
     `0x1A66D4`). This is the ordinary fight path: a reaction header is dropped before the fighter's own
     transitions are walked.
   - `M ≠ 0`, `F+0x4c == 0`, `F+0x19d == 1` (CPU), `F+0x180 == 1` and `(s16)F+0x14c == 0`: the header is
     **not** restored. Then `0x1A1BF8(F, O)` (`0x1A6678`), and if nothing was queued and `F+0x6bc > 0`, a
     second `0x1A1BF8(F, O)` (`0x1A66BC`). If a move was queued with class type `0x1800` (throw):
     `O+0x68 = F` and `demo_throw_link(O, F)` (`fn @ 0x1B2B40`). When `F+0x6bc ≤ 0`, the walk runs only once.
   - `M ≠ 0`, `F+0x4c == 0`, `F+0x19d == 0` (pad), `F+0x180 == 1` and `(s16)F+0x14c == 0`: the
     target-scan variant of step 6.
6. **Target scan** (only for the last case of step 5):
   - `F+0xb8 = hdr0`.
   - `G = u32@(0x2A9420 + 4·(u16 F+0x3e + 1))`. If `G+0x19b ≠ 0`, first try G:
     - save `F+0x68`, set `F+0x68 = G`, `facing_update(F, G)`, `0x1A1BF8(F, G)` (`0x1A650C`).
     - Nothing queued: `F+0x68` is restored.
     - Queued with class type `0x1800`: `O = G`, `F+0x68 = G`, `demo_throw_link(F, G)`.
     - Queued with another type: `F+0x68` stays G.
   - If still nothing is queued, save `F+0x68` and scan the roster. For each fighter `R` with `R+0x4c == 6`:
     set `F+0x68 = R`, run `facing_update(F, R)`, skip R if `R+0x6bc ≤ 0`, else run `0x1A1BF8(F, R)`
     (`0x1A65B8`). The scan stops at the first R that queues a move; when that move has class type
     `0x1800`, R becomes `O` and stays in `F+0x68`.
   - After the scan: if a throw was found, `demo_throw_link(F, F+0x68)`. Otherwise `F+0x68` is restored and
     `facing_update` runs again with it.
   - If nothing is queued after all this, `0x1A1BF8(F, O)` (`0x1A66BC`).
7. **Tail.**
   - If `F+0x6bc == 0` exactly (health 0) and `F+0x257 ≠ 0`: let `r = record(F+0x328)` (`fn @ 0x1A0250`).
     When `r+0x28 & 0x800` is clear, and either `r+0x10` is 0x8001 or 0x8002, or (`r+0x04 & 4` is clear
     and `r+0x1d == 0`), call `reaction_whiff(F, O)` (`fn @ 0x1A18C8`, queues move 0x8019) and set
     `F+0x180 = 1`.
   - Then, if `F+0x324 & 0x3c00 == 0x1800`, the two fighters are linked: `F+0x64 = O`, `O+0x64 = F`,
     `O+0x19c = 1`, `F+0x19c = 1`. `0x1A6990` uses this link (§6).

## 4. The walk and its result — `fn @ 0x1A1BF8(F, O)` (verified, `0x1A1BF8..0x1A21D0`; replay)

1. `F+0x278 = 0`, `F+0x279 = 0`.
2. Return if `F+0x334 ≠ 0` (already queued) or `(s16)F+0x2d0 ≥ 0x1A`.
3. `F+0x58 = F+0xb8`. Then `e = 0x1A04C0(u32(F+0xc0)+0x0c, (s16)F+0x94, F, O)`: the current record's
   transition list at the current frame (§5).
4. If `u32@0x3577D8 ≠ 0` (no examined entry still had its window open or ahead, `requirements.md` §5), call
   `pose_eval(F, 0)` (`fn @ 0x1B2438`, site `0x1A1C70`).
5. If `u32@0x3577DC == 0`, set `F+0x278 = 1`.
6. If `e` is not the end entry (`u16 e+0x00 ≠ 0x8000`): queue **kind 2**, see "Kind 2" below.
7. Otherwise `e` is the end entry. Let `start = u8 e+0x10`, `end = u8 e+0x11`, `f = (s16)F+0x94`,
   `H = (s16)F+0x14a`.
   - **Look-ahead** when `H > 0` and either `start ≤ f ≤ end`, or `start − 5 ≤ f < start` with a newly pressed
     button (`F+0x6ca & 0xF ≠ 0`, `requirements.md` §4.1). See "Kind 3" below. If the look-ahead finds
     nothing, continue with the end-of-move check.
   - **End-of-move check** in every other case: let `len = u8 (F+0xc0)+0x1c`. If `len < f + H` or
     `f + H ≤ 0`, queue **kind 4**, see below. Otherwise return with nothing queued.

**Kind 2 — an entry fired** (stores in this order):

| Field | Value |
|---|---|
| `+0x328` | `e+0x08` |
| `+0x334` | `record(e+0x08)` (`0x1A0250`) |
| `+0x322` | `e+0x12` when `H ≥ 0`, else `e+0x11`. Then, if that is 0xff: the current record's length (`(F+0xc0)+0x1c`) |
| `+0x324` | `0x1A0B68(F, e+0x0c & 0x3fff)` |
| `+0x331`, `+0x330`, `+0x332` | bits 15, 14, 16 of `e+0x0c` |
| `+0x178` | 2 |
| `+0x333` | bit 17 of `e+0x0c` |
| `+0x32a` | `e+0x08 >> 15` |

The entry's effects already ran inside `0x1A04C0` (`requirements.md` §5 step 5). **Replay:** LP from idle
gave `+0x328 = 0x10A`, `+0x322 = 1`, `+0x324 = 0x104`, `+0x178 = 2` (runs `blk`, `la`). A crouch transition
queued at frame 10 with `+0x322 = 10` (class `0x46A`) and was picked up in the next frame at start frame **11**:
class type 0x400 continues at `f + 1` (§6 table; run `cr3`, frames 11–12).

**Kind 3 — look-ahead** (`0x1A1DD4..0x1A20C8`): "would the move after this one already react to the input?"

1. `F+0x279 = 1`, `F+0x278 = 1`.
2. `T = record(e+0x08)`. `list2 = u32 T+0x0c` is the follow-up move's transition list.
3. **Turn the fighter temporarily.** Let `R = F+0xc0` be the current record.
   - Save `F+0x7e` (u16) and the float `F+0x20`.
   - `F+0x7e −= u16 R+0x12`.
   - `a = (s16)R+0x12`. The game takes the remainder by 65535 first, which changes no s16 value.
     `d = ((a + a)·π) / 65535` in single precision, then `wrap(d)`.
   - `F+0x20 = wrap(F+0x20 − d)`.
   - If `e+0x0c & 0x8000`: `F+0x7e += 0x7FFF` (not 0x8000), `F+0x20 = wrap(F+0x20 + π)`.
   - `wrap(x)` applies one step only: `x − 2π` if `x > π`, else `x + 2π` if `x < −π`. The constants are the
     floats at `0x354BCC` (π) and `0x354BD0` (65535.0), then alternating 2π/−π/2π/π up to `0x354BFC`.
4. `facing_update(F, O)`.
5. `own = (e+0x08 & 0x8000) ≠ 0`. `F+0x58 = own ? F+0x54 : F+0xb8`.
6. `fn @ 0x1B4C50(1, e)`: sets `u32@0x3560CC = 1` (look-ahead flag) and `u32@0x3560D0 = e` (ported:
   `flow_set_look_ahead`, diff test `flow_set_look_ahead`). Requirement
   id 0x6d reads both (`requirements.md` §3.4).
7. `e2 = 0x1A04C0(list2, 1, F, O)`: the follow-up's list at **frame 1**. The globals `0x3577D8/DC` it sets
   are not read afterwards.
8. `0x1B4C50(0, e)`. Restore `F+0x7e` and `F+0x20`, then `facing_update(F, O)`.
9. `pose_eval(F, 0)` (site `0x1A1F8C`), then `fn @ 0x1B2378(F)`: **pose ring reset** (`F+0xd84 = 0` and
   the sixteen u16 at `F+0xd88` zeroed). Both run whether or not the look-ahead found something.
10. If `e2` is the end entry, go to the end-of-move check. Otherwise queue:

| Field | Value (in order) |
|---|---|
| `+0x328` | `e2+0x08` |
| effects | `fn @ 0x1A0448(e2, F, O)` then `0x1A0448(e, F, O)`: the follow-up entry's effects first, then the end entry's (phase 1 then 0 for each pair, `requirements.md` §5) |
| `+0x334` | `own ? moveset_record_alt(F, +0x328)` (`0x1A0308`, always the own header) `: record(F, +0x328)` |
| `+0x322` | `e+0x10`: the **end entry's** window start |
| `+0x324` | `c = 0x1A0B68(F, e2+0x0c & 0x3fff)`. Then, if `e2`'s type (`+0x0c & 0x3c00`) is 0x400 or 0x800 **and** `e`'s type is 0x800: `+0x324 = (c & 0x3ff) + 0x800` (bits 10–13 replaced by type 0x800) |
| `+0x331` | bit 15 of `e+0x0c` **xor** bit 15 of `e2+0x0c` |
| `+0x330`, `+0x332`, `+0x333` | bits 14, 16, 17 of `e+0x0c` |
| `+0x32a` | `own` |
| `+0x178` | 3 |
| `+0x199` | bit 30 of `u32 (F+0xc0)+0x28` |

**Replay** (runs `la`, `lb`, `lc`). P0's LP `0x135E438` (length 37) has an end entry targeting the stance
0x8001 with window 26..255.
- At frames 26–28 with no press, `+0x278 = +0x279 = 1`; at frame 25 they are 0.
- An LP press at frame 28 queued kind 3: `+0x328 = 0x10A`, `+0x334 = 0x135E438`, `+0x322 = 26`,
  `+0x32a = 1`, `+0x324 = 0x104`.
- A press at frame 22 (inside `start − 5`) queued the same and **stayed queued** through frames 22–26. The
  switch happened at frame 26.
- A press at frame 20 was ignored.

**Kind 4 — end of move** (`0x1A20D8..0x1A21A4`):

| Field | Value (in order) |
|---|---|
| `+0x322` | `f` (the current frame, so the pickup gate passes at once) |
| `+0x328` | `e+0x08` |
| effects | `0x1A0448(e, F, O)` |
| `+0x334` | `record(F, +0x328)` |
| `+0x324` | `0x1A0B68(F, e+0x0c & 0x3fff)` |
| `+0x331`, `+0x330`, `+0x332`, `+0x333` | bits 15, 14, 16, 17 of `e+0x0c` |
| `+0x178` | 4 |
| `+0x199` | bit 30 of `u32 (F+0xc0)+0x28` |
| `+0x32a` | `e+0x08 >> 15` |

**Replay:** P0 at frame 32 of the 32-frame crouch `0x1368858` with `H = 1` queued kind 4: `+0x328 = 0x433`,
`+0x322 = 32` (run `cr`, frame 33).

## 5. Entry to the list walk — `fn @ 0x1A04C0(list, frame, F, O)` (verified)

| Argument | Main walk (`0x1A1C58`) | Look-ahead (`0x1A1F5C`) |
|---|---|---|
| `list` | `u32 (F+0xc0)+0x0c`, the current record's list | the follow-up record's `+0x0c` |
| `frame` | `(s16)F+0x94` | 1 |
| context `F+0x58` | `F+0xb8` | `F+0x54` if the end entry's target has bit 15, else `F+0xb8` |

The list layout (0x14-byte entries), the window test, the per-entry gates and requirement lists, the effects
and the return value are in `requirements.md` §1–§5. `0x1A04C0` reaches requirement lists only through the
`+0x04` pointer of each entry. Sub-lists (`0x8003`) and command sequences go through `F+0x58`. That is why
`0x1A1BF8` sets `F+0x58` before every walk.

## 6. Pickup — `fn @ 0x1A6990()` and the head and tail of `fn @ 0x1A25A8(F, O)` (verified; replay)

`0x1A6990`, once per frame in the movement phase:

1. If `u32@0x3560A0 ≠ 0`: clear it and return (one frame skipped). The setter of `0x3560A0`,
   `0x1A6988`, is ported: `pickup_skip_set`, diff test `pickup_skip_set`.
2. Over the fighter array `u32@0x2A9420 + 4i`, with `i` from 0 (or 2 in the special mode of §2) to
   `count + 2`: collect the fighters with a queued move (`+0x334 ≠ 0`), `(s16)+0x94 ≥ (s16)+0x322`, and
   class type `+0x324 & 0x3c00 == 0x1800`.
3. If any were collected, take `T = list[u32@0x35601C % count]` (unsigned). Let `P = T+0x64` (the partner
   linked in §3 step 7). Run `fn @ 0x1A1820(P, T)` (§6.1), then `0x1A25A8(P, T)`, then `0x1A25A8(T, P)`.
4. For every fighter in the array, **always from index 0** (also in the special mode) up to `count + 2`,
   other than T and P: `0x1A25A8(fighter, fighter+0x60)`. With nothing collected, T = P = 0, so only null
   entries would be skipped.

Details (verified, raw code `0x1A6990..0x1A6B1C`, diff test `fight_pickup_phase`):
- the fighter count is read **before** the skip test of step 1;
- both loop bounds are signed compares against `count + 2`;
- the collect tests are in the order `+0x334`, then `(s16)+0x94 < (s16)+0x322` (skip), then the class type;
- the collected list lives in a 100-word stack buffer; the array entries are re-read on every iteration.

### 6.1 Throw pickup — `fn @ 0x1A1820(P, T)` (verified, `0x1A1820..0x1A18C4`, diff test `fight_throw_pickup`)

`T` is the thrower whose queued move is a throw (class type 0x1800), `P` its partner.

1. `P+0xb8 = T+0x54` when `(u16)T+0x32a ≠ 0`, else `T+0x5c`.
2. `e = fn @ 0x1A4298(T, P, T+0x334)` (the hit-condition walk of `frame_data.md` "Damage", attacker T,
   defender P). The partner's reaction id is the u16 at `(e+8)+0x34` (the first id of the reaction block).
3. `P+0x328 = id`, `P+0x334 = record(P, id)` (`fn @ 0x1A0250`), `P+0x322 = 1`, `P+0x94 = 1`.
4. `P+0x324 = fn @ 0x1A0B68(P, 0x1ED6)` (reaction class, read with the new `+0x334`).
5. `P+0x331 = T+0x331`, then `T+0x331 = 0`; `P+0x32a = 0` (u16), `P+0x330 = P+0x332 = P+0x333 = 0`.

The pickup then runs on both (step 3 above), so the partner takes its reaction in the same frame as the
thrower.

The pickup gate at the head of `0x1A25A8`:
- When mode `F+0x4c` is 1..7 and `fn @ 0x1B9E50(F) ≠ 0` (the fighter is out of the camera view, `view_probe.md`), return.
- Otherwise, with `H = (s16)F+0x14a` and `f = (s16)F+0x94`, the queued move is **taken** when
  `F+0x334 ≠ 0` and:
  - `H > 0`: `f ≥ (s16)F+0x322` or `f ≥ u8 (F+0xc0)+0x1c` (the current move ended);
  - `H == 0`: always;
  - `H < 0`: `f ≤ (s16)F+0x322` or `f ≤ 0`.
- When nothing is taken, the routine only steps the clock (§7) and returns.

So **`+0x322` is a frame of the move being left**, not the start frame of the new move. For kind 2 it is the
entry's `+0x12`: a move pressed early in a window still waits for that frame. The `+0x11` value applies when
the clock runs backwards.

Start frame of the new move: after `pose_eval(F, F+0x334)` (site `0x1A2CFC`; the code between `0x1A280C` and
there was not traced) and `F+0xb8 = F+0x54` when `F+0x32a ≠ 0`, the class type picks it. `f` is the frame in
the old move and `len` the new record's `+0x1c`. Every row also sets `+0xbc` to the new record and `+0xa0` to
the start frame.

| `+0x324 & 0x3c00` | Start frame `+0x94` | Also |
|---|---|---|
| 0x0000 | 1 | `+0x14c = 0` |
| 0x0400 | `f + 1` if `reaction_exit_ok(F)` (`0x1A0AD0`), else 1; then capped at `len` (**replay**: 10 → 11, run `cr3`) | `+0x14c = 0` |
| 0x0800 | from `+0x326` (set by effects 0x5d..0x68), `lo = +0x326 & 0xff`: bit 0x1000 → `f + lo`; 0x2000 → `f − lo`; 0x4000 → `+0x9c + lo`; 0x8000 → `+0x9c − lo` (tested in that order); none → `+0x326`. Then, if above `len`: the signed remainder by `len` | `+0x14c = 0` |
| 0x0C00 | `len` | **`+0x14a = −1`**, `+0x14c = 0` |
| 0x1000 | `f − 1`, at least 1 | **`+0x14a = −1`**, `+0x14c = 0` |
| 0x1400 | `f + 1`, capped at `len` | `+0x17f = 1` |
| 0x1800 | 1 | |
| 0x1C00 | 1 | when `(s16)+0x14c ≥ 0`: `+0x186 = 1` if (`(F+0xc0)+0x18 ≠ 0` and `f < (F+0xc0)+0x30`) or `(s16)O+0x2c8 ≠ 0`, else 0 |
| 0x2000 | 1 | `+0x14c = 0`, `+0x181 = 1`, `+0x15a += 1`, `+0x2c2 = move_clock(F)`, then `fn @ 0x1B1550(F)` (`move_setup.md`) |
| other | handled by the common code after `0x1A3000` (not traced) | |

Before that dispatch (`0x1A280C..`): `+0x322 = 1` when `+0x178 == 3`, `+0x318` = the old frame, `+0x31a` =
the old `+0x15c`, `+0x31c = +0x333`, **`+0x148 = −1`**, **`+0x14a = 1`**, `+0xcc = 0x1000`, and a long list
of byte resets (not listed here; they belong to the `0x1A25A8` spec).

Tail of the pickup (`0x1A40E0..0x1A4184`), in order:
- `+0xc0` = the queued record; `+0x15c = +0x328` (current move id); `+0x334 = 0`; `+0x328 = 0`.
- Then `+0x324`, `+0x330..+0x333`, `+0x199`, `+0x32a` are zeroed.
- Finally `+0x322 = 0x100` if `+0x14a > 0`, else 0. That value is out of reach, so a stale gate never fires.

**Replay:** after every pickup, `+0x334 = 0`, `+0x328 = 0`, `+0x322 = 256` (all runs).

## 7. The clock counters `+0x148` / `+0x14a` (verified; meanings inferred)

Writers of either field in the program (searched over `build/re/disasm.s`):
- `0x199E08` (`+0x148 = −1`);
- `0x1A16F8` (`+0x14a = 1`);
- `0x1A25A8` (`+0x148 = −1` and `+0x14a = 1` at pickup, `+0x14a = −1` for types 0xC00/0x1000,
  `+0x148 −= 1` while holding);
- `0x1B1550` (`+0x148 = 255`);
- requirement effect 0x4b (`+0x148 = p`).

No requirement effect writes `+0x14a`.

**`+0x14a`, clock direction.**
- Read by the kind-2 switch frame (`+0x12` vs `+0x11`), by the look-ahead (only when > 0) and by the
  end-of-move check `len < f + H` or `f + H ≤ 0` (with `H = −1` that triggers at frame 1).
- Read by the pickup gate (§6) and by condition 0x6d.
- Read by the clock step: when no pickup happens, `0x1A25A8` advances the fixed-point clock `+0xac` by the
  speed `+0xcc` (0x1000 = one frame per frame, set at pickup; effects 0x6a/0x6b set or add to it). Before
  adding, it forces the speed to +1 when `H > 0` and the speed is ≤ 0, and to −1 when `H ≤ 0` and the speed is
  0. Then `+0x94 = +0xac >> 12` (rounded toward zero), clamped to `[1, len]`, and the float `+0xa4` gets the
  fractional frame.

**`+0x148`, hold counter.** In the same clock step, after the `+0xb0/+0xb4` accumulators are updated: when
`+0x148 > 0` and `+0x94` equals the current record's `+0x1f`, the clock does not advance. Instead
`+0x148 −= 1`, `+0x98` gets the frame, and the routine returns. So a record with a `+0x1f` frame stops on it
for `+0x148` frames. 255 comes from the launch arc (`0x1B1550`), −1 means off.

## 8. Fighter setup — `fn @ 0x1A16F8(F, O)` (verified)

1. `F+0x19b = 0`.
2. `F+0x328 = fn @ 0x1A0360(F, 0)` (the default move id).
3. An override of that id: when `u32@0x2AE618 ≠ 0` (`fn @ 0x1AA0E0`, ported: `flow_get_2ae618`, diff
   test `flow_get_2ae618`), `u32@0x2AE61C == 0` (`fn @ 0x1AA100`, ported: `flow_get_2ae61c`, diff
   test `flow_get_2ae61c`)
   and `u32@0x2AE620 == F` (`fn @ 0x1AA360`), `fn @ 0x1AA3C0(F)` reads `c = u16@0x2AE610` (`fn @ 0x1AA170`)
   and, for `c` = 2..7, sets `F+0x328` to `0x8004, 0x1DC, 0x1FB, 0x220, 0x20A, 0x231` (jump table at
   `0x30A310`). Any other `c` leaves `+0x328` alone. The default id is stored as a u16 and re-read as one,
   so only its low 16 bits survive.
4. `r = record(F, F+0x328)`. Set `+0x334 = r`, `+0x322 = 1`, `+0xc0 = +0xbc = r`, `+0x94 = 1`.
5. `+0x324 = 0x1A0B68(F, u32@0x2A8BF8 == 9 ? 0x40 : 0x80)`.
6. `+0x331 = +0x330 = +0x333 = 0`, `+0x32a = 0`, `+0x199 = 0`, `+0x14a = 1`, `+0x332 = 1`.
7. `0x1A25A8(F, O)` (the pickup runs immediately), then `0x1A1BF8(F, F+0x60)`.
8. When mode `F+0x4c` is 0 or ≥ 8 (unsigned), the pair is linked as in §3 step 7, in this order:
   `F+0x64 = O`, `O+0x19c = 1`, `O+0x64 = F`, `F+0x19c = 1`.

Notes (verified, raw code `0x1A16F8..0x1A181C`, diff test `fight_fighter_setup`): step 2 is `fn @ 0x1A0360(F, 0)`,
the first word of the own header's indirection table (`F+0x54` + 0x14); step 4's record comes from
`fn @ 0x1A0250`; step 7's `O` for `0x1A1BF8` is `F+0x60` read after the pickup, not the argument.

## 9. Pose evaluator call sites (verified; `pose_eval` = `t4r::fight::pose_eval`, `core/fight/pose.cpp`)

| Site | Caller | Arguments | When |
|---|---|---|---|
| `0x1A1C70` | `0x1A1BF8` | `(F, 0)` | after the main walk, when `u32@0x3577D8 ≠ 0` |
| `0x1A1F8C` | `0x1A1BF8` | `(F, 0)` | after every look-ahead, once the facing is restored; followed by the pose ring reset `0x1B2378(F)` |
| `0x1A2CFC` | `0x1A25A8` | `(F, F+0x334)` | on pickup, before the start-frame dispatch |
| `0x1C2660` | `0x1C1240` | `(F, record(p))` | requirement effect 0xa4 |

With `src = 0` the evaluator pushes id 0 into the ring (`frame_data.md` "Poses").

## 10. Replay runs (scratch, `build/rq/`, not in git)

All runs start from `mid_fight2` with P1 patched to pad input (`fighter+0x19d = 0`). The stub format is
`frame:p0/p1`, with raw pad words in hex (0x80 = LP, 0x40 = LK, 0x4000 = down).

| Run | Stub | Shows |
|---|---|---|
| `cr2` | `1:0/0x4000,8:0x40/0x4000,10:0/0x4000` | kind 2 (LK at frame 8), pickup next frame |
| `cr3` | `1:0x4000/0,2:0x4000/0x90,4:0x4000/0` | kind 2 with `+0x322 = 10` |
| `cr` | `1:0x4000/0,2:0x4000/0x60,4:0x4000/0` | kind 4 at the end of a 32-frame record |
| `blk`, `g0` | see `frame_data.md` | kind 1 (reactions) |
| `la` | `1:0x80/0,2:0/0,29:0x80/0,30:0/0` | kind 3 inside the window |
| `lb` | `1:0x80/0,2:0/0,23:0x80/0,24:0/0` | kind 3 buffered 4 frames early, waits for `+0x322` |
| `lc` | `1:0x80/0,2:0/0,21:0x80/0,22:0/0` | press 6 frames early: ignored |

## 11. Open

1. ~~The paths from `0x1A280C` to `0x1A2CF8` in the pickup, and the class types 0x2400..0x3C00 after
   `0x1A3000`.~~ Closed 2026-12-05: the whole routine is in `move_setup_step.md` (ported, diff-tested).
2. Meanings: `F+0x254`/`+0x255` (hit taken / take the human's header), `A+0x180` (0/1/2), `+0x257`,
   `+0x26c/+0x26d`, `+0x278/+0x279` consumers, the special mode `u32@0x2DFBBC`, and when `0x199C28` runs.
3. ~~`fn @ 0x1AA0E0/0x1AA100/0x1AA360/0x1AA3C0` in the setup (§8) and `fn @ 0x1A1820` in the throw pickup.~~ Done: §8 step 3 and §6.1.
4. The `0x1A1BF8` gate `(s16)+0x2d0 ≥ 0x1A`: `+0x2d0` is also the "keep scanning" counter of
   `requirements.md` §5 step 6; its writer is not traced.
