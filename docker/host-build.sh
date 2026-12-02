#!/bin/sh
# Run a one-shot command in the toolchain image, repo at /work, game read-only at /game.
# Usage: docker/host-build.sh <command...>
#   docker/host-build.sh decomp setup                              # free tools into data/home (once)
#   docker/host-build.sh decomp import /game/SLUS_xxx.xx --yes --name tekken4   (server must be running)
#   docker/host-build.sh mips-linux-gnu-readelf -p .comment /game/SLUS_xxx.xx
# Env: IMAGE (default tekken4-dd:local), GAME_DATA (host folder mounted at /game, default ./game)
set -eu
. "$(cd "$(dirname "$0")" && pwd)/common.sh"
[ $# -gt 0 ] || { sed -n '2,8p' "$0"; exit 2; }
TTY=""; [ -t 0 ] && TTY="-it"
# shellcheck disable=SC2086
exec docker run --rm $TTY $RUN_ARGS "$IMAGE" "$@"
