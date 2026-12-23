# Texture packets: how character textures reach GS VRAM (J3)

Status: **verified** (2026-12-03). The EE program applies **no transform to texture pixels**. A character
texture page on the disc is already a complete GIF packet. The game sends it to the GS byte for byte,
except for one relocation: the `DBP` field of every BITBLTBUF in the packet gets a VRAM base added. Most
character pages are not resident in VRAM. They are streamed into a shared slot (`DBP 0x3b60`) right before
each draw, which is why earlier searches of save-state VRAM never found them.

This replaces the "blk16 → VRAM transform" blocker (HANDOFF 2026-12-03). The earlier reading of the page
layout was off by 0x80 bytes, and the page's CLUT was thought to live elsewhere. Both are corrected below.

Tooling: `tools/pcsx2_state/texpkt.py` (index / state / gs / replay); commands under §Verification.

## 1. The packet (on the disc and in EE RAM)

A texture packet is a GIF PATH2 stream with two halves. Each half is an A+D register block followed by an
IMAGE transfer. The game's own name for the A+D block is unknown, so it is called a *packet* here. Offsets
are from the packet start (16-byte aligned).

| Off | Size | Content |
|---|---|---|
| +0x00 | 16 | GIFtag: NLOOP=1, EOP=0, FLG=PACKED, NREG=4, REGS=`A+D`×4 (`0xEEEE`) |
| +0x10 | 16 | A+D: value = **BITBLTBUF**, register byte at +0x18 = `0x50` |
| +0x20 | 16 | A+D: **TRXPOS** (`0x51`), 0 on the disc |
| +0x30 | 16 | A+D: **TRXREG** (`0x52`), RRW × RRH = texture width × height |
| +0x40 | 16 | A+D: **TRXDIR** (`0x53`), 0 = host → local |
| +0x50 | 16 | GIFtag: FLG=IMAGE, NLOOP = payload size / 16, EOP=0 when a CLUT half follows |
| +0x60 | NLOOP×16 | pixel payload, raster order; for PSMT4 the even pixel is the **low** nibble |
| +0x60+N | 0x60 | second A+D block, same layout: BITBLTBUF DPSM=CT32, TRXREG 8×2 (16 colours) or 16×16 (256 colours) |
| +0xC0+N | … | IMAGE GIFtag, EOP=1, then the CLUT as RGBA32 (64 B or 1 KiB) |

So a 128×128 PSMT4 page with a 16-colour CLUT is 0x60 + 0x2000 + 0x60 + 0x40 = **0x2100** bytes. That is
the page stride seen in the containers (rec 321: 30 pages). The packet ends exactly where the next one
starts.

Header fields on the disc (verified on all 8,243 packets in decompressed records 250–800): TRXPOS = 0,
TRXDIR = 0, and BITBLTBUF's SBP/SBW/SPSM = 0. The texture half's IMAGE tag has EOP=0 when a CLUT half
follows. The last half has EOP=1. `DPSM` and `DBW` are final (e.g. PSMT4 with DBW 2 for a 128×128 page, or
DBW 16 for rec 16's 64×64 UI pages). **`DBP` is relative to a base that is added at run time (§2).** A
streamed page has texture DBP 0 and CLUT DBP = the page's size in blocks (`0x20` after a 128×128 PSMT4
page, which is 32 blocks; `0x08` after a 64×64 PSMT4). Textures that are uploaded as a group carry their
offset within the group (disc DBPs `0x10` … `0x3c0` occur).

### Where the packets sit in a character record

- **`{2, 0x20}` page container** (the "blk16" of earlier notes; recs 321, 705, 729 …): header `u32 2,
  u32 0x20, …`, `u32 count` at +0x20, then `count` × `{u32 off, u32 size}` at +0x24. **`off` is relative
  to container+0x20**, not to the container start. So page *i*'s packet starts at
  `container + 0x20 + off[i]`, and its pixels start at `container + 0x20 + off[i] + 0x60`, which is
  `container + off[i] + 0x80`. Earlier notes used `+0x100`, which is wrong. Entry 0 of rec 321 (size 0x3a0) is not a packet.
