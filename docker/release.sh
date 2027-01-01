#!/bin/sh
# Build the Linux release tarball (plan J7): a Release build of t4r in the dev image, packaged with
# a README and the known-differences list into build/release/honmaru-linux-x86_64-<VERSION>.tar.gz.
# Usage: docker/release.sh   (VERSION=... to stamp a release; output is gitignored under build/)
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(dirname "$HERE")
VERSION=${VERSION:-$(date -u +%Y%m%d)}
OUT=$REPO/build/release

"$HERE/dev.sh" sh -c 'cmake -S . -B build/release-tree -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_BUILD_RPATH='\''$ORIGIN/lib'\'' \
  && cmake --build build/release-tree --target t4r'

STAGE=$OUT/honmaru-linux-x86_64-$VERSION
rm -rf "$STAGE" "$STAGE.tar.gz"
mkdir -p "$STAGE"
cp "$REPO/build/release-tree/t4r" "$STAGE/t4r"
# FFmpeg's shared libraries (LGPL, D14) go next to the binary, where the user can replace them.
"$HERE/dev.sh" sh -c 'mkdir -p build/release-tree/lib && for l in avcodec avutil swscale swresample; do
  f=$(ls /usr/local/lib/lib$l.so.[0-9]* | grep -E "\.so\.[0-9]+$") && cp -L "$f" build/release-tree/lib/; done'
cp -r "$REPO/build/release-tree/lib" "$STAGE/lib"
cp "$REPO/docs/KNOWN_DIFFERENCES.md" "$STAGE/KNOWN_DIFFERENCES.md"
cp "$REPO/THIRD-PARTY-NOTICES.md" "$STAGE/THIRD-PARTY-NOTICES.md"
cp "$REPO/LICENSE" "$STAGE/LICENSE.txt"
"$HERE/dev.sh" sh -c 'mkdir -p "$1/licenses" && cp /usr/local/share/licenses/SDL3/LICENSE.txt "$1/licenses/SDL3.txt" \
  && cp /usr/share/common-licenses/LGPL-2.1 "$1/licenses/FFmpeg-LGPL-2.1.txt" && strip "$1/t4r"' sh "build/release/$(basename "$STAGE")"
cat > "$STAGE/README.md" <<'EOF'
# honmaru — a Tekken 4 reimplementation (Linux)

Not an emulator: a native reimplementation of the Tekken 4 engine. It contains no game code or
data — point it at your own NTSC-U disc image (`SLUS-20328 (1.00).iso`, the US release):

    ./t4r "SLUS-20328 (1.00).iso"

You need 64-bit Linux with glibc 2.38 or later (Ubuntu 24.04, Fedora 39, Debian 13 or newer) and X11 or Xwayland.
The picture is drawn by the graphics card (Vulkan 1.0 or later) at the window's size; without one, by the processor.

Options: `--width N --height N` (window), `--fullscreen` (F11 or Alt+Enter while playing), `--supersample 1..4`
(pixels drawn for each one shown, each way: 1 is the fastest, 2 the usual), `--software` (no graphics card), `--import-sys Mcd001.ps2` (read your PS2
memory card's system data), `--export-sys FILE` (write it back). The rest is in the game: OPTIONS, DISPLAY has the
screen, the window, the aspect ratio (16:9 at first), the life bars and the movies at 4:3 or 16:9, the resolution, the texture filter and vsync, and remembers them.

**Controls**
- Any gamepad SDL knows: DualShock/DualSense, Xbox, Switch Pro, 8BitDo and others. Hot-plugging
  works.
- Two players: a second gamepad, or `--keyboard-player-2` to give the keyboard to player two.
- The face buttons follow their position: west = Square (Xbox X), north = Triangle (Xbox Y),
  south = Cross (Xbox A), east = Circle (Xbox B).
- The D-pad or the left stick moves; Start is Start; L1/R1, and the triggers act as L2/R2.
- Keyboard: arrows = D-pad, Enter = Start, Backspace = Select, Z/X/A/S = Cross/Circle/Triangle/Square,
  Q/W = L1/R1, 1/2 = L2/R2. Esc quits, and so does QUIT GAME in the options.

**What to expect.** `./play.sh "<iso>"` (or `./t4r "<iso>"`) starts like the console: the notice, the opening
film, the main menu; left alone, the menu goes on to the logo and the demo fights. Start pauses a fight and
opens the pause menu, with the command list and the controller setup. Start + Select leaves a mode.

The fights, the menus and the films have sound. **Read KNOWN_DIFFERENCES.md** for what is missing or not checked yet.

Saves and settings are in `~/.local/share/t4r`. Something wrong? https://github.com/AngeloGalav/honmaru/issues

honmaru is free software under the GNU General Public License, version 3 (`LICENSE.txt`); its source is at
https://github.com/AngeloGalav/honmaru. The libraries in `lib/` are FFmpeg n7.1, unmodified, under the LGPL (`licenses/`): you may replace
them; their source is at https://git.ffmpeg.org/ffmpeg (tag n7.1) and beside this download. Tekken is
a trademark of Bandai Namco Entertainment; this project is not affiliated with or endorsed by it.
EOF
cat > "$STAGE/play.sh" <<'PLAY'
#!/bin/sh
# The game, from the start. usage: ./play.sh <disc image> [t4r options...]
set -eu
[ $# -ge 1 ] || { echo "usage: $0 <disc image> [options]" >&2; exit 2; }
HERE=$(cd "$(dirname "$0")" && pwd)
ISO=$1; shift
exec "$HERE/t4r" "$ISO" "$@"
PLAY
chmod +x "$STAGE/play.sh"
tar -C "$OUT" -czf "$STAGE.tar.gz" "$(basename "$STAGE")"
echo "wrote $STAGE.tar.gz"
