# Frame data: active frames, damage, reactions, hit and hurt boxes (J4)

Status: **first pass, 2026-12-03.** Facts recorded from the program (Ghidra, read only — rule 1) and from
whole-frame replays in the diffharness. Each fact is marked **verified** (with how), **inferred** or
**unknown**. Addresses are the original's; offsets are into the moveset record (stride 0x34,
`docs/formats/skeleton.md` §5.3) or into the fighter object (stride 0xf20, pointers at `0x002a9420/24`).

## How it was measured

Whole-frame replay (`docs/dev/DIFF_HARNESS.md`, "Running one whole game frame") from Angelo's
`mid_fight2` state (both fighters in looping idle-type moves), one main-loop iteration per run, chained
through `--dump`/`--load`, with P0's raw pad word injected through `--stub 221540=<p0>,<p1>` (scratch driver
`build/fd/chain2.py`). P0 presses a button on frames 2–4; P1 has no input.

| Button (raw pad) | P0 move record | len (+0x1c) | +0x30/+0x31 | P0 frame at hit detection | raw dmg | applied | P1 HP |
|---|---|---|---|---|---|---|---|
| Square 0x0080 (LP) | 0x135E438 | 37 | 8 / 8 | 8 | 5 | 4 | 165 → 161 |
| Triangle 0x0010 (RP) | 0x135E8E4 | 40 | 10 / 10 | 10 | 10 | 8 | 165 → 157 |
| Cross 0x0040 (LK) | 0x135EAB8 | 56 | 12 / 12 | 12 | 18 | 14 | 165 → 151 |

Control: with no input P1 stays in its loop record (0x13DB774) for the whole run. **Verified**, 3/3 moves.

The move starts the frame after the press (clock 1); the hit is **detected** in the frame where the
attacker's frame counter (fighter+0x94) equals record+0x30, and the defender's reaction record becomes
current one frame later (P1 enters 0x13D6870 at P0 frames 9 / 11 / 13).

## Where in the frame (verified, call stacks from `--watch`)

The per-frame fight update is **`fn @ 0x0019AA48`**, called by the mode-4 / sub-13 handler
`fn @ 0x001DFE80` (see `main_loop.md`). It runs `0x19A3E8`, `0x19A460`, `0x19A790`, `0x19A7B0`, then
returns `0x1BB590()`:

- `0x19A460` (movement phase), in order: `0x269248`, `0x19C1B0`, `0x216928`, `0x2164F0` ×2, `0x2165A8`,
  `0x1B4B40` (builds attacker hitboxes, `0x1B4340`), **`0x1A6990`** (applies queued moves: calls
  `fn @ 0x001A25A8(fighter, opponent)` for each fighter — move switch + motion clock step), `0x1A5720`,
  `0x1C2B08(0)`, `0x1A4CE8`, **`0x1B0C00`** (per-fighter frame bookkeeping, `0x1AF168`: active-hitbox count),
  `0x1BFB28`, `0x197EE0`, `0x220D00`.
- `0x19A7B0` (contact phase), in order: `0x1BA7A0`, `0x25B330(0)`, `0x1A4DE0`, `0x1C2B08(1)`, `0x1B0D68`,
  **`0x1B4BC8`** (builds defender hurtboxes, `0x1B4538`), `0x1AEC50`, [`0x1A57E0`], `0x242040`, `0x1A6B90`,
  **`0x1A6DC0`** (hitbox × hurtbox tests, `0x1A5A48` per attacker/defender pair), `0x1B0DF0`, `0x1A61F8`,
  `0x1A6C18`, **`0x1A6CA0`** (damage and hit condition, `0x1A5DA8` per fighter), `0x197E18`,
  **`0x1A67B0`** (per fighter `0x1A6348` → `0x1A21D0`: queue the reaction move), `0x226338`, `0x226370`.

So a hit found in frame N is turned into a queued move (fighter+0x334) in frame N's contact phase and
applied by `0x1A6990` in frame N+1's movement phase. **Verified** (writes to P1+0x334 and P1+0xbc caught
with `--watch` in consecutive frames).

## Record fields (moveset record, stride 0x34)

| Offset | Size | Meaning | Status |
|---|---|---|---|
| +0x00 | u32 | motion pointer | verified (§5.3) |
| +0x04 | u32 | move state flags, copied to fighter+0xC8 at move start; bits 0–2 = the levels this state can be hit at (tested against the attack mask below); bit 1 (2) selects the "crouch"-column reactions; bits 2, 9, 10 route reactions (see Reactions) | verified (copy and the `&7` test, code + values); meaning of individual bits inferred |
| +0x08 | u32 | attack flags; low u16 → attacker+0x154; **bits 0–2 = hit-level mask**: a hit needs `(attacker+0x154 & defender+0xC8 & 7) != 0` (bit 0 is forced on when defender+0x17f == 2) | verified (code; LP: 0x412 & 0x842 & 7 = 2) |
| +0x0c | ptr | **transition list**: 0x14-byte entries `{u16 dir, u16 btn, ptr requirements, u16 target id, u32 flags, u8 first, u8 last, u8 start, u8 no-input}` with sentinels 0x8000/0x8003/0x8004 — commands, cancels and follow-ups; layout and walk in [requirements.md](requirements.md) | verified (code + harness) |
| +0x10 | u16 | (unknown) | unknown |
| +0x12 | s16 | an angle the look-ahead walk turns the fighter by (`0x1A1BF8`, read) | read |
| +0x14 | u16 | move group id, compared by requirement ids 0x69/0x6a/0xb9/0xf0/0xf7 (requirements.md §3.3) | verified (code) |
| +0x18 | ptr | **hit-condition list** (below) | verified |
| +0x1c | u8 | motion length in frames | verified (§5.3) |
| +0x1d, +0x1e | u8 | a frame window `[+0x1d, +0x1e]` that sets fighter+0x261 while the fighter's frame is inside it. While set: no guard (`+0x156 = 0`), hits on the fighter take **80 %** damage (slot+0x2e) and its reactions bypass the table (`0x1B19B8`) | verified (code + replays below: P1's back-step `0x13DB948`, window 1..15, +0x261 = 1 on frames 1–15 and 0 from 16) |
| +0x20 | ptr | u16 list (values 0x6015, 0x700D, 0xFFFF…), zero on reaction moves | unknown |
| +0x24 | ptr | u32 pairs `{0x80xxyyyy, value}` ended by `{0, 0}` (event/property list) | inferred |
| +0x28 | u32 | flags (bit 0x40000 tested before multi-fighter hit checks) | unknown |
| +0x2c | 2 × {u8 bone, u8 flag} | **hitbox bones**. Bone < 0x6f: skeleton node (world point at node+0x70 + bone·0x90); 0x70/0x71: two special points (fighter+0x610/+0x620). An entry is used only if its flag byte is 0. The first byte equal to `'s'` (0x73) switches to a separate hitbox source (`0x2405E8`) | verified (code; LP bone 0x0C, RP 0x08, LK 0x14) |
| +0x30 | u8 | **first active frame** | verified (3/3 moves) |
| +0x31 | u8 | **last active frame**; on that frame, if nothing was hit, attacker+0x259 is set (whiff) | verified (window: code; 3/3 values) |
| +0x32, +0x33 | u8 | (LP: 0x00, 0x05) | unknown |