- The same packets also appear in other blocks: the `01 00 00 00` tagged container (block 0, large PSMT8
  textures + 256-colour CT32 CLUTs), the `04 00 00 00` block 13, and block 16 of recs 537/549 (a
  `01 00 00 00` container holding 0x2100-stride 128×128 PSMT4 pages). Verified by the disc index: 12,890
  packets, 4,227 distinct payloads, in the decompressed records (`texpkt.py index`).

The index finds packets by their signature (A+D GIFtag + registers 0x50..0x53 + IMAGE tag), not by
walking each container. Which container types hold packets is therefore **verified by content**. Each
container's own field semantics beyond the offset table are **open**.

## 2. The relocation (the only change before the GIF)

For every packet the game sends:

```
for each A+D block in the packet (texture half, then CLUT half):
    BITBLTBUF.DBP  <-  BITBLTBUF.DBP(disc) + base        (14-bit field, bits 32..45)
everything else (GIFtags, TRXPOS, TRXREG, TRXDIR, payload, CLUT) is unchanged
```

- **Additive, one base per packet** (verified): over 30,659 texture+CLUT packets received by the GS,
  `received DBP − disc DBP` is identical for both halves in every case. It is an addition, not an OR:
  disc CLUT DBP `0x20` becomes `0x3b80` with base `0x3b60`. An OR would give `0x3b60`, because bit 5 is
  already set in the base.
- **The patch is persistent in EE RAM** (verified): in `fight4.p2s`, 613 of the 615 resident packets
  whose payload is on the disc differ from it only in BITBLTBUF.DBP. So the patched value is
  stored in the resident copy; it is **inferred** to be applied once when the texture is set up, not
  per send. The routine that applies it is **not located yet** (it does not compare the register byte
  against 0x50; inferred to patch the fixed offsets +0x14 and +0x74+N).
- **Base values** (verified, GS dumps): `0x3b60` for 81 % of transfers (the streaming slot, §3). Fixed
  per-texture bases are used for resident textures (e.g. `0x3be4`, `0x3be0`, `0x3bdc`, `0x3b88`,
  character-select portraits at `0x3de0 + 4k`).
- **Exception, rec 16 copy** (verified, `fight4.p2s`): two EE copies of rec 16's packet at record offset
  `0x4baf0` (64×64 PSMT4) have DBW rewritten from 16 to 2 as well as DBP. They are attached to a
  character's page list (rec 417).
- **Exception, rec 1054** (verified, GS dumps): 144 transfers of 32×64 PSMT4 character-select packets also
  get TRXPOS DSAX/DSAY (64/96, 64) and the IMAGE tag's EOP bit set. These are UI placements, not
  character pages.
- 4 of 34,926 received texture payloads are not on the disc (64×64 PSMT4, generated at run time; source
  open).

## 3. Sending: per-page VIF1 list entries, streaming slot

Each character has a list of 0x40-byte entries in EE RAM, one per texture packet (verified,
`fight4.p2s`: 30 entries at EE `0xb0c380` for rec 417's pages; 202 entries at `0x1cdb210` for rec 16's UI
set).

| Off | Content |
|---|---|
| +0x00 | DMAtag **REF**, QWC = packet size / 16, ADDR = packet; tag VIF codes: `FLUSHE`, `DIRECTHL(QWC)` |
| +0x10 | DMAtag **REF**, QWC = 2, ADDR = `0x002c7540`; VIF codes: `FLUSHE`, `DIRECT(2)` |
| +0x20 | 16 bytes not part of the entry's logic (contents vary; meaning open) |
| +0x30 | u64 **TEX0** for drawing the texture, then u32 0, then u32 packet address |

