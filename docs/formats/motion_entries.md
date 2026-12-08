# Motion entries: how a fighter's motion is chosen (J6)

Status: **first pass, 2026-12-08.** Answers "which motion-bank entry is the idle/guard stance for a
character". Bank layout and decoding are in `skeleton.md` §5; the move record is in `specs/frame_data.md`.

Markers: **verified** (command or capture), **inferred**, **unknown**.

```sh
docker/dev.sh python3 -I tools/flow/t4flow.py stance "/game/SLUS-20328 (1.00).iso"
```

## 1. The game never picks a bank entry directly

The played motion is always the **current move record's** `+0x00` (fighter `+0xBC/+0xC0`, record =
`header+0x11C + id·0x34`, frame_data.md). On the disc that word is `bank << 14 | index`: bank 1 = the
character's own bank, bank 2 = the shared bank, record 18 (skeleton.md §5.3). So the bank index of a
"pose" is whatever the character's move record says. It differs per character, and may be in either bank.
Bank entries do not line up across characters. (verified, below)

## 2. The moveset file and the indirect table

- Character file f's moveset is record **319 + 6f**, Namco LZ77 from byte 0 (data_bin.md; `t4flow.py`
  `lz77`). Kazuya's (655) inflates to 239,140 bytes. (verified)
- The decompressed file is the header the fighter points at (`+0x54`/`+0xB8`). Its pointer words are file
  offsets **minus 0x1A0**: e.g. the record base `+0x11C` is 0x28818 on the disc and 0x1A0 + 0x28818 past
  the header in RAM (`round1_transition_match1`, P0 header 0x132C300 → base 0x1354CB8). (verified)
- `+0x14`: the **indirect table**, u32 move ids; id `0x8000 | k` resolves to `u32@(header+0x14+4k)`
  (`fn 0x1A0360`, ported as `moveset_indirect`). It is the per-character mapping from generic move slots to
  that character's own move ids. (verified: code; table bytes equal between disc and RAM)
- **Slot 1 (`header+0x18`) is the stance**, the fighting stance the fighter stands in when no move runs.
  (verified below) Other slots are **unknown** (slot 0 always points at a record whose motion is
  shared-bank 1021).
- Record `+0x1C` (frame count) is 0 on the disc and filled by the loader from the motion (60 and 88 in RAM).
  (verified)

## 3. Verification against the captures (verified)

`round1_transition_match1` (intro, after READY?) and `practice_mode` (both standing): every fighter's current
record is exactly `base + 0x34 · slot1`, and its RAM motion pointer resolves, among the banks found in RAM
by the header `{1, n, 23, 23}`, to:

| Capture | Fighter | Slot 1 id | Motion in RAM | Disc table (§4) |
|---|---|---|---|---|
| round1_transition_match1 | P0 Kazuya | 0x7D | shared bank (rec 18, at 0x39B400) entry 415 (alias 1016), 88 frames | (2, 415) |
| round1_transition_match1 | P1 King | 0x78 | own bank entry 0 (aliases 473, 474), 60 frames | (1, 0) |
| practice_mode | P1 Law | 0x7D | own bank entry 2, 98 frames | (1, 2) |

## 4. Stance motion per character file (verified, `t4flow.py stance`)

Files missing from the list have no moveset record of their own. Pairs (f, f+1) are the two costumes and
share it.

| Files | Character | Moveset rec | Stance id | Motion (bank, index) |
|---|---|---|---|---|
| 0, 1 | Paul | 319 | 0x81 | (1, 3) |
| 4, 5 | Law | 343 | 0x7D | (1, 2) |
| 8, 9 | Lei | 367 | 0x77 | (1, 5) |
| 12, 13 | King | 391 | 0x78 | (1, 0) |
| 16, 17 | Yoshimitsu | 415 | 0x83 | (1, 10) |
| 20, 21 | Nina | 439 | 0x7B | (1, 13) |
| 24, 25 | Hwoarang | 463 | 0x7B | (1, 3) |
| 28–30 | Xiaoyu | 487 | 0x7C | (1, 13) |
| 31 | Miharu | 505 | 0x7C | (1, 13) |
| 32–34 | Christie / Eddy | 511 | 0x7A | (1, 9) |
| 36–39 | Jin | 535 | 0x8E | (1, 19) |
| 40, 41 | Julia | 559 | 0x7B | (1, 12) |
| 44 / 45 | Kuma / Panda | 583 | 0x7D | (1, 3) |
| 48, 49 | Bryan | 607 | 0x7E | (1, 2) |
| 52, 53 | Heihachi | 631 | 0xA7 | (1, 39) |
| 56, 57 | **Kazuya** | 655 | 0x7D | **(2, 415)** |
| 60–63 | Violet / Lee | 679 | 0x7D | (1, 4) |
| 64, 65 | Steve | 703 | 0x79 | (1, 3) |
| 68, 69 | Marduk | 727 | 0x7D | (1, 3) |
| 72, 73 | Combot | 751 | 0x7D | (2, 415) |
| 76, 77 | Force (Heihachi-type) | 775 | 0xA7 | (1, 39) |
| 80–89 | Force soldiers | 799… | 0x15 | (1, 0) |
| 92, 93 | Paul (file 92) | 871 | 0x7D | (2, 415) |

This supersedes the 2026-12-08 handoff note "entry 27 = guard for Paul/King". Their stances are own-bank
entries 3 and 0. Entry 27 is some other stance-like motion. (inferred: what 27 is was not checked)

## 5. For the engine

- The engine's fight screen should take the stance motion from this table (or compute it like the tool):
  decompress 319+6f, read slot 1, then the record's `+0x00`. Bank 2 means record 18, so `fight_char` must
  be able to sample the shared bank, not only the character's own bank (needed for Kazuya, Combot and
  file 92).
- The record's frame count comes from the motion header, not from the disc record's `+0x1C`.
- Open: the meaning of the other indirect slots (guard-back, crouch, win and KO poses); win poses are
  probably chosen by the round-end code (round_flow.md state 9) through move ids, **unknown**.
- Win-screen capture facts (`saves/fights/you_win_screen_match1`, fighters at `u32@0x2A9420/24`):
  the winner's current record (`fighter+0xC0`) is PAUL move id **900**, LAW **1534** — neither is an
  indirect-table slot (slots 0–11 read from the RAM header), no per-char id table was found in the
  program image or the moveset, and record `+0x04 = 0x842` is just the standing/crouching flag
  (frame_data.md). Round-end action 7 (`fn 0x198DD0` → `fn 0x1A72E8`) picks the win **camera** shot,
  not the motion. The motion-id selection is inside the per-fighter action machine — open.
  (verified: `build/youwin_mem.bin` reads)
