#!/usr/bin/env python3
"""The J8.1 port autopilot: one call for the work packet, one for every §4 check.

Usage (in Docker, repo at /work; the tools/re/autopilot.sh host wrapper does this for you):
    docker/dev.sh python3 -I tools/re/port_autopilot.py next
        The queue's next task plus everything needed to port it without further shell calls:
        the disassembly block, spec hits, the RAM window the diff test needs, and where the
        dispatch_table.cpp entry sorts.
    docker/dev.sh python3 -I tools/re/port_autopilot.py check --test NAME
        Build (aborting on a failed build, so a stale binary can never "pass"), the table
        check, the diff test and the four spine captures. Exit 0 only when all pass.

The commit/push half lives in tools/re/autopilot.sh (git lives on the host).
"""
import os
import re
import subprocess
import sys

sys.dont_write_bytecode = True

ISO = "/game/SLUS-20328 (1.00).iso"
HARNESS = "./build/dev/t4r_diffharness"
DISASM = "build/re/disasm.s"
TABLE = "core/fight/dispatch_table.cpp"
SPINE_STATES = [
    "build/ref/stance_a/ee.bin",
    "build/ref/mid_swing/ee.bin",
    "build/cap/ko_match1_mem.bin",
    "build/cap/timeout_match3_mem.bin",
]
SPINE_FRAMES = "200"


def run(cmd, env=None):
    r = subprocess.run(cmd, shell=True, capture_output=True, text=True, env=env)
    out = (r.stdout + r.stderr).strip().splitlines()
    return r.returncode, out


# ---------------------------------------------------------------- next packet


def cmd_next():
    code, lines = run("python3 -I tools/re/port_queue.py next")
    print("\n".join(lines))
    if code != 0:
        return code
    m = re.search(r"next task: \w+ ([0-9A-Fa-f]{5,8})", "\n".join(lines))
    if not m:
        return 0  # nothing actionable; the queue already said so
    addr = int(m.group(1), 16)
    print_packet(addr)
    return 0


def disasm_block(addr):
    want = "fn_%08X:" % addr
    out, on = [], False
    with open(DISASM) as f:
        for line in f:
            if line.startswith(want):
                on = True
            elif on and line.strip() == "":
                break
            if on:
                out.append(line.rstrip())
    return out


def spec_hits(addr):
    pat = re.compile(r"0x0*%08X|%06X" % (addr, addr), re.I)
    out = []
    for root, _, files in os.walk("docs/specs"):
        for fn in sorted(files):
            path = os.path.join(root, fn)
            try:
                for n, line in enumerate(open(path), 1):
                    if pat.search(line):
                        out.append("%s:%d: %s" % (path, n, line.strip()))
            except (OSError, UnicodeDecodeError):
                pass
    return out[:12]


def ram_hint(block):
    addrs = [int(x, 16) for x in re.findall(r"# &([0-9A-Fa-f]{6,8})", "\n".join(block))]
    if not addrs:
        return "no absolute addresses seen; a 0x359000 window usually suffices"
    hi = max(addrs)
    return "touches up to 0x%X -> diff-test window >= 0x%X" % (hi, (hi | 0xFFF) + 1)


def table_insert(addr):
    entries = []
    with open(TABLE) as f:
        for n, line in enumerate(f, 1):
            m = re.match(r"\s*P\(0x([0-9A-Fa-f]{6,8}),", line)
            if m:
                entries.append((int(m.group(1), 16), n, line.strip()))
    for a, n, line in entries:
        if a >= addr:
            return "sorts before line %d: %s" % (n, line)
    return "sorts after the last P() entry"


def print_packet(addr):
    block = disasm_block(addr)
    print("\n--- disassembly ---")
    print("\n".join(block))
    hits = spec_hits(addr)
    if hits:
        print("\n--- spec hits ---")
        print("\n".join(hits))
    print("\n--- diff test ---")
    print(ram_hint(block))
    print("\n--- dispatch_table.cpp ---")
    print(table_insert(addr))


# ---------------------------------------------------------------------- checks


def cmd_check(test):
    if not test:
        return fail("check", "no --test NAME given")
    code, out = run("cmake --build build/dev --target t4r_diffharness")
    if code != 0:
        return fail("build", out)
    for what, cmd in [
        ("table", '%s "%s" fight_dispatch_table' % (HARNESS, ISO)),
        ("diff", '%s "%s" %s' % (HARNESS, ISO, test)),
    ]:
        code, out = run(cmd)
        if code != 0 or not out or "1 passed, 0 failed" not in out[-1]:
            return fail(what, out)
    for state in SPINE_STATES:
        env = dict(os.environ, T4R_FIGHT_STATE=state, T4R_FIGHT_FRAMES=SPINE_FRAMES)
        code, out = run('%s "%s" fight_frame_spine' % (HARNESS, ISO), env=env)
        if code != 0 or not out or "1 passed, 0 failed" not in out[-1]:
            return fail("spine " + state, out)
    print("ALL PASS")
    return 0


def fail(what, out):
    print("FAIL: " + what)
    if isinstance(out, list):
        print("\n".join(out[-8:]))
    return 1


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    if sys.argv[1] == "next":
        return cmd_next()
    if sys.argv[1] == "check":
        test = None
        if "--test" in sys.argv:
            test = sys.argv[sys.argv.index("--test") + 1]
        return cmd_check(test)
    print("unknown subcommand " + sys.argv[1])
    return 2


if __name__ == "__main__":
    sys.exit(main())
