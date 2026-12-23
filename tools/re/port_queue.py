#!/usr/bin/env python3
"""The port queue (J8.1.3): which original routines the live fight still needs, in the order to port them.

Usage (in Docker, repo at /work; needs build/re from tools/re/analyze.py):
    docker/dev.sh python3 -I tools/re/port_queue.py [--re build/re] [--root ADDR]... [--out build/port_queue.md]
    docker/dev.sh python3 -I tools/re/port_queue.py next      # the next routine to work on, with context
    docker/dev.sh python3 -I tools/re/port_queue.py show ADDR # one routine's row, callers and callees
    Option --coverage DIR (default build/coverage when it exists): scope the live fight to the routines the
    original actually entered in whole fight frames (fight_frame_spine with T4R_FRAME_COVERAGE, one .tsv per
    capture; docs/dev/PORTING_CHECKLIST.md says how to make them). The static reach of the fighter-setup root
    0x202D78 is added. Without coverage, the static reach of both roots is used (much larger: it includes
    menus and drawing the fight never runs).

Statuses, per routine reachable from the roots through the static call graph (direct jal only):
    dispatched  in the port table (core/fight/dispatch_table.cpp)
    ported      a port exists (a header says "fn @ 0x..." or "original's 0x...", or the notes file says so)
                but it is not in the table. Callers that are not ported reach it by address, so it needs a
                table entry: the queue lists it as task "table".
    noentry     the notes file marks a port that takes no table entry by design (the dispatcher's u32 ABI
                cannot carry the original's arguments, or the ported callers call the C++ function
                directly): done, no task
    stub        the notes file marks it presentation (drawing, sound, hardware, streaming): the engine
                stands in for it, the queue does not descend into it
    hard        the notes file marks it for review (a stronger model or a human): skipped by "next"
    todo        none of the above

Tasks, in queue order:
    1. "table": ported routines that a non-ported caller reaches, smallest first.
    2. "port", ready: todo routines whose direct callees are all dispatched/ported/stub/hard, smallest first.
    3. "port", blocked: the rest, by how many todo callees they wait on, then size.

The notes file docs/dev/port_queue_notes.tsv (committed) holds: addr<TAB>status<TAB>reason, status one of
stub, hard, ported, note. Facts only, no code.
"""
import os
import re
import sys
from collections import defaultdict

sys.dont_write_bytecode = True

ROOTS = [0x1DFE80, 0x202D78]  # sub-mode 13 (the live fight) and the resource-slot handler (fighter setup)
NOTES = "docs/dev/port_queue_notes.tsv"
TABLE = "core/fight/dispatch_table.cpp"
HEADER_DIRS = ["core/fight", "core/sdk"]
HEADER_RE = re.compile(r"(?:fn @ |original's |\boriginal )0x([0-9A-Fa-f]{5,8})\b")


def read_tsv(path):
    rows = []
    with open(path) as f:
        head = f.readline().rstrip("\n").split("\t")
        for line in f:
            rows.append(dict(zip(head, line.rstrip("\n").split("\t"))))
    return rows


def load_coverage(d):
    hits = defaultdict(int)
    if d and os.path.isdir(d):
        for fn in sorted(os.listdir(d)):
            if fn.endswith(".tsv"):
                for line in open(os.path.join(d, fn)):
                    f = line.split()
                    if len(f) == 2:
                        hits[int(f[0], 16)] += int(f[1])
    return hits


def load(re_dir, roots, hits):
    funcs = {}
    for r in read_tsv(os.path.join(re_dir, "functions.tsv")):
        funcs[int(r["start"], 16)] = r
    calls, callers = defaultdict(set), defaultdict(set)
    for r in read_tsv(os.path.join(re_dir, "callgraph.tsv")):
        a, b = int(r["caller"], 16), int(r["callee"], 16)
        calls[a].add(b)
        callers[b].add(a)
    table = set()
    for m in re.finditer(r"(?:\{|P\()0x([0-9A-Fa-f]{6}),", open(TABLE).read()):
        table.add(int(m.group(1), 16))
    ported = set()
    for d in HEADER_DIRS:
        for fn in sorted(os.listdir(d)):
            if fn.endswith(".h"):
                for m in HEADER_RE.finditer(open(os.path.join(d, fn)).read()):
                    ported.add(int(m.group(1), 16))
    notes = {}
    if os.path.exists(NOTES):
        for line in open(NOTES):
            if line.startswith("#") or not line.strip():
                continue
            f = line.rstrip("\n").split("\t")
            notes[int(f[0], 16)] = (f[1], f[2] if len(f) > 2 else "")

    def status(a):
        if a in table:
            return "dispatched"
        n = notes.get(a, ("", ""))[0]
        if n in ("stub", "hard", "noentry"):
            return n
        if a in ported or n == "ported":
            return "ported"
        return "todo"

    reach, todo = set(), list(roots)
    if hits:  # dynamic scope: what the fight runs, plus the static setup tree
        reach = {a for a in hits if a in funcs}
        todo = [0x202D78]
    while todo:
        a = todo.pop()
        if a in reach:
            continue
        reach.add(a)
        if status(a) == "stub":
            continue
        todo.extend(calls.get(a, ()))
    return funcs, calls, callers, reach, status, notes


