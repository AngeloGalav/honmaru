#!/usr/bin/env python3
"""Disc-free guard for the tree (CI and pre-commit), next to tools/check_program_code.py (which needs the disc).

Fails (exit 3) when a tracked or staged file
  - lives where game data or tool output belongs (game/, data/, build/), or has a disc/program extension;
  - is larger than 1 MiB (game data, dumps or captures);
  - carries decompiler fingerprints: Ghidra's FUN_/DAT_/LAB_ names, undefinedN types, param_N/local_N/
    uVarN/iVarN variables, unaff_/extraout_ registers, or m2c's M2C_ markers (AGENTS.md rule 1).
The README's screenshots, docs/screenshots/*.jpg, are the one kind of binary file there may be (Angelo, 2026-12-29).

Usage: python3 -I tools/check_tree.py [repo]       (exit 0 clean, 3 findings)
"""
import os
import re
import subprocess
import sys

BAD_DIRS = ("game/", "data/", "build/")
BAD_EXT = {".iso", ".bin", ".elf", ".irx", ".img", ".cnf", ".vag", ".pss", ".tm2", ".gpr", ".rep", ".o", ".a"}
MAX_SIZE = 1 << 20
PATTERNS = [
    ("Ghidra name", re.compile(r"\b(FUN|DAT|LAB|PTR|SUB)_[0-9a-fA-F]{8}\b")),
    ("Ghidra type", re.compile(r"\bundefined[1248]\b|\bundefined\s*\*+\s*\w")),
    ("Ghidra variable", re.compile(r"\b(param_\d+|local_[0-9a-f]+|[uic]Var\d+|[pb]Var\d+|unaff_\w+|extraout_\w+|in_\w+_\d+)\b")),
    ("m2c marker", re.compile(r"\bM2C_[A-Z_]+|\bsaved_reg_\w+|\btemp_[a-z]\d+\b")),
]
SELF = "tools/check_tree.py"
SCREENSHOT = re.compile(r"docs/screenshots/[a-z0-9_-]+\.jpg")
INLINE_CODE = re.compile(r"`[^`]*`")


def tracked(repo):
    out = subprocess.run(["git", "-C", repo, "ls-files", "-z", "--cached"], capture_output=True, check=True).stdout
    return [p for p in out.decode().split("\0") if p]


def main(argv):
    repo = argv[1] if len(argv) > 1 else "."
    findings = []
    for rel in tracked(repo):
        path = os.path.join(repo, rel)
        if rel.startswith(BAD_DIRS):
            findings.append("%s: game data / tool output location" % rel)
            continue
        if os.path.splitext(rel)[1].lower() in BAD_EXT:
            findings.append("%s: disc or binary file type" % rel)
        if os.path.islink(path) or not os.path.isfile(path):
            continue
        size = os.path.getsize(path)
        if size > MAX_SIZE:
            findings.append("%s: %d bytes (> 1 MiB)" % (rel, size))
            continue
        if rel == SELF:
            continue
        with open(path, "rb") as f:
            data = f.read()
        if SCREENSHOT.fullmatch(rel) and data[:3] == b"\xff\xd8\xff" and data[-2:] == b"\xff\xd9":
            continue
        if b"\0" in data[:4096]:
            findings.append("%s: binary file" % rel)
            continue
        text = data.decode("utf-8", "replace")
        markdown = rel.endswith(".md")
        fence = False
        for n, line in enumerate(text.splitlines(), 1):
            if markdown:
                # Docs may name the fingerprints in inline `code`; fenced blocks are checked in full.
                if line.lstrip().startswith("```"):
                    fence = not fence
                    continue
                if not fence:
                    line = INLINE_CODE.sub("", line)
            for what, rx in PATTERNS:
                m = rx.search(line)
                if m:
                    findings.append("%s:%d: %s %r" % (rel, n, what, m.group(0)))
    for f in findings:
        print(f)
    print("check_tree: %d finding(s) in %d files" % (len(findings), len(tracked(repo))))
    return 3 if findings else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
