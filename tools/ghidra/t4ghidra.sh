#!/bin/sh
# Runs inside the tekken4-ghidra image (docker/ghidra.sh). Project: build/ghidra/project/T4.gpr.
# Everything written here is derived from the disc and stays in build/ (AGENTS.md rules 1 and 2).
set -eu
G=build/ghidra
mkdir -p "$G/home" "$G/out" "$G/project"
export HOME="/work/$G/home"
LANG_ID=r5900:LE:32:default
SCRIPTS=/work/tools/ghidra/scripts
log="$G/last.log"
headless() { analyzeHeadless /work/$G/project T4 "$@" -scriptPath "$SCRIPTS" >"$log" 2>&1 || { tail -n 40 "$log" >&2; exit 1; }; }
need_project() { [ -f "$G/project/T4.gpr" ] || { echo "no Ghidra project yet: run docker/ghidra.sh import" >&2; exit 2; }; }
cmd="${1:-}"; [ $# -gt 0 ] && shift
case "$cmd" in
import)
    [ -f build/re/functions.tsv ] || { echo "run the toolkit first: docker/dev.sh python3 -I tools/re/analyze.py \"$T4R_DISC_IN\" build/re" >&2; exit 2; }
    python3 -I -c 'import sys; sys.path.insert(0, "tools/re")
from t4re import image
layers = image.iso_layers(sys.argv[1]); name = image.boot_elf_name(layers)
data = next(i.read_file(name) for i in layers if i.find(name))
open(sys.argv[2], "wb").write(data); print("extracted", name, len(data), "bytes")' "$T4R_DISC_IN" "$G/SLUS_203.28"
    echo "importing and analysing (several minutes; log in $log)"
    headless -import "/work/$G/SLUS_203.28" -overwrite -processor "$LANG_ID" -cspec default \
        -preScript T4ImportSymbols.java /work/build/re/functions.tsv /work/build/re/symbols.txt \
        -postScript T4Summary.java "/work/$G/out/summary.txt"
    cat "$G/out/summary.txt" ;;
decompile|xrefs)
    need_project
    [ $# -gt 0 ] || { echo "usage: $cmd <addr|name>..." >&2; exit 2; }
    out="$G/out/$cmd-$$.txt"
    script=T4Decompile.java; [ "$cmd" = xrefs ] && script=T4Xrefs.java
    headless -process SLUS_203.28 -noanalysis -readOnly -postScript "$script" "/work/$out" "$@"
    cat "$out"; rm -f "$out" ;;
info)
    need_project
    headless -process SLUS_203.28 -noanalysis -readOnly -postScript T4Summary.java "/work/$G/out/summary.txt"
    cat "$G/out/summary.txt" ;;
*)
    sed -n '2,7p' /work/docker/ghidra.sh; exit 2 ;;
esac
