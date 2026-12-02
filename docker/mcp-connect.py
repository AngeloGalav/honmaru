"""Create (or revoke) an MCP connection for one decompdecomp project, without the web UI.

Runs inside the toolchain image (docker/mcp-connect.sh calls it). It talks to the running server the same
way `decomp import` does: with the secret in $DECOMP_HOME/.decomp/server.json. Prints JSON on stdout:
{"id", "name", "slug", "token", "url", "instructions"} for create, {"ok": true} for revoke.
"""
import json
import sys

from decompnet.app.cli import _call, _state, home_dir


def main(argv):
    if len(argv) < 2 or argv[0] not in ("create", "revoke", "list"):
        print("usage: mcp-connect.py create <slug> | revoke <id> | list <slug>", file=sys.stderr)
        return 2
    info = _state(home_dir() / ".decomp" / "server.json")
    if info is None:
        print("decompdecomp is not running: docker/serve.sh start", file=sys.stderr)
        return 1
    action, arg = argv[0], argv[1]
    if action == "create":
        out = _call(info, "/api/manual-mcp", {"action": "create", "slug": arg}, timeout=60)
    elif action == "revoke":
        out = _call(info, "/api/manual-mcp", {"action": "revoke", "id": int(arg)}, timeout=60)
    else:
        out = _call(info, f"/api/manual-mcp?slug={arg}", timeout=60)
        out.pop("tools", None)
    print(json.dumps(out))
    return 0 if not out.get("error") else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
