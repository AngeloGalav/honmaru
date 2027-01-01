#!/bin/sh
# Build the Windows zip for players, on Linux: t4r.exe, FFmpeg's DLLs, a README and the known differences, in
# build/release/honmaru-windows-x86_64-<VERSION>.zip.
# Usage: docker/release-windows.sh   (VERSION=... to stamp a release; output is gitignored under build/)
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(dirname "$HERE")
VERSION=${VERSION:-$(date -u +%Y%m%d)}
NAME=honmaru-windows-x86_64-$VERSION

"$HERE/windows.sh" sh -c 'cmake -S . -B build/release-tree-windows -G Ninja -DCMAKE_TOOLCHAIN_FILE=/opt/windows.cmake \
  -DCMAKE_BUILD_TYPE=Release -DT4R_PORT=windows && cmake --build build/release-tree-windows --target t4r'

STAGE=$REPO/build/release/$NAME
rm -rf "$STAGE" "$STAGE.zip"
mkdir -p "$STAGE"
cp "$REPO/docs/KNOWN_DIFFERENCES.md" "$REPO/THIRD-PARTY-NOTICES.md" "$STAGE/"
cp "$REPO/LICENSE" "$STAGE/LICENSE.txt"
cat > "$STAGE/README.txt" <<'TEXT'
honmaru - a Tekken 4 reimplementation (Windows)

Not an emulator: a native reimplementation of the Tekken 4 engine. It contains no game code or data. You need your
own image of the disc: the PS2's US release, SLUS-20328.

To play: drop the disc image on t4r.exe, or put it (one .iso) in this folder and start t4r.exe.
You need 64-bit Windows 10 (version 1903) or later. A graphics card with Vulkan is best: its usual driver has it.
Without one the processor draws, at the console's size.
The program is not signed, so Windows may ask before it starts it the first time.
This is the first Windows release. It was tried in Wine only, not on a real Windows PC: please tell us how it goes.

Controls
  Any usual gamepad (Xbox, DualShock, DualSense, Switch Pro, 8BitDo and others). The face buttons go by their place:
  west = Square, north = Triangle, south = Cross, east = Circle.
  Keyboard: arrows, Z/X/A/S = Cross/Circle/Triangle/Square, Q/W = L1/R1, 1/2 = L2/R2, Enter = Start, Backspace = Select.
  F11 or Alt+Enter: the full screen. Esc: quit. Start + Select: leave a mode.
  Two players: a second gamepad, or start it with --keyboard-player-2.
  The rest is in the game: OPTIONS, DISPLAY.

Saves, settings and the log are in %APPDATA%\t4r (paste that into the Explorer's address bar).

Something wrong? https://github.com/AngeloGalav/honmaru/issues - please add log.txt from that folder.
KNOWN_DIFFERENCES.md lists what is missing or not checked yet.

honmaru is free software under the GNU General Public License, version 3 (LICENSE.txt); its source is at
https://github.com/AngeloGalav/honmaru. The av*.dll and sw*.dll files are FFmpeg n7.1, unmodified, under the LGPL (licenses): you may replace them;
their source is at https://git.ffmpeg.org/ffmpeg (tag n7.1) and beside this download.
Tekken is a trademark of Bandai Namco Entertainment. This project is not affiliated with or endorsed by it.
TEXT
# The program and each DLL it needs that isn't Windows' own, from wherever ours are.
"$HERE/windows.sh" sh -c '
  cd "/work/build/release/$1" && cp /work/build/release-tree-windows/t4r.exe . && x86_64-w64-mingw32-strip t4r.exe
  todo=t4r.exe
  while [ -n "$todo" ]; do
    more=
    for f in $todo; do
      for d in $(x86_64-w64-mingw32-objdump -p "$f" | sed -n "s/.*DLL Name: //p"); do
        if [ ! -f "$d" ] && [ -f "/opt/windows/bin/$d" ]; then cp "/opt/windows/bin/$d" . && more="$more $d"; fi
        if [ ! -f "$d" ] && [ -n "$(find /usr/lib/gcc /usr/x86_64-w64-mingw32 -name "$d")" ]; then
          echo "$f needs $d of the compiler, which no player has" >&2; exit 1
        fi
      done
    done
    todo=$more
  done
  mkdir licenses && cp /opt/windows/share/licenses/SDL3/LICENSE.txt licenses/SDL3.txt && cp /usr/share/common-licenses/LGPL-2.1 licenses/FFmpeg-LGPL-2.1.txt \
    && cp /usr/share/doc/mingw-w64-common/copyright licenses/MinGW-w64.txt && cp /usr/share/doc/libz-mingw-w64/copyright licenses/zlib.txt || exit 1
  sed -i "s/\$/\r/" README.txt
  cd .. && zip -qr "$1.zip" "$1" && ls -l "$1" "$1.zip"' sh "$NAME"
echo "wrote $STAGE.zip"
