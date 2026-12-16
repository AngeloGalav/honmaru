# Shared settings for docker/*.sh (sourced, not run).
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(dirname "$HERE")
# Callers may set IMAGE and DOCKERFILE before sourcing (dev.sh does); default: the decompdecomp image.
IMAGE=${IMAGE:-tekken4-dd:local}
DOCKERFILE=${DOCKERFILE:-decompdecomp.Dockerfile}
GAME_DATA=${GAME_DATA:-$REPO/game}
mkdir -p "$REPO/data/home" "$REPO/data/projects"
if ! docker image inspect "$IMAGE" >/dev/null 2>&1; then
  echo "== building $IMAGE" >&2
  docker build -t "$IMAGE" -f "$HERE/$DOCKERFILE" "$HERE" >&2
fi
# Host network: decompdecomp binds 127.0.0.1 only, so this keeps it on the host's loopback
# and lets one-shot commands (decomp import, decomp agents) reach the running server.
# EXTRA_MOUNTS: optional extra docker -v arguments (e.g. to show a linked worktree's gitdir).
RUN_ARGS="--network=host -u $(id -u):$(id -g) -v $REPO:/work -v $GAME_DATA:/game:ro -w /work${EXTRA_MOUNTS:+ $EXTRA_MOUNTS}"
