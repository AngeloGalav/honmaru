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


ZIP_ZSTD = 93  # PCSX2 2.x stores most members zstd-compressed


def read_member(path, name):
    """Return one member of a .p2s as bytes.

    Python 3.14's zipfile reads zstd members natively; older interpreters (the dev image has 3.12)
    get them through the `zstandard` module by reading the raw compressed stream from the archive.
    """
    with zipfile.ZipFile(path) as z:
        info = z.getinfo(name)
        if info.compress_type != ZIP_ZSTD:
            return z.read(name)
        try:
            return z.read(name)
        except NotImplementedError:
            pass
    import zstandard  # installed in docker/dev.Dockerfile
    with open(path, "rb") as f:
        f.seek(info.header_offset)
        hdr = f.read(30)
        if hdr[:4] != b"PK\x03\x04":
            sys.exit(f"error: bad local header for {name} in {path}")
        nlen, xlen = struct.unpack_from("<HH", hdr, 26)
        f.seek(info.header_offset + 30 + nlen + xlen)
        raw = f.read(info.compress_size)
    return zstandard.ZstdDecompressor().decompress(raw, max_output_size=info.file_size)


def read_vmstate(path):
    """Return vmstate.bin from the state as bytes."""
    with zipfile.ZipFile(path) as z:
        names = z.namelist()
    if "vmstate.bin" not in names:
        sys.exit(f"error: no vmstate.bin in {path} (entries: {', '.join(names)})")
    return read_member(path, "vmstate.bin")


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

    if args.cmd == "blocks":
        with zipfile.ZipFile(args.state) as z:
            names = z.namelist()
        if "vmstate.bin" not in names:
            print("no vmstate.bin: new-format state, every block is a zip member (see list)")
            return
        data = read_vmstate(args.state)
        print(f"vmstate.bin: {len(data)} bytes")
        for tag, off, size in iter_blocks(data):
            print(f"  {printable_tag(tag):<6}  off={off:#010x}  size={size:#08x} ({size})")
        return

    if not args.tag or not args.out:
        sys.exit("usage: p2s.py raw <state> <tag> <outfile>")
    with zipfile.ZipFile(args.state) as z:
        names = z.namelist()
    if "vmstate.bin" not in names and args.tag in names:
        # New-format state (PCSX2 2.x): the block is a zip member of that name.
        blob = read_member(args.state, args.tag)
        with open(args.out, "wb") as f:
            f.write(blob)
        print(f"wrote {len(blob)} bytes to {args.out}")
        return
    data = read_vmstate(args.state)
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
