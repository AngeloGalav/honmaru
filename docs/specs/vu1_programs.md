# The geometry programs (J8.6)

Status (2026-12-22): **verified**. `core/gs/geometry.*` sends the same packets as the developer VU1 interpreter on the
display lists of eight save states (18,966 packets, 0 differ), and the pictures are byte-identical:

```sh
docker/dev.sh build/dev/t4r_gsreplay build/sv/survival --tag 1000a0 --with both
```

The comparison leaves out what cannot be seen: the drawing bit of a strip's first two places, and the texture of a place no
drawn triangle has. Both depend on what earlier programs left in the registers. Facts only, no microcode.

The basics (matrices, header, passes, texture and colour modes) are in
[stage_vertex_pipeline.md](stage_vertex_pipeline.md) and [character_render.md](character_render.md). This file adds what
they leave open. Addresses are quadwords of VU1's data memory; `top` is the current buffer.

## 1. All programs

| Entry | What it draws | Packet |
| --- | --- | --- |
| 0 | nothing (a wait) | |
| 0x2B | nothing: writes the jump tables into q0..q9 | |
| 0x53 | nothing: loads an instance's matrices, lights and colours | |
| 0x65 | the stage, lit or with a computed texture | top + 0x100 |
| 0x295 | the stage | top + 0x100 |
| 0x456 | the stage, texture scrolled | top + 0x100 |
| 0x3ED | the stage's mirroring surfaces | top + 0x100 |
| 0x37D | a picture thrown on the ground (shadows) | top + 0x106 |
| 0x780 | the same with the back faces left out | top + 0x100 |
| 0x312, 0x318 | props and people of two bones | top + 0xE4, sent by the next call |
| 0x3B9 | a fighter's silhouette into the shadow's texture | top + 0xE4, sent by the next call |
| 0x4D5, 0x560 | dust, leaves, snow | top + 0x40 |
| 0x58D, 0x588 | nothing: skins a batch's places in memory, from 0x5E or 0x2B2 | |
| 0x654 | a fighter's strips | top + 0x2D |

0x312 sets the packet to send to 0x320, which the EE filled. 0x318 and 0x3B9 share that "next packet".

## 2. Additions and corrections

- **Depth bias** (0x295, 0x65, 0x456, 0x3ED): added after the guard band's test, not before it.
- **0x58D**: the Q it stores (and so the strips' ST) is 1 / (w − bias), like the depth.
- **0x65, seam of texture mode 7**: up to two turns are added or taken. Mode 5 always adds one, mode 6 when u < 0.
- **0x65, colour modes 4 and 5**: the view's third column mirrored about the normal, lit by light 0; the dot squared `e` times
  (low byte of header q4.w), times colour 0, q4.w and the place's colour; added to mode 2's result, or alone. **Inferred**: no
  capture uses them, nor texture modes 2 to 6, 8 and 9.
- **0x780**: alpha 0 in the captures (it comes from a register no program sets for it).

## 3. Two bones, 0x318

Header at `top` + 1 (5 quadwords, copied), then 5 quadwords a place: (s, t, bone A, bone B), normal in A, normal in B, place in
A, place in B; normals and places are already multiplied by their weights, the weight in the place's w. A bone's address `a`: rows
a − 1 to a + 2 are the bone to clip space matrix, a + 3 to a + 5 give the normal's product with each light. Colours are at
0x7E..0x81 (light 0 with the fog's slope, light 1 with its base, light 2, ambient with alpha).

`colour = min(ambient + 128 (c0 d0 + c1 d1 + c2 d2), 255)`, d not below 0; alpha 128 × ambient's w. No depth bias. The back faces' test
has the opposite sign of the stage's.

## 4. Silhouette, 0x3B9

The same layout without normals and texture: the place is `A·pa + B·pb`, already on the shadow's texture; colour 128, no divide.

## 5. Dust, 0x4D5 (first call) and 0x560 (next ones)

Constants from q0: q0..q3 and q7 tags, q4 colour, q5 the box's reference (x, z), y and w for alpha, q6 the first tag, q8 the box
(size x, 1/size x, size z, 1/size z), q9.y the time's mask, q10 (swing's scale; mask, middle, offset as integers), q11 sway, q16 to
q19 the corner offsets, q20..q25 drag and pull of three legs, q32..q35 the camera, q36.z, q37, q38.z, q39 (time, ADC's base).

Eight items a call, 4 quadwords each: (end of leg 2, end of leg 3, start time, end of leg 1), place, speed × 16, size with its scale
in w.

1. Age = (start + time) & mask. While the age is past the leg's end: place += speed × end, speed = speed × drag + pull.
2. x and z are moved by whole boxes to stay round the reference. When the z factor is negative one box more is taken; x has no such step.
3. sway × sin((|t & mask − middle| − offset) × scale) is added.
4. Four sprites, at the offsets q16 to q19: corners place ± size over w;
   alpha = place's w − q5.w × w − q5.y / w, drawn when positive, inside the guard band and not nearer than q38.z.
   The texture's corners turn by a quarter each sprite.

## 6. Speed

With 12 threads for the GS, a whole frame (list, geometry, drawing, no cache kept) takes 11 to 14 ms on the development machine; with the
interpreter 42 to 66 ms.
