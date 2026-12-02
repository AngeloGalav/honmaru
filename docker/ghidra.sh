#!/usr/bin/env bash
# Ghidra headless on SLUS_203.28, in Docker (image tekken4-ghidra:local, built on first use).
#   docker/ghidra.sh import                       build the project in build/ghidra from the disc (~minutes)
#   docker/ghidra.sh decompile <addr|name>...     print Ghidra's C for functions (reading aid only)
#   docker/ghidra.sh xrefs <addr|name>...         references to an address, callers and callees of a function
#   docker/ghidra.sh info                         program and project summary
# Disc: $T4R_DISC (path on the host), else the first game/*.iso. Output is never committed (AGENTS.md rule 1).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(dirname "$HERE")"
disc="${T4R_DISC:-$(ls "$REPO"/game/*.iso 2>/dev/null | head -n1 || true)}"
[ -n "$disc" ] && [ -f "$disc" ] || { echo "ghidra.sh: no disc image (set T4R_DISC or put it in game/)" >&2; exit 2; }
export GAME_DATA="$(cd "$(dirname "$disc")" && pwd)"
export T4R_DISC_IN="/game/$(basename "$disc")"
IMAGE=tekken4-ghidra:local DOCKERFILE=ghidra.Dockerfile
. "$HERE/common.sh"
tty=(); [ -t 0 ] && [ -t 1 ] && tty=(-it)
exec docker run --rm "${tty[@]}" $RUN_ARGS -e T4R_DISC_IN -e GHIDRA_MAXMEM "$IMAGE" tools/ghidra/t4ghidra.sh "$@"
