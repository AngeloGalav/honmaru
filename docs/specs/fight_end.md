# How a fight ends (J8.5)

Read from the program 2026-12-22. **Verified** by the differential test `fight_end` (record tables, each mode's end, each
state). `g` is `0x2A8BF8`.

## The states of mode 4 after the live fight (table `0x30D320`)

| State | Routine | What it does |
| --- | --- | --- |
| 14 | `0x1E00D8` | Game over starts: music 0x11, voice 0x11B, wait `0x356008` = 0, state 15 |
| 15 | `0x1E0128` | "GAME OVER" (`0x30D2D0`) over the fight for 180 frames; Tekken Force enters its score; then `0x1FDAC8` |
| 16/17 | `0x1E03E8`/`0x1E0430` | A challenger: "NEW CHALLENGER" (`0x30D300`), over 150 frames and the film ready → select |
| 18/19 | `0x1E0220`/`0x1E02B0` | Continue: countdown `0x1E8878`, shown as `left/110 + 1`; out → 14; START → state 0, or the select screen when `g+0xD` |
| 20 | `0x1E0018` | Mode 1 → `fight_over`; mode 2 → main mode 9; mode 10 → the mode at `0x357890/91` when `0x3564B8` is set, else reset 1; others reset 2 |
| 21 | `0x1DEC70` | Waits for the scene (`0x201BA0`), then state 2 |
| 22 | `0x1DEBC8` | The next round once loaded and `0x35788C` ran out: state 13 |
| 23 | `0x1E04C0` | A challenger while still loading |
| 24 | `0x1DFF88` | Story: the next fight, or the ending |
| 29 | `0x1E0580` | A film (`0x228580(0x1DEA28(), 3, 4, 30, 4, 30)`), main mode 8 |
| 30 | `0x1E05C0` | State 3 |

## The end of a match by mode

`g+0x29` the player's side, `+0x2D` winner, `+0x2E` loser, `+0x2C` how (1/2 won, 3 draw), `+0x27` how many play, `+0x30` fights
won, `+0x24` fights in all, `+0x38` this fight's time, `+0x3C` a lost one's, `+0x40` total. Every loss against the CPU but
survival's goes to state 18 (continue).

| Routine | Win |
| --- | --- |
| `0x1E8C38` time attack | time added; last: unlock (`0x1EC1A0`), record table 0, results page `0x266CF0`, main mode 12 |
| `0x1E95D8` story | state 3 |
| `0x1E9668` story, after its scene | next (state 1) or: seen and won in the save, unlocks (`0x1EC248`), state 20 |
| `0x1E8E80` versus | wins `+0x44` (a u16 each 4 bytes), draws `+0x4C`, the save's won/lost/drawn per character; select |
| `0x1E91B0` team battle | losses `+0x72` of team size `+0x75` (0x0D apart); a team out → results `0x265660`, mode 12 |
| `0x1E99E8` survival | wins, and per beaten character at `+0x68`; a loss → record table 1, results `0x266F50` |
| `0x1E9808` / `0x1E8D70` | next stage or the ending (main mode 9) |
| `0x1E8DE8` practice | select |

## Record tables

12 bytes a record: three letters (`0x1FBBC0`: the character's name), u16 `+4` slot, u32 `+8` value; 20 records.
Table 0 time attack `0x36C5F8` (0xF0 a character, lower is better, at most 0x57E04), 1 survival `0x36D7C8` (at most 999), 3
`0x36E998` (0x30 a character, 4 records), 4 Tekken Force `0x36ED28` (at most 999999). `0x1EA190`/`0x1EA330`/`0x1EA650` find
the place, move the rest down and note it at `0x36EE18` (1, character, place); `0x1EA788` writes; `0x1FBA10` asks for the name
(`0x39AEC8`: bits 1 time, 2 survival, 4 force; `0x357938` = 1).
