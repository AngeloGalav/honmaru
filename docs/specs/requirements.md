# Requirements, commands and the move-transition list (J4)

How a fighter's current move decides **what it can turn into next**: the move record's **+0x0c list**
(transitions: commands, cancels, follow-ups, reactions to game state) and the **requirement lists** that gate
both those transitions and the hit-condition entries of `frame_data.md`. Facts for porting
`fn @ 0x001A04C0` (the list walk), `fn @ 0x0019DD08` (the command matcher), `fn @ 0x001B5088` (the requirement
evaluator) and their helpers.

Conventions: **verified** = read in the raw disassembly (`build/re/disasm.s`) with delay slots checked, or
measured with the harness (command given); **read** = read from Ghidra's output and cross-checked on the raw
code only at the points named; **inferred** = reasoned, not measured. All addresses are NTSC-U `SLUS_203.28`.
"A" and "B" are the two fighters a requirement is evaluated for (see §3): in the transition walk A = the fighter
whose move list it is and B = the opponent; in the hit-condition walk A = the attacker and B = the defender.

## 1. The move record's +0x0c list (verified)

`record+0x0c` points at an array of **0x14-byte entries**, walked in order (data checked on P0 of the
`mid_fight2` save, §6):

| Offset | Type | Meaning |
|---|---|---|
| +0x00 | u16 | **direction condition** (§4), or a sentinel: `0x8000` end of list, `0x8003` call a shared sub-list, `0x8004` return from it. Values `0x8001`/`0x8002` are dash commands, `≥ 0x8005` command sequences (§4.3) |
| +0x02 | u16 | **button condition** (§4) |
| +0x04 | ptr | requirement list (§2) |
| +0x08 | u16 | target move id (bit 15 set = id in the fighter's own moveset, see §5); for `0x8003` the sub-list index |
| +0x0c | u32 | flags: bits 0–13 = reaction-class key for `fn @ 0x1A0B68`; `& 0x3c00` = class type (`0x2400` = keep scanning after a match); `& 0x3f == 0x10` together with `fighter+0x2d0 ≠ 0` = keep scanning; bit 14 → `fighter+0x330`, bit 15 → `+0x331`, bit 16 → `+0x332`, bit 17 → `+0x333`; bit 18 (`0x40000`) exempts the entry from the `+0x6d0 == 1` input bypass (§4) |
| +0x10 | u8 | first frame of the window in which the entry is live |
| +0x11 | u8 | last frame of the window (255 = to the end) |
| +0x12 | u8 | **switch frame**: the frame of the *current* move at which the fired target takes over (`fighter+0x322`; +0x11 is used instead while `fighter+0x14a < 0`); `0xff` = the current record's +0x1c. Not the new move's start frame (verified + replay, `transitions.md` §4/§6) |
| +0x13 | u8 | non-zero: the entry needs no input (`0x19DD08` returns 1 at once) |

Sub-lists: `0x8003` jumps to `u32(fighter+0x58) + 0x10c → array + index·0x14` (index = entry+0x08);
`0x1A1BF8` sets `fighter+0x58 = fighter+0xb8` (the context header) before walking. The sub-list runs until a
`0x8004`, which resumes after the calling `0x8003` entry. Only one return address is kept (no nesting).

## 2. Requirement lists (verified)

A requirement list is a sequence of `{u16 id, u16 param}` pairs ended by **id 0x107**. Ids with **bit 15 set
are effects**: `0x1B5088` returns 1 for them without looking further, and `0x1C1240` performs them when the
owning entry fires (§5). Ids `0..0x106` are conditions (§3); ids `0x107..0x7fff` evaluate to 0.

| Function | What it does |
|---|---|
| `fn @ 0x001A4460(entry, A, B)` | AND over `entry+0x04`'s list: evaluates `0x1B5088` until the first 0, then only walks to 0x107. Empty list → 1 |
| `fn @ 0x001A4298(A, B, record)` | the hit-condition walk of `frame_data.md`: per 12-byte entry of `record+0x18`, the same AND; first passing entry wins. Clears `A+0x32c` first; for the winning list stores `B+0x32e` = (list contains id 0x18), `B+0x32c` = (contains id 0xe9); `A+0x152 = damage & 0x3fff` |
| `fn @ 0x001A43A0(A, B, record)` | the same walk without the stores (returns the entry) |
| `fn @ 0x001B4F38(_, _, entry)` | 1 if the entry's list has an id **≥ 0xEB without bit 15** (the "positional" ids 0xEB–0x106), else 0 |
| `fn @ 0x001B4FC8(entry, id)` | 1 if the entry's list contains `id` |
| `fn @ 0x001B5058(fighter)` | zeroes the 17 s16 class cache slots at `fighter+0x1a2` (§3.1) |
| `fn @ 0x001B4C50(flag, entry)` | stores `u32@0x3560CC = flag`, `u32@0x3560D0 = entry` (look-ahead marker, §3) |

## 3. Condition ids — `fn @ 0x001B5088(req, A, B)` (verified; diff test `fight_req_condition`)

**Verified 2026-12-05** by the port `t4r::fight::req_condition` (`core/fight/conditions.cpp`) and the diff
test `fight_req_condition` (`tools/diffharness/diff_conditions.cpp`): every id 0..0x106 plus ids with bit
15 and ids past the table, 80 random states per id, raw `v0` and all RAM below `0x358000` compared,
0 mismatches. Every non-constant id both passed and failed in the run. The corrections the test forced are
marked **(corrected)** below.

**Return value (corrected).** The routine returns its raw result, not always 0/1: id 0x1f returns the byte
`B+0x256`, 0x20 the byte `A+0x259`, 0x55 `B+0xc8 & 4` (0 or 4), 0x5a..0x5c the byte, 0x83 the word
`u32@0x1CC9CB8`, 0x88/0x89 the demo word, 0xc8 the masked bit, 0xd4 the byte. Callers only test non-zero.

Dispatch (verified): `id & 0x8000` → 1; `id ≥ 0x107` → 0; else jump table `0x0030B270` (263 words).
`p` = the u16 param; comparisons with p are as below (`(s16)p` where marked; float ids use `float(p)`).
Unless said otherwise "A+x"/"B+x" are fighter fields. Result 1 = pass.

**Constant:** `0, 0x5d, 0x76, 0xd2` → 1. `0x3f, 0x6e, 0xdf..0xe4` → 0.

### 3.1 Hit-direction classes — ids 0x02..0x17

A class `c` is cached in `A+0x1a2 + 2·(u16)B+0x3e` (0 = not computed; `0x1B5058` clears it at the start of
every `0x1A04C0` walk). When the slot is 0 it is computed and stored:

1. Demo swap: if the demo is active (`fn @ 0x25C028`), `A+0x4c == 0`, `A+0x19d == 1`, `B+0x4c == 0` and
   `B+0x19d == 0`: save `B+0x68`/`B+0x88`, set `B+0x68 = A`, run `facing_update(B, A)` (`0x1A54A0`), and
   restore both fields after the store.
2. `c = −1` if `A+0x258 == 0` (A's attack has not connected) or `B+0x261 ≠ 0` or `B+0x267 ≠ 0`.
3. Else with `a = (s16)A+0x82` (|bearing| from A to B, 0x4000 = 90°), `C8 = B+0xc8`, `d = (s16)B+0x88`:
   - `a < 0x2aaa`: `C8 & 0x80` → (`C8 & 0x200` ? 0x0e/0x10/0x0f/0x11 : 0x0a/0x0c/0x0b/0x0d); else `C8 & 0x40`
     → 2/4/3/5; else `C8 & 0x20` → 6/8/7/9; else −1. The four values are for `d` = 0/1/2/3; other d → −1.
   - `0x2aaa ≤ a < 0x5556`: −1.
   - `a ≥ 0x5556`: `C8 & 2` → `d == 0` ? 0x12 : `d == 2` ? 0x13 : −1; else −1.

With `dist = f32 A+0x1c4 + 4·(u16)B+0x3e` (the x–z distance to that fighter, verified numerically: 1332.6 in
the save, equal to the position difference):

- `0x02..0x13`: `c == id && dist ≤ float(p)`.
- `0x14`: c ∈ {2, 6}; `0x15`: {3, 7}; `0x16`: {4, 8}; `0x17`: {5, 9} — each also `dist ≤ float(p)`.

### 3.2 Distances, angles, directions

`A+0x20c` is the x–z distance to the opponent (same 1332.6 in the save); `A+0x210` a second distance
(1000.0 in the save, **unknown**). Float compares verified (`c.le.s` operand order at `0x1B5CCC/0x1B5CE8`).

| id | Pass when |
|---|---|
| 0x18, 0x1a | `A+0x20c ≤ p` |
| 0x19, 0x1c | `A+0x20c ≥ p` |
| 0x1b / 0x1d | `A+0x210 ≤ p` / `A+0x210 ≥ p` |
| 0x2d / 0x2e | `(s16)A+0x82 ≥ 0x4001` / `< 0x4001` (B behind / in front of A's 90° line) |
| 0x2f / 0x30 | `(s16)A+0x80 < 0` / `≥ 0` (side B is on) |
| 0x31 / 0x32 | `(s16)A+0x82 ≥ p` / `< p`, with p **zero-extended** (corrected: p ≥ 0x8000 never passes 0x31) |
| 0x33 | `(s16)A+0x80 ≥ 0x3fff` |
| 0x34 | `(s16)A+0x80 < 0` and `(u16)A+0x80 ≤ 0xbfff` |
| 0x35 | `(s16)A+0x80 ≥ 0x4e38` |
| 0x36 | `(s16)A+0x80 < 0` and `(u16)A+0x80 ≤ 0xb1c6` |
| 0x37 / 0x38 / 0x39 / 0x3a | `(s16)A+0x88` == 0 / 1 / 3 / 2 |
| 0x3b / 0x3c / 0x3d / 0x3e | `(s16)B+0x88` == 0 / 1 / 3 / 2 |
| 0x40 | `B+0x154 == 0x412`, `(s16)B+0x94 ≤ u8 B.rec+0x31`, and `A+0x20c < 1792.0` (raw-checked `0x1B5F1C`) |
| 0xe5 / 0xe6 | `A+0xe04 − floor(A+0xe00) < p` / `≥ p` (`floor` = `fn @ 0x189D18`, the stage floor height at a point, `stage_floor.md`) |
| 0xe7 | `A+0xe04 ≤ p` |

### 3.3 Hit, block and opponent-state flags

`B.rec` = `*(u32)B+0xc0` (B's current record), `B.f` = `(s16)B+0x94` (B's current frame).

| id | Pass when |
|---|---|
| 0x01 | `A+0x258 ≠ 0` (A's attack connected this frame — `frame_data.md` hit consumer) |
| 0x1e | `A+0x258 ≠ 0` and `(A+0x154 & B+0x156) == 0` |
| 0x1f | `B+0x256` (the block flag of the reaction table, **inferred** block) |
| 0x20 | `A+0x259` (A's whiff flag) |
| 0x21 | `(B+0x324 & 0x3c00) ≠ 0x1800` (B's reaction class is not throw-type) |
| 0x22 / 0x25 | `(s16)B+0x152 ≠ 0` / `== 0` |
| 0x23 / 0x24 | `B+0x152 ≠ 0` and `(B+0xc8 & 7)` == 2 / == 1 |
| 0x26 / 0x27 | `(B+0xc8 & 0x407)` == 2 / == 1 |
| 0x28 / 0x29 / 0x2a | `(s16)B+0x154` == 0x412 / 0x217 / 0x10f (B's own attack flags; LP is 0x412) |
| 0x2b | `B+0x154` ∈ {0x412, 0x217} |
| 0x2c | bone group p of `B.rec+0x2c` (§3.7) |
| 0x41 / 0x42 / 0x43 | `(s16)(u8 B.rec+0x30 − B.f)` `<` / `≥` / `==` `(s16)p` |
| 0x44 / 0x45 / 0x46 | the same with `B.rec+0x31` |
| 0x47 | `B.f ≤ u8 B.rec+0x31 + (s16)p`, or else `B.rec+0x30 == 0` |
| 0x48 / 0x49 / 0x4a | `B.f` `≥` / `<` / `==` `(s16)p` |
| 0x4b / 0x4c / 0x4d | `(s16)A+0x9c` `≥` / `<` / `==` `(s16)p` |
| 0x4e / 0x4f / 0x50 | `(s16)A+0xa2` `≥` / `<` / `==` `(s16)p` |
| 0x51 / 0x52 | bytes `A+0x2c2..+0x2c5` all zero / not all zero |
| 0x53 | any of floats `A+0x6b0/+0x6b4/+0x6b8` non-zero |
| 0x54 | 0x53, and `B+0x261 == 0` and `(B+0xc8 & 4) == 0` |
| 0x55 / 0x56 | `B+0xc8 & 4` set (returns 4) / clear |
| 0x57 | `B+0xc8 & 4`, `u8 B.rec+0x1d == 0`, and `A+0x20c ≤ p` |
| 0x58 | `B+0xc8 & 4` and `(s16)A+0x82 ≥ 0x4000` |
| 0x59 | `B+0x25a ≠ 0` and `B+0x261 == 0` |
| 0x5e | `A+0x6bc == 0` (A's health, 16.16, is zero) |
| 0x5f | `(s32)B+0x6bc < (s32)B+0x6c0 / 2` (`+0x6c0` = maximum health, 165.0 in the save) |
| 0x60 / 0x61 | `A+0x19e == 0` / `≠ 0` (`+0x19e` = the side used for the d-pad table, §4.1) |
| 0x62 / 0x63 | 0x60 / 0x61, and `(s16)A+0x82 ≥ 0x4001` |
| 0x64 / 0x65 | 0x60 / 0x61, and `(s16)A+0x82 < 0x4001` |
| 0x66 / 0x67 | `(s16)A+0x2c8 ≠ 0` / `== 0` |
| 0xe8, 0xe9 | `B+0x261 ≠ 0` or `B+0xc8 & 0x400` (raw-checked `0x1B7088`) |
| 0xb4, 0xeb, 0xf9 | 0xb4: `B+0x261 == 0`; 0xeb/0xf9: `A+0x254 ≠ 0`; then all: `(s16)A+0x82 < 0x2aaa` and `(s16)B+0x82 < 0x2aaa` (face to face) |
| 0xf2, 0x100 | `A+0x254 ≠ 0`, `A+0x82 < 0x2aaa` and `B+0x82 ≥ 0x5556` (A faces B's back) |
| 0xf0, 0xfe | `u16 B.rec+0x14 == p`, then face to face as 0xb4 |
| 0xf7, 0x105 | `u16 B.rec+0x14 == p`, `A+0x82 < 0x2aaa`, `B+0x82 ≥ 0x5556` |
| 0xb9 | `B+0x261 == 0`, face to face, and `u16 B.rec+0x14 == p` |

**Throw-style positional ids** (all: gate, then `A+0x82 < 0x2aaa`, then the B-angle test, then B's attack flags,
then the bone group of `B.rec+0x2c` with p, §3.7):

| ids | gate | B angle | `B+0x154` |
|---|---|---|---|
| 0xb5 / 0xb6 / 0xb7 | `B+0x261 == 0` | `< 0x2aaa` | 0x412 / 0x217 / 0x10f |
| 0xb8 | `B+0x261 == 0` | `< 0x2aaa` | 0x412 or 0x217 |
| 0xec·0xfa / 0xed·0xfb / 0xee·0xfc | `B+0x189 == 0` | `< 0x2aaa` | 0x412 / 0x217 / 0x10f |
| 0xef·0xfd | `B+0x189 == 0` | `< 0x2aaa` | 0x412 or 0x217 |
| 0xf3·0x101 / 0xf4·0x102 / 0xf5·0x103 | `B+0x189 == 0` | `≥ 0x5556` | 0x412 / 0x217 / 0x10f |
| 0xf6·0x104 | `B+0x189 == 0` | `≥ 0x5556` | 0x412 or 0x217 |

**Move-group ids** (`fn @ 0x001B4EC0(A, id, p)`: 1 if `id` occurs in the 0-terminated u16 list at
`u32(u32(A+0xb8)+0x13c)`, starting at index p):

| id | Pass when |
|---|---|
| 0x69 | `u16 B.rec+0x14 == p` |
| 0x6a | `u16 B.rec+0x14` is in A's group list from index p |
| 0xba | `B+0x261 == 0`, then as 0xf1 |
| 0xf1, 0xff | `A+0x82 < 0x2aaa`, `B+0x82 < 0x2aaa`, then as 0x6a |
| 0xf8, 0x106 | `A+0x82 < 0x2aaa`, `B+0x82 ≥ 0x5556`, then as 0x6a |

### 3.4 Fighter identity, counters, input flags

| id | Pass when |
|---|---|
| 0x5a / 0x5b / 0x5c | `A+0x268` / `A+0x269` / `A+0x26a` non-zero — **side effect: sets `A+0x179 = 1`** (the input latches of §4.1) |
| 0x6f | p == 0x10: any of bytes `A+0x280..+0x285` non-zero; else any of them `& p` |
| 0x70..0x75 | byte `A+0x280 + (id − 0x70)`: p == 0x10 → non-zero, else `& p` |
| 0x77 | `(s16)A+0x40 == p`, except p == 7 → `A+0x40` ∈ {7, 0x12} and p == 0x13 → ∈ {8, 0x13}. `A+0x40` is the **character id** (P0 = 1, P1 = 4 in the save; the shared sub-lists branch on it with p = 0, 1, 3, 5, 7, 9, 0xC, 0xD, 0x11) |
| 0x78 | `(s16)A+0x40 ≠ p` |
| 0x79 / 0x7a | `(s16)B+0x40` == / ≠ p |
| 0x7b / 0x7c | `(s16)A+0x42` == / ≠ p |
| 0x7d / 0x7e | `(s16)B+0x42` == / ≠ p |
| 0x7f | p ≠ 0: `A+0x19d == p`. p == 0: 1 if `A+0x19d == 0`; else needs `u32@0x2A8BF8 == 7` and (`u32@0x2AF1F8 == 2`, or `u32@0x2AF1F8 == 0` and `u32@0x2AF248 == 10`) — raw-checked `0x1B6420`; the `0x2AF248` getter `0x1AC2E8` is ported: `flow_get_2af248`, diff test `flow_get_2af248` |
| 0x80 | `B+0x19d == p` |
| 0x81 | `u16@(0x30E102 + 0x1c·(s16)A+0x48) == p` |
| 0x82 | `(s32)A+0x50 == p` |
| 0xd6 | `A+0x19b == p` |
| 0xea | `(s32)A+0x6d0 == p` |
| 0x8a..0x90 | `u16` at `A+0x2d6 / 0x2d8 / 0x2da / 0x2dc / 0x2de / 0x16a / 0x2e0` (in that order) `≥ p` |
| 0x91..0x97 | the same seven fields `≤ p` |
| 0x98..0x9e | the same seven fields `== p` |
| 0x9f..0xa4 / 0xa5..0xaa / 0xab..0xb0 | `B+0x2d6/2d8/2da/2dc/2de/16a` `≥` / `≤` / `==` p (no `+0x2e0` for B) |
| 0xb1 / 0xb2 / 0xb3 | `(s32)A+0xcc` `≥` / `≤` / `==` `(s16)p` |
| 0xc6 | `v == p` with `v` = 0 if `B+0x8e < A+0x8e`, 1 if `A+0x8e < B+0x8e`, 2 if equal (s16) |
| 0xc7 | `v == p` with `v` = 2 if `A+0x90 == −1` and `B+0x90 == −1`, else 0 if `(s16)A+0x90 > 0`, else 1 |
| 0x68 | p < 2: fighter `F = u32@(0x2A9420 + 4p)`; p ≥ 2: if `p < count + 2` (`count` = `fighter_count()`), `F = fighter_at(0) + (count − 2)·0xf20` (sic: the index does not depend on p; raw-checked `0x1B632C`), else 0. Then pass when `F.rec+0x28 & 0x20` and `(s16)F+0x9c == 1` |

### 3.5 Game state, randomness, timers

`T` = `u32@0x35601C` (a frame counter; 847 in the save, also the defender seed in `frame_data.md`).

| id | Pass when |
|---|---|
| 0x6b / 0x6c | `u32@0x3560CC` == 1 / ≠ 1 (inside / outside the look-ahead walk of `0x1A1BF8`) |
| 0x6d | (corrected) `u32@0x3560CC == 0`: 1. Any other value: `e = u32@0x3560D0` (the outer entry) must be non-null, `(s16)A+0x94 ≥ e+0x10 − p`, `(s16)A+0x94 ≤ e+0x11`, and `(s16)A+0x14a > 0` |
| 0x83 | `u32@0x1CC9CB8` (non-zero) |
| 0x84 | `fn @ 0x25C520(A) == p` (demo recorder: u16 at `+0x12` of A's node in the list `*(u32@0x357468)+0x1b0`, −1 if absent) |
| 0x85 | `u16@0x2AE60E == p` |
| 0x86 | `p0 = u32@0x2AF5B0` non-null and `(s16)p0+0x32 == 9` — the `0x2AF5B0` getter `0x1AD460` is ported: `flow_get_2af5b0`, diff test `flow_get_2af5b0` |
| 0x87 | `(s32)T ≥ p + (u16)A+0x2e2 % 90` (unsigned `%`, signed compare; raw-checked `0x1B6510`) |
| 0x88 / 0x89 | demo active and `u32@(*(u32@0x357468) + 0x1db4)` / `+0x1db0` non-zero |
| 0xbb | `rand() % p == 0` with the runtime LCG `fn @ 0x2A2538` (signed `%`; **advances the RNG**) |
| 0xbc | `((T + A+0x2e2) & 1) == (p & 1)` |
| 0xbe / 0xc2 | `((T + A+0x2e2) ^ p) & 3` / `& 7` == 0 |
| 0xbd / 0xbf / 0xc0 / 0xc1 | `(T + A+0x2e2) % n == p % n` for n = 3 / 5 / 6 / 7 — **both unsigned** (`divu`, raw `0x1B65D8`; Ghidra shows a signed `%`) |
| 0xc3 / 0xc5 | `u32@0x357830` (game-flow state, `fn @ 0x1BB590`) == 10 / == p |
| 0xc4 | `u32@0x357D38` (main mode) == p |
| 0xc8 | bit of `u32@0x357838` chosen by p: 0→1, 1→2, 2→0x20, 3→4, 4→8, 5→0x10 (other p → 0) |
| 0xc9 | `u32@0x356078 == p` |
| 0xca | if `u32@0x357D78 ≤ u32@0x356078`: 1; else 1 when `u16(u32@0x2A9420)+0x8e ≥ u32@0x357D74` or `u16(u32@0x2A9424)+0x8e ≥ u32@0x357D74`, else 0 |
| 0xcb | `u32@0x357D44` (sub-mode) == p |
| 0xcc | `u32@0x2A8BF8 == 2` |
| 0xcd | `u32@0x2A8C28 == p` |
| 0xce / 0xcf | `u32@0x357D5C` == / ≠ p |
| 0xd0 / 0xd1 | `u32@0x3577E0` == / ≠ p (getter `0x1A7270`, ported: `flow_get_3577e0`) |
| 0xd3 | p = 0: 0 (`fn @ 0x1EB8F8` returns 1); p = 1, 2: 1 (`0x1EB8F0`/`0x1EB900` return 0); other p: 0 |
| 0xd4 | `u8@0x2A8C15` |
| 0xd5 | `u8@0x2A8C16 == p` |

### 3.6 Bone heights — ids 0xd7..0xde (read; raw-checked `0x1B6950..0x1B6A64`)

Raw-checked in full and verified by the diff test. The height correction `g = fn @ 0x1AF0F8(A)`
(`t4r::fight::height_correction`, diff test `fight_height_correction`), with `y = A+0x04`:
- `A+0x270 ≠ 0`: `v = (A+0x304 + (A+0x2f0 − 6.0)·f32@0x354ED0) + (A+0x308 − (−A+0x300 + A+0x2fc))`,
  `g = v − y` (corrected: the branch skips the `y − v` step);
- otherwise: `v = −A+0x2f0 + (A+0x2ec + 6.0)`, `g = (y − v) − y`.

Point and height for bone `k`, with `g = fn @ 0x1AF0F8(A)` (a height correction from `A+0x270/+0x2ec/+0x2f0/
+0x2fc/+0x300/+0x304/+0x308`) and `floor()` = `fn @ 0x189D18` (stage floor height, `stage_floor.md`):

- `A+0x4c == 0`: node `n = u32(u32(A+0xf08)+0x18c) + k·0x90`; `top = n+0x74 + g`, `fl = floor(n+0x70)`.
- `A+0x4c` 1..7 and the demo active: `k' = k < 0x6f ? u16@(0x2B0AC8 + 2k) : 0xd`;
  `n = u32(u32(A+0xf0c)+0x24) + k'·0x40`; `top = n+0x34 + g`, `fl = floor(n+0x30)`.
- `A+0x4c` 1..7, no demo: `top = A+0xe04 + g`, `fl = floor(A+0xe00) + 800.0`.
- `A+0x4c ≥ 8`: the id fails.

| id | k | Pass when |
|---|---|---|
| 0xd8 / 0xd9 / 0xda / 0xdb / 0xdc / 0xdd | 0 / 0xc / 8 / 0x14 / 0x10 / 3 | `top − fl ≤ p` and `A+0x644 < 0.0` |
| 0xd7 | p | `top ≤ fl`. In the third case (corrected) `top = ((A+0xe04 − A+0x2ec) − 6.0) + A+0x2f0` **without `g`**, and `fl = floor(A+0xe00) + 800.0` |
| 0xde | p | `fn @ 0x18A750(pt, 5) − 100.0 ≤ pt+4` with `pt` the point of the three choices (the third without +800); `0x18A750` = the lowest surface of collision layer 5 above the point (`stage_floor.md` §"Layer query") |

### 3.7 Bone groups — `fn @ 0x001B4C60(bytes, p)` (verified, jump table `0x0030B210`)

p == 0 → 1. Else 1 if any of the **four bytes** at `record+0x2c` (both hitbox `{bone, flag}` pairs) is in the
group of p:

| p | group |
|---|---|
| 1 | 1, 2, 0x1b..0x22 |
| 3 | 3, 4, 0x16, 0x55..0x59, 0x5c..0x6e |
| 7 | 7, 0x28 |
| 8 | 8, 0x37..0x45 |
| 0xb | 0xb, 0x2e, 7, 0x28 |
| 0xc | 0xc, 0x46..0x54 |
| 0xd | 0xd |
| 0xe / 0xf / 0x12 / 0x13 | {0xe, 0x31} / {0xf, 0x32} / {0x12, 0x35} / {0x13, 0x36} |
| 0x10 | 0x10, 0x11, 0x17, 0x18 |
| 0x14 | 0x14, 0x15, 0x19, 0x1a |
| 2, 4, 5, 6, 9, 0xa, 0x11, ≥ 0x15 | exactly p |

(LP's hitbox bone is 0x0C, RP's 0x08, LK's 0x14 — `frame_data.md`; the groups look like a limb and its
sub-nodes, **inferred**.)

## 4. Commands — `fn @ 0x0019DD08(fighter, entry)` (verified)

### 4.1 The fighter's input words (verified, writer `fn @ 0x0019DA48` + history `fn @ 0x0019D8D8`)

`fn @ 0x0019F200` calls `0x19DA48(fighter, side, state, edge)` then `0x19D8D8(fighter)` once per frame.
`fighter+0x19d` selects the source: 0 = pad (port `fighter+0x3e`), 1 = CPU (verified: P1 has 1 in the save
and ignores pad 1 until patched to 0). `side` is `fighter+0x19e` (read; P0 = 0, P1 = 1 in the save, and P1
holding raw right `0x2000` produced `+0x6cc = 0x10`, numpad 4). `state`
/ `edge` are the remapped pad bits (`docs/specs/input.md`: `0x80` □, `0x10` △, `0x40` ×, `0x20` ○, `0x04` L1,
`0x08` R1, `0xf000` d-pad) or the CPU's equivalent (`fn @ 0x1C3A08`).

- **`+0x6ca` buttons**: bits 0–3 pressed this frame, 4–7 held, 8–11 not held, in the order **□ △ × ○**
  (bit 0/4/8 = □ …). With the save's mapping □ = LP, △ = RP, × = LK (verified by injection,
  `main_loop.md`), so bit 0 = LP, 1 = RP, 2 = LK, 3 = RK (○, **inferred**). Idle = `0xF00` (save).
- **`+0x6cc` held direction**: `1 << n`, `n` = numpad direction 1..9 (5 = neutral, 4/6 = back/forward)
  looked up in the d-pad table `0x0030A090 + 0x12·side` (side 0: 1 = down+left, 4 = left, 6 = right …; side 1
  mirrors left/right). Plus L1 held → `0x2000`, R1 held → `0x4000`, L1 pressed → `0x800`, R1 pressed →
  `0x1000`. Idle = `0x20` (save).
- **`+0x6ce` new direction**: `1 << n` of a direction entered this frame; `0x20` when it returned to neutral;
  `1` (n = 0) when nothing changed. Same L1/R1 bits as `+0x6cc`. Idle = `1` (save).
- `+0x6d4` = the last `state`. `+0x268/+0x269/+0x26a` latch □ pressed / △ pressed / □+△ held with one pressed
  (cleared when neither is pressed), only while `+0x179 == 0` or all three are clear.
- History (`0x19D8D8`): ring of 256 frames, write index `+0x6dc` (0..255, next slot): `+0x6ea[i]` = `+0x6ca`,
  `+0x8ea[i]` = `+0x6cc`, `+0xaea[i]` = `+0x6ce`. A 25-slot change-only log lives at `+0xcea/+0xd1c/+0xd4e` (index
  `+0x6e0`; not read by the matcher). The log fires only on a change: with `+0x6d8` set, held buttons
  (`+0x6ca & 0xf0` vs the masked `+0x6e4`) or held direction (`+0x6cc` vs `+0x6e6`) — a held-button change logs
  the masked buttons with a zero new-direction and zeroes `+0x6e8`; with `+0x6d8` clear, any change of the
  packed `{+0x6ca, +0x6cc}` vs `{+0x6e4, +0x6e6}` or of `+0x6ce` vs `+0x6e8`, logging the full words. A logged
  frame advances `+0x6e0` (wraps past `0x17`) and refreshes `+0x6e4/+0x6e6` (+ `+0x6e8`, except the
  held-button path). Returns the new `+0x6dc`. (ported: `input_history_record`, diff test `input_history_record`)
  `fn @ 0x0019D838` clears all of it.

### 4.2 One step `{u16 dir, u16 btn}` against one frame `(K, D, P)` = (`+0x6ca`, `+0x6cc`, `+0x6ce`)

1. **Direction**: `m = dir & 0x87ff`. If `m ≠ 0`: need `m & D`, and if `dir & 0x400` also `m & P` (bit 0x400 =
   "must be freshly entered"). Else (m == 0) any direction. Fail → 0.
2. **Bypass**: `bypass = (s32)fighter+0x6d0 == 1 && !(entry+0x0c & 0x40000)`. With bypass the step passes iff
   `btn == 0`.
3. **Buttons**: `K == 0x4004` → `btn == 0`. Else by `btn`: `0` → 1; `0x4000` → no button pressed
   (`K & 0xf == 0`); `0x4001` → none held (`K & 0xf0 == 0`); `0x4002` → `K & 0xf`; `0x4003` → `K & 0xf0`.
4. Otherwise `pr = btn & 0xf` (must be pressed), `hd = btn & 0xf0` (must be held), `rl = btn & 0xf00` (must be
   released), `Kx = K`. If `dir & 0x7800`: `dir` bits 0x800/0x1000 add 0x1000/0x2000 to `pr`, bits 0x2000/0x4000
   add 0x4000/0x8000 to `hd`; `D` bits 0x800/0x1000/0x2000/0x4000 add 0x1000/0x2000/0x4000/0x8000 to `Kx`.
5. If `pr ≠ 0`: `btn & 0x1000` → need any of `pr` in `Kx`. Else `btn & 0x2000` → convert: `hd |=` the held bits
   of every pressed bit (1→0x10, 2→0x20, 4→0x40, 8→0x80, 0x1000→0x4000, 0x2000→0x8000), then need any of `pr`.
   Neither → need **all** of `pr`.
6. Need all of `hd` and all of `rl` in `Kx`.

So `0x2001` (the usual LP) = LP pressed; `0x200A` = RP+RK with one pressed this frame and the other held; a
plain `0x000A` would need both pressed on the same frame.

### 4.3 `0x19DD08` itself

- `entry+0x13 ≠ 0` → 1.
- `dir < 0x8000`: one step against the current frame (§4.2).
- `0x8001` / `0x8002` (**dash forward / back**, **inferred** names): needs `P & 0x87ff` == 0x40 / 0x10 this
  frame. Then in the `+0x8ea` history starting at the previous frame (`index − 2`, wrapping 0 → 255): ≥ 1
  frame of exactly `0x20` (neutral), then ≥ 1 frame of exactly 0x40 / 0x10, then any other value. With `n`
  neutral and `f` direction frames it passes iff `(n − 1) + (f − 1) ≤ 18` (counter 19, one decrement per extra
  frame, fail at 0).
- `0x8000`, `0x8003`, `0x8004` → 0 (the walk never passes them here).
- `≥ 0x8005` **command sequence**: table at `u32(fighter+0x58) + 0x12c`, entry `(dir − 0x8005)·8` =
  `{u16 W, u16 N, ptr steps}` (steps = N `{dir, btn}` pairs). Matched backwards:
  - If the last step's `btn ≠ 0`, it must match the current frame (live `K/D/P`, §4.2, bypass applies) — else
    0; with N = 1 → 1. Scanning then starts one frame back. If its `btn == 0` it is matched from the history
    like the others, starting at the current frame.
  - Up to `W − 1` history frames, newest first (`+0x6ea/+0x8ea/+0xaea` at the ring index): if the frame
    matches the current step, step back (all steps done → 1); if not and `K' & 0xf ≠ 0` (a button pressed on
    that frame) → 0; else skip the frame. Out of frames → 0.

## 5. The walk — `fn @ 0x001A04C0(list, frame, self, other)` (verified, harness run in §6)

1. `u32@0x3577DC = 1`, `u32@0x3577D8 = 1` (the second store is in the `jal` delay slot), clear self's class
   cache (`0x1B5058`). Return pointer `ret = 0`.
2. Per entry `e` (loop): `0x8000` → go to 6. `0x8003` → `ret = e`, `e = sub-list entry` (§1) and evaluate it
   as a normal entry (even if it is a sentinel). `0x8004` → `e = ret + 0x14`, loop.
3. If `frame ≤ e+0x11`: `0x3577D8 = 0`. If `frame < e+0x10` or `frame > e+0x11`: next entry.
4. If `u32@0x2A8BF8 == 7`: `0x3577DC = 0` when `u32 e+0x00 ≠ 0` or the list contains id 0x5a, 0x5b or 0x5c.
5. `0x19DD08(self, e)` fails → next. `0x1B4F38` (list has ids 0xeb..0x106) → next (those entries are handled
   by `fn @ 0x001A06F0`, below). `0x1A4460(e, self, other)` fails → next. Else **fire**: `fn @ 0x001A0448(e,
   self, other)` runs `0x1C1240(req, self, 1)` then `0x1C1240(req, self, 0)` for every pair of the list; if
   `(e+0x0c & 0x3c00) ≠ 0x2400` go to 6 with this entry, else next.
6. `v = e+0x0c`. If `v == 0x3fff` and `e` is not the end: skip to the end entry and take its `+0x0c`.
   If `(v & 0x3f) == 0x10`, `e` is not the end and `(s16)self+0x2d0 ≠ 0`: continue at `e + 0x14` (step 2).
   Else return `e` (the fired entry, or the `0x8000` end entry when nothing fired).

Raw-code details the port reproduces (verified by the diff tests `fight_transition_walk`,
`fight_command_match`, 2026-12-04):

- The `0x3fff` skip in step 6 looks for a `0x8000` entry, not a `0x8004`. A fired entry inside a sub-list
  therefore skips past the sub-list's return into whatever follows it in memory.
- A `0x8004` with no pending `0x8003` resumes at address `0x14` (`ret` starts at 0). The data never does this.
- In mode 7 the "has input" test of step 4 reads the entry's first **word** (`dir | btn << 16`), so an entry with
  only a button condition also clears `0x3577DC`.
- `0x1A0448` passes `(req, self, phase)`: the effect routine never receives `other` (it reads `self+0x68`).
- `0x19DD08` returns the raw value for buttons `0x4002`/`0x4003` (`K & 0xf`, `K & 0xf0`), not 1. The caller only
  tests for non-zero. Dashes and sequences return 0 or 1.
- With the bypass (`+0x6d0 == 1`), a sequence whose last step has buttons fails at once. History steps still
  check their direction, then pass only when `btn == 0`.

`0x3577D8 == 1` afterwards means no entry's window was still open; `0x1A1BF8` then runs the pose evaluator
`fn @ 0x1B2438(self, 0)`. `0x3577DC == 0` sets `self+0x278 = 1`.

**Siblings (read):** `fn @ 0x001A06F0` is the same walk (same `0x8003`/`0x8004` call and return) for
entries **with** the positional ids: it requires `0x1B4F38` to be non-zero, and has no globals, no cache clear
and no `0x3fff`/`0x10` continuation; it returns the first fired entry whose class type is not `0x2400`, or the
end. `fn @ 0x001A0840` (ported: `transition_walk_76`, diff test `fight_transition_walk_76`) walks only
entries whose list contains id **0x76** (the gate `0x1B4FC8(e, 0x76)` runs first) and checks the window,
`0x19DD08` and `0x1A4460`; it returns the first fired entry whose class type is not `0x2400`, **0** when a
`0x2400`-class entry fired (the scan continues past it), and the end entry when nothing fired.
Single callers: `fn @ 0x001A1BF8` → `0x1A04C0`, `fn @ 0x001A1948` → `0x1A06F0`,
`fn @ 0x001A1A90` → `0x1A0840`; `0x1A1BF8` is called from `fn @ 0x001A16F8` and five times from
`fn @ 0x001A6348`.

**Applying the result — `fn @ 0x001A1BF8(self, other)`:** now documented from the raw code, with replays, in
`transitions.md` §4: the three queue kinds (fired entry, look-ahead, end of move), their field writes and order,
and the pickup gate. Correction to the earlier reading: `+0x322` is a frame of the move being **left**, not the
new move's start frame.

### 5.1 Effects — `fn @ 0x001C1240(req, F, phase)` (verified; diff tests `fight_req_effect`, `fight_transition_walk_e2e`)

Verified on the raw code and by the diff test (every id 0..0xc0 in both phases, the outside callees as logging
stand-ins on both sides): `e = id & 0x7fff`, return if bit 15 is clear; `O = *(u32)F+0x68` (the opponent);
`p` = the u16 param, `ps` = `(s16)p`, `pf` = `float(p)` (unsigned convert). **Phase 1** (`phase ≠ 0`) returns
at once when `F+0x4c` is 1..7 and handles only `e = 0x0c..0x21`; **phase 0** handles the rest; ids not listed
do nothing.

**Phase 1 — presentation** (no fighter state). The staging block at `0x361040` holds a point as three s32
(`+0x0/+0x4/+0x8`) and three s16 direction words (`+0x10/+0x12/+0x14`). A *bone point* of fighter X for an
index b is: b = 0x70 → the floats `X+0x610..+0x618`, b = 0x71 → `X+0x620..+0x628`, b < 0x70 → skeleton node b
(`u32(u32(X+0xf08)+0x18c) + 0x90·b + 0x70`), each float truncated to int (`cvt.w.s`); b > 0x71 leaves the
point as it was. Except for 0x1a/0x1b, every phase-1 id first stores F's bone point for b = p.

| e | Effect (S = `0x361040`; "clear" = the three direction words = 0) |
|---|---|
| 0x0c | `fn @ 0x220F38(F+0x3c, 1)` (rumble), clear, `fn @ 0x23BFF8(u16 F+0x3e, S)` |
| 0x0d | clear, `fn @ 0x23BFF8(u16 O+0x3e, S)` |
| 0x0e / 0x0f / 0x11 | clear, `fn @ 0x23C178(k, S)` for k = 0 then 1 / 7 then 8 / 5 |
| 0x10 | clear, then `0x23C178(9, S)` — skipped when `F+0x4c == 0` and p = 0x10 with bit 0, or p = 0x14 with bit 1, set in the pad word `u32@(0x1CE6D80 + 16·(F+0x3c & 1))` (`fn @ 0x186C28`) |
| 0x12..0x19 | nothing (after the point) |
| 0x1a | point = `fn @ 0x1A89C8(tmp, p >> 8)` (a scene object point, four floats) truncated; `0x23C178(p & 0xff, S)` |
| 0x1b | point = F's bone point `p >> 8`; `0x23C178(p & 0xff, S)` |
| 0x1c | return if `O+0x4c` is 1..7; point = O's bone point `p >> 8`; `0x23C178(p & 0xff, S)` |
| 0x1d | the direction words = `(s16)to_int` of node `p & 0xff` − node `p >> 8` (x, y, z); then the x word is overwritten with p (the handler's exit branch lands in the next handler's delay slot) |
| 0x1e / 0x1f / 0x20 | direction word x / y / z = p |
| 0x21 | the vector `{0, 0, 1000, 1}` (rodata `0x30B9E0`) turned about y by `turn(ps)` (below) through a VU0 matrix–vector product (rows `(c,0,−s,0) (0,1,0,0) (s,0,c,0) (0,0,0,1)` built as `0 + c`, `0 − s`; fused accumulation); x and z words = `(s16)to_int` |

`turn(v)` = `float((s16)(v % 0xffff)) · 2 · π / 65535` (as `(x + x) · π / 65535`), then once: above π → − 2π,
below −π → + 2π. The gp constants it uses (`0x3550AC..0x355120`) are only π, −π, 2π and 65535.

**Phase 0 — state** (`=` set, `+=`/`−=`/`|=`/`&=` with p; "O." = on the opponent; u16 arithmetic wraps):

| e | Effect |
|---|---|
| 0x01..0x04 / 0x05..0x08 | `fn @ 0x216538` / `fn @ 0x216570` with 0, 1, 2, p |
| 0x09 | `fn @ 0x241AD8(X+0x3c, F+0xe00)` with X = O when `F+0x4c == 6`, else F; then `fn @ 0x220F38(F+0x3c, 2)` |
| 0x0a | `fn @ 0x241CA8(F+0x3c, F+0xe00, F+0x290)` |
| 0x22 / 0x23 / 0x24 | `F+0x28a = p`, `F+0x26c` = 1 / 2 / 3 |
| 0x26 / 0x27 / 0x28 | `F+0x2d6` / `+0x2d8` / `+0x2da` = p; 0x29..0x2b the same on O |
| 0x2c / 0x2d / 0x2e | `F+0x2dc` = / += / −= p; 0x3e..0x40 the same on O |
| 0x2f / 0x30 / 0x31 | `F+0x16a` = / += / −= p |
| 0x32..0x36 | `F+0x2de` = / += / −= / \|= / &= p; 0x41..0x45 the same on O |
| 0x37 / 0x38 / 0x39 | `F+0x2e0` = p / `p + F+0x2e0` / `F+0x2e0 − p` |
| 0x3a / 0x3b / 0x3c / 0x3d | `F+0x2e0` = `p + F+0x9c` / `p − F+0x9c` / `p + F+0x94` / `p − F+0x94` |
| 0x47, 0x48, 0x4e..0x51, 0x58, 0x59, 0x5c, 0x6f, 0x71, 0x8e, 0x8f, 0x92, 0x93, 0x94, 0xaa | byte = p at `F+` 0x17f, 0x187, 0x193, 0x189, 0x18a, 0x182, 0x18e, 0x18f, 0x192, 0x17a, 0x17b, 0x191, 0x19b, 0x18c, 0x271, 0x272, 0x197 (in that order); 0x52: `O+0x182`; 0x90: `O+0x19b`; 0x4d: `F+0x188`; 0x5a: `F+0x190` |
| 0x49 / 0x4a / 0x4b / 0x55 | u16 `F+0x2c8` / `+0x2c6` / `+0x148` / `+0x160` = p |
| 0x53 | `F+0xc8` (u32 state flags) = p |
| 0x54 | `F+0x154` (attack flags) = p |
| 0x56 | `F+0x25e = O+0x25e = (p == 0)` |
| 0x57 | `F+0x18b = p ? 2 : 0` |
| 0x5b | `F+0x2b4 = ps + to_int(w · 65535 / 2π)`, w = the facing float `F+0x20` wrapped once into [−π, π] as in `turn`, plus 2π when negative |
| 0x5d..0x65 | `F+0x326` = p / `p + F+0x94` / `F+0x94 − p` / `p + 0x1000` / `p + 0x2000` / `p + F+0x9c` / `F+0x9c − p` / `p + 0x4000` / `p − 0x8000` |
| 0x66 / 0x67 / 0x68 | `r = rand() % p` (`fn @ 0x2A2538`, signed, **advances the RNG**; p = 0 leaves r = rand(), the divider's remainder on a zero divisor): `F+0x326` = r (1 when `r & 0xffff == 0`) / `F+0x94 + r` / `F+0x9c + r` |
| 0x69 | `fn @ 0x1A1B90(F, O, p)`: `O+0x328 = p`, `O+0xb8 = F+0xb8`, `O+0x334 = record(F, p)` (looked up on **F**), `O+0x324 = 0x40`, `O+0x322 = 1`, byte `O+0x178 = 2`, `O+0x32a = 0`, bytes `O+0x330..+0x333 = 0`, `O+0x94 = 1` |
| 0x6a / 0x6b | `F+0xcc` = / += ps; 0x6c/0x6d the same on O |
| 0x6e | `dst = record(p)` (`0x1A0250`): copy the current record (`*(u32)F+0xc0`) over `dst` except `dst`'s motion pointer (+0x00), then `F+0xbc = F+0xc0 = dst` — **writes moveset data in RAM** |
| 0x70 | `F+0xc4 = record(p)`, `F+0x17c = (u8)F+0x94` |
| 0x72 / 0x8d | float `F+0x100` / `F+0x670` = `ps / 4096` |
| 0x73 | `t = u32(u32(F+0xb8)+0xf4) + 12p`: `F+0x314 = t`, `F+0x2b8 = u32 t+8`, `F+0x2ae = u16 t+0`, float `F+0x2e8 = (s16)t+2`, `F+0x2b0 = u16 t+4`; 0x77 the same into O (F's table); 0x7a copies `F+0x314`'s entry into O (if set); 0x7b copies `F+0x2b8/+0x2ae/+0x2e8/+0x2b0` to O |
| 0x74 / 0x75 | `F+0x2b2` = `p + F+0x290` / `F+0x7c + ps − 0x8000`; 0x78/0x79 write O+0x2b2 from F's fields |
| 0x76 | `F+0x26f = p`; zero `F+0x300`, byte `F+0x270`, `F+0x2ec`, `F+0x2f0`, `F+0x2fc` |
| 0x7e / 0x80 | `F+0x300 = F+0x2f0` = `float(ps)` / `F+0x2f4 + float(ps)` |
| 0x81 | `F+0x2ae = 0xff`, `F+0x2e8 = F+0x2f8 + float(ps)` |
| 0x82 | float `F+0xfc = float(ps)` |
| 0x83 / 0x84 | `F+0x162 = p`, `F+0x18d` = 0 / 1 |
| 0x85 / 0x86 | turn F / O by p: `+0x7e += p`, `+0x0e += p`, float `+0x20 += turn(ps)`, the sum wrapped once into [−π, π] the same way |
| 0x87 / 0x88 | `F+0x16c` / `F+0x16e` = p |
| 0x89 | float `F+0x04 = pf` |
| 0x8a | `F+0x04 = floor(F+0xe00) + pf`, `F+0xe04 +=` (new − old `F+0x04`) |
| 0x8b / 0x8c | `fn @ 0x18DE48(F+0x3c, 0)`: `u32@(0x357AC8 + 4·port) = 0`, `u32@(0x357AD0 + 4·port) = 0` (ported: `flow_clear_357ac8_set_357ad0`, diff test `flow_clear_357ac8_set_357ad0`) / `fn @ 0x193A90(u32 F+0xf08, 0)` (scene graph, outside the fight core; its callee `0x18FD20(node, v)` sets `node+0 = 1`, `node+1 = v` and returns 1 — ported: `scene_node_mark`, diff test `scene_node_mark`) |
| 0x91 | if `F+0x4c == 0` and `(s32)p < u32(u32(F+0xf08)+0x1e8)`: `u32(F+0xf08)+0x1f0 = p`, `F+0x320 = p` |
| 0x96..0x99 / 0x9a..0x9d | `fn @ 0x1A8110(F / O, p, 0..3)` |
| 0x9e / 0x9f | `u32@0x357850` / `u32@0x357854` = p |
| 0xa0 / 0xa1..0xa3 | `fn @ 0x1FEE60(7, 7, u32@0x357854)` / `fn @ 0x1FEED8(7, 7, u32@0x357854, 0xe6..0xe8)` |
| 0xa4 | pose evaluator `fn @ 0x1B2438(F, record(p))` |
| 0xa5 / 0xa7 / 0xa8 | `u32@0x2AF254 += ps` (`fn @ 0x1AC530`) / `u32@0x2AF258 = u32@0x2AF254 = 0` (`0x1AC548`) / `u32@0x2AF5A8 = 0x78` (`0x1AC560`); 0xa6 = 0xa7 when `O+0xc8 & 0x402 == 2` |
| 0xa9 | if `u32@0x2A8BF8 == 7`: `F+0x196 = p` |
| 0xab | if `u32@0x2A8BF8 == 7` and `F+0x4c == 0`: v = node 0 y + `height_correction(F)` − floor(node 0) (§3.6); `F+0x27b = 1` when `pf < v` or `F+0x644 ≥ 0` |
| 0xac..0xb8 | 0xac..0xb5 first set `F+0x185 = 1` (0xac and 0xb6 do nothing else); then 0xad/0xae/0xaf/0xb0/0xb1 set the block `F+0xec4..+0xed2` (lo = `p & 0xff`, hi = `float(p >> 8)`), 0xb2 sets `F+0xedc/+0xee0/+0xee2`, 0xb3/0xb4/0xb5 set `F+0xef0 = p`, `F+0xeec = 0` and call `fn @ 0x21E890(0x2CA540, 8, F, F, p, 0xb5 ? 0 : F+0x3c + 1)` |
| 0xb7 / 0xb8 | `F+0xeb4/+0xeb8/+0xeba` (same lo/hi pattern) |
| 0xb9 / 0xba / 0xbb | if `fn @ 0x1C1188(F, ps)`: `fn @ 0x226BE8(0 / F / O, 0 / 1 / 2, p)` (camera). `0x1C1188` = 1 when `F+0x4c ≠ 0`; otherwise 0 when ps is already in the eight s16 slots at `F+0x29c`, else ps goes into the first slot holding −1 (if any) and 1 |
| 0xbc | if `(s16)F+0x42 ≠ 0x12`: `fn @ 0x224A48(F, p, 2, 0x10f)` |
| 0xbd | `F+0x168 = p` unless `(s16)F+0x14c ≠ 0` and `(s16)F+0x168 == 1` |
| 0xbe | `F+0x0e = F+0x7e =` u16 at `u32(F+0xf10)+0x1120` |
| 0xbf | the vector `{F+0x0, F+0x4, F+0x8, 1.0}` transformed in place by `fn @ 0x255B38(u32(F+0xf10)+0x1010, v)`; x and z go to `F+0x0/+0x8` and `F+0xe00/+0xe08` |

The callees outside the fight core (sound `0x216538/0x216570`, particles `0x241AD8/0x241CA8/0x23C178/0x23BFF8`,
rumble `0x220F38`, scene `0x1A89C8/0x1A8110/0x193A90/0x255B38`, text `0x1FEE60/0x1FEED8`, task `0x21E890`, camera
`0x226BE8`, hit effect `0x224A48`) are hooks of the port (`EffectHooks`, no-ops by default); the pose evaluator
(0xa4) defaults to the port of `0x1B2438`.

## 6. Checks run

- LP entry on real data (verified): P0 of `mid_fight2` (`fighter 0x2A95B0`, record `0x135C794`, frame 63) —
  its +0x0c list has 13 entries (11 `0x8003` calls + direct entries); sub-list `0x22E` contains
  `{dir 0x0020, btn 0x2001, id 0x010A, flags 0x104, window 1..255}` (neutral + LP). `--call 1A0250
  i:0x2A95B0 i:0x10A` on the save returns `0x135E438`, the LP record measured in `frame_data.md`.
- The walk (verified): `--load mid_fight2_mem.bin@0 --load mid_fight2_spr.bin@70000000 --call 1A04C0
  i:0x133B7AC i:63 i:0x2A95B0 i:0x2AA4D0` returns the end entry `0x133B914`; with P0's `+0x6ca/+0x6cc/+0x6ce`
  patched to `0xE11/0x20/0x1` (LP pressed, neutral) it returns `0x1353CA8`, the LP entry.
- Fields from the save: `+0x6ca = 0xF00`, `+0x6cc = 0x20`, `+0x6ce = 1` idle; `+0x40` = 1 / 4, `+0x3c/+0x3e` =
  player index; `+0x6c0 = +0x6bc = 165.0`; `+0x6d0 = 2`; `+0x20c = +0x1c4[1] = 1332.6` = the x–z distance
  between `+0xe00/+0xe08` of the two fighters.
- The real routines together (verified): `fight_transition_walk_e2e` runs `0x1A04C0` with its own `0x1B5088` and
  `0x1C1240` against `transition_walk` with `req_condition` / `req_effect` (4000 samples, about a quarter fire
  an entry with effects); `move_hit_condition_e2e` does the same for `0x1A4298` (6000 samples). Only the facing
  routine, the layer query and the effects' outside callees are stand-ins.

## 7. Open

1. ~~Raw-code check of the `0x1C1240` table~~ — done, §5.1 verified (`fight_req_effect`). The meaning of
   the effect fields (`+0xec4..+0xef0`, `+0x2ae..+0x2b8`, `+0x2ec..+0x304`) is unknown.
2. ~~`0x1A1BF8`'s look-ahead and chain branches~~ — done, `transitions.md` §4 (open items of the chain are
   in `transitions.md` §11).
3. Names of many fighter fields used above (`+0x154/+0x156` values 0x412/0x217/0x10f, `+0x261`, `+0x267`,
   `+0x189`, `+0x2c2..+0x2c5`, `+0x280..+0x285`, `+0x2d6..+0x2e2`, `+0x6d0`, `+0x8e`, `+0x90`).
4. The game-struct words `0x2A8BF8` (7 = a mode with the `0x3577DC` rule, 9 = demo), `0x2A8C15/16/28`.
