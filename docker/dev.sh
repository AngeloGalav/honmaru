#!/bin/sh
# Run a command in the development image: repo at /work, game read-only at /game, as the host user.
# Usage: docker/dev.sh <command...>
#   docker/dev.sh python3 -I tools/re/analyze.py "/game/SLUS-20328 (1.00).iso" build/re
#   docker/dev.sh cmake -S . -B build/dev -G Ninja && docker/dev.sh cmake --build build/dev
# Outputs that come from the game (RE reports, dumps) go to build/ (gitignored), never elsewhere in the repo.
# Env: GAME_DATA (host folder mounted at /game, default ./game)
set -eu
IMAGE=${IMAGE:-tekken4-dev:local}
DOCKERFILE=dev.Dockerfile
. "$(cd "$(dirname "$0")" && pwd)/common.sh"
[ $# -gt 0 ] || { sed -n '2,8p' "$0"; exit 2; }
TTY=""; [ -t 0 ] && TTY="-it"
# shellcheck disable=SC2086
exec docker run --rm $TTY $RUN_ARGS "$IMAGE" "$@"