- The packet goes to the GS through **VIF1 DIRECTHL (PATH2)** as one REF transfer of the whole packet,
  texture half and CLUT half together.
- `0x002c7540` (program data) is a fixed 2-qword GIF packet: GIFtag NLOOP=1 EOP=1 A+D, then A+D
  `TEXFLUSH` (register `0x3f`).
- The TEX0 matches the relocated packet (verified on the rec 417 and rec 16 lists): TBP0 = texture DBP,
  TBW = DBW, PSM = DPSM, TW/TH = log2 of TRXREG's width/height, CBP = CLUT DBP, CPSM = CT32, CSM = 0,
  CSA = 0, CLD = 1, TCC = 1, TFX = 0 (MODULATE).
- How the 0x40 entries become the frame's DMA chain is **open**. The qword at +0x20 is not a valid tag
  for the next transfer, so the entries are inferred to be templates copied into the chain.

**Streaming slot** (verified): character pages are relocated to `DBP 0x3b60`, with their CLUTs at
`0x3b80` (16 colours after a 32-block page) or `0x3b70`/`0x3b68`. So every page overwrites the same VRAM
before it is drawn. The HUD/UI textures use the same slot and are drawn last in the frame. In all 8
save states the slot holds a UI glyph texture, and no resident character page or page CLUT matches
there. This is why no blk16 page appears anywhere in save-state VRAM (the earlier negative results),
and why it cannot be checked in a single save state.

### 3.1 Container blocks, page tables and upload lists (verified 2026-12-03, fight4/char2/charsel/attract/paused)

- A container `{off,size}` entry may be a **packed block of several texture+CLUT pairs**, not one page.
  rec 417: 2 entries — `0xf780` (= 12 × `0x14c0`) + `0x14c0`; the true unit is a 64×64 PSMT8 packet
  (payload `0x1000`) + its 16×16 CT32 CLUT (256 colours) = `0x14c0` per pair, 30 pairs in the container.
- At run time the container is copied to EE RAM and a page table `{u32 count, {u32 ptr, u32 size}…}`
  is built over the copy (fight4 rec 417: EE `0xaa1d40`, count 30: the `0x340` float table, then 29
  pairs of `0x14c0`, terminator `{0xffffffff, 0x900}`). The first table entry (disc `0x3a0`/`0x340`) is
  **animation float data** (VIF-style tags `0x10500/0x10003` + f32 tracks), not a texture.
- The per-character **upload list** (the `0x40`-byte entries above) holds **one entry per container
  page, in container order** — verified by matching every entry's packet against the disc index across
  the save states: rec 321 → 31 entries (attract/char2/paused, same address each), rec 417 → 29 + 1
  rec-16 entry, rec 513 → 29, rec 537 → 30, rec 393 → 24, rec 1054 → 32. The shared UI list (rec 16)
  has 201 entries at EE `0x1cdb210` in every state.
- So the upload list is the streaming mechanism, **not** the batch→page binding: rec 321 has 27 mesh
  batches but 31 upload entries. Which page a given batch draws with is still **open** — the CHRTK4
  node list is groups of `{f2=0 header, 20 × f2=1 texture nodes, 1–7 × f2=2 batches}` (rec 321: 9
  groups; rec 417: 7), and the binding must be in the batch display-list setup qwords whose register
  semantics are open (chrtk4.md §display list).

## 4. GS side (no game logic)

