# Specifications

Behavioural specifications of Tekken 4, one file per system, written from the reverse-engineering process
(`../REVERSE_ENGINEERING.md`). **Facts only**: what the game does, its algorithms, constants, table layouts and
order of operations, with the original program's addresses (NTSC-U `SLUS_203.28` unless marked). No
disassembly, no decompiled code.

Each spec says, for every statement, whether it is **verified** (with how: Ghidra reading, harness run, capture)
or **inferred**, and lists what is still unknown. Implementations in `src/` follow the spec and note deviations.

Planned files (created when work starts on them): `fight.md` (game tick, rounds, timers), `motion.md` (moves,
frame data, cancels), `hits.md` (hitboxes, hit/guard/counter, damage, juggles, walls), `input.md` (pad reading,
buffer, command recognition), `ai.md`, `camera.md`, `presentation.md` (rendering, effects, HUD), `sound.md`,
`menus.md`, `modes.md` (Arcade, VS, Time Attack, Survival, Team Battle, Practice, Story, Tekken Force, ...), `saves.md`.
