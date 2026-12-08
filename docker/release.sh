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
  && cmake --build build/release-tree --target t4r'

STAGE=$OUT/t4r-linux-x86_64-$VERSION
rm -rf "$STAGE" "$STAGE.tar.gz"
mkdir -p "$STAGE"
cp "$REPO/build/release-tree/t4r" "$STAGE/t4r"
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

**Controls** — any gamepad with SDL's standard mapping (Cross = confirm on the map screen, Circle
on menus), or the keyboard: arrows = D-pad, Enter = Start, Backspace = Select, Z/X/A/S =
Cross/Circle/Triangle/Square, Q/W = L1/R1, 1/2 = L2/R2. Esc quits.

**Read KNOWN_DIFFERENCES.md first** — most notably, player input does not drive the fighters in a
fight yet (the command-recognition port is the next track), and FMV movies are placeholders.

The game: https://github.com/AngeloGalav/honmaru — source, docs and the research trail. Tekken is
a trademark of Bandai Namco Entertainment; this project is not affiliated with or endorsed by it.
EOF
tar -C "$OUT" -czf "$STAGE.tar.gz" "$(basename "$STAGE")"
echo "wrote $STAGE.tar.gz"
