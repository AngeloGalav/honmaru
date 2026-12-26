# The game's floats

Decided by Angelo, 2026-12-24: the fight need not be the PS2's to the last bit any more; and of the ways tried, for now "fast, but exact division and root".

## Two builds of the core

| | The game (`t4r_game`, the default) | Exact (`T4R_EXACT`; `t4r_game_exact` and so on) |
| --- | --- | --- |
| Sums, differences | the processor's, chopped, the smaller one's bits below the adder's guard bit taken off first: **the PS2's bits** | the PS2's bits, in whole numbers |
| Products | the processor's, chopped, less one where the PS2's multiplier loses its carry: **the PS2's bits** | the PS2's bits |
| Quotients, roots | **the PS2's bits**, by the divider's digits | the same |
| The largest numbers | none above 0x7F7FFFFF; a division by nothing gives that | up to 0x7FFFFFFF |
| For | the ports | the differential harness, `t4r_picture_diff`, `t4r_posecmp`, `t4r_fight_log_exact` |

The code of the game is the same in both: only `core/base/ee_float.h` (and `ee_vec.h`) differ. The top `CMakeLists.txt` adds the core twice; a port alone gets the first, or the second with `-DT4R_EXACT=ON`.

**The processor has to chop** while the game's code runs (`ee::Chopping`, `core/base/rounding.h`): `Game::start`, `Game::step`, `fight::dispatch`, `draw_frame` and the waves worked out beforehand
turn it on for their thread and put it back. Anything new that runs the game's sums from outside needs it too: without it some sums and products are a bit off. A 32-bit ARM's vectors never chop,
so these floats don't use them.

## The player's choice: FIGHT ACCURACY (2026-12-26)

GAME OPTIONS has PS2 (as above, the default) and FAST MATH (`ee::loose()`, `Platform::fast_math`): quotients and roots by the processor alone, chopped; no lost carry; and on a 32-bit ARM the matrix
products (`ee::v4::rows`) four numbers at a time, to the nearest. Asked once a call in routines that are out of line, so PS2 costs no more than before; the sums written out in place are the same in both.
The exact build has no such choice. On a PC the matrix products stay as they were, so its fast fights are not the Vita's to the last bit.

`Game::step` sets it, each step. **A replay has the buttons alone** and wants the sums it was played with: byte `+0x44` of its header (`0x357E04`: nothing in the program names it, the date before it takes 15 bytes)
is 0x46 for a fight with fast sums, and is saved with it. A replay goes by that byte, a fight by the option. The console's own replays have nothing there.

Counted (ARM build, simulated mega-cycles of `Game::step`, helper busy, PS2 and fast): the console's demo fight 4.37 and 3.28; 56/28 6.23 and 4.98; beach 5.86 and 4.70. Not times. Twelve fights between computers, 2,400
frames, on ARM: 7 the same to the end in state, time, health and moves; the others part 750 to 1,700 frames in; no wild number. The helper in time, late or never: the same fight.

## How close

- `t4r_float_test [millions] [seed]`: 39 million pairs on x86-64 and as many on ARM (qemu), away from the largest numbers: every sum, product, quotient and root has the PS2's bits. Quotients and
  roots are checked against the divider digit by digit (`tools/ee_vec_test/divider.h`).
- Whole fights beside the exact ones:

  ```sh
  docker/dev.sh python3 -I tools/fight_diff/compare.py build/dev "/game/SLUS-20328 (1.00).iso" 2400 16
  ```

  35 plays of 2,400 frames, every kind of game: in all 35 the state, time, health, moves and places (to a thousandth) are the same in every frame. One of the 35 (VS) never gets to a fight: it wants
  a second pad. No sum was without an answer (the processor's "invalid" note, looked at after every frame).
- What can still differ: anything that reaches the numbers above 0x7F7FFFFF, which the PS2 has and the processor has not. The "invalid" note does not show one that is read as such: in the demo's start a matrix of
  leftover memory was multiplied by nothing, nine words that reached neither picture nor sound (`mat_mul` leaves such a product out now, and has the PS2's words). Not tried: replays from a real save.
- The picture's own floats (PICTURE_FLOATS.md) chop too now, but for a 32-bit ARM's vectors, which round to nearest: so the memory they alone use, and the picture's last bits, differ between ARM and a PC,
  and from before. With those vectors off, ARM and PC are the same in 6,000 frames of six runs; with the chopping off, the exact build is `8140b1d` in 8,000 frames of eight.

## What was tried (the heavy fight's game step, instructions a frame on ARM; twenty fights between computers, 2,400 frames)

| | Instructions | Fights the same to the end |
| --- | ---: | ---: |
| exact, in whole numbers | 6.97 M | 20 |
| exact, by the processor with every doubtful case looked at | 6.21 M | 20 |
| **the same without the look at the largest numbers: the game's** | **5.55 M** (5.97 when tried) | **20** |
| sums and products exact, quotients and roots guessed (9 in 10 right) | 4.49 M | 18 |
| that, without the lost carry | 3.53 M | 11 |
| only chopped | 2.66 M | 7 |
| ordinary floats, rounded to nearest | 2.66 M | 7 |
