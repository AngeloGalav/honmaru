#!/bin/sh
# Run a command in the image that builds for Windows (docker/windows.Dockerfile): repo at /work, game read-only at /game, as the host user.
# Usage: docker/windows.sh <command...>
#   docker/windows.sh sh -c 'cmake -S . -B build/windows -G Ninja -DCMAKE_TOOLCHAIN_FILE=/opt/windows.cmake -DCMAKE_BUILD_TYPE=Release -DT4R_PORT=windows && cmake --build build/windows --target t4r'
# docker/release-windows.sh makes the zip for players.
# Env: GAME_DATA (host folder mounted at /game, default ./game)
set -eu
IMAGE=${IMAGE:-tekken4-windows:local}
DOCKERFILE=windows.Dockerfile
. "$(cd "$(dirname "$0")" && pwd)/common.sh"
[ $# -gt 0 ] || { sed -n '2,7p' "$0"; exit 2; }
# shellcheck disable=SC2086
exec docker run --rm $RUN_ARGS "$IMAGE" "$@"
