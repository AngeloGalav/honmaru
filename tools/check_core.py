#!/usr/bin/env python3
"""Keeps core/ free of the machine (docs/ARCHITECTURE.md): no window, graphics, sound or film library, no threads, files or environment.

usage: check_core.py [repository]; exit 3 when something is found.
"""
import pathlib
import re
import sys

RULES = [
    (r'#\s*include\s*[<"](SDL|vulkan|GL|EGL|libav|libsw|psp2|vitaGL|vitashark|windows\.h|unistd\.h|sys/|fcntl\.h|dlfcn\.h|pthread)', "a platform's header"),
    (r"#\s*include\s*<(thread|future|filesystem|fstream|condition_variable)>", "threads or files (a port gives them: platform/platform.h)"),
    (r'#\s*include\s*"(common|linux|vita|windows)/', "a port's header"),
    (r"\b(getenv|setenv|fopen|freopen|popen|system)\s*\(", "files or the environment"),
    (r"\bstd::(thread|jthread|async)\b", "a thread of its own"),
]


def main() -> int:
    root = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ".") / "core"
    files = [p for p in sorted(root.rglob("*")) if p.suffix in (".h", ".cpp")]
    if not files:
        print(f"check_core: nothing in {root}")
        return 2
    found = 0
    for path in files:
        for n, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            code = line.split("//")[0]
            for rule, what in RULES:
                if re.search(rule, code):
                    print(f"{path}:{n}: {what}: {line.strip()[:120]}")
                    found += 1
    print(f"check_core: {found} finding(s) in {len(files)} files")
    return 3 if found else 0


if __name__ == "__main__":
    sys.exit(main())
