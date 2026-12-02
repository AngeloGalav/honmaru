#!/usr/bin/env python3
"""Inspect and extract PCSX2 2.x save states (.p2s) for reference captures.

Usage:
    python3 -I tools/pcsx2_state/p2s.py list <state.p2s>
    python3 -I tools/pcsx2_state/p2s.py blocks <state.p2s>
    python3 -I tools/pcsx2_state/p2s.py raw <state.p2s> <tag> <outfile>

A .p2s is a zip archive holding `header.ini` and `vmstate.bin`. `vmstate.bin` is a sequence of blocks,
each one a 4-character tag, a little-endian u32 payload size, and the payload (PCSX2's StateWrapper
format). This tool lists the archive and its blocks and dumps a block's raw payload, so the memory
images (EE RAM, GS VRAM, VU memory, GS registers) can be probed without a running emulator.

Run with -I (isolated mode). Output files go only where you point them; keep them under the gitignored
build/. Save states and their extracts contain game data: never commit them. See docs/dev/PCSX2_CAPTURE.md.
"""
import argparse
import struct
import sys
import zipfile

sys.dont_write_bytecode = True  # keep the repo free of __pycache__


def read_vmstate(path):
    """Return vmstate.bin from the state as bytes."""
    with zipfile.ZipFile(path) as z:
        names = z.namelist()
        if "vmstate.bin" not in names:
            sys.exit(f"error: no vmstate.bin in {path} (entries: {', '.join(names)})")
        return z.read("vmstate.bin")


def iter_blocks(data):
    """Yield (tag, offset, size) for each block in a vmstate.bin image."""
    pos = 0
    while pos + 8 <= len(data):
        tag = data[pos:pos + 4]
        size = struct.unpack_from("<I", data, pos + 4)[0]
        if pos + 8 + size > len(data):
            print(f"warning: block at {pos:#x} claims {size} bytes past the end", file=sys.stderr)
            break
        yield tag, pos, size
        pos += 8 + size


def printable_tag(tag):
    return "".join(chr(c) if 32 <= c < 127 else "." for c in tag)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=["list", "blocks", "raw"])
    ap.add_argument("state")
    ap.add_argument("tag", nargs="?", help="block tag for raw (as shown by blocks)")
    ap.add_argument("out", nargs="?", help="output file for raw")
    args = ap.parse_args()

    if args.cmd == "list":
        with zipfile.ZipFile(args.state) as z:
            for info in z.infolist():
                print(f"{info.file_size:>10}  {info.compress_size:>10}  method={info.compress_type}  {info.filename}")
        return

    data = read_vmstate(args.state)
    if args.cmd == "blocks":
        print(f"vmstate.bin: {len(data)} bytes")
        for tag, off, size in iter_blocks(data):
            print(f"  {printable_tag(tag):<6}  off={off:#010x}  size={size:#08x} ({size})")
        return

    if not args.tag or not args.out:
        sys.exit("usage: p2s.py raw <state> <tag> <outfile>")
    want = args.tag.encode("latin-1")
    found = False
    for tag, off, size in iter_blocks(data):
        if tag == want:
            with open(args.out, "wb") as f:
                f.write(data[off + 8:off + 8 + size])
            print(f"wrote {size} bytes to {args.out}")
            found = True
            break
    if not found:
        sys.exit(f"error: no block with tag {args.tag!r}")


if __name__ == "__main__":
    main()