def size(funcs, a):
    try:
        return int(funcs[a]["size"])
    except (KeyError, ValueError):
        return 0


def build(funcs, calls, callers, reach, status):
    st = {a: status(a) for a in reach}
    done = {"dispatched", "ported", "stub", "hard", "noentry"}
    tasks = []
    for a in reach:
        s = st[a]
        if s == "ported":
            outside = [c for c in callers.get(a, ()) if c in reach and st[c] not in ("dispatched", "ported")]
            if outside:
                tasks.append((0, 0, size(funcs, a), a, "table", len(outside)))
        elif s == "todo":
            waiting = [c for c in calls.get(a, ()) if c in reach and c != a and st.get(c) not in done]
            tasks.append((1 if not waiting else 2, len(waiting), size(funcs, a), a, "port", len(waiting)))
    tasks.sort()
    return st, tasks


def row(funcs, st, notes, hits, a, kind="", extra=""):
    f = funcs.get(a, {})
    lib = f.get("lib", "")
    return "| %06X | %s | %d | %s | %s | %d | %s | %s |" % (
        a, st.get(a, "?"), size(funcs, a), kind, extra, hits.get(a, 0), lib, notes.get(a, ("", ""))[1])


def main(argv):
    re_dir, out, roots, cmd, arg = "build/re", "build/port_queue.md", [], "report", None
    cov = "build/coverage"
    i = 1
    while i < len(argv):
        if argv[i] == "--re":
            re_dir, i = argv[i + 1], i + 2
        elif argv[i] == "--root":
            roots.append(int(argv[i + 1], 16)); i += 2
        elif argv[i] == "--coverage":
            cov, i = argv[i + 1], i + 2
        elif argv[i] == "--out":
            out, i = argv[i + 1], i + 2
        elif argv[i] in ("next", "show"):
            cmd = argv[i]
            if cmd == "show":
                arg = int(argv[i + 1], 16); i += 1
            i += 1
        else:
            print(__doc__)
            return 2
    hits = load_coverage(cov)
    funcs, calls, callers, reach, status, notes = load(re_dir, roots or ROOTS, hits)
    st, tasks = build(funcs, calls, callers, reach, status)

    def detail(a):
        print("routine %06X  status %s  size %d  entries %d  %s" % (
            a, st.get(a, status(a)), size(funcs, a), hits.get(a, 0), notes.get(a, ("", ""))[1]))
        print("  callers (in reach): " + " ".join("%06X[%s]" % (c, st.get(c, "?"))
                                                  for c in sorted(callers.get(a, ())) if c in reach))
        print("  callees: " + " ".join("%06X[%s]" % (c, st.get(c, status(c))) for c in sorted(calls.get(a, ()))))

    if cmd == "show":
        detail(arg)
        return 0
    if cmd == "next":
        for _, _, _, a, kind, n in tasks:
            print("next task: %s %06X" % (kind, a))
            detail(a)
            return 0
        print("queue empty")
        return 0

    count = defaultdict(int)
    bytes_ = defaultdict(int)
    for a in reach:
        count[st[a]] += 1
        bytes_[st[a]] += size(funcs, a)
    lines = ["# Port queue (generated by tools/re/port_queue.py; do not commit)", "",
             ("Scope: coverage %s (%d routines entered) + the static setup tree from 202D78" % (cov, len(hits))
              if hits else "Scope: static reach of " + ", ".join("%06X" % r for r in (roots or ROOTS))), "",
             "| status | routines | bytes |", "|---|---|---|"]
    for s in ("dispatched", "ported", "noentry", "stub", "hard", "todo"):
        lines.append("| %s | %d | %d |" % (s, count[s], bytes_[s]))
    lines += ["", "## Tasks in order", "",
              "| addr | status | size | task | waits on / outside callers | entries | lib | note |",
              "|---|---|---|---|---|---|---|---|"]
    for prio, _, _, a, kind, n in tasks:
        lines.append(row(funcs, st, notes, hits, a, kind if prio < 2 else kind + " (blocked)", str(n)))
    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
    with open(out, "w") as f:
        f.write("\n".join(lines) + "\n")
    print("\n".join(lines[:12]))
    ready = sum(1 for t in tasks if t[0] < 2)
    print("tasks: %d (%d ready), report in %s" % (len(tasks), ready, out))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
