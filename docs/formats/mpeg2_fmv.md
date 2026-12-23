# The FMVs: DATA.BIN records 47..74 (J6.5)

Facts verified 2026-12-19 and 2026-12-22 on the NTSC-U disc. **This replaces the first version of this file**,
which said the streams held damaged data and no sound: it was reading the sound as video (§2).

## 1. Which record is which movie

Movie `m` (the id the mode-8 player takes, modes.md §3) is DATA.BIN record `47 + m`, `m = 0..27`. The records
are raw (`id_hi = 0xFFFF`: no flip). Record 59 (movie 12) is empty.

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

## 2. The interleave

A record is a run of **41-sector blocks** (83,968 bytes): **39 sectors of MPEG-2 video, then 2 sectors of
sound**. Every record's size is a whole number of blocks, checked by hand for movies 0..26.

- Verified on the first 292 blocks (220 for movie 14, its whole length) of all 27 movies: the two sound
  sectors hold only valid PS-ADPCM frames in every block. With them removed, the video has **0** out-of-place
  MPEG start codes; with them left in, 41 to 169 per movie.
- With the split, FFmpeg decodes movies 1, 8, 13 and 14 from start to end with 0 errors, and the first 120
  shown pictures of every movie with 0 errors (`t4r_video_tests`).

**Video:** MPEG-2 MP@ML, 640x448, 4:3 (`aspect_ratio_information` 2), `frame_rate_code` 4 (30000/1001 per
second), 8 Mbit/s, frame pictures, interlaced top field first.

**Sound:** stereo PS-ADPCM without a header, filter/shift coding as in sound.md §3.1. L and R alternate every
**0x200 bytes**, L first, as in the music streams: each channel opens with a silent frame, at bytes 0 and
0x200 of the first sound sector (verified, movies 1, 2, 8, 13, 14, 24). The history runs on across blocks.

**Rate: 44,100 Hz.** Verified by length: at 44.1 kHz the last audible sound of movies 8, 13, 14 and 24 falls
within 0.06 s of the last picture; at 48 kHz it would end 1.4 to 5 s early. A block carries 1.8 % more sound
than its video lasts, so sound accumulates ahead of the picture and the tail is silence.

## 3. The movie table at `0x31D690`

16-byte rows, one per movie: `{u32 movie, s16 first, s16 end, s32, s32}`. (verified: reading `fn 0x00227BD8`)

- Pictures before `first` are decoded and not shown. Playback ends once picture `end` is reached. Movie 0 shows
  [40, 2562) and movie 1 [40, 3642); the others have `first` 0 and `end` 10000 or 10900, past their length.
- The word at +0xC selects whether the sound is stopped on the way out. +0x8: unknown.

## 4. The original player, as far as the port needs it (`fn 0x00227BD8`, verified by reading)

- The sound starts when three shown pictures are queued. It starts from the beginning of the sound data, even
  when `first` is not 0 (**inferred**: nothing on the EE side skips any).
- 20 ticks after that, a skip is accepted. For request kind 1 it is any face button or Start; for kind 3, Start
  on a port the request allows; kinds 0 and 2 can't be skipped.
- After the end or a skip it waits 20 ticks, then goes to the request's first (mode, sub) pair at the end of
  the movie, or the second after a skip.

## 5. The port

`core/video/movie_stream.*` holds the interleave, the table and the ADPCM decode. `ports/linux/video/film_ffmpeg.*` decodes the
picture through FFmpeg (D14; optional, CMake `T4R_FFMPEG`: without it `open` fails with a message).
`--screen movie --movie N` plays one movie with sound (`core/game/film.*`), one picture every two
59.94 Hz ticks, and closes at the end or on a skip. It always uses kind 1's skip rule and does not
deinterlace. Not wired into the game flow yet.
