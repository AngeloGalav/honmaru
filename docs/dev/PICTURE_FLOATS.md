# Which numbers are only the picture's

The game's arithmetic is the PS2's, bit for bit (`core/base/ee_float.h`), and that is dear on a machine without it. Where a result reaches
nothing but the picture, ordinary floats do (`core/fight/real.h`). This page says which routines those are, and how it was shown.

This is about the exact build of the core (`GAME_FLOATS.md`), where the game's own numbers are to the last bit; the game itself has its own floats too.

`fight::exact_picture` puts the exact way back everywhere: the differential harness always sets it, `t4r_picture_diff` runs both.

## The callers of the exact arithmetic

Thousands of instructions a frame on the ARM build, in the exact functions themselves (`ee::v4::rows`, `ee::div`, `ee::sqrt` and `rsqrt`), called
from there; the demo's fight on stage 0, frames 800 to 820, counted by qemu at `b2c3d59`. **A**: only the picture. **B**: the fight.
**C**: both, or not known yet, and kept exact.

| Caller | K a frame | Kind | Why |
| --- | ---: | --- | --- |
| `node_matrices`, `draw_node` | 775 | **A**, done | a local block, then `gs::ModelAt`. Not the nodes a fighter's shadow falls on: they write the shadow's matrix, and stay exact |
| `stage_object_update` | 798 | **A**, done | writes the node's +0x40, +0x60, +0x74, +0x78, +0x7C, +0xA4: in the runs below nothing else in the memory ever changed with them |
| `plane` (its own multiplications) | 216 | **A**, done | under `stage_object_update` |
| `fighters_ready` | 640 | split | the bones from their rest to the camera (rig +0x190): **A**, done. Where the head is on the screen (fighter +0xDA8, +0xDAC): **B**, `ai.cpp` and `frame.cpp` read it. The rig's place before the camera (+0x160), copied into the camera's record: C, exact |
| `cast_shadow` | 50 | **A**, done | the bones for the silhouette, and the highest of them (0x1D436C0) |
| `draw_sword_trail`, `mat_project_to` from there | none here; 319 in the story's fight | **A**, done | the trail's places on the screen (0x1CE15B0), which its strips take. Other callers of `mat_project_to` stay exact |
| `draw_trail`: which points show, their places on the screen, the ribbon | some 300 (all of it, 2 Xiaoyus) | **A**, done 2026-12-30 | the places (0x1CE05B0, 0x100 bytes) and what is drawn. The trail itself (its last points and path) stays exact, and which points are kept came out the same in every frame looked at |
| `skeleton_eval`, `world_matrices` and below (`chains`, `rebuild`, port 0x1D57C0's table entry) | 513 | B | bones that hits and pushes use |
| `fighter_pose_frame`, the bones on the screen | about half of it | **A**, done | pose +0x28, 0x70 bytes a bone. Two things are B and stay as they were to the bit: bone 11's w, which `camera_focus_weight` reads (not on stage 8), with the matrices it hangs on; and pose +0x10, whether one of ten bones is in the picture, which `cpu_ai_tick` reads: within two pixels of an edge, or near the eye, it is all done the exact way |
| `person_drawn` (`fighter_pose.cpp`): the turns of a person's bones (pose +0x20) and of its head | a third of it | **A**, done | not for bone 11 and those it hangs on, nor in the demo's modes and Tekken Force, which make the bones in the world of them. Where the head looks (pose +0x3C to +0x44) goes to the head's bone only, on which nothing hangs. When the bones on the screen can't tell pose +0x10, the turns are made again the exact way first |
| `fighter_pose_frame`, the rest | the rest | B | the motion's quads, the blend, the root: read by later frames and by the players' places |
| `body_collision` | 139 | B | pushes |
| `rig_builder` | 250 | **A**, done 2026-12-29 | the cloth. It keeps its points from frame to frame, so its folds part from the exact ones; nothing else in the memory does, in four fights of 2,400 frames |
| `atan2f`, `atanf`, `acosf` | 218 | B | angles of the moves |
| `cpu_ai_tick`, its solvers, `cell_index` | 230 | B | the computer players |
| `vu0_sincos`, `vu_sincos` | 86 | B | turns of the bones |
| the rest, each below 40 | about 400 | B | taken as the fight's until shown otherwise |

## How it is shown

```sh
docker/dev.sh ./build/dev/t4r_picture_diff "/game/SLUS-20328 (1.00).iso" --stage 0 --kind 1 --files 9,65 --frames 1500 --out build/scratch/pic
```

Two games run side by side, one exact and one with floats. After **every** frame all 32 MB of memory, the sound and the 640 by 448 picture are compared.
A word that differs outside the places below is an error (exit 3). `--same` runs both exact: nothing may differ at all.

Places that may differ, because only the drawing reads them:

- the display list, 0x100000 to 0x180000;
- of a stage node: +0x40 to +0x4F and +0x60 to +0x6F (its places before the camera), +0x74 (how much of it shows), +0x78 and +0x7C (its texture's
  shift), +0x88 (the next one drawn), the byte +0xA4 (whether it is seen). The other bytes of that word are the game's and are compared.
- 0x40 bytes a bone at rig +0x190 (its bones from their rest to the camera); 0x1D436C0 to 0x1D436CF (the highest bone that casts the shadow);
  0x1CE15B0 and 75 times 0x60 bytes (the sword's trail on the screen); 0x1CE05B0, 0x100 bytes (the limbs' trails on the screen);
- of a person behind the fight: the bones on the screen (pose +0x28), the turns of the 18 bones at pose +0x20 but for bone 11's and those it hangs on, and where the head looks (pose +0x40, +0x44);
- +0x88 of the 0x180 entries at 0x1B21930 (what is seen through, from far to near): made and used up by each frame's drawing. The loose pieces are
  stage nodes too; they are taken from their stock (0x357330, 0x357334), since their list may be empty again by the end of the frame.

**Not every stage comes by the demo** (`--kind 1`): it leaves some out, and asked for 11 it shows another. The tool prints the stage it ended on.
Stage 11 comes by the ladder: `--stage 11 --pad 230:cross,560:cross,760:start`. Stages 12 to 15 are Tekken Force's, and
the tool plays them as such (kind 9, at the stage's place in the ladder): `--stage 14 --pad 560:cross,760:start`. With `--bot` the player walks
through the stage by itself, and is never short of life or time. In another kind of fight these stages stop with "read past end of buffer", in the
core before this work too: they come with eight sets of moves, and there player 1's moves are loaded over the crowd's. The game never asks for it.
