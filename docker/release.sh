#!/bin/sh
# Build the Linux release tarball (plan J7): a Release build of t4r in the dev image, packaged with
# a README and the known-differences list into build/release/t4r-linux-x86_64-<VERSION>.tar.gz.
# Usage: docker/release.sh   (VERSION=... to stamp a release; output is gitignored under build/)
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(dirname "$HERE")
VERSION=${VERSION:-$(date -u +%Y%m%d)}
OUT=$REPO/build/release

"$HERE/dev.sh" sh -c 'cmake -S . -B build/release-tree -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_BUILD_RPATH='\''$ORIGIN/lib'\'' \
  && cmake --build build/release-tree --target t4r'

STAGE=$OUT/t4r-linux-x86_64-$VERSION
rm -rf "$STAGE" "$STAGE.tar.gz"
mkdir -p "$STAGE"
cp "$REPO/build/release-tree/t4r" "$STAGE/t4r"
# FFmpeg's shared libraries (LGPL, D14) go next to the binary, where the user can replace them.
"$HERE/dev.sh" sh -c 'mkdir -p build/release-tree/lib && for l in avcodec avutil swscale swresample; do
  f=$(ls /usr/local/lib/lib$l.so.[0-9]* | grep -E "\.so\.[0-9]+$") && cp -L "$f" build/release-tree/lib/; done'
cp -r "$REPO/build/release-tree/lib" "$STAGE/lib"
cp "$REPO/docs/KNOWN_DIFFERENCES.md" "$STAGE/KNOWN_DIFFERENCES.md"
cp "$REPO/THIRD-PARTY-NOTICES.md" "$STAGE/THIRD-PARTY-NOTICES.md"
cat > "$STAGE/README.md" <<'EOF'
# honmaru — a Tekken 4 Reimplementation (Linux preview)

Not an emulator: a native reimplementation of the Tekken 4 engine. It contains no game code or
data — point it at your own NTSC-U disc image (`SLUS-20328 (1.00).iso`, the US release):

    ./t4r "SLUS-20328 (1.00).iso"

Options: `--width N --height N` (window), `--fullscreen`, `--import-sys Mcd001.ps2` (read your PS2
memory card's system data), `--export-sys FILE` (write it back), `--screen title|menu|select|
options|fight|arcade|...` (start at a screen).

**Controls**
- Any gamepad SDL knows: DualShock/DualSense, Xbox, Switch Pro, 8BitDo and others. Hot-plugging
  works.
- The face buttons follow their position: west = Square (Xbox X), north = Triangle (Xbox Y),
  south = Cross (Xbox A), east = Circle (Xbox B).
- The D-pad or the left stick moves; Start is Start; L1/R1, and the triggers act as L2/R2.
- Keyboard: arrows = D-pad, Enter = Start, Backspace = Select, Z/X/A/S = Cross/Circle/Triangle/Square,
  Q/W = L1/R1, 1/2 = L2/R2. Esc quits.

**A playable fight (early).** A fight entered from the menus doesn't run the live fight core yet. A
live fight starts from a RAM image of one of your own PS2 save states, captured by the project's
`tools/refframes` (`ee.bin`):

    ./play-fight.sh "SLUS-20328 (1.00).iso" /path/to/ee.bin

You control player 1 (left), and the CPU fights back. The stage, the fighters and the camera are the
capture's. In Tekken notation, Square = left punch, Triangle = right punch, Cross = left kick and
Circle = right kick.

**The ported menus (early).** `./t4r "<iso>"` alone still boots into the older stand-in menus. The
main menu, character select and options page ported from the game run from RAM images of your own save
states, taken on MODE SELECT, CHOOSE YOUR FIGHTER and OPTIONS. Put the three ee.bin files in sibling
folders named main_menu, character_select and options_menu, then:

    ./play-menus.sh "SLUS-20328 (1.00).iso" /path/to/main_menu/ee.bin

- Main menu: up/down move, right on ARCADE goes to TIME ATTACK, any face button or Start confirms.
- Fight modes open the ported select: move, pick a costume with a face button, then (PRACTICE) the
  partner and the stage. The fight that follows is still the older one.
- OPTIONS opens the ported page; its sub-pages are still the older screens.

**Read KNOWN_DIFFERENCES.md first.** The movies play with `--screen movie --movie N` (0–27), with sound,
but are not part of the game flow yet. There is no other sound.

The game: https://github.com/AngeloGalav/honmaru — source, docs and the research trail. Tekken is
a trademark of Bandai Namco Entertainment; this project is not affiliated with or endorsed by it.
EOF
cat > "$STAGE/play-fight.sh" <<'PLAY'
#!/bin/sh
# A live fight from a RAM image of your own save state (tools/refframes ee.bin). See README.md.
# usage: ./play-fight.sh <disc image> <ee.bin> [t4r options...]
set -eu
[ $# -ge 2 ] || { echo "usage: $0 <disc image> <ee.bin> [options]" >&2; exit 2; }
HERE=$(cd "$(dirname "$0")" && pwd)
ISO=$1 SEED=$2
shift 2
T4R_FIGHT_SEED=$SEED T4R_LIVE_DISPATCH=1 exec "$HERE/t4r" "$ISO" --screen fight "$@"
PLAY
chmod +x "$STAGE/play-fight.sh"
cat > "$STAGE/play-menus.sh" <<'PLAY'
#!/bin/sh
# The ported main menu, live with the pad, from a RAM image of your main-menu save state
# (tools/refframes ee.bin of a capture taken on MODE SELECT). See README.md.
# usage: ./play-menus.sh <disc image> <main menu ee.bin> [t4r options...]
set -eu
[ $# -ge 2 ] || { echo "usage: $0 <disc image> <main menu ee.bin> [options]" >&2; exit 2; }
HERE=$(cd "$(dirname "$0")" && pwd)
ISO=$1 SEED=$2
shift 2
T4R_MENU_SEED=$SEED exec "$HERE/t4r" "$ISO" --screen front "$@"
PLAY
chmod +x "$STAGE/play-menus.sh"
tar -C "$OUT" -czf "$STAGE.tar.gz" "$(basename "$STAGE")"
echo "wrote $STAGE.tar.gz"
