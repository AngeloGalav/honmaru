# The FMV streams — raw MPEG-2 in DATA.BIN records 47..74 (J6.5)

The game's movies are plain MPEG-2 video elementary streams stored as raw DATA.BIN records;
there is no container, no header, no Namco wrapping. Decision D14 (Angelo, 2026-12-17): J6.5
plays them through FFmpeg (LGPL build, dynamically linked), so this file records only the
facts the player needs. Facts verified 2026-12-19 against the NTSC-U disc (`SLUS_203.28`) with
FFmpeg n7.1 (`--disable-gpl` build in `docker/dev.Dockerfile`) and the raw disc bytes.

## 1. Which record is which movie

Movie `m` (the id the mode-8 player takes, modes.md §3: `0x228580(movie, kind, A, subA, B,
subB)`, player fn `0x227BD8`) is **DATA.BIN record 47 + m**, `m = 0..27`. The records are raw
(`id_hi = 0xFFFF`, so the first-4-KiB flip of data_bin.md does not apply) and every non-empty
one begins with `00 00 01 B3` (MPEG-2 `sequence_start`). Record 59 (movie 12) is empty — the
game has no movie 12.

| record | movie | lba | size (MB) |
| --- | --- | --- | --- |
| 47 | 0 | 21943 | 92.9 |
| 48 | 1 | 67289 | 129.0 |
| 49 | 2 | 130265 | 61.5 |
| 50 | 3 | 160318 | 79.2 |
| 51 | 4 | 198981 | 74.6 |
| 52 | 5 | 235389 | 58.3 |
| 53 | 6 | 263843 | 60.0 |
| 54 | 7 | 293117 | 80.0 |
| 55 | 8 | 332190 | 27.8 |
| 56 | 9 | 345761 | 79.3 |
| 57 | 10 | 384506 | 145.7 |
| 58 | 11 | 455641 | 60.0 |
| 59 | 12 | 484956 | 0 (empty) |
| 60 | 13 | 484956 | 66.2 |
| 61 | 14 | 517264 | 18.5 |
| 62 | 15 | 526284 | 76.8 |
| 63 | 16 | 563799 | 122.3 |
| 64 | 17 | 623495 | 53.4 |
| 65 | 18 | 649571 | 103.4 |
| 66 | 19 | 700083 | 96.1 |
| 67 | 20 | 747028 | 89.5 |
| 68 | 21 | 790734 | 179.2 |
| 69 | 22 | 878228 | 38.9 |
| 70 | 23 | 897211 | 67.8 |
| 71 | 24 | 930339 | 49.7 |
| 72 | 25 | 954611 | 82.9 |
| 73 | 26 | 995078 | 67.3 |
| 74 | 27 | 1027960 | 44.4 |

The record tail is zero-padded (the last bytes are `00 00 00 00 00 00 00 00`), so the stream
ends with padding after the last access unit; the parser tolerates it.

## 2. The stream format (verified from the sequence headers + FFmpeg decode)

Every record's `sequence_start` decodes to: **640×448**, `aspect_ratio_information = 2`
(4:3), `frame_rate_code = 3` (29.97 fps), MPEG-2 Main Profile @ Main Level, 4:2:0,
**interlaced, top field first** (FFmpeg: `interlaced_frame = 1`, `top_field_first = 1`,
`field_order = TT`). This matches modes.md §3's claim (640×448 4:3 rate 3 MP@ML interlaced).
There is no audio in these records — the game's FMV audio is separate (unknown where; not
needed for J6.5's video playback).

FFmpeg decodes them with the `mpegvideo` parser + `mpeg2video` decoder out of the box: movie 1
(record 48) yields 640×448 yuv420p frames, access units of 8–88 KB, ~600 frames in the first
~30 MB. Frames come out in display order; the caller paces them (the engine shows one per
draw).

## 3. Damaged data

The streams carry damaged macroblocks ("ac-tex damaged", "Invalid mb type in I-frame",
concealment messages) that FFmpeg conceals — the PS2's IPU had to do the same. Worse, at least
one access unit is rejected outright: movie 1 at record offset **3668968** (66120 bytes,
starting with a valid `sequence_start` + extension + a complete picture) makes
`avcodec_send_packet` return `AVERROR_INVALIDDATA`. The bytes are exactly the disc bytes (the
parser split is correct) — the stream itself is malformed there. The player therefore **drops
any AU the decoder rejects** and keeps playing (one dropped AU ≈ a skipped frame, what the
original hardware effectively showed at that point).

## 4. The movie parameter table at `0x31D690`

The program holds a 16-byte-row table at vaddr `0x31D690`, one row per movie id:
`{u32 m, u32 packed, u32 1, u32 flag}` — e.g. m=0 `0x0A020028`, m=1 `0x0E3A0028`, m=26
`0x2A940000`, all others `0x27100000`. Its layout is **not decoded** (unknown); the player
does not need it for standalone playback.

## 5. How t4r plays them

`src/video/fmv.{h,cpp}` (`t4r::video::FmvPlayer`): streams the record through
`Disc::read_record_range` in 64 KiB blocks into a 512 KiB parser window (records run to
179 MB — never slurped whole), feeds `av_parser_parse2` → `avcodec_send_packet` →
`avcodec_receive_frame`, and converts with `sws_scale` to RGBA8 (the framebuffer's
`0xAABBGGRR` order). `--screen movie --movie N` plays one movie (`src/app/movie_screen.cpp`);
Start skips, the stream end holds the last frame. FFmpeg is dynamically linked (D14): the
image builds it `--disable-gpl --enable-shared --disable-everything
--enable-parser=mpegvideo --enable-decoder=mpeg2video`, and CMake finds it via pkg-config
(`libavcodec libavutil libswscale`).