The GS writes the payload with the standard HOST→LOCAL swizzle for DPSM/DBW at DBP (`tools/pcsx2_state/
vram.py`, a port of PCSX2's `GSOffset`). An engine that renders natively only needs the payload
(linear raster, PSMT4 low-nibble-first) and the CLUT. Packet layout, relocation and slot matter only for
reproducing GS memory exactly.

**CLUT bytes** are CT32 stored little-endian `R,G,B,0` (verified: decoded pages render with correct
colours). A PSMT4 page pairs with a 16-colour CLUT (TRXREG 8×2), a PSMT8 texture with a 256-colour CLUT
(16×16); the CLUT colour count must match the texture depth. Large PSMT8 atlases (e.g. rec 321's
256×512) do **not** keep their CLUT in the adjacent half — the association is open.

`tools/pcsx2_state/texpkt.py png <rec.bin> <prefix>` decodes every texture packet in a record whose
adjacent CLUT matches its depth to a PNG (verified on recs 321/472: PSMT4 fire/effect pages, PSMT8
256×256 stone-wall textures). It skips textures whose CLUT is not adjacent at the matching depth.
The same decode is in the engine: `core/disc/texpkt.{h,cpp}` and `t4tool tex <iso> <rec> [image]`
pick the `+0x04 == 0x20` container block and write image *image* as PNG (verified byte-equivalent to
the Python decode on recs 321/472; TIM2 records keep the old path).

## Verification

Records decompressed with `t4tool extract` into `build/u16/recs/` (all 1,121 records, in Docker), then:

```sh
T=tools/pcsx2_state/texpkt.py; I=build/u16/texpkt_index.pkl
docker/dev.sh python3 -I $T index build/u16/recs $I
docker/dev.sh python3 -I $T state $I build/pcsx2_dump/fight4.p2s
docker/dev.sh sh -c "python3 -I $T gs $I build/u16/recs build/pcsx2_dump/*.gs build/pcsx2_dump/loads*/*.gs"
docker/dev.sh python3 -I $T replay $I build/pcsx2_dump/charsel.gs build/pcsx2_dump/charsel.p2s
```

Results (2026-12-03):

1. **EE RAM = disc** (`state`, fight4): 617 resident texture packets; 615 have a payload byte-identical to a
   disc packet. 613 of those differ only in BITBLTBUF.DBP, and 2 also in DBW (the rec 16 exception above).
2. **What the GS received = disc + relocation** (`gs`, 310 dumps): 34,926 texture packets; 34,778 differ
   from the disc only in BITBLTBUF.DBP, 144 are the rec 1054 exception, and 4 have no disc source. The 10
   captured packets that are 128×128 PSMT4 pages of a `{2,0x20}` container (recs 321 ×4, 705 ×2, 729 ×4; 4
   dumps) match the disc over the **whole 0x2100 bytes** except the two BITBLTBUF qwords (base `0x3b60`,
   CLUT `0x3b80`/`0x3b68`). Command: scratch `build/u16/blk16_gs.py` (same comparison as `gs`, restricted
   to the container).
3. **GIF → VRAM is byte-exact** (`replay`, charsel dump + state taken together): 19 of 19
   character-record transfers (recs 537/538/549: a PSMT8 256×448 texture, a PSMT8 128×640 texture
   relocated into the streaming slot `0x3b60`, and 17 CT32 256-colour CLUTs) reproduce exactly on all
   186,000+ VRAM nibbles they were last to write. Earlier verification of the same addressor: 10/10
   uploads in `paused` (HANDOFF 2026-12-03), plus in `fight4` 131 resident CT32 CLUT packets and in
   `fight3` a 128×128 PSMT4 packet (rec 1006, DBP `0x24e0`) at 100 %.
4. **Not possible: a blk16 page in a save state's VRAM.** No save state can contain one, because of the
   streaming slot (§3). The packets are verified on the GIF side (2) and the GS side (3) separately.
   Proving it end to end with one capture needs a gs dump plus a save state taken when a character page
   is the slot's last writer, for example with the HUD off.

## Open

- The routine that adds the base, and where the base comes from (no `0x3b60` literal in `.text`; no
  aligned `0x3b60` word in program data).
- How the 0x40-byte entries become the frame's VIF1 chain; meaning of entry +0x20.
- The 4 run-time 64×64 PSMT4 payloads with no disc source.
- Semantics of the `{2,0x20}` container's entry 0 (size 0x3a0, floats) and of the header words +0x08..+0x1c.
