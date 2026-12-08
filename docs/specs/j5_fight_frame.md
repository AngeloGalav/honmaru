# J5 calibration: the `ko_match1` fight frame vs the GS

Status (2026-12-08): **calibrated.** `t4r_fightshot` renders the `saves/ko_match1` frame (stage +
both fighters, one depth-resolved pass) and the result is compared feature-by-feature against the
save's embedded `Screenshot.png`. What still differs is listed in §4 with its cause; everything
there is a dynamic-texture or not-yet-ported system, not a geometry/projection error.

Reproduce:

```sh
# extract (host python3; container python cannot read the zstd zip)
python3 -I -c "import zipfile; z=zipfile.ZipFile('saves/ko_match1'); \
  [open('build/ko_match1_'+n,'wb').write(z.read(n)) for n in ('eeMemory.bin','Screenshot.png')]"
docker/dev.sh sh -c 'cd /work && VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json \
  SDL_VIDEODRIVER=offscreen ./build/dev/t4r_fightshot build/ko_match1_ee.bin build/shot_cal.png \
  --slot 0 --stage 0xcef9f0 --stage 0xd410c0 --chars "/game/SLUS-20328 (1.00).iso" \
  --crec 657,399 --drawn'
```

The screenshot is 640×480 with the GS frame in rows `y·480/448`; comparisons below use 448-line
coordinates.

## 1. What matches (verified)

| Feature | Screenshot | Render | How checked |
| --- | --- | --- | --- |
| Camera / projection | `sx = 320 + fx·x/z`, `sy = 224 + fy·y/z`, fx=686.2422 fy=640.4927 | same (CPU-projected) | camera.md §1, §4; cx/cy from GS XYOFFSET |
| Backdrop wall rows (col 560) | 173.6–254.8 | 172–255 | water.md §1 (replay vs fightshot) |
| Backdrop wall colour | (75,80,106) | (101,102,106) | box (380–560, 200–238); tint (56,62,79) + fog + blended cap strips |
| Kazuya silhouette | - | within 2–4 px | character_render.md §2.6 |
| King silhouette | - | within 12 px | character_render.md §2.6 (airborne, fast frame) |
| Palm trunk, fence line, horizon | - | aligned | 50% blend overlay (`build/j5_blend2.png`) |
| Sand-grid texture | tan | tan | `--only 13 --tex`: tbp0 0x2360 PSMT4 1024² survives in the dump |

## 2. Floor brightness

Arena floor boxes (render vs screenshot): foreground (137,131,122) vs (155,148,145); mid
(133,130,128) vs (162,166,177); bottom (129,128,126) vs ≈(150,145,140). The render is ~20–35/255
darker and less blue: the game's top floor layers are the grey128/38/51 quads of water.md §4
modulated by textures re-uploaded every frame (the sky's blue is their blue tint). The static
capture cannot recover those textures (the VRAM window holds overwritten data), so the renderer
draws the grey128 sand base and skips the water layers by default (`--water` draws them, black).

## 3. Why the dark mosaic is gone

The floor is a stack of coplanar y=400 layers (water.md §4.1). With their dynamic textures missing
they rendered as a black/grey z-fighting mosaic; `--skip`/`--instcolor` debugging attributed the
bands to instances 149–204 (container B 63..121). Skipping them (default) leaves one uniform base.
Depth compare stays LESS: the game uses ZTST GEQUAL (later coplanar wins), but its later layers are
exactly the unrecoverable ones, and LEQUAL made the fighters' own inner surfaces win (black pants).

## 4. Known differences (the J5 gate's "differences listed")

| Difference | Cause |
| --- | --- |
| Sky is flat grey, not a blue gradient | sky dome is grey128; its texture is dynamic (not in the save) |
| No sea/foam animation, floor ~25/255 dark | water.md §4 dynamic textures + per-batch ALPHA not decoded |
| No HUD, timer, KO text | J6 (menus/HUD) |
| Ground shadows are a hard-edged approximation | §6: mesh projection, not the 0x37D shadow map (soft edges need the map) |
| No motion blur on fast limbs | GS effect, not ported |
| Wall has no graffiti detail | wall texture (tbp0 0x2a07) samples dark in the replay; `--tex` off by default |
| FOGCOL (102,110,143) is fitted, not read | `.p2s` states do not save GS registers (HANDOFF 2026-12-08) |

## 5b. Fighter ground shadows (2026-12-08, approximation)

The game draws the fighters' ground shadows with the projective-texture pass `0x37D`
(water.md §3): the ground is textured by a shadow map rendered from a light whose matrix lives
in VU1 data memory, not in the save. Static equivalent implemented in `t4r_fightshot` (on by
default, `--noshadows` off):

- each fighter's skinned mesh is projected along `normalise(L0.x, L0.y·6, L0.z)` onto
  `y = --ground + 2` and drawn black at α 55/255. The scene light `L0` (0.842, 0.258, −0.474)
  is ~15° up, which would stretch the blob to 3× the fighter height; the reference blob sits
  ~0.5× height from the feet, so the shadow light is steeper — **K=6 and α=55 are fitted to
  `ko_match1`, not read** (blob: sand 165–215 → 105–150 luminance, mine 127 → 100).
- the projected mesh is coplanar and self-overlapping, and coplanar depth ties are an epsilon
  coin flip, so a plain blend pass stacks 2–3 blends per pixel. Two passes fix it: first draw
  the shadow with a no-op blend (src ZERO, dst ONE) writing depth only, then re-draw it blended
  with depth compare EQUAL — only the exact depth winner passes, so each pixel darkens exactly
  once, and shadow behind opaque geometry fails EQUAL (as the real pass would).
- verified: `ko_match1` blob position/darkness matches the reference within the fitted tolerance
  (`build/ko_cmp_full.png`); `ko_round1_match2` shadows land on the y=0 pavement (`--ground 0`).
- still differs: hard silhouette edges vs the map's soft blur, and no self-shadow softness.

## 5. Second stage check: `ko_round1_match2` (city, verified 2026-12-08)

The same pipeline (no per-stage code) renders the city stage: MAPTK4 `0xcf16e0` + `0xcf6850`, camera
slot 0 (same slot table), fighters auto-found (Kazuya 657, Marduk 729). The floor here is y=0 and the
arena is behind **glass panels** (inst 304/311, vertex α 0..102, ALPHA_1 0x44): with the alpha pass
they blend instead of hiding the scene, matching the screenshot's see-through glass. What still
differs is the same list as §4 (dynamic storefront/floor textures → flat grey geometry; night lighting
comes from those textures).
