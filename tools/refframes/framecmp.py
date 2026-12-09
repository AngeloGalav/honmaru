#!/usr/bin/env python3
"""Compare an engine frame with a capture's screenshot (J8.0, docs/PLAN-J8-fidelity.md).

Usage:
    python3 -I tools/refframes/framecmp.py <reference.png> <ours.png> <out_prefix>
                                           [--regions file] [--region name:x,y,w,h]...

The reference is PCSX2's 640x480 shot of the 448-line GS frame: our row y is its row y*480/448
(j5_fight_frame.md). Ours is the engine's 640x448 frame. Writes:
    <out_prefix>_side.png   reference (resampled to 448 rows) | ours | difference heatmap
    <out_prefix>.txt        scores: mean absolute error per channel average, on the 0..255 scale, for the
                            whole frame, an 8x7 grid of 80x64 tiles, and each named region
A regions file holds "name x y w h" lines (the engine writes one next to a --from-state shot).
The D17 tolerance for a region is a mean error of 12/255 (plan §7); regions above it are flagged.
"""
import struct
import sys
import zlib

sys.dont_write_bytecode = True

TOLERANCE = 12.0  # D17: region colour mean error, /255


def read_png(path):
    d = open(path, "rb").read()
    if d[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("%s: not a PNG" % path)
    p, idat = 8, b""
    w = h = ct = None
    while p < len(d):
        n, t = struct.unpack(">I4s", d[p:p + 8])
        c = d[p + 8:p + 8 + n]
        p += 12 + n
        if t == b"IHDR":
            w, h, bd, ct, _, _, il = struct.unpack(">IIBBBBB", c)
            if bd != 8 or ct not in (2, 6) or il:
                raise ValueError("%s: only 8-bit RGB/RGBA, non-interlaced" % path)
        elif t == b"IDAT":
            idat += c
    bpp = 4 if ct == 6 else 3
    raw = zlib.decompress(idat)
    st = w * bpp
    out = bytearray(w * h * 3)
    prev = bytearray(st)
    i = 0
    for y in range(h):
        f = raw[i]
        line = bytearray(raw[i + 1:i + 1 + st])
        i += 1 + st
        if f == 1:
            for x in range(bpp, st):
                line[x] = (line[x] + line[x - bpp]) & 255
        elif f == 2:
            for x in range(st):
                line[x] = (line[x] + prev[x]) & 255
        elif f == 3:
            for x in range(st):
                a = line[x - bpp] if x >= bpp else 0
                line[x] = (line[x] + ((a + prev[x]) >> 1)) & 255
        elif f == 4:
            for x in range(st):
                a = line[x - bpp] if x >= bpp else 0
                b = prev[x]
                c = prev[x - bpp] if x >= bpp else 0
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        prev = line
        o = y * w * 3
        if bpp == 3:
            out[o:o + w * 3] = line
        else:
            for x in range(w):
                out[o + 3 * x:o + 3 * x + 3] = line[4 * x:4 * x + 3]
    return w, h, out


def write_png(path, w, h, rgb):
    rows = b"".join(b"\0" + bytes(rgb[y * w * 3:(y + 1) * w * 3]) for y in range(h))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


def to_448(w, h, rgb):
    """The reference's rows mapped onto the 448-line frame (nearest row y*h/448)."""
    if h == 448:
        return rgb
    out = bytearray(w * 448 * 3)
    for y in range(448):
        sy = min(h - 1, y * h // 448)
        out[y * w * 3:(y + 1) * w * 3] = rgb[sy * w * 3:(sy + 1) * w * 3]
    return out


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    ref_path, ours_path, prefix = argv[:3]
    regions = []
    i = 3
    while i < len(argv):
        if argv[i] == "--region" and i + 1 < len(argv):
            name, box = argv[i + 1].split(":")
            regions.append((name,) + tuple(int(v) for v in box.split(",")))
            i += 2
        elif argv[i] == "--regions" and i + 1 < len(argv):
            for line in open(argv[i + 1]):
                f = line.split()
                if len(f) == 5:
                    regions.append((f[0],) + tuple(int(v) for v in f[1:]))
            i += 2
        else:
            print("unknown argument %s" % argv[i])
            return 2
    rw, rh, ref = read_png(ref_path)
    ow, oh, ours = read_png(ours_path)
    if rw != 640 or ow != 640 or oh != 448:
        print("expected a 640-wide reference and a 640x448 frame, got %dx%d and %dx%d" % (rw, rh, ow, oh))
        return 2
    ref = to_448(rw, rh, ref)
    W, H = 640, 448
    err = [0] * (W * H)  # per-pixel mean abs error over RGB
    for p in range(W * H):
        o = 3 * p
        err[p] = (abs(ref[o] - ours[o]) + abs(ref[o + 1] - ours[o + 1]) + abs(ref[o + 2] - ours[o + 2])) / 3.0

    def score(x, y, w, h):
        x0, y0, x1, y1 = max(0, x), max(0, y), min(W, x + w), min(H, y + h)
        n = (x1 - x0) * (y1 - y0)
        if n <= 0:
            return None
        return sum(err[yy * W + xx] for yy in range(y0, y1) for xx in range(x0, x1)) / n

    lines = ["reference %s" % ref_path, "ours %s" % ours_path,
             "whole %.1f" % score(0, 0, W, H), "grid (8x7 tiles of 80x64, mean abs error /255):"]
    for ty in range(7):
        lines.append("  " + " ".join("%5.1f" % score(tx * 80, ty * 64, 80, 64) for tx in range(8)))
    flagged = 0
    for name, x, y, w, h in regions:
        s = score(x, y, w, h)
        if s is None:
            lines.append("region %s (%d,%d %dx%d) off screen" % (name, x, y, w, h))
            continue
        bad = s > TOLERANCE
        flagged += bad
        lines.append("region %s (%d,%d %dx%d) %.1f%s" % (name, x, y, w, h, s, "  > tolerance" if bad else ""))
    with open(prefix + ".txt", "w") as f:
        f.write("\n".join(lines) + "\n")
    print("\n".join(lines))

    side = bytearray(W * 3 * H * 3)
    for y in range(H):
        row = y * W * 3 * 3
        side[row:row + W * 3] = ref[y * W * 3:(y + 1) * W * 3]
        side[row + W * 3:row + 2 * W * 3] = ours[y * W * 3:(y + 1) * W * 3]
        for x in range(W):
            e = min(255, int(err[y * W + x] * 3))  # x3 so a 12/255 miss is visible
            o = row + 2 * W * 3 + 3 * x
            side[o:o + 3] = bytes((e, e, e))  # black = match, white = 85/255 or more off
    for name, x, y, w, h in regions:  # outline regions on the ours panel in yellow
        for xx in range(max(0, x), min(W, x + w)):
            for yy in (y, y + h - 1):
                if 0 <= yy < H:
                    o = yy * W * 9 + (W + xx) * 3
                    side[o:o + 3] = b"\xff\xff\x00"
        for yy in range(max(0, y), min(H, y + h)):
            for xx in (x, x + w - 1):
                if 0 <= xx < W:
                    o = yy * W * 9 + (W + xx) * 3
                    side[o:o + 3] = b"\xff\xff\x00"
    write_png(prefix + "_side.png", W * 3, H, side)
    return 1 if flagged else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
