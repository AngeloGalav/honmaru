#!/bin/sh
# The decompdecomp server (judge + MCP + web UI on http://127.0.0.1:${PORT:-6464}).
# Usage: docker/serve.sh start|stop|status|logs
# The web sign-in code is printed by `start` and `logs`.
set -eu
. "$(cd "$(dirname "$0")" && pwd)/common.sh"
NAME=${NAME:-tekken4-dd}
PORT=${PORT:-6464}
case "${1:-status}" in
  start)
    # shellcheck disable=SC2086
    docker run -d --name "$NAME" $RUN_ARGS "$IMAGE" decomp serve --port "$PORT" >/dev/null
    i=0; until docker logs "$NAME" 2>&1 | grep -q "sign-in code" || [ $i -ge 30 ]; do i=$((i+1)); sleep 1; done
    docker logs "$NAME" 2>&1 | grep -E "Server:|sign-in code|ready"
    # keep opencode.json pointing at the MCP gateway's current port
    [ -f "$REPO/data/mcp-connection.json" ] && "$HERE/mcp-connect.sh" refresh || true ;;
  stop)
    docker exec "$NAME" decomp stop 2>/dev/null || true
    docker rm -f "$NAME" >/dev/null 2>&1 || true
    echo "stopped" ;;
  status) docker ps -a --filter "name=^${NAME}\$" --format '{{.Names}}  {{.Status}}' ;;
  logs)   docker logs -f "$NAME" ;;
  *) sed -n '2,4p' "$0"; exit 2 ;;
esac
