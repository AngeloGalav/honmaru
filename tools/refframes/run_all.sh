#!/bin/sh
# J8.0 batch (docs/PLAN-J8-fidelity.md): render every exported fight capture with --from-state and
# score it against its screenshot. Run in the dev image from the repo root, after the export:
#   docker/dev.sh python3 -I tools/refframes/refframes.py build/ref saves/fights/* saves/...
#   docker/dev.sh sh tools/refframes/run_all.sh [build/ref] [build/j8]
# Writes <out>/<capture>.png, _side.png (reference | ours | error) and .txt (scores), then prints
# one summary line per capture. Only fight-mode captures (game mode 4) are rendered.
ref=${1:-build/ref}
out=${2:-build/j8}
iso=${T4R_DISC:-"/game/SLUS-20328 (1.00).iso"}
mkdir -p "$out"
for d in "$ref"/*/; do
  n=$(basename "$d")
  [ "$(awk '$1 == "mode" {print $2}' "$d/state.txt")" = 4 ] || continue
  VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy \
    ./build/dev/t4r "$iso" --from-state "$d" --frames 1 --shot "$out/$n.png" >/dev/null 2>"$out/$n.err" ||
    { echo "$n: render failed: $(tail -1 "$out/$n.err")"; continue; }
  python3 -I tools/refframes/framecmp.py "$d/screenshot.png" "$out/$n.png" "$out/$n" \
    --regions "$out/$n.png.regions" >/dev/null
  echo "$n: $(grep -E '^whole|^region' "$out/$n.txt" | sed 's/ (.*)//; s/  > tolerance/!/' | tr '\n' ' ')"
done
