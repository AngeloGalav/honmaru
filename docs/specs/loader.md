# The resource loader (DATA.BIN records into RAM)

Status: **verified** 2026-12-18 from listings (`build/re/disasm.s`, `docker/ghidra.sh decompile`) and the
main_menu capture, unless a line says otherwise. Facts only; the port is `core/fight/loader.{h,cpp}`, the diff
tests `tools/diffharness/diff_loader.cpp`.

Every screen and the fight get their DATA.BIN records through **resource slots**. A screen requests a slot
(record kind + file number + destination); the servicer `0x203E00` (main loop step 9, main_loop.md) resolves
the record, queues a read, waits for it, runs the slot kind's post-load hook and marks the slot loaded. Screens
poll `0x201A88(slot)` (loaded) in their setup sub-states (menus.md §3.2 sub 1, §8 sub 1).

Three layers:

1. the slot table `0x2C1148` and its small routines (§2);
2. the servicer `0x203E00` and the post-load hooks `0x202D78` / `0x203978` (§3);
3. the read queue `0x1CC8800`, its pump `0x214CB8` (loop tail, main_loop.md step 11) and, below it, the
   IOP sector read (§4).

The native engine keeps layers 1–3 as the original's and replaces only the IOP call under the pump (§4.4).

## 1. Record numbers

`0x196F98(file, kind)` returns the index **row**; the record is row − 1 (modes.md §6). The index is at
`0x313380 + 16·row`: +0 sector (from the start of DATA.BIN), +4 size, +8 checksum, +0xC u16 row, +0xE s16
key (−1: the record is stored plain; data_bin.md). The resolver table `0x309760` has 71 rows of
`{s32 a, s32 read type, s32 type, s32 self}`:

| type | row |
| --- | --- |
| 0 | a + file |
| 1 | 0x3E0 + a + 4·file |
| 2 | 0x140 + a + 6·file; game kind 7 or 9 with kind 0x13: 0x142 + 6·file; game kind 9 with kind 0x19 / 0x1A: 0x118 + (0 / 1) + 2·f, where f = 0x12 for file 0x1F, 0x13 for file 0x22, else file / 4 (signed) |
| 3 | 0x77 + a + 3·file |
| 4 / 5 / 6 | 0x456 / 0x44E / 0x44C + a + file |
| other | 0 |

Kind 5 with file 100, 0x65, 0x67 gives rows 0x72, 0x73, 0x74 before the table is read.

