#!/bin/sh
# Connect opencode (running on the host) to the decompdecomp server, no web UI needed.
# Usage:
#   docker/mcp-connect.sh <project-slug>   create a connection for that project (revokes the previous one)
#   docker/mcp-connect.sh refresh          rewrite opencode.json with the server's current MCP URL
#                                          (serve.sh start runs this; the gateway port can change)
# Writes ./opencode.json (mcp.servers.decompdecomp) and data/mcp-connection.json (id, slug, url, token).
# Both are gitignored: they hold the bearer token. The server must be running (docker/serve.sh start).
set -eu
. "$(cd "$(dirname "$0")" && pwd)/common.sh"
[ $# -eq 1 ] || { sed -n '2,8p' "$0"; exit 2; }
STATE="$REPO/data/mcp-connection.json"
py() {  # mcp-connect.py inside the image, no TTY so stdout stays clean JSON
  # shellcheck disable=SC2086
  docker run --rm $RUN_ARGS "$IMAGE" /opt/uv/tools/decompnet/bin/python /work/docker/mcp-connect.py "$@"
}
field() { python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))[sys.argv[2]])' "$1" "$2"; }

if [ "$1" = refresh ]; then
  [ -f "$STATE" ] || { echo "no connection yet: docker/mcp-connect.sh <project-slug>" >&2; exit 1; }
  url=$(py list "$(field "$STATE" slug)" | python3 -c 'import json,sys; print(json.load(sys.stdin)["url"])')
  python3 - "$STATE" "$url" <<'PY'
import json, sys
p, url = sys.argv[1], sys.argv[2]
d = json.load(open(p)); d["url"] = url; json.dump(d, open(p, "w"))
PY
else
  [ -f "$STATE" ] && py revoke "$(field "$STATE" id)" >/dev/null 2>&1 || true
  umask 077
  py create "$1" > "$STATE.tmp" && mv "$STATE.tmp" "$STATE"
fi

python3 - "$STATE" "$REPO/opencode.json" <<'PY'
import json, os, sys
state, out = sys.argv[1], sys.argv[2]
c = json.load(open(state))
cfg = json.load(open(out)) if os.path.exists(out) else {}
cfg.setdefault("$schema", "https://opencode.ai/config.json")
cfg.setdefault("mcp", {}).setdefault("servers", {})["decompdecomp"] = {
    "type": "remote", "url": c["url"], "headers": {"Authorization": "Bearer " + c["token"]}}
fd = os.open(out, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
with os.fdopen(fd, "w") as f:
    json.dump(cfg, f, indent=2); f.write("\n")
print(f"opencode -> {c['url']} (project {c['slug']}, connection {c['id']})")
PY
