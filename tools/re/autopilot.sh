#!/usr/bin/env bash
# The J8.1 port autopilot, host side. See tools/re/port_autopilot.py.
#
#   tools/re/autopilot.sh next
#       The queue's next task with its work packet (disasm, spec hits, RAM window,
#       where the table entry sorts).
#   tools/re/autopilot.sh done [--test NAME] --subject "..." [--body "..."]...
#       Runs every §4 check in Docker; when all pass, commits the changed files under
#       core/ tools/ docs/ (subject + bodies + the Qwen trailer) and pushes.
#       --test defaults to the DIFF_TEST name the working tree adds.
set -u
cd "$(dirname "$0")/../.." || exit 1

if [ "${1:-}" = "next" ]; then
    docker/dev.sh python3 -I tools/re/port_autopilot.py next
    exit $?
fi
[ "${1:-}" = "done" ] || { sed -n '2,10p' "$0"; exit 2; }
shift

TEST=""
SUBJECT=""
BODIES=()
while [ $# -gt 0 ]; do
    case "$1" in
        --test) TEST="$2"; shift 2 ;;
        --subject) SUBJECT="$2"; shift 2 ;;
        --body) BODIES+=("$2"); shift 2 ;;
        *) echo "unknown option $1" >&2; exit 2 ;;
    esac
done

if [ -z "$TEST" ]; then
    TEST=$(git diff -U0 -- tools/diffharness | sed -n 's/^+.*DIFF_TEST(\([A-Za-z0-9_]*\).*/\1/p' | head -1)
fi
[ -n "$TEST" ] || { echo "no --test NAME and the working tree adds no DIFF_TEST" >&2; exit 2; }
[ -n "$SUBJECT" ] || { echo "--subject is required" >&2; exit 2; }

docker/dev.sh python3 -I tools/re/port_autopilot.py check --test "$TEST" || exit 1

git add -u src tools docs
git add src tools docs 2>/dev/null
ARGS=(-m "$SUBJECT")
for b in "${BODIES[@]:-}"; do
    [ -n "$b" ] && ARGS+=(-m "$b")
done
ARGS+=(-m "Co-Authored-By: Qwen Flash Next <qwen-flash-next@noreply.invalid>")
git commit -q "${ARGS[@]}" || exit 1
git push 2>&1 | tail -1