The **read type** (the table's second word) is 0 for every kind but 5 → 2, 28 → 2, 29 → 3, 35 → 2,
36 → 7, 60 → 3 (verified, `build/scratch`-style dump of `0x309760`).

## 2. Slots

### 2.1 The slot record (0x54 bytes, 120 of them at `0x2C1148`)

| Off | Type | Meaning |
| --- | --- | --- |
| +0x00 | s16 | slot number |
| +0x02 | s16 | record kind (resolver row) |
| +0x04 | s16 | buffer id: `0x205CE8(id)` is the slot's buffer (u32 `0x1B213C0 + 4·id`); −1 none |
| +0x06 | s16 | owner (fighter 0/1, or 99) |
| +0x08 | s8 | setup group for `0x202208` (−1 none) |
| +0x09, +0x0A | s8 | per-kind arguments |
| +0x0C | s32 | file number of the request |
| +0x10 | s32 | id loaded (−1 after a reset) |
| +0x14 | s32 | id requested |
| +0x18 | s32 | request pending |
| +0x1C | s32 | **status**: 0 requested, 1 reading, 2 read, 3 loaded, 4 empty |
| +0x20 | s32 | read stage: 0 idle, 1 issued, 2 read, 3 done, 4 reset |
| +0x24 | s32 | parent slot whose read fills this one; 0x79 = none (the slot reads for itself) |
| +0x28 | s32 | parent whose record holds this slot's block (0x79 none) |
| +0x2C | s32 | cleared by a request and a reset |
| +0x30 | u32 | destination loaded |
| +0x34 | u32 | destination requested |
| +0x38 | u32 | read request (an entry of `0x1CC8800`) |
| +0x3C | s32 | bytes read |
| +0x40 | u32 | dependency list: s16 slot numbers |
| +0x44 | s32 | its length |
| +0x48 | s32 | a cancel is waiting for the read to end |
| +0x4C | s32 | request again after the cancel |
| +0x50 | s32 | the read's result (1 good, −3, −4 bad checksum) |

The image holds only +0..+0xA; the rest is set at boot by `0x203A50` and by requests.

### 2.2 The routines

- `0x2019A0(S)` reset: +0x20 = 4, +0x10 = −1, +0x3C = 0, +0x18 = 0, +0x2C = 0, +0x30 = 0, +0x1C = 4.
- `0x2019C8(a, b)`: slot a + b: +0x18 = 0, +0x1C = 4.
- `0x2019F8(slot)` cancel: when +0x20 = 1 and +0x24 = 0x79, `0x214BA8(+0x38)` and +0x48 = 1. Else the
  reset, and when +0x4C ≠ 0: +0x20 = 4, +0x18 = 1, +0x4C = 0, +0x1C = 0 (requested again).
- `0x201A88(slot)`: +0x1C = 3. `0x201AB0(slot)`: +0x1C = 3.
- `0x201AD0(slot, file, id, dest)` **request**: +0x18 = 1, +0x0C = file, +0x14 = id, +0x1C = 0, +0x34 = dest
  (or, with a parent, the parent's +0x34), +0x2C = 0.
- `0x201B68(slot)`: +0x48 = 0 and +0x1C ∈ {3, 4}. `0x201BA0()`: all 120 slots pass `0x201B68`.
- `0x201BE8(slot, S)` release: nothing when `0x201B68(slot)`. Otherwise r = 1, or by kind 0x1A
  `0x20B110(+6)`, 0x19 `0x20B0C0(+6)`, 0x1C / 0x1D `0x20B6D0(+6)`; when r = 1: `0x2019F8(slot)`, +0x4C = 0,
  +0x1C = 4, +0x18 = 0, +0x20 = 0.
- `0x20B110(place)` (table `0x1B33AB8`), `0x20B0C0` (`0x1B33A90`), `0x20B6D0` (`0x1B33AE0`): a file's place given back to its table, 1 when it could be
  (verified, `res_place_back`, test `loader_place_back`).
- `0x201CF8(slot, S)`: loaded → `0x2019C8(slot, 0)`; else `0x201BE8`. `0x201D48()`: `0x201BE8` on all.
- `0x201D98(S)`: 1 when each dependency is loaded and `0x2154F0(dep)` is 0. `0x201E68(S)`: 1 when each is
  loaded.
- `0x201E38(slot, a, b)`: +0x1C = 3, +0x10 = a, +0x30 = b, +0x20 = 3 (loaded without a read).
- `0x201EF0(S)`: +0x1C = 3, +0x30 = +0x34, +0x10 = +0x14, +0x18 = 0, +0x20 = 3.
- Lists of slot numbers ended by 0x7B, each number plus a base: `0x201F18` all loaded, `0x201F88` release
  each (`0x201CF8`), `0x202000(list, b)` `0x2019C8` each, `0x202060` `0x215528` each, `0x2020C0` all
  `0x201B68`, `0x202130(list, base, file, id)` request each, dest `0x205CE8(+4)` for a slot without a
  parent, else 0.

### 2.3 Boot: `0x203A50` (from `0x229B90`)

1. Every slot: the reset, +0x48 = +0x40 = +0x44 = 0.
2. Dependency lists: from `0x311610`, per slot: skip one u16, the list starts there and runs to a −1
   (+0x40 = its start, +0x44 = its length), skip the −1.
3. Every +0x24 and +0x28 = 0x79; `0x39B248[0..70]` = −1.
4. `0x39B248` (the block of the parent's record that a kind's data is, by kind): 0→8, 1→9, 2→3, 3→10,
   4→7, 6→2, 7→1, 8→0, 11→12, 12→13, 13→14, 14→6, 15→4, 16→5, 17→11, 18→3, 19→0, 20→13, 21→12,
   22→15, 23→14, 24→9, 27→16, 30→6.
5. Parents: slot 0 has +0x28 = 0, slots 1–14 read through slot 0 (+0x24 = +0x28 = 0). For p = 0, 1, slot
   20 + 13p has +0x28 = itself, and slots 21–28 + 13p read through it. Slot 46 has +0x28 = 46, slots 47–54
   read through it.

Verified against the main_menu capture's table (every link and `0x39B248` entry) and by `loader_init`.

## 3. The servicer `0x203E00`

For each slot u (S its record, P = S or its parent by +0x24):

- **+0x48 ≠ 0 (cancelling):** r = `0x2152E0(+0x38)`. Unless r is 1, 2 or −4, wait. Then `0x214B50(+0x38)`,
  +0x38 = 0. With +0x4C = 0: keep +0x1C and +0x18, reset; when the kept status was not 1, put both back.
  With +0x4C ≠ 0: +0x1C = 0, +0x20 = 4. Then +0x48 = 0.
- **+0x18 = 0:** nothing.
- **status 0:** when +0x20 = 3, +0x30 = +0x34, +0x10 = +0x14 and the kind is not 0x1C / 0x1D, the record is
  still in place: `0x203978(S)`, +0x1C = 3, +0x18 = 0. Else +0x4C = 0; when P's +0x20 = 1 (the parent is
  reading): +0x4C = 1 and `0x2019F8(u)`. Else +0x20 = 0, and a slot without a parent queues (u,
  `0x196F98(+0xC, kind)`); +0x1C = 1.
- **status 1:** +0x20 = 1. Without a parent wait for `0x2152E0(+0x38)` ≠ 0, then +0x3C = `0x215358(+0x38)`;
  with one wait for P's status ≥ 2, then +0x3C = P's +0x3C. +0x1C = 2. Without a parent: +0x50 =
  `0x2152E0(+0x38)`, `0x214B50(+0x38)`; on −4, +0x20 = 2 and +0x1C = 0 (read again). +0x20 = 2, then as
  status 2 without its first step.
- **status 2:** +0x20 = 2. When `0x201E68(S)`: `0x215510(u, 0)`; without a parent and +0x50 = −3:
  `0x215510(u, 6)` and stop. (With a parent and +0x3C > 0, +0x3C = P's +0x3C.) `0x202D78(S)`, +0x10 = +0x14,
  +0x30 = +0x34, +0x18 = 0, +0x20 = 3, **+0x1C = 3**.

After the loop the queue (on the stack) is sorted by row, ascending (`0x22B5D0(q, n, 1)`, an insertion sort
on unsigned keys), and for each: +0x38 = `0x197160(+0x34, +0xC, kind, s8 +9)`, +0x20 = 1, and for u < 15
the word `0x3569AC` = 0.

`0x197160(dest, file, kind)` = `0x214A70(0x196F98(file, kind), dest, 0x205C10(kind), 0, read type)`.
`0x205C10(kind)` reads a per-kind word from `0x312018` in modes 1, 2, 3, 5, 0xD; in mode 4 from `0x311DD8`
(game kind 7) or `0x311EF8` (9); else `0x311CB8`.

### 3.4 The post-load hook `0x202D78(S)`

c = +0x3C (on its stack). When c > 0: data = `0x202CE8(&c, S)` (the slot's +0x34, or, when `0x39B248[kind]`
≠ −1, that block of the +0x28 parent's record, and c becomes the block's size by `0x257D78`). Kinds 0x1C /
0x1D with c = 0 take c = 1. A slot with a parent calls `0x205CD0(+4, data)` (its buffer id points at the data).

With c < 1 only kinds 1, 2 (`0x215580(0)` first), 0x26, 0x27, 0x28/0x3F–0x41, 0x3D, 0x3E, 0x46 run, with
data 0. With c ≥ 1, by kind (jump table `0x3112B0`):

| Kind | Call |
| --- | --- |
| 0 | `0x20F6B8(data)` |
| 1, 2 | `0x20A228(data, s8 +0xA, kind)` |
| 3 | `0x214240(data)` |
| 4 | `0x39B230[s8 +8]` = 0, `0x202208(S)`, `0x20E610(data)`, `0x3569AC` = data, `0x35796C` = `0x20E518(data)` |
| 5 | `0x224E28(2, +0x14, +0x34)` |
| 6 / 7 / 8 | `0x206B50` / `0x2569C0` / `0x256BE0` (data) |
| 0xC / 0xD | `0x25DAB0` / `0x25DAD8` (S, data) |
| 0xE–0x10 | `0x20CB18(data, s8 +9, kind)`; when s8 +9 = 2: `0x209348`, `0x20CBE8`, `0x20AEC8` |
| 0x11 | `0x2341A8(data)` |
| 0x1B | when +6 ≠ 99: `0x23A500(fighter[+6], data)` |
| 0x1C | `0x224E28(+6 + 3, +0x14, +0x34)`; when `0x20B730()`: `0x224E28(4, …)`, `0x201EF0(0x2C1F10)` |
| 0x1D | `0x224EF8(+6 + 2, +0x14, +0x34)`; when `0x20B730()`: `0x224EF8(3, …)`, `0x201EF0(0x2C1F64)` |
| 0x22 | `0x20D850(data)` |
| 0x23 | `0x224E28(0, +0x14, +0x34)`, `0x224EF8(0, 0, 0)` |
| 0x25 | `0x214548(0)`, `0x23A3E0(+0x34)` |
| 0x26 | `0x1DC3A8(data)` = 0 → r = `0x2142D0(0xC)`, r ≠ −1 → `0x1DC508(r, 0x100)`; else `0x215510(0x3F, 1)` |
| 0x27 | `0x2484D8(s8 +9, data)` |
| 0x28, 0x3F, 0x40, 0x41 | `0x248298(S, data)`: **the 2D layout builder** (§5.1) |
| 0x29 | `0x1EF128()` |
| 0x30 | `0x1F7A70()` |
| 0x3C | `0x224EF8(1, +0x14, 1)` |
| 0x3D / 0x3E | `0x2495B8` / `0x249808` (data) |
| 0x44 | `0x213890(data)` |
| 0x46 | `0x1FECD0(data)` |
| 9, 0x12–0x18, 0x19, 0x1E, 0x20 | fighter set-ups (through `0x2A9420[+6]`, or the demo fighter for 99) |
| other | nothing |

The fighter files are §8, the stage files §9.

`0x203978(S)` (the record was still in place): c = +0x3C; when c > 0, `0x202CE8(&c, S)`, and when still
c > 0, by kind: 0 `0x20F7F0()`, 1–2 `0x20AB20(s8 +0xA)`, 0xE–0x10 `0x20CAD0(s8 +9)` then, when s8 +9 = 2,
`0x20CD78()`. Otherwise kind 2 calls `0x215580(0)`.

## 4. The read queue

### 4.1 Requests (48 × 0x28 at `0x1CC8800`)

+0 result, +4 state (0 free, 1 queued, 2 reading, 3, 4 done, 5 cancelled before issue), +8 read type, +0xC
row, +0x10 destination, +0x14 size (0: the record's), +0x18 id `0xCD00 + i`, +0x1C bytes read, +0x20 cap
(`0x205C10`), +0x24 −1. The queue `0x1CC8F80` holds 48 request pointers in issue order; `0x1CC9040` counts
requests in use; `0x1CC904C` is set while a sector read is in flight.

- `0x214958()` (boot, from `0x229968`): every request free with its id and +0x24 = −1, the queue empty, the
  counters and the busy flag 0, then the IOP calls `0x2227F8(0..2, …)` and `0x228EA0(0/2/3, 0x1B3D800 /
  0x1C1E800 / 0x1C73800)`, and `0x1CC9058` = 1.
- `0x214A70(row, dest, cap, size, type)` (type in t0): the first free request (none: request 0 at address
  0, as the original). For type < 8 other than 1 and 5: +8 = type, +0x10, +0x14, +0x20. Then +0xC = row,
  state 1, appended to the queue, count + 1.
- `0x2152E0(r)`: state 0 → −1; state 4 → the result, except −12..−10 → 0; state 5 → 2; else 0.
- `0x215358(r)`: +0x1C. `0x214B50(r)`: in state 4 or 5, state 0, result −10, count − 1.
- `0x214BA8(r)`: state 1 → 5. State 2 → the IOP abort `0x223400(sector, m)` with m by type (0 → 0, 2 → 6,
  3 → 10, 5 → 8, 6 → 9; type 4 → `0x223400(0xDEC20, 7)`).

### 4.2 The pump `0x214CB8`, once per frame

1. Tidy: queue entries whose request is free or done are cleared; then each gap is filled with the next
   non-empty entry (entries 0–46).
2. The head request, if any. busy = `0x1CC904C` ≠ 0 and `0x228E50()` = 0 (the IOP has not finished).
   - State 0, 4, 5: result 2, state 4.
   - State 1: unless busy, issue it. When the record's size is 0 and the type is not 8 or 9: +0x1C = 0,
     result −2, and the check below runs at once. Else n = +0x14, or the record's size when +0x14 < 1;
     `0x280620(0)`; by type: 0 → mode 0; 2 → mode 6; 3 and 7 → +0x10 is a buffer selector (0 →
     `0x1B3D800`, 1 → `0x205CE8(0x13)` with `0x228EA0(1, it)` when `0x1CC9058` = 1, 2 → `0x1C1E800`, 3 →
     `0x1C73800`, other → 0), mode 0; 4 → mode 7; each of these after `0x228E60(0)`. Then busy flag = 1,
     **`0x223360(sector, +0x10, n, mode)`**, +0x1C = n. Other types read nothing. State 2.
   - State 2: result −3..−1 → state 4. Unless busy, the check.
   - State 3: busy flag 0, state 4, result 2.
   - **The check** (types 0, 1, 10; other types pass): with key ≥ 0 the first min(size/4, 1024) words of
     the destination become `~w + key`; then the sum of size/4 words must equal the row's checksum. Busy
     flag 0, state 4, result 1 (good) or −4.
3. Tidy again.

### 4.3 What the EE sees

After a type-0 read, the destination holds the record **decoded** (the pump undoes the key on the EE side):
compared against the main_menu capture, every loaded front-end slot (57–119) matches the decoded record
except where its hook rewrote it afterwards (verified with a scratch script comparing `+0x34` against the
disc). Types 2 and 4 read to the IOP (sound banks; slot 60 kind 35 has destination 0x5010, slot 61 kind 36
0 → buffer 0x1B3D800 by type 7).

### 4.4 The native engine

Only `0x223360` (sector read to EE or IOP memory), `0x228E50` (IOP done), `0x228E60`, `0x280620` (cache
flush), `0x228EA0`, `0x2227F8` and `0x223400` are not ported. The engine answers mode 0 by copying the
record's raw sectors into RAM at the destination at once and reports the IOP done; the ported pump then
decodes and checks them as the original does. Mode 6 writes to the sound chip's RAM (sound.md §3), mode 7 to I/O processor memory: nothing in EE RAM. A read
therefore takes two pump frames instead of the disc's many; screens wait on the slot status, so only their
waiting time changes.

A port may give the game a `Reader` (`Platform::reader`): then the read goes on beside the game (`core/game/disc_loads.*`), `0x228E50`
answers 0 until it is over, as on the console, and the bytes go into RAM on the game's thread when it is asked and it is over. A read taken
back (`0x223400`) runs out and leaves nothing. Without a `Reader` (the PC, the tests) a read is over at once, as before.

## 5. The front end's setup after a load

### 5.1 The 2D layout record `0x248298(S, data)` (kinds 0x28, 0x3F–0x41)

The record holds a TIM2 set at data + u32 [data + 4] and a layout (layout2d.md §1.1) at data + u32
[data + 0xC]. In order:

1. `0x2480C8()`, the layout camera. Once (word `0x357374` = 0, then 1): f = 320 / `tanf`(f32
   `0x355A74`) to `0x357AE0` (`0x297C20` is the SDK `tanf`). Every time: `0x235810(0x1CE5060; f)` and
   `0x1D5EE0(0x1CE50A0; f, 1.0, [0x355A7C], 2048, 2048, 0, [0x355A80], 200)` with the ninth float, [0x355A78],
   at the caller's stack +0.
2. For each picture i < u16 [tim2 + 6]: `0x1DCC00(0x1EE2D0(tim2, i))` (picture packing, already ported).
3. s16 id = S+0; `0x235850(L, tim2)` relocates the layout:
   - every object pointer L+0x30 + 4i (i < u32 L+0x28, re-read after each) and L+0x2C become L + offset;
   - then `0x236EE8(obj, L, tim2)` for each object, counting down from the last count read.
   `0x236EE8`: s16 +0x52 = 1 (shown), f32 +0x5C = 1.0, s16 +0x50 = 0; +8 (parent) = 0 when negative,
   else the relocated pointer of object +8. Then for each of s32 +0xC groups g (the first at obj+0x60):
   g+4 = g + 0x10 (the group's primitives), g+8 = g + its offset; each of s32 g+0xC primitives p (16
   bytes): p+8 = u32 L+0x2C + 32·p[0] + 0x10, p+0xC = `0x1EE2D0(tim2, p+4)`. The next group: from the
   relocated g+8, skip s32 g+0 blocks of 16·[+4] + 0x30 bytes.
4. By id: 0x4A `0x2623C8(L)`, `0x249E78(L)`; 99 `0x27D830`; 100 `0x273930`; 0x65 `0x273FB0`; 0x66 `0x274DA8`;
   0x67 `0x276658`; 0x68 `0x275998`; 0x69 `0x277620`; 0x6A `0x277F10`; 0x6B `0x26F468`, `0x272908`; 0x6C
   `0x27DF50`, `0x26D3B0`, `0x24E338(L)`, `0x262470(L)`; 0x6D `0x24D1E8(L)`; 0x6F word `0x357370` = L. The
   two-argument calls take (tim2, L).

### 5.2 The options pages

The page hooks 0x273FB0, 0x274DA8, 0x276658, 0x275998 and 0x277620 were ported before
(fighter_setup.md, menus.md). They store (tim2, L) in the page's block and hide its objects.

`0x277F10(tim2, L)`, page 6 (MEMORY CARD), sorts its objects into six lists. The lists are at
`0x1E34E00 + 0x4F0·k`, each with u32 +0x28 count and +0x30 [300] pointers. Steps:

1. Every count is zeroed. Word `0x1E36B98` = tim2, `0x1E36B9C` = L.
2. Each object goes by its s32 id at +0x54, tested in this order:

   | id | list |
   | --- | --- |
   | 7, 0x7E7, 0x78–0x125, 0x2774–0x2856, 10000–10003 | 0 |
   | > 49999 | 5 |
   | > 39999 | 4 |
   | 0x7535, 0x1838–0x206B | 3 |
   | 0x4E25, 0x1004–0x1837 | 2 |
   | 5 | 1 |
   | 2000–4099 | 0 if id % 100 < 40, else 1 |
   | any other | none |

   An object is appended only while its list's count < 300.
3. Word `0x357C80` = the largest count (unsigned). Words `0x3576CC`, `0x3576D8`, `0x3576E0` and
   `0x3576E4` = 0.

The options sub 0 calls `0x27DCA0`, which is `0x201AD0(100, 4, 4, 0x205CE8(0x4D))`, and `0x27DCF0`, which
does the same for slots 0x65 + k with files and ids 5 + k and buffer 0x4E + k, for k = 0..5. `0x27DDB0`
returns 1 when slots 0x65–0x6A are all loaded, checking them in order.

### 5.3 The main menu's sub 0 helpers

- `0x27D7B0` = `0x201AD0(99, 0, 0, 0x205CE8(0x4C))`.
- `0x27D800`: with b = `0x27FBB0()`, b+8 = 1, b+0 = 0, b+0xC = 0.
- `0x250C38`: words `0x1CE6610`, +4, +8, +0xC, +0x10 = 0, bytes +0x14, +0x15, +0x16 = 0, then `0x251690`,
  which does the same at `0x2D8790`.
- `0x27CF70`: word `0x357724` = 0.
- `0x197550(v)`: word `0x35600C` = v.
- `0x22A980(v)`: byte `0x1CCAFB6` = v.

Verified by `front_layout_build` (layout records from the disc, on the main_menu and options_menu captures)
and `front_requests`. 12 of 13 hand mutants are killed (`build/scratch/mut_front.py`). The survivor changes the walk from
one group to the next. It cannot show with the game's records, which give every object exactly one group
with sub-blocks (checked on the options_menu capture), so the walk's result is never used. The records'
parent indices are all −1; the test gives some objects parents.

## 6. Tests of §1–§5

`tools/diffharness/diff_loader.cpp`, any capture (`T4R_FIGHT_STATE`; run on main_menu):

| Test | Routines |
| --- | --- |
| `loader_row` | `0x196F98` (every kind, game kind, special file), `0x205C10` |
| `loader_init` | `0x203A50` from a scrambled table |
| `loader_slots` | `0x2019A0` … `0x202130` |
| `loader_requests` | `0x214A70`, `0x2152E0`, `0x215358`, `0x214B50`, `0x214BA8` |
| `loader_pump` | `0x214CB8` with a scripted sector read whose checksum passes or fails |
| `loader_service` | `0x203E00` on the quiet front-end slots (hooks that do nothing) in every state |
| `loader_hooks` | `0x202D78`, `0x203978` for every kind, on made-up slots; kinds whose routine reads the file itself only with nothing read |
| `front_layout_build` | `0x248298`, `0x235850`, `0x2480C8`, `0x277F10` (§5) |
| `front_requests` | §5.2–5.3's requests and setters |

## 7. The mode switch (loop tail `0x1978D0`)

Status: **verified** 2026-12-19 (listings; diff tests `mode_release`, `mode_areas`, `mode_film`,
`mode_switch` on the title, main menu, options and select captures). Port: `core/fight/mode_switch.{h,cpp}`.

### 7.1 `0x1978D0`, once per frame after the mode's handler

1. Pending mode p = u32 `0x357D3C`. When p ≠ 0xE: the pending word = 0xE, previous (`0x357D40`) = current,
   current (`0x357D38`) = p, then in order:
   - `0x205B48(p, the old mode)` (§7.2);
   - `0x25DB70()` when the game kind (u32 `0x2A8BF8`) is 9 and the mode is 4;
   - the film object's reset (§7.6): `0x2674B0(0x2DFCDC, 0, 0)`, `0x267690(0x2DFCB4, 0x2DFCDC, 1, 0, 0)`,
     `0x268400(0x2DFBB8, 0x2DFCB4)`;
   - `0x24F078()`, `0x1EFCE8()`, `0x214610(mode)` (§7.6), `0x233548()`.
2. Pending sub-state s = u32 `0x357D48`. When s ≠ 0x1F: the pending word = 0x1F, previous (`0x357D4C`) =
   current, current (`0x357D44`) = s; then `0x2686A0(0x2DFBB8)`, unless s is 0x10 or 0x11 and the mode is 4.
3. u32 `0x357D8C` = u32 `0x357D90`.

`0x196F60(mode)` is the front end's way back: `0x1DDDE8()`, `0x22A980(0)`, `0x197888(mode, 0)`.

### 7.2 `0x205B48(new, old)`

| New mode | Calls |
| --- | --- |
| 1, 2, 3, 5 | `0x2048E0()`, `0x2050C0()` |
| 6 | `0x204930()` when old = 4, else `0x2048E0()`; then `0x205390()` |
| 4, 9 / 7 / 8 / 0xB / 0xD | `0x205540` / `0x205630` / `0x205688` / `0x2056F0` / `0x205788` (§7.7) |
| other | nothing |

### 7.3 Release

`0x2048E0` (everything): `0x2046F0(0)`, `0x204738`, `0x2047A8`, `0x204818`, `0x2047F8`, `0x204868`, `0x2048A8`.
`0x204930` (keeps the fighters): `0x2046F0(2)`, `0x204818`, `0x2047F8`, `0x204868`, `0x2048A8`.

- `0x2046F0(keep)`: buffer id i (0–0x9E) is zeroed when u8 `0x312220 + i` & (keep | 1) = 0.
- `0x215528(slot)` flags a slot for release: u32 `0x1CC9060 + 4·slot` = 1. `0x202060(list, base)` flags a list.
- `0x2024A0(i)`: list `0x311898` + 13i, u32 `0x3579E8 + 4i` = 1, u32 `0x3569A0 + 4i` = 0.
- `0x202400`: list `0x3118D8`. `0x202B28`: list `0x3118C0` + 13i for both players. `0x2047F8`: slot 0x6E.
- `0x2028B8`: lists `0x311900`, `0x311910`, `0x3569B0`, `0x311948`, `0x3569B8`; u32 `0x356BFC` = 1,
  u32 `0x356C00` = 1, u32 `0x3569A8` = 0.
- The other five flag their slots, then recompute one allocator area (§7.4) and store it:
  `0x204738` areas 0 and 1 (after `0x2024A0(i)`), `0x2047A8` area 4 (after `0x202400`), `0x204818` area 2
  (after `0x2028B8`), `0x204868` area 3, `0x2048A8` area 5.

A flag does not empty the slot: the options' layouts stay loaded on the main menu, and the request that finds
its record in place completes without a read (§3).

### 7.4 The allocator areas

`0x1B3D6C0 + 12·area`: +0 end, +4 start, +8 cursor. `0x213F60(area, start, end)` stores the pair;
`0x213E08(area)` puts the cursor at the end in modes 4, 6, 7, 9, 0xB, 0xD. Each routine below returns the start
and writes the end at its first argument; 0 and 0 outside the modes listed.

| Routine | Area | Modes | Start by game kind | Size |
| --- | --- | --- | --- | --- |
| `0x204388(out, i, kind)` | 0, 1 | 4, 6, 7 | 7, 9: `0x881800 + 0x145780·i`; 0–6, 8, 10: `0x909A40 + 0x1CD9C0·i`; other: 0 | 0x40000 |
| `0x204480(out, kind)` | 4 | 4, 6, 7 | 7: `0xA93380`; other: none (0, 0) | 0xCCCC |
| `0x204510(out, kind)` | 2 | 4, 6, 7, 0xB | 7: `0xF89B80`; 9: `0xE84B00`; 0–6, 8, 10 and mode 0xB: `0xFFF7C0`; other: 0 | 0x2DCAE0 |
| `0x2045F0(out, kind)` | 3 | 4, 6, 7, 0xD | 2: `0xEB4C40`; mode 0xD: `0x119DB40`; other: none | 0x100000 |
| `0x204698(out)` | 5 | 0xD | `0xDC0340` | 0x40000 |

### 7.5 The buffer table (`0x1B213C0 + 4·id`)

`0x2050C0` (modes 1, 2, 3, 5) = `0x204D08(0x77C0C0)`, `0x202B28()`. With b the base:

| Ids | Address |
| --- | --- |
| 0x4C–0x54 | b + 0x47E2C0, 0x4F2340, 0x4FD640, 0x513100, 0x51F140, 0x53E840, 0x545B00, 0x54F900, 0x5DD980 |
| 0x74–0x78 | b + 0, 0x47E100, 0x47E180, 0x5100, 0x366100 |
| 0x98 | f = b + 0x60A700 |
| 0x13, 0x14, 0x15 | s = f + 0x79B80, s + 0x200000, s + 0x39C000 |
| 0x71, 0x72, 0x73 | e = b + 0x132E640, e + 0x74040, e + 0x744C0 |

`0x205390` (mode 6), by game kind (nothing above 10): two fighter blocks of size z from b = 0x77C0C0, ids
0x18 + i at b + z·i and 0x30 + i at the block's end − 0x40, then `0x204E28(c)`:

| Kind | z | c |
| --- | --- | --- |
| 0–6, 8, 10 | 0x1CD9C0 | b + 2z |
| 7 | 0x145780 | b + 0x325740 |
| 9 | 0x145780 | b + 2z |

`0x204E28(c)`: ids 0x79–0x8B at c + 0, 0x459B00, 0x45AC00, 0x45AE80, 0x45B100, 0x41000, 0x459D00, 0x45D900,
0x50000, 0x45A000, 0x45DB80, 0x256800, 0x45A380, 0x45E080, 0x270100, 0x45A700, 0x45FE80, 0x348300, 0x430700.

### 7.6 What else the switch resets

The film object at `0x2DFBB8` is a `HiFilmStopMode` (the replay's stopped mode) with one film (`0x2DFCB4`)
and one track (`0x2DFCDC`).

- `0x2674B0(track, start, size)` = `0x268D30`, `0x268D08`. `0x268D30`: a = start rounded up to 16; +0x44 =
  +0x48 = a; +0x4C = size − (a − start). `0x268CD8`: the 16 words from +4 = 0, +0x48 = +0x44. `0x268D08`:
  `0x268CD8`, then +0 = 0.
- `0x267690(film, tracks, n, start, size)`: +8 = tracks, +0xC = 0, +0 = n; n tracks (0x50 bytes apart) of
  size / n each from start; `0x268C80(film)`.
- `0x268C80(film)`: the 8 bytes at `0x3575A8` to +0x18 and +0x20. `0x268C20(object)`: the 8 bytes at
  `0x3575C0` to +0x174 and +0x17C.
- `0x268400(object, film)`: +0 = film, +0xF8 = 0, `0x2686A0(object)`.
- `0x2686A0(object)`: m = object + 8, +4 = m; calls entry 1 of m's virtual table (u32 m+0x28: s16 +8 this
  adjustment, u32 +0xC routine; `0x267988` here) with (m + adjustment, object); then the film's marks as
  `0x268C80`, and `0x268C20(object)`.
- `0x267988(m, object)`: m+0 = film = u32 [object]; +0xC, +0x10, +0x20 = 1; +0x14, +0x1C = 1.0; +0x18, +0x24
  = 0; the film's marks; `0x268C20(object)`.

`0x214610(mode)`, the picture memory by mode: 1, 2, 5, 10 → `0x214548(1)`; 4, 6, 7, 9 → `0x214548(0)`; 0xD →
`0x214548(4)`. `0x214548(k)`: `0x214290()`; by k `0x2143A0`, `0x214428`, `0x214460`, `0x2144C8`, `0x214508`
(k > 4 none); `0x1EF298()`; a = `0x2142D0(0xC)`, a ≠ −1 → `0x1DC508(a, 0x100)` (GS packets, not ported);
`0x257158()`.

**Corrected 2026-12-19:** `0x1EF298` keeps every descriptor bit but 37–50 (mask `0xFFF8001FFFFFFFFF`). The
older port masked with `0xFFFF00000000FFFF`; its test marked the wrong slot word as loaded, so the body never
ran. Both are fixed.

### 7.7 The modes that fight, the movies, the ranking and the Theater

Status: **verified** 2026-12-22 (`mode_switch`, every mode and game kind). Port: `core/fight/mode_switch.cpp`.

- `0x205540(old)`: `0x1F0340`, `0x1FE5B8`, list `0x3569C0` flagged. From 4 or 7 nothing more. From 6 or 8 `0x204930`, else
  `0x2048E0`; then `0x205320(old != 8)`.
- `0x205630(old)`: from 4 nothing; else `0x2048E0`, `0x205320(old != 8)`.
- `0x205688(new, old)`: from 4 `0x204930`; from 1, 2, 5, 0xD nothing; else `0x2048E0`. Then `0x205408(old)`: `0x2028B8`, and buffers
  0x95, 0x96 = `0xB17440`, `0x1137440` from mode 4, or `0x129DB40`, `0x18BDB40` from 5 and 0xD.
- `0x2056F0(old)`: `0x204970` from 9, 0xC, and from 4 unless the game kind is 7 to 9; else `0x2048E0`. Then `0x206000(0xB17440)`,
  `0x204C48(0x77C0C0)`.
- `0x205788(old)`: from 4 `0x2048E0`, `0x2050C0`; from 1, 2, 8 `0x204868`, `0x2048A8`, `0x204AB8(0xD867C0)`; else nothing.
- `0x204970` = `0x2046F0(8)`, `0x204738`, `0x2047A8`, `0x204868`, `0x2048A8`.

`0x205320(fighters)` by game kind, 0 to 10; b = `0x77C0C0`. At the end, when asked for: `0x20B028`, `0x20B668`, `0x19AC20`.

| Kind | Routine | Buffers |
| --- | --- | --- |
| 7 | `0x2051A0` | stage at `0xAA1800`; fighters at b + `0x145780`*i; 0x33 at `0xA06FC0` and nine ids `0x990C0` after it; 0x40 = `0xAA00C0`; replay at `0x1A34AC0` |
| 9 | `0x205268` | 0x97 = `0x1473E40`; stage (`0x206110`) at `0xA06FC0`; fighters as kind 7; replay at `0x1A52B40` |
| other | `0x2050E8` | stage and sounds at `0xB17440`; fighters at b + `0x1CD9C0`*i; replay at `0x1AAA700` |

The stage's ids 4, 0x44, 9, 0xA, 0x12 are at + 0, 0, `0x7C4E80`, `0x7D4E80`, `0x814E80` (`0x206110`: `0x75A640`, `0x883640`, `0xA6CE40`). A
fighter's second id (0x30 + i) is at the block's size less 0x40. `0x19AC20` points the ten replay records (0x70 bytes at buffer
0x72) at their poses (buffer 0x71, `0xB9A0` each, half per fighter) and at 0x400 bytes each of buffer 0x73; fighter + `0xD80` =
the first record + 0x48 + 16*i.

## 8. A fighter's files (kinds 9, 0x12-0x19, 0x1E, 0x20)

Status: **verified** 2026-12-22 (`hooks_rig`: RAM images taken just before each hook of an Arcade match, both fighters, replayed
through the original and the port). Port: `core/fight/rig_load.{h,cpp}`.

Whose file: s16 slot +6 is the fighter, 99 the intro's figure. The hook keeps {demo?, fighter, rig pointer, 13*fighter, bones,
costume} at `0x39B368`; the rig is u32 [fighter + `0xF08`].

| Routine | What it does |
| --- | --- |
| `0x251378(n)` | Tekken Force's other fighters: their records, from the heap |
| `0x200530(file, rig)` | binds the model: header offsets, `0x1FFEC8` (its parts), `0x1FFBC8` (buffers), `0x2006D8` (its GS packets moved to the rig's texture base) |
| `0x1FFD78(rig, file)` | bones from the file, parents by `0x253F50` (first child, next sibling) |
| `0x243AA0(rig)`, `0x2438A0` | the body's boxes from the bones |
| `0x244090(rig)`, `0x243DB8` | the joints of the chains (hair, belts) |
| `0x244130(rig, file)` | the textures' upload list; a texture address in a GS register is moved by the rig's base (14 bits at 0 and at 37) |
| `0x245080`, `0x244D40`, `0x244508`, `0x245210` | cloth: offsets, model, the weights of each vertex |
| `0x256CE0`, `0x2566E8` | the chains' own model and its packets |
| `0x209868(model, matrix, blend)` | a model's header, packets and vertices; also used by the stage |

## 9. A stage's files (kinds 0-3, 6, 8, 0xE-0x11, 0x1B, 0x44)

Status: **verified** 2026-12-22 (`hooks_stage`: images of every stage number 0-23 replayed; `0x213890`: `hooks_other`). Port:
`core/fight/stage_load.{h,cpp}`. "Room" is the heap `0x213E70(2, bytes, tag, align)`. Offsets in files become addresses, 0 stays 0.

### 9.1 Models, kind 0: `0x20F6B8(file)`

Next model number (u32 `0x3579B8`) = 1; the late list at `0x1B34900` empty (+0xC4, +0xC0 = itself, +0x8C, +0x88 = 0); `0x209170`. Each
block i of the file: empty, then u32 `0x1B348D0 + 4i` = 0; else `0x20EA88(that rig, block, 2, 0, i)`:

- once per block (byte +0x10). `0x209828` first. n = +0x7C, parts (0xA0 each) +0x80, textures +0x84.
- Room for n models of 0xC0 (tag `0x40001 + i`); rig +0x80 = file, +0x230 = n, +0x234 = models, two empty draw lists at
  +0x90 and +0x160.
- A model: +0xA0 = its number, +0x84 = its part, then the stage's exceptions (below), its matrix (`0x20E950`), +0x70 = part +0xC, +0x74 =
  1.0, +0x98 its texture word, +0xA5 = u32 [`0x3569E0` + 4 * part byte +0x90], +0x80 = rig +0x238, +0xA6 = not bit 11 of part +0x50,
  `0x20E9E8`, `0x209E00(model, 0, matrix, 0)`. With u32 `0x3569E8` set, the four vectors at `0x1B349D0` go through its matrix.
- It joins the end of draw list +0xA5 when that is 1 or bit 7 of part +0x50 is clear, else the front of the late list.
- Last, models that follow each other with one number (s16 part +0x8C, 0 = none) form a group: `0x1B348E0` = {groups, members, counts,
  members' list, each group's start}, and part +0x9C, an index in the group, becomes the parent model (-1: none).

Exceptions by stage and model number: stage 4 (0xBE; 0x113, 0x118, 0x119; 0x1A4, 0x1A5) and stage 3 (0x1D3-0x276) set draw flags and fade
distances; stage 10 (0x6F-0xB0) also gives some models a matrix made from two vectors at `0x2C7F90`-`0x2C81D0`. The port's table
(`stage_model_quirk`) lists them all.

### 9.2 Colliders, kinds 1 and 2: `0x20A228(file, which, kind)`

Entry `0x2C6E88 + 12*which` = {file, kind, file +0x30}. Header offsets at +0x30, +0x38, +0x40 ... +0x94. Faces: +0x34 of 0x60 bytes at +0x38
(offsets +0x44, +0x54). Moving objects: +0x3C of 0x80 bytes at +0x40 (offsets +0x44, +0x54). Kinds 3 and 9 of object +0x40 get a body
in room `0x40056 + which`: 0xC0 or 0xB0 bytes and 0x50 per box. The body keeps the object's place (+0x50) and matrix (+0x60); the object's
place goes through its matrix (xyz only, w kept) and so do each box's five points. Cells: +0x74 rings at +0x78, filled from u16 lists
at +0x7C {count, face numbers} with 12-byte nodes (room `0x40054 + which`).

### 9.3 Lights, kind 6: `0x206B50(file)`

Lights (+0x38, 0x30 bytes at +0x3C: position, direction +0x10, colour +0x20, kind +0x2E, fighter +0x2F) and ambients (+0x44, 0x20 bytes at
+0x48, kind +0x1E). Kind 0 goes twice, in the two buffers at `0x1B21790 + 0x50*i` (room for three lights at least), colours times 255; a light of
fighter 1-3 also in that fighter's list. Kinds 1 and 3 go in `0x1B21770` and `0x1B21830` (kind 3's colours times 255, no empty rooms). Kind 4
is the clear colour `0x1B218F0`. Counts at `0x1B21908`.

### 9.4 Chains, kind 8: `0x256BE0(file)`

Each block (32 at most, more is error (3, 5)) is prepared by `0x2566E8` and kept in `0x1D42AF0 + 12*i`.

### 9.5 Links and repeated models, kinds 0xE-0x10

`0x20CB18(file, which, kind)` keeps the file at `0x1B33B08 + 8*which` and relocates it once (`0x20C6A8`). For which = 2 `0x20C730` turns the links
of types 2 and 3 from a model's number into the first such model of the three rigs, and lists every link's target (room `0x40051 + which`).

Then `0x209348`: sets of models drawn many times (+0x60 of them at +0x64). A set of 0x140 bytes copies its models; the packed number +0x134
says how they repeat. From 100000000 a grid (`0x23D458`): the digits are T XX ZZ RR CC = type, steps in x, steps in z, rows, columns; a step is the
smallest distance between two models. From 10000 a ring (`0x23E0C0`): digits 3-4 the step count, 1-2 the copies, by angle about the set's place.
`0x20AEC8` then collects the colliders tied to links in the list `0x1B21640`.

**Corrected 2026-12-22:** the older port of `0x20AEC8` wrote that list into the link file (its test gave both the same address), and the
older `0x2569C0` never stored the end of the chains it had built (`0x1D43670`). Both are fixed.

### 9.6 Animated textures, kinds 0x11 and 0x1B

A file is n pairs to tables of n pairs, all offsets. `0x2341A8` (stage): one list of records per rig (`0x1FEF68`); a room holds 0x20 bytes per
record, 0x10 per table and 0x40 per picture after the first; `0x233CE0` fills a table; `0x233E38` starts each record at a random half picture and
builds its two GS registers. `0x23A500` (a fighter's) does the tables only, at `0x1CDB1B0 + 0x30*fighter`.

### 9.7 Places, kind 3: `0x214240(file)`

Records (+0x30 of them at +0x34, each +0x18 bytes long) are sorted by the bits of +0x10: bit 0 chained at `0x1B3D72C`, bits 12, 13, 15, 16, 1, 14 into
lists 1-6 at `0x1B3D770 + 8*k` {count, list}.

### 9.8 The fight's 2D, kind 0x44: `0x213890(file)`

Its pictures are packed (`0x1DCC00`), its layout relocated (`0x235850`), and `0x2125A8` keeps each known object by its number +0x54 in a word
of its own between `0x1B34ADC` and `0x1B34D9C`. Most of the messages also move down 448 or 896 lines, out of the picture, until they are
wanted. The port's table `kHud` has the numbers.

## 9.9 The same stage again

When a fight reuses the files already in place (§3, `0x203978`), its objects go back to where the files put them (**verified**, test `stage_again`):

- `0x20F7F0`: for each of the three rigs at `0x1B348D0` and each of its models (`+0x230` of them at `+0x234`, `0xC0` bytes): byte `+0xA6` = the inverse of bit 11 of the record's
  `+0x50` (record at `+0x84`); the matrix at `+0x9C`, if any, copied over the model's; `0x20E950(model, record, first)`; `0x20E9E8(record, model)`.
- `0x20AB20(which)`: bit 0 of byte `+0x5C` of every box (`+0x34` of them at `+0x38`, `0x60` bytes), `0x209EE0` on every thing (`+0x3C` at `+0x40`, `0x80` bytes);
  for 0, `0x20AAC0` on the scene's own block.
- `0x20CAD0(which)`: the links' values, kept in a list at `0x1B33B0C + 8 * which`, are put back in the order of the chains (`+0x58` at `+0x5C`), their nodes and the nodes' pairs.
- `0x20CD78`: the two lists of actors emptied and filled again from set 2 (`+0x50` of them at `+0x54`, `0x70` bytes): script at `+0x68`; an actor whose script's first word is
  100,000 to 199,999 gets kind 100,000.
