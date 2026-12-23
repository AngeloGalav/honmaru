# Moments of a fight outside its plain frames (J8.5)

Read from the program 2026-12-22. **Verified** by the differential test `fight_moments` over the captures that hold a fight.

- **`0x1A8A78(p1, p2, action)`**, called by round actions 7 and 8 (`0x198DD0`): a wall or balcony move changes the part of the
  stage the fight is in, word `0x3577E0`. The move is u16 `+0x14` of the record at `+0xC0` of the fighter with `+0x19B` set
  (P1 first). Action 8: moves 0x3C6E/0x546E/0x786E on stage 1, part 2→1. Action 7: 0x63DC with character 8 on stage 3, 0→1; with
  character 0x14 on stage 5, 3→0; 0x63DD on stage 3 (2,3→0) and stage 4 (2→0); 0x8772/0xCFB2 on stage 4 (1,2→0); 0x3D0 on
  stage 4 (0,1,2→3); 0x3D3 on stage 1 (1→2) when `0x1E2F80(slot of P1)` is 1. A change puts both fighters, and their six past
  places at `+0x5B0`, at entry `part % count` of the set `0x20CAB8(0)` (`+0x38` count, `+0x3C` list, 0x70 each: place `+0x30`,
  turn in radians `+0x44`); no entries: at the origin.
- **`0x1A8710`**: the other fighters of Tekken Force to the places of `0x20CAB8(1)+0x4C` (kind 1 and 2 stay). **`0x1BAEB0`**:
  on stage 1, hidden. **`0x1BAF18`**: kinds 1 and 2 closer than `f32@0x355074` to the middle between the players go away.
- **`0x2695B0(a, b)`**: the film's frame posed onto both fighters, which then stand where their roots are.
- **`0x1A1188(a, b, stay)`**: a throw's thrower moves to where the pair animation needs it; what is left of the way goes to
  `+0x30C`/`+0x310` over 16 frames (`+0x2BC`).
- **`0x1B1550(f)`**: aims a jump: speed up from height, floor (`0x189D18`) and a per-kind table (`0x30A690`, frames
  `0x30A6A0`), gravity 6 a frame squared; start frame and flight are fitted to the move's length.
- **`0x241CA8(who, place, turn)`**: six 0x35 sparks around a wall's normal, each within its sixth of the circle.
- **`0x2161A8(turn, to)`**: Y rotation matrix. **`0x21F3E0`**: which way the fighter that started an attack faced, into
  the camera's history of 26.
- **`0x1E0220`**, state 18: the continue scene starts: countdown `u16@0x3578B4` = 0x3DE (`0x1E8860`), voice 0x11A, music 0x10,
  round action 8 (0x15 in a demo), then state 19.

## A fighter on one of the stage's marks

`0x1A8110(fighter, mark, list)`, reached by the requirements' effects 0x96 to 0x9D. The marks are records of `0x70` bytes in the stage's sets (`0x20CAB8`): list 1 = set 0's `+0x38`
(count) and `+0x3C`, list 2 = set 0's `+0x40`/`+0x44`, list 3 = set 1's `+0x40`/`+0x44`; any other list has none. The first record whose `+0x60` is the mark gives x (`+0x30`) and z (`+0x38`), written
to the fighter's `+0`, `+0x14` and `+0xE00`, and the turn (`+0x44`, radians, as in the knock-out's place), written to `+0xE` and `+0x7E`. Mark or not, the six points from
`+0x5B0` then move by the change of `+0xE00`, and the feet start again (`0x186810`).

`0x220EB0(fighter)`: on map 8 only, the pad's shake of kind 5 for the fighter's player (`0x2206C8`). **Verified**: test `mark_place`.
