# Third-party notices

Tools downloaded at image build time (not in this repository): Ghidra (Apache-2.0) and
ghidra-emotionengine-reloaded (Apache-2.0), pinned in `docker/ghidra.Dockerfile`; decompdecomp, pinned in
`docker/decompdecomp.Dockerfile`; rabbitizer (MIT), pinned in `docker/dev.Dockerfile`; SDL3
(zlib-libraries license), pinned and built from source in `docker/dev.Dockerfile`; FFmpeg
(LGPL-2.1-or-later, `--disable-gpl`), pinned and built from source in `docker/dev.Dockerfile` and
**dynamically linked** by the engine for FMV playback (J6.5, decision D14) — no FFmpeg code is
copied into this repository, and the build configuration and version pin live in the Dockerfile.
The Windows build (`docker/windows.Dockerfile`) has the same SDL3 and FFmpeg, FFmpeg as DLLs of its own, and zlib and parts of
MinGW-w64 and GCC's runtime inside the program; the zip carries their licences in `licenses/`.

## font8x8

`src/app/font8x8.h` is generated from [font8x8](https://github.com/dhepper/font8x8) by Daniel Hepper
(based on Marcel Sondaar and IBM's public-domain VGA fonts), Public Domain. The generated file keeps the
attribution in its header comment.

## GT3 Revisited

Parts of this repository are copied or adapted from
[GT3 Revisited](https://github.com/matt-pulsipher/GT3-revisited) (commit
`c4e696c5e47e126818119a77a2a466b0234a0851`, 2026-12-02), under the MIT License below:

| Here | From GT3 Revisited | Changes |
|---|---|---|
| `tools/re/analyze.py`, `tools/re/t4re/` | `tools/re/analyze.py`, `tools/re/gt3re/` | Loads the PS2 boot ELF named by `SYSTEM.CNF` instead of `CORE.GT3`; no `GT3.VOL` listing |
| `tools/check_program_code.py` | `tools/check_program_code.py` | Uses `t4re` |
| `tools/diffharness/ee*.{h,cpp}`, `asm.h`, `ps2float.h`, `selftest_*.cpp`, `float_check.cpp` | `tools/diffharness/` (same names) | Namespace `t4r`; libc HLE addresses are parameters |
| `tools/diffharness/harness.{h,cpp}`, `main.cpp` | same names | GT3's program versions, disc and course helpers removed |
| `tools/diffharness/program.{h,cpp}`, `devtool.cmake` | new / `devtool.cmake` | ISO9660 + ELF loader written here |
| `core/base/bytes.h`, `core/base/ee_float.{h,cpp}` | `core/base/` (same names) | Namespace `t4r` |
| Documentation structure and rules (`docs/REVERSE_ENGINEERING.md`, `docs/dev/RE_TOOLKIT.md`, `docs/dev/DIFF_HARNESS.md`) | the files of the same names | Rewritten for Tekken 4 |

```
MIT License

Copyright (c) 2026 Matthew Pulsipher and the GT3 Revisited contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
