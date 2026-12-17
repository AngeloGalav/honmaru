# GS blending and tests in the fight renderer

How `src/render/fight_renderer.cpp` reproduces the GS pixel pipeline for the stage batches, and what each
part rests on. The register layouts are the GS's (public hardware documentation). The values are the
ones the stage batch headers carry (`StageStrip::alpha1` / `test1`, stage_geometry.md §1.5).

## 1. Draw order

The game draws a stage batch by batch, in the order of its containers' instances and their strips
(water.md §8.1's table follows instance order: A:11, A:73, B:64 …). The scene keeps that order
(`StageScene::ordered`) and groups consecutive batches with the same ALPHA_1 and TEST_1 into one run
(`GsDraw`). The fighters follow the stage and keep the earlier calibrated path. **Inferred:** the
characters are drawn after the stage; their place in the VIF1 chain has not been checked.

## 2. ALPHA_1: the blend (A − B)·C + D

| Field | Bits | 0 | 1 | 2 |
| --- | --- | --- | --- | --- |
| A, B, D | 0–1, 2–3, 6–7 | Cs | Cd | 0 |
| C | 4–5 | As | Ad | FIX (bits 32–39) |

The colour target keeps the GS alpha / 128 (clamped at 1.0), so the GPU's SRC_ALPHA and DST_ALPHA are
As and Ad on the GS scale (0x80 = 1.0), and FIX/128 is the blend constant. Each (A, B, D) form maps to
GPU blend factors (`gs_blend`). The four forms with a factor of 1 + C, (Cs−Cd)C+Cs, (Cs−0)C+Cs,
(Cd−Cs)C+Cd and (Cd−0)C+Cd, have no factor form and fall back to (Cs−Cd)·As+Cd
(`FightRenderer::inexact_blends` counts them). The alpha channel is always written with As, as the GS
does without FBA.

Values seen in the stage headers (beach and airport, `T4R_STAGE_LIST=1`, verified):

| ALPHA_1 | Equation | Use |
| --- | --- | --- |
| 0x44 | (Cs−Cd)·As+Cd | the usual blend |
| 0x48 | Cs·As+Cd | additive; with vertex colour 0, the mask writers (water.md §8) |
| 0x54 | (Cs−Cd)·Ad+Cd | lerp by destination alpha |
| 0x58 | Cs·Ad+Cd | added through destination alpha |
| 0x89 | Cd·As | multiplies the destination; with As = 1.0 it leaves the colour as it was |

## 3. TEST_1: alpha and depth tests

| Field | Bits | Meaning |
| --- | --- | --- |
| ATE | 0 | alpha test on |
| ATST | 1–3 | 0 NEVER, 1 ALWAYS, 2 LESS, 3 LEQUAL, 4 EQUAL, 5 GEQUAL, 6 GREATER, 7 NOTEQUAL |
| AREF | 4–11 | reference |
| AFAIL | 12–13 | what a failing pixel writes: 0 nothing, 1 colour and alpha, 2 depth only, 3 colour only |
| ZTE | 16 | depth test on |
| ZTST | 17–18 | 0 NEVER, 1 ALWAYS, 2 GEQUAL, 3 GREATER (larger Z is nearer) |

Values seen, decoded bit by bit (verified):
- `0x51809`: ATST **EQUAL**, AREF 0x80, AFAIL 1, depth GEQUAL. Nothing is discarded: every pixel is
  drawn and blended, and only fully opaque pixels (As = 0x80) write depth.
- `0x51801`: ATST NEVER, AFAIL 1, depth GEQUAL. Every pixel writes colour and alpha but no depth: the
  mask writers.

water.md §8.1 reads `0x51809` as "ATST GEQUAL"; the field says EQUAL. For As ≤ 0x80 only the depth
write differs between the two readings.

The renderer draws a batch whose test can both pass and fail as two draws: pixels that pass (all writes),
then pixels that fail (the AFAIL writes). The shader applies the test to As after MODULATE
(`test` uniform). Our depth grows with distance, so GEQUAL becomes LESS_OR_EQUAL and GREATER becomes LESS.

## 4. Not modelled yet

- The ALPHA values the VU1 programs write themselves. water.md §8.1's replay shows floor layers drawn
  with 0x54 / 0x58 / 0x48 where the header's q1 says otherwise, so the header is not always the register
  value used (**inferred**).
- As above 0x80 (vertex alpha 140 exists): the target clamps alpha at 1.0.
- The 88 batches the loader points at the run-time texture 0x3b60 (stage_geometry.md §1.6) keep their disc state.
- FBA, PABE, DATE and FBMSK.

## 5. Verification

`--screen fight` from the captures, mean absolute difference against the original's screenshot
(`build/cmpshot.py`), before → after:

| Capture | Old split | GS state |
| --- | --- | --- |
| practice_mode (airport) | 37.28 | 33.46 |
| survival (beach) | 34.49 | 32.96 |
| mid_fight | 40.88 | 36.27 |

On the airport, the floor (dark-vertex-colour batches the old "water" rule skipped) and the plane now
draw. `T4R_LEGACY_BLEND=1` restores the old split for comparison.

Then each container got its own texture slot, and the background batches got their textures
(stage_geometry.md §1.7; `T4R_NO_BG_TEX=1` turns those off): practice_mode **21.88**, survival **27.74**,
mid_fight **30.90**. Still different (by eye): the airport floor is lighter and shows markings the
original's darker floor hides; a few white quads in the airport sky; the beach billboard is missing.