Startup in the usual fighting-game sense is therefore **+0x30 frames after the move starts** (the move
itself starts the frame after the input is read). Active frames are `+0x31 − +0x30 + 1`. Recovery is not a
stored number: the move lasts **+0x1c** frames unless a transition from the +0x0c list fires earlier: each entry has a frame
window `[+0x10, +0x11]` and a command; the first entry whose window, command and requirements pass starts its
target move (verified, [requirements.md](requirements.md) §5). "Actionable" therefore means: the frame from
which the current record's list has an input-driven entry whose window is open.

### Active hitbox count (verified, `0x1AF168`)

Each frame: fighter+0x26b = 0 if `frame < +0x30` or `frame > +0x31`; otherwise 1, or 2 when the second
bone pair (byte +0x2e) is non-zero. `0x1C0FB0` tests up to `min(fighter+0x26b, 4)` hitboxes.

## Damage (verified)

**Hit-condition list (record+0x18):** entries of 12 bytes `{ptr requirements, u32 damage, ptr reaction}`.
`fn @ 0x001A4298(attacker, defender, record)` walks it and takes the **first entry whose requirement list
passes** (ported: `core/fight/moveset.cpp` `move_hit_condition`, diff test `move_hit_condition`; the
requirement ids are evaluated through an injected callback since `0x1B5088` is not ported yet). A requirement list is a sequence of `{u16 id, u16 param}` ended by id **0x107**; each is evaluated
by `fn @ 0x001B5088` (an empty list — just 0x107 — always passes). While walking, id 0x18 sets
defender+0x32e and id 0xe9 sets defender+0x32c. The chosen entry's `damage & 0x3fff` goes to
attacker+0x152; its reaction pointer to defender+0x338. (LP: first entry `{0x1334000 → [0x107], 5,
0x133004C}`; the following entries carry 5, 8, 8, 10, … behind requirements 0x51, 0x62, 0x63, ….)

**Hit slots:** each defender has two at fighter+0x544 (stride 0x30). Layout (verified on the LP hit):
+0x00 attacker pointer; +0x04..+0x0c contact point (int x, y, z); +0x10..+0x14 the hitbox segment's
delta (3 × s16); +0x1c s16 hurtbox index; +0x24 s16 raw damage (copy of attacker+0x152); +0x26 s16 applied
damage; +0x28 u8 in use; +0x29..+0x2e flags read by the damage formula.

**Applied damage** (`fn @ 0x001A4858`, per slot; ported: `core/fight/damage.cpp`
`hit_apply_damage`, diff test `hit_apply_damage`): raw `d` = attacker+0x152, then

- slot+0x29 set: 0, or `d/10 + 2` if slot+0x2a is set (special cases);
- else `d` (slot+0x2d clear; `fn @ 0x001A4500` is the identity; it sign-extends the low 16 bits,
  ported: `sext16`, diff test `sext16`) or `d + d/2` (slot+0x2d set);
- slot+0x2c set: add a term from the defender's own +0x152 and the defender's frame position in its
  own move (counter-hit style, `(… + d·12/10)`; exact conditions **inferred**);
- slot+0x2e set: multiply by 80/100 or 40/100 (40 when the defender's +0x15a is non-zero in one branch);
  in the three first test hits slot+0x2e was set: 5→4, 10→8, 18→14 (truncating), because P1 was inside its
  record's +0x1d/+0x1e window (below).

**Slot classification — `fn @ 0x001A4738(defender, attacker, slot)`** (called from `0x1A5DA8`; verified from
the raw code, delay slots checked):

1. `(s16)attacker+0x152 == 0` → slot+0x2f = 1, done.
2. **Guarded** when `defender+0x156 & attacker+0x154` and `(u16)defender+0x82 < 0x4000` (attacker in front):
   slot+0x29 = 1; slot+0x2a = 1 when `fn @ 0x197B38()` is non-zero (ported: `flow_get_357d6c`, diff
   test `flow_get_357d6c`) or `u32 attacker+0x2c8 ≠ 0`; done.
3. Otherwise slot+0x2b = 1 (clean hit), then slot+0x2c = 1 (**counter**) when any of: `defender+0x152 ≠ 0`
   and `(s16)defender+0x94 < u8 defender.rec+0x30` (defender in its attack's startup); `(s16)defender+0x2c8 ≠
   0`; `u32 attacker+0x2c8 ≠ 0`; `defender+0x6bc == 0`; or `fn @ 0x1AC2F8(defender) ≠ 0` (ported:
   `flow_counter_gate` — 1 needs `u32@0x2A8BF8 = 7`, the transition-override and practice
   infinite-time words clear, `u32@0x2AF1F8 ∈ {0,2}`, `u32@0x2AF214 ≠ 0`, `s16 defender+0x88 = 0`
   and `u32@0x2AF254 = 0`).
4. Always (after 3): slot+0x2e = 1 when `defender+0x261 ≠ 0` or `defender+0xC8 & 0x400` — the same test that
   routes the reaction through `0x1B19B8`.

Measured (whole-frame replays from `mid_fight2` with P1's `+0x19d` patched 1 → 0 so that P1 reads pad 1 —
`+0x19d` selects the input source, 0 = pad port `+0x3e`, 1 = CPU, `fn @ 0x19F200`; pad values must be written
in hex, `--stub 221540=0x80,0x2000`):

| Run | Hit | Slot +0x29..+0x2e | Raw → applied | Reaction (column) |
|---|---|---|---|---|
| P0 LP vs P1 back-stepping, P1 frame 17 (window over) | P1 | +0x2b | 5 → 5 (165 → 160) | 0x2DF (+0x34) |
| P1 LP+RP rush (`0x13EC500`, 0x412, active 18–19) vs idle P0 | P0 | +0x29 | 16 → 0 | 0x75A (+0x48, key 0x17), P0 `+0xC8` → 0x1052, pushed 670 → 1490 |
| same rush, P0 in RP startup (frame 9 < +0x30 = 10) | P0 | +0x2b, +0x2c | 16 → 19 (165 → 146) | 0x7F0 (+0x38, `+0x25a` = 1) |
| P0 LK vs P1 crouching from its stance (window open) | P1 | +0x2b, +0x2e | 18 → 14 | indirect 0x801A |

(The counter run fed P1 the raw word `0x7D0` by mistake, decimal "2000"; its record and damage are as
measured.)

**Guard mask `fighter+0x156`** (written in `fn @ 0x001AF168`, raw-read `0x1B08D4..0x1B0998`; which path runs
when is not traced): `+0x156 = +0xC8 & 0x18`, forced to 0 while `+0x261 ≠ 0` or `(s16)+0x82 ≥ 0x4000`
(opponent behind). One path copies record+0x04 into `+0xC8` (clearing bits 3–4 when record+0x04 has 0x100 and
`+0x1a1 == 0`). The other, for records with `+0x28 & 8`, replaces `+0xC8` by **0x1052** when `+0x6cc & 0x10`
(back held) and by **0x3029** when `+0x6cc & 2` (down-back); with `+0x1a1 ≠ 0` the tests are `& 0x30` (back
or neutral) and `& 6` (down-back or down). So 0x1052 guards attacks with bit 0x10 (0x412, 0x217) and 0x3029
those with bit 0x08 (0x10f) (**inferred** from the masks). Measured: P0 idle (`+0xC8 = 0x1952`) has
`+0x156 = 0x10` and blocked the 0x412 rush; P1 in its back-step (window open) had `+0x156 = 0` while holding
back.

**Health:** fighter+0x6bc, s32 in 16.16 fixed point. `fn @ 0x001A5DA8` subtracts
`(fn @ 0x001A46C0() + Σ slot damage) << 16`; fighter+0x298 accumulates the raw damage, +0x29a holds this
frame's applied total. Starting value in the save: 165.0 for both fighters (verified: P1 165 → 161 → 157 /
151 above). Whether 165 is the full bar is **unknown**.

## Reactions — what decides hitstun and blockstun (verified structure)

Ported: `core/fight/reaction.cpp` (`reaction_class` = `fn @ 0x001A0B68` + helper `0x1A0B28`,
`reaction_indirect` = `fn @ 0x001B19B8` (six-entry id table at `0x30A6B0`, indexed by the
direction class stored at `+0x158`; `+0x331 = 1` when the bit-9 path finds `+0x15a == 0`),
`reaction_pick` = `fn @ 0x001A21D0`; diff tests `reaction_class` / `reaction_indirect` /
`reaction_pick`).

**Reaction-application leaves — ported** (diff tests in `diff_leaves.cpp`): the fighter roster
`fighter_count` (`fn @ 0x001B9DF8`, `u32@0x3560E0`) and `fighter_at` (`fn @ 0x001B9E08`,
`u32@0x2A9420 + (i+2)·4`; the per-fighter stride is 0xf20 — `core/fight/fighters.cpp`);
`moveset_record_alt` (`fn @ 0x001A0308`, like `moveset_record` but always through the own header
`fighter+0x54`); `reaction_whiff` (`fn @ 0x001A18C8`: queues move 0x8019 at frame 1 — +0x328 =
0x8019, +0x94 = +0x322 = 1, record at +0x334 (stored in the class call's delay slot), class of
key 0x40 at +0x324, +0x257 = 1 **after** the class call, +0x32a = 1, +0x330..0x333/+0x256/+0x156
= 0); and the demo throw link `demo_throw_link` (`fn @ 0x001B2B40`: when `fighter+0x4c == 0` and
`fighter+0x19d == 0`, zeroes `u32@0x3577FC/0x357800` and replaces `fighter+0x68` with the other
fighter when it points at the demo fighter — `u32@0x357468 + 0x7E0`, `fn @ 0x0025C0F0`). The
reaction application itself is `fn @ 0x001A6348` (calls `facing_update`, `reaction_pick`, and the
not-yet-ported frame walker `fn @ 0x001A1BF8` → `fn @ 0x001A04C0`, which needs the requirement
system of §Open).

The reaction pointer (defender+0x338) points at a **0x50-byte block**: seven pointers (+0x00..+0x18), twelve
u16 (+0x1c..+0x32, zero in the LP block), then **fourteen u16 move ids at +0x34..+0x4e**. LP block:

| Offset | id | Chosen by `fn @ 0x001A21D0` when… (defender state) |
|---|---|---|
| +0x34 / +0x36 | 0x2DF / 0x2DF | hit from direction 0 (fighter+0x88 == 0), counter key 0x5b; +0x34 if fighter+0xC8 bit 1 set, else +0x36 |
| +0x38 / +0x3a | 0x2C4 / 0x2C4 | direction 0 with fighter+0x25a set (key 0x1a) |
| +0x3c / +0x3e | 0x2C5 / 0x2C5 | direction 1 (key 0x5d) |
| +0x40 / +0x42 | 0x2C6 / 0x2C6 | direction 3 (key 0x5e) |
| +0x44 / +0x46 | 0x2C3 / 0x2C3 | direction 2 (key 0x5c) |
| +0x48 / +0x4a | 0x23C / 0x249 | fighter+0x256 set (key 0x17), checked first — **block** (verified: P0 blocking P1's rush got that block's +0x48 id 0x75A, `+0x256 = 1`, slot+0x29) |
| +0x4c | 0x32D | fighter+0xC8 bit 2 (key 0x19) |
| +0x4e | 0x32F | fighter+0xC8 bit 0x200 (key 0x19) |

The pair is picked by fighter+0xC8 bit 1 (set → first column; verified for +0x34 and +0x48 with `+0xC8` =
0x89842 and 0x1952. P0's ordinary crouch also has bit 1 set (`+0xC8 = 0x842`), so "standing/crouching" is
**not** confirmed as the meaning); the "key" goes through
`fn @ 0x001A0B68` into fighter+0x324 (reaction class; `& 0x3c00 == 0x1800` marks throw-type reactions in
`0x1A6990`). The id is stored at fighter+0x328 and mapped to a record with `fn @ 0x001A0250` **in the
attacker's moveset**: on a hit `0x1A6348` points the defender's context header (+0xb8) at the attacker's
(+0x5c). Some defender states bypass the table (verified, branch at `0x001A2230`): with fighter+0x261
set (the +0x1d/+0x1e window) or fighter+0xC8 bit 0x400, the reaction class is `0x1A0B68(key 0x2318)` and,
when defender+0x32c is 0, `fn @ 0x001B19B8(defender, attacker)` computes the id instead. In all three
test hits P1 was in such a state (+0x261 = 1, frame 51 of record 0x13DB774 whose window is 1..255) and got
indirect id **0x801A → record 0x13D6870** (50 frames), checked with
`--call 1A0250 i:0x2aa4d0 i:0x801A` (verified).

**Hitstun / blockstun are therefore not numbers in the attack record.** They are the length of the
reaction record the defender is put into (its +0x1c, here 50) up to the point where that record lets the
defender act again (its +0x0c list — **inferred**). Frame advantage = (defender's reaction length until
actionable) − (attacker's remaining frames until actionable), both read from records. Pushback comes from
the seven pointers at the start of the reaction block (**inferred**, not yet read).

## Move-setup leaves — clocks and reaction bookkeeping (verified, ported)

Six small routines read and write the fighter's clock and reaction fields and are called **only** by
the move-setup step `fn @ 0x1A25A8` (callgraph). Ported as `core/fight/setup.cpp` with diff tests
`reaction_frame_count` / `reaction_exit_ok` / `move_clock` / `move_clock_blend` / `pos_from_source` /
`reaction_block_apply`.

**`fn @ 0x001A09B0(fighter)` — reaction frame count.** Only for reaction classes (`+0x324`)
0x5C..0x5E: if the limit `+0x2CE` is 0 the counter `+0x2CC` is zeroed; else if the stored class
`+0x31E` equals the current one the counter increments; **a changed class leaves the counter alone**
(the `bnel` at `0x1A09D8` skips both stores). Then `+0x31E` = class and
`+0x2CE` = record(`+0x334`)+0x1C + 10. Something else counts `+0x2CE` down (not read).

**`fn @ 0x001A0AD0(fighter) → bool` — leave check.** False when `+0x178` == 3 (the `bne` at
`0x1A0AD8` runs the record checks for every *other* state). Otherwise true when the reaction record
has no leave frame (`+0x30` == 0), or its total frames (`+0x1C`) reach `+0x30` and the current frame
`+0x94` has not passed `+0x31`.

**`fn @ 0x001A0C28(fighter) → s32` — move clock.** 0 when the move record (`+0xC0`) flag word
`+0x28` has bit 2; else `s16(+0x286) + trunc2(s16(+0x2C2))` (halved toward zero: `(v + sign) >> 1`),
sign-extended, capped at 0x42 (negative sums pass through). Always stores record(`+0x334`)+0x1C to
`+0x2C4`.

**`fn @ 0x001A0C88(a, b)` — clock blend.** With `recX` = record at `X+0x334`: when `recB+0x1F` is
set, `a+0x2C4` = `recB+0x1F + recA+0x1C` and the `+0x2C4` clamps are skipped; else `a+0x2C4` =
`recB+0x1C` — **on both sides of the frame compare** (the `blezl` at `0x1A0CC0` jumps straight to
the store with that value in its delay slot) — then clamped: negative → 0, ≥ 0x12D → 0x12C. Both
paths clamp `a+0x2C2` into [0x22, 0x42] (signed compares; ≥ 0x42 → 0x42, else < 0x23 → 0x22).

**`fn @ 0x001A1350(fighter)` — position copy.** Mode `+0x4C` 0 or 6: floats `+0x14/+0x1C` →
`+0x00/+0x08`; mode < 8: `+0xE00/+0xE08` → `+0x00/+0x08`; other modes copy nothing (the `beqz`
chain at `0x1A1378` returns).

**`fn @ 0x001A13D0(fighter, anim)` — reaction-block application.** With `id = anim & 0x3F` and the
block at `+0x338`, four slots pick (base, block u16, block s16, sub pointer):

| id | base | block u16 | block s16 | sub |
| --- | --- | --- | --- | --- |
| 0x1C | +0x7C | +0x1E | +0x2A | block+0x04 |
| 0x1D | +0x7C | +0x20 | +0x2C | block+0x08 |
| 0x1E | +0x7C | +0x22 | +0x2E | block+0x0C |
| else | +0x8A | +0x1C | +0x28 | block+0x00 |

`delta = s16(base − (block u16 − 0x8000))`. The sub-record pointer goes to `+0x314`, its `+0x08` to
`+0x2B8`, `u16 +0x00` to `+0x2AE`, `s16 +0x02` converted (`cvt.s.w`) to float `+0x2E8`, `u16 +0x04`
to `+0x2B0`, and `delta` to `+0x2B4` and `+0x2B2`. When mode `+0x4C` ∉ {1, 4, 5} the facing pair is
turned: `+0x0E = +0x7E = u16(+0x7E − block s16)`.

## Facing — the direction index at +0x88 (`fn @ 0x1A54A0`, verified)

Ported: `core/fight/facing.cpp` (`facing_update`); diff test `facing_update`. The SDK atan2 wrapper
`fn @ 0x297EA8` is ported in `core/sdk/atan2.cpp` (docs/specs/sdk_libm.md); the diff test lets the
original run its real chain.

Called with (fighter, other). Ten float constants live at `0x354D08..0x354D2C` (gp−0x7e68, C0..C9).

1. Angle wrap on `f = float(fighter+0x20)`: if `C0 < f` then `f −= C1`, else if `f < C2` then
   `f += C3`; then if `f < 0` then `f += C4`; `ang = f * C5 / C7`; `s4 = low16((int)ang)`.
   (`float(other+0x20)` is loaded and compared against C6/C8 — dead code, the flag is never used.)
2. The opponent vector: `other` normally; in a replay (`fn @ 0x25C028`) with `fighter+0x19d != 1`
   the stored opponent pointer `fighter+0x68` instead. `dx = (int)(src+0xe00 − fighter+0xe00)`,
   `dz = (int)(src+0xe08 − fighter+0xe08)` (float subtract, truncate);
   `v0 = (int)(atan2((float)dx, (float)dz) * C9)`.
3. Stores: `+0x80 = low16(s4 − v0)`, `+0x84 = low16(u16(+0x7e) − v0)`, `+0x7c = low16(v0)`;
   `+0x82 = s16(+0x80) < 0 ? ~s16(+0x80) : u16(+0x80)` (note: −v−1 for negatives), same for
   `+0x86` from `+0x84`.
4. Zone table: four u16 at `u32(+0xb8) + u8(+0x18c) * 8 + 0x98` (behind the moveset header).
   With `u4 = (z1 + z2) & 0xffff` and `u7 = ((s4 − v0) + z0) & 0xffff`:
   `+0x88 = u7 <= z1 ? 0 : u7 <= u4 ? 1 : ((u4 + z3) & 0xffff) < u7 ? 3 : 2`.
5. When `float(+0x20c) > 512.0` (`+0x20c` is the x–z distance to the opponent — 1332.6 in the save, equal to
   the position difference; verified 2026-12-04, requirements.md §3.2 — so: when the fighters are more than 512
   apart): `+0x8a = u16(+0x7c) − (u16(+0x82) >=
   0x4000 ? 0x8000 : 0)`.
6. Last: `+0x88` 1 ↔ 3 swap (so 0 = forward, 1 and 3 are the sidesteps — **inferred**; the reaction
   picker and `reaction_indirect` read `+0x88` as the direction 0..3, values ≥ 4 mean "no key").

## Hit and hurt boxes (verified layout, geometry partly read)

- **Hitboxes** (attacker): up to 4 entries at fighter+0x33c, stride 0x18, each two int points
  `A = [0..2]`, `B = [3..5]` in world units. `fn @ 0x001B4340` writes A each frame from the record's bone
  (node world point, adjusted by `fn @ 0x001B4210`, float → int). The contact point stored on a hit is B,
  and B − A the stored delta, so an entry is a **segment** (inferred: the bone's path over the frame).
- **A-point builder `fn @ 0x001B4340(fighter)` — ported:** `core/fight/hitbox.cpp` (`hitbox_build`),
  diff test `hitbox_build`. Verified facts:
  - Gated on `fighter+0x4c`: **0** → move-record pass; **6** → node pass; anything else does nothing.
  - Box list: `*(fighter+0xc0) + 0x2c`, `fighter+0x17d` (u8) entries of `{u8 id, u8 skip}`; `skip != 0`
    leaves the entry untouched (its slot keeps last frame's point). The count is re-read after each
    *processed* entry (not after a skipped one).
  - Output: `fighter + 0x33c + i*0x18` = `{int x, y, z}` = truncated (cvt.w.s) world coords.
  - **Move-record pass:** skeleton = `**(fighter+0xf08) + 0x18c`; bone world coords at
    `skel + id*0x90 + 0x70` for `id < 0x6f`; `id 0x70` → `fighter+0x610`, `id 0x71` → `fighter+0x620`;
    any other `id ≥ 0x6f` **reuses the previous bone** (initially `skel+0x70`). Then `fn @ 0x001B4210`
    shifts x,z by the entry `e = 0x1CE6630 + kind*0x70 + (u16 fighter+0x3e)*0x310 + 0x50`, kind from id
    (3→4, 4→5, 8→2, 0xc→3, 0x10→0, 0x14→1, any other id no shift): if `0.0 < e.y` then
    `p.x −= trunc(e.x)`, `p.z −= trunc(e.z)`, else `+=` (y never shifted).
  - **Node pass:** node array = `*(*(fighter+0xf0c) + 0x24)`; `id < 0x6f` → `nodes + (map[id] << 6) + 0x30`
    with the u16 map at `0x2B0AC8` (`fn @ 0x001B4F08`, which answers 0xd for `id ≥ 0x6f` — unreachable
    here); `id ≥ 0x6f` **reuses the previous source** (initially `fighter+0xE00`, the fighter's own
    position). No shift is applied.
- **Hurtboxes** (defender): **14 spheres** at fighter+0x39c, stride 0x14: `{int x, y, z, r², r}`, built
  by `fn @ 0x001B4538` from skeleton nodes. Radii in the LP capture: 200, 200, 120, 120, 300, 300, 100,
  100, 250, 300, 300, 200, 400, 400 (verified dump).
- **Box/hurtbox builder `fn @ 0x001B4538(fighter)` — ported:** `core/fight/hurtbox.cpp`
  (`hurtbox_build`), diff test `hurtbox_build`. It writes **both box points** (so it owns point B,
  which `fn @ 0x001B4340` never touches), the 14 sphere centres and 8 radius-source points.
  Verified facts:
  - Gated on `fighter+0x4c`: **0** → skeleton pass; **6** → node pass; any other value `< 8` →
    collapse pass; `≥ 8` → does nothing.
  - Box points (skeleton and node passes): for each list entry (same list, count and reload rules as
    `fn @ 0x001B4340`), byte **0** is the bone of point **B** (`entry+0xc`) and byte **1**, when
    non-zero, is the bone of point **A** (`entry+0x00`) — complementary to `fn @ 0x001B4340`, which
    writes A only for entries whose byte 1 is zero. Bone selection and carry-over are the same as in
    that routine (skeleton pass: `id < 0x6f` → `skel + id*0x90 + 0x70`, `0x70` → `fighter+0x610`,
    `0x71` → `fighter+0x620`, else previous, initially `skel+0x70`; node pass: the `0x2B0AC8` map,
    initially `fighter+0xE00`). The `fn @ 0x001B4210` shift applies in the skeleton pass only.
    Points are stored truncated (cvt.w.s).
  - **Sphere centres:** 14 truncated bone points at `fighter+0x39c + j*0x14`, bone = the j-th int of
    the table at **0x2AFD08** = {0x14, 0x10, 0xc, 0x8, 0x13, 0xf, 0xb, 0x7, 0x3, 0xa, 0x6, 0x0, 0x12,
    0xe}; after truncation `y += 0x78` for j = 8 and `y += 0x3c` for j = 0xb (integer add). Radii are
    not written here.
  - **Radius sources:** 8 slots at `fighter+0x4b4 + j*0x10`, raw float xyz (no truncation) of the
    bone given by the j-th int of the table at **0x2AFC90** = {0x3, 0xb, 0x7, 0x0, 0x13, 0xf, 0x14,
    0x10}.
  - **Collapse pass** (`0 < fighter+0x4c < 8`): every sphere centre = `fighter+0xE00` xyz (truncated,
    `y − 600` for j = 0); every radius slot copies the three floats at **`fighter+0x00`** (not
    `+0xE00` — verified quirk).
  - **Special bones (skeleton pass, `(s16)fighter+0x40 == 4`):** `fighter+0x610` and `+0x620` get the
    last row of `T(v) × M`, where `T(v)` is the identity with row 3 replaced by `(v.x, v.y, v.z, 1)`,
    `v` = the four floats at **0x30B1F0** = {100.0, 0.0, 720.0, 1.0} or **0x30B200** = {100.0, 0.0,
    400.0, 1.0}, and `M` = the 4×4 row-major float matrix at `skel+0x700`. Computed on the stack
    through three VU0 macro-mode helpers: `fn @ 0x001D59D8` writes
    the identity (rows 0–2 zero with 1.0 at +0x00/+0x14/+0x28, row 3 = (0,0,0,1)); `fn @ 0x001D5958`
    copies a matrix and adds a vector's xyz to row 3; `fn @ 0x001D57C0(out, m1, m2)` = `m2 × m1`
    (per output lane one `vmulax` then `vmadday/vmaddaz/vmaddw`; all rows are loaded before any store,
    so aliasing `out == m2` is safe). Only row 3 of each product is stored (`sq` to +0x610/+0x620).
    The multiply's **operand order matters**: the VU0 multiplies (m1 element, m2 element) and the
    shared float model's multiply is operand-order sensitive.
- **Hit test — ported:** `core/fight/hittest.cpp` (`seg_sphere` = `fn @ 0x001C0C38`, `hit_test` =
  `fn @ 0x001C0FB0`), diff tests `seg_sphere`/`hit_test`. Verified facts (all int32, wrapping):
  - `seg_sphere(seg, sph)` with `seg` = box entry (A xyz, B xyz) and `sph` = sphere (centre xyz,
    r², r): rejects on **x, then z, then y** when `|extent|/2 + r < |centre − midpoint|` (midpoint
    and halves truncate toward zero); if `A.y ≠ B.y`, clips each endpoint outside the slab
    `[cy − r, cy + r]` to the slab boundary via `t = ((y − A.y) << 12) / dy` and
    `A.xz + trunc(t · dxz / 4096)`; then compares the squared **x-z** distance from the centre to
    the (clipped) segment against `r²`: closest point is A when the segment is degenerate or the
    projection parameter `tnum = dot(s, c − A)` is negative, B when `tnum > |s|²`, else the
    projection `A + s · tnum / |s|²` (truncating division). (Here A, B, s refer to the clipped
    endpoints and their difference.)
  - `hit_test(attacker, defender, slot)`: boxes come from the authored per-character table
    (**0x1CDF6B8** count, **0x1CDF6C0** boxes, row `*(u16)(attacker+0x3c) * 0x188`) when the first
    byte of the box list is `'s'` (0x73), else from `attacker+0x33c` with count
    `min(u8 attacker+0x26b, 4)`. No test at all when `*(u16)(defender+0x2ac) ≠ 0`. On the first
    accepting pair the slot gets `{int Bx, By, Bz}` at +0x00, the shorts `B − A` at +0x10/+0x12/
    +0x14 and the sphere index (u16) at +0x1c, and the routine returns 1. The wrapper
    `fn @ 0x001C1128` (hit_test's result truncated to s16 — a no-op for the 0/1 result) is
    ported as `hit_test_s16`, diff test `hit_test_s16`; the port of `0x1A5A48` inlines it.
- **Hit consumer — ported:** `core/fight/hitconfirm.cpp` (`hit_confirm` = `fn @ 0x001A5A48`,
  `core/fight/demo.cpp` for the recorder cluster `fn @ 0x25C028/0x215E60/0x25CAA0/0x1B4040/0x263D20`),
  diff tests `hit_confirm`, `hit_confirm_demo`, `demo_recorder`. The defender has **two hit slots**
  (+0x544, +0x574), free when the flag byte at +0x56c / +0x59c is 0; a recorded slot gets the
  attacker pointer at +0x00, 1 at +0x28, and `hit_test`'s contact data from slot+4. Gate order (all verified): no free slot → tail; then with `bit(m, i)` =
  `u32@0x3579E0 & (m << (i & 31))` (`fn @ 0x215E60`):
  - `attacker+0x4c == 0`: demo inactive → needs `bit(0x40, s) && bit(0x40, 0)` where **s is the
    stale slot-scan value** (0 for slot 0, 2 for slot 1 — the original jumps into the call's own
    delay slot, so `$a1` survives from the scan); demo active → `bit(0x40, (s16)attacker+0x3c)`,
    plus `bit(0x40, 0)` when `defender+0x4c == 0`. (The second test is `bit(0x40, 0)`, **not**
    `bit(0x40, 1)`: the `addiu $a1, 1` sits in that call's delay slot. Ghidra reads both wrong.)
  - `attacker+0x4c == 6` and demo active: tail when `defender+0x4c ≠ 0` and both `+0x170 == 10`, or
    when `defender+0x4c == 0` and (`attacker+0x170 == 10` or `defender+0x170 == attacker+0x170`).
  - demo active and `(s16)defender+0x14c ≠ 0` → tail; defender already in attacker's three-entry
    `+0x104` list (`fn @ 0x1A4C90`) → tail.
  - move id `(u16)attacker+0x154 == 0x10f` and `defender+0x171 == 0x13`: with `v = (s16)defender+0x94`
    and `rec = *(u32)defender+0xc0`, tail when `v ≥ u8 rec+0x1d && v ≤ u8 rec+0x1e − 5`, or when
    `defender+0x261 ≠ 0`.
  - `(id | (defender+0x17f == 2 ? 1 : 0)) & (u16)defender+0xc8 & 7` and `hit_test(att, def, slot+4)`.
  On a hit: push defender onto attacker's `+0x104` list (`fn @ 0x1A4C48`, dropped when full);
  attacker+0x174/+0x258 = defender+0x173/+0x254 = 1; slot+0x28 = 1; slot+0 = attacker; if
  `attacker+0x170 == 10`: `defender+0x195 = attacker+0x195 + 1`, a recorder event when the demo is
  active, `defender+0x2e6 = attacker+0x2e6`; else `defender+0x2e6 = (u16)(u32@0x35601C % 0xFFFF)`;
  and `defender+0x2ac = 4` when `(s16)attacker+0x152 ≠ 0` or `defender+0x261 ≠ 0`.
- **Tail (always runs):** with `rec = *(u32)attacker+0xc0`: if `u8 rec+0x31 == (s16)attacker+0x94`
  (signed compare) and `attacker+0x174 == 0` → `attacker+0x259 = 1`. Then when `defender+0x25d ≠ 0`
  and the demo is active: `att2 = *(u32)defender+0x250`; if defender is not in att2's `+0x104` list
  and defender has a free slot: push, `defender+0x255/+0x173/+0x254 = 1`, slot+0 = att2, slot+0x28 = 1.
- **Demo globals:** active = `u32@0x2A8BF8 == 9 && u32@0x357D38 == 4`; recorder off when
  `u32@0x2DDF20 ≠ 0`; recorder struct at `*(u32)0x357468` (+0x1780 score, +0x1DE0 last value,
  +0x1DE2 event count, +0x1DE6 = 0x80). A hit event (`fn @ 0x1B4040`): `u32@0x357804 += 1`,
  `u32@0x357808 = 0x80`, `u32@0x35780C = (x + 1) % 50` (signed, stored after the recorder call),
  then record(total, 0x80): while `(s16)count < total`: `count++`, `score += total < 10 ?
  total · 100 : 1000` (32-bit wrap); finally `+0x1DE0 = value`, `+0x1DE6 = 0x80`.

## Poses — the blend-pose evaluator (`fn @ 0x1B2438`, verified, ported)

**Ported:** `core/fight/pose.cpp` (`pose_eval` = `fn @ 0x1B2438`, `pose_slot_apply` = `fn @ 0x1AAA60`,
with gates `fn @ 0x1B7308/0x1B7390/0x1B23B0/0x19BE58/0x1AC2D8/0x1AC448/0x1E2F80` (0x1AC2D8 ported:
`flow_get_2af1f8`, diff test `flow_get_2af1f8`)), diff tests
`pose_eval`, `pose_slot_apply` (1000 synthetic samples each, green; pose_eval also run clean at 3000).

- **Layout.** Fighter: `+0x4c` gate (return when ≠ 0), `+0x54` animation record, `+0x19d` input source
  (gates the counters), `+0x2d4` applied pose index (u16), `+0x140` applied pose pointer, `+0xd84` ring
  index (u32), `+0xd88` ring of 16 u16 move ids. Record: `+0xda` base frame u19, `+0x13c` **tbl13c**
  (u16 list, 0-terminated), `+0x154` pose array (stride 0x38), `+0x158` pose count (re-read per pose),
  `+0x15c` **tbl15c** ({u16 start, u16 flag}), `+0x164` **tbl164** ({u16 count, u16 start} per frame),
  `+0x168` gate, `+0x19c` i32 counters (−1 = disabled). Pose entry: `+0x2e` i16 start frame (−1 skip),
  `+0x30` i16 frame count, `+0x32` type, `+0x36` counter index.
- **Ring push.** id = `src ? u16(src+0x14) : 0`. When the current ring slot is non-zero the index
  advances first (mod 16); the id is then written to the (possibly new) slot. `old` = the slot value
  before the push; old == 0 and id == 0 ends the call.
- **Per-pose gates.** Types 5, 6, 8, 9, 10 and `+0x2e == −1` skip; frame count ≤ 0 skips. Type 1 passes
  when `fighter+0x42 == 0xF` and the character-table i16 (`0x30E100 + char·0x1C + 2`, char =
  `fighter+0x48`) is 2 or 3, or `fighter+0x42 == 0x12`; type 2 passes when `+0x42 == 0xF` and the
  character i16 is 0 or 1.
- **Per-frame walk** (`f0` from `pose+0x2e`, `pose+0x30` iterations): `t0 = u16(tbl164[f0].count)`,
  `s3 = tbl164[f0].start` into tbl13c; `s1` starts at id, `s2` walks the ring backwards; `s5 = s3·2`
  is fixed until the frame tail, so every "next halfword" below is `tbl13c[s3+1]` of the frame's
  current entry. Entry `v1 = tbl13c[s3]`:
  - `0` → **apply**; `t0` exhausted → apply when the list ended, else next frame.
  - `0xFFFF` blend entry: `a0 = tbl13c[s3+1]`; pass when `a0 < u19 ? a0 == s1 : blend_check(s1, a0−u19)`.
    Pass → `s3++`, next entry. Failure → step back one ring slot (`r = wrap(s2−1)`, `s1 = ring[r]`,
    `s2 = r`) and undo `s3` exactly when the retry against the new id fails (`blend_check(s1, a0−u19)`
    when `a0 ≥ u19`, else `a0 != s1`), then `s3++`, next entry. No failure counter here.
  - `v1 < u19`: requires `v1 == s1` (else next frame); success steps the ring back and `s3++`.
  - `v1 ≥ u19`, `e = tbl15c[v1−u19]`: flag 0 → scan the tbl13c list at `e.start` for `s1`: found → one
    ring step back and `s3++`, not found → next frame. Flag ≠ 0 → on the frame's first entry (`t0`
    equal to the reloaded count) `old == 0` ends the frame; a hit of `s1` in the list at `e.start` ends
    the frame; the list terminator hands over to the next-halfword check `a0 = tbl13c[s3+1]`: pass when
    `a0 < u19 ? a0 == 0 or a0 == s1 : blend_check(s1, a0−u19)` (the id override only on the no-call
    path). Pass → `s3++`, next entry. Failure (and the first entry's terminator, whose pass flag is
    cleared at `0x1B276C`) → the ring retry with a per-frame failure counter: step back (`s1 = ring[r]`,
    `s2 = r`), undo `s3` exactly when the retry fails (`blend_check(ring[r], a0−u19)` when `a0 ≥ u19`,
    else `a0 != ring[r]`), then the first failure advances `s3` and continues the frame; on the second
    consecutive failure the frame ends when `s3` is back at its start, else `s3++` and the frame
    continues.
  - Tail: `t0--`; exhausted → next frame (apply if the list ended); reload `s5`/`v1`, `v1 == 0` → apply.
- **blend_check** (`fn @ 0x1B23B0(id, rec, delta)`): scan the tbl13c list from the tbl15c entry at
  `delta`'s start index; nonzero when the flag is set and the id is **absent**, or the flag is clear and
  the id **appears** (the flag inverts the answer).
- **Apply.** Counters: when `fighter+0x19d == 0` and (`mode != 2` or (`mode == 2` and `+0x19d == 0` and
  `u32@0x2A8BF8 == 7` and `u32@0x2AF1F8 == 2`)) and type ∉ {4, 7} and `counters[i] != −1`:
  `counters[pose+0x36]++`. Then `fighter+0x2d4 = i`, `fighter+0x140 = pose`, and slot registration runs
  unless type == 7. Multiple poses may apply in one call (each applies and moves to the next pose).
- **Slot registration** (`fn @ 0x1AAA60`): gate — mode 7 requires `u32@0x2AF20C == 1` and **skips** the
  other gate; other modes require `u32@0x2AE63C != 0`. The mode block word `u32@0x2AF218` (getter
  `0x1AC398`, ported: `flow_get_2af218`, diff test `flow_get_2af218`) is cleared by the mode reset
  `0x1AC580` and read by the demo-mode handler. Table `0x2AE944`: 2 banks × 8 slots ×
  {u32 timer, u32 pose}, bank = `(fighter+0x3e & 1) << 6`. First slot in the bank with timer 0; none →
  return. Then for every bank slot with timer ≥ 0x55 (`t1 = timer − 0x54`): every **non-empty** slot of
  the bank gets `timer − t1`, floored at 0. The found slot gets timer `0x78` and the pose pointer.
- **Raw-code traps (Ghidra reads these wrong):** the `movn` at `0x1B2788` is the delay slot of the type
  test at `0x1B2784`, so it zeroes the pass flag on the blend path too — the blend result does decide
  `a0 ≥ u19`; only `a0 == 0` passes unconditionally. The compares at `0x1B2724/0x1B2768` test the
  countdown against `u16(tbl164[f0].count)` reloaded through `$t1` (the "first entry of this frame"
  test). The mode-7 path of `0x1AAA60` branches past the `0x2AE63C` gate (`0x1AAAA4`). The `s3++`
  delay slots of the likely branches `0x1B2674/0x1B27C8` are **nullified when the test fails** (R5900
  `bnel` semantics), so a failed blend does not advance `s3` before its retry; likewise the `v1++` at
  `0x1B2898` is nullified when the scan hits the id. And the `b` at `0x1B28A8` jumps past the
  `bne $v1, $s1` at `0x1B28B0` — that compare belongs to the `v1 < u19` entry path, not to the
  flag-0 scan's hit.

## Open

1. ~~The requirement ids~~ — done: [requirements.md](requirements.md) §3. The LP hit conditions' ids 0x51,
   0x62, 0x63 test `attacker+0x2c2..+0x2c5` and the attacker's side flag `+0x19e` with the bearing.
2. ~~The +0x0c list~~ — done: requirements.md §1, §5. Still open: per-move "actionable" frames measured on
   the reaction records (walk their lists for the first input-driven window).
3. ~~Why slot+0x2e was set~~ — done (`0x1A4738`, the +0x1d/+0x1e window). What the window *means* in game
   terms (stances, back-step start) is **inferred** only.
4. Block column +0x48 done; still open: a hit on a defender with `+0xC8` bit 1 clear (second column), and a
   crouching defender actually hit — the rush whiffed over P0's crouch (closest 904 on its active frames).
