#!/usr/bin/env python3
"""Check the game's prebuilt GIF texture packets against PCSX2 captures (docs/formats/texture_packets.md).

Character (and most other) textures are stored on the disc as complete GIF packets: an A+D GIFtag with
BITBLTBUF/TRXPOS/TRXREG/TRXDIR, an IMAGE GIFtag and the pixels, usually followed by the same for the CLUT.
This tool indexes every such packet in the decompressed records and compares captures with them.

Usage (inside docker/dev.sh; records come from `t4tool extract <iso> <rec> -o <dir>`):
    python3 -I tools/pcsx2_state/texpkt.py index <records-dir> <index.pkl>
    python3 -I tools/pcsx2_state/texpkt.py state <index.pkl> <state.p2s>        # EE-resident packets
    python3 -I tools/pcsx2_state/texpkt.py gs <index.pkl> <records-dir> <dump.gs>...   # what the GS got
    python3 -I tools/pcsx2_state/texpkt.py replay <index.pkl> <dump.gs> <state.p2s>    # VRAM, last writer

`state`  : for each packet resident in EE RAM, is its payload byte-identical to a disc packet, and which
           header fields differ.
`gs`     : for each packet inside a gs-dump transfer, the same, plus the relocation rule (received DBP
           minus disc DBP is one constant for the texture and the CLUT half).
`replay` : replays every HOST->LOCAL transfer of the dump through vram.py into a last-writer map and
           checks, per source record, the surviving nibbles against the paired save state's VRAM.

Everything this reads or writes is game data: keep the index and records under the gitignored build/.
"""
import hashlib
import os
import pickle
import struct
import sys
import zlib
from collections import Counter, defaultdict

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gsdump  # noqa: E402
import p2s  # noqa: E402
from vram import pa4, pa8, pa32  # noqa: E402

# GIFtag NLOOP=1 NREG=4 PACKED, REGS = A+D x4
AD4 = bytes.fromhex("0100000000000040eeee000000000000")
BITBLTBUF, TRXPOS, TRXREG, TRXDIR = 0x50, 0x51, 0x52, 0x53


def q(b, o):
    return struct.unpack_from("<Q", b, o)[0]


def is_packet(b, j):
    """A+D GIFtag then BITBLTBUF/TRXPOS/TRXREG/TRXDIR descriptors then an IMAGE GIFtag."""
    return (j + 0x60 <= len(b) and b[j:j + 16] == AD4 and b[j + 0x18] == BITBLTBUF and b[j + 0x28] == TRXPOS
            and b[j + 0x38] == TRXREG and b[j + 0x48] == TRXDIR and (q(b, j + 0x50) >> 58) & 3 == 2)


def payload_len(b, j):
    return (q(b, j + 0x50) & 0x7FFF) * 16


def packets(b, lo=0, hi=None):
    hi = len(b) if hi is None else hi
    j = b.find(AD4, lo, hi)
    while j >= 0:
        if is_packet(b, j) and j + 0x60 + payload_len(b, j) <= hi:
            yield j
        j = b.find(AD4, j + 1, hi)


def dbp(v):
    return (v >> 32) & 0x3FFF


def regs(b, j):
    bb, tp, tr = q(b, j + 0x10), q(b, j + 0x20), q(b, j + 0x30)
    return dict(dbp=dbp(bb), dbw=(bb >> 48) & 0x3F, psm=(bb >> 56) & 0x3F, dx=(tp >> 32) & 0x7FF,
                dy=(tp >> 48) & 0x7FF, w=tr & 0xFFF, h=(tr >> 32) & 0xFFF)


def key(payload):
    return hashlib.sha1(payload).digest()


def cmd_index(recdir, out):
    idx = {}
    for fn in sorted(os.listdir(recdir)):
        if not (fn.startswith("rec") and fn.endswith(".bin") and fn[3:-4].isdigit()):
            continue
        r = int(fn[3:-4])
        d = open(os.path.join(recdir, fn), "rb").read()
        for j in packets(d):
            idx.setdefault(key(d[j + 0x60:j + 0x60 + payload_len(d, j)]), []).append((r, j, d[j:j + 0x60]))
    pickle.dump(idx, open(out, "wb"))
    print(f"disc packets {sum(len(v) for v in idx.values())}, distinct payloads {len(idx)} -> {out}")


def header_diff(disc_hdr, got_hdr):
    """Names of the 16-byte header slots that differ (BITBLTBUF value split into DBP / rest)."""
    out = set()
    for i in range(0x60):
        if disc_hdr[i] == got_hdr[i]:
            continue
        if 0x10 <= i < 0x18:
            m = q(disc_hdr, 0x10) ^ q(got_hdr, 0x10)
            out.add("BITBLTBUF.DBP" if m & ~(0x3FFF << 32) == 0 else "BITBLTBUF(other bits)")
        else:
            out.add({0x20: "TRXPOS", 0x30: "TRXREG", 0x40: "TRXDIR", 0x50: "IMAGE tag"}.get(i & ~15, "GIFtag"))
    return tuple(sorted(out))


def best_source(srcs, got_hdr):
    return min(srcs, key=lambda s: len(header_diff(s[2], got_hdr)) * 1000 + sum(
        1 for i in range(0x60) if not 0x10 <= i < 0x18 and s[2][i] != got_hdr[i]))


def cmd_state(index, state):
    idx = pickle.load(open(index, "rb"))
    ee = p2s.read_member(state, "eeMemory.bin")
    res = Counter()
    for j in packets(ee):
        srcs = idx.get(key(ee[j + 0x60:j + 0x60 + payload_len(ee, j)]))
        psm = regs(ee, j)["psm"]
        if not srcs:
            res[(psm, "payload not on disc")] += 1
            continue
        s = best_source(srcs, ee[j:j + 0x60])
        res[(psm, "payload == disc; header diffs: " + (", ".join(header_diff(s[2], ee[j:j + 0x60])) or "none"))] += 1
    print(f"{state}: {sum(res.values())} resident texture packets")
    for (psm, what), n in sorted(res.items()):
        print(f"  PSM {psm:#04x}  {n:5d}  {what}")


def cmd_gs(index, recdir, dumps):
    idx = pickle.load(open(index, "rb"))
    cache = {}

    def rec(r):
        if r not in cache:
            cache[r] = open(os.path.join(recdir, f"rec{r}.bin"), "rb").read()
        return cache[r]

    res, reloc, bases = Counter(), Counter(), Counter()
    for fn in dumps:
        gs = gsdump.parse(fn)
        data = gs["data"]
        for r in gsdump.records(gs):
            if r[1] != "xfer":
                continue
            for j in packets(data, r[4], r[4] + r[3]):
                n = payload_len(data, j)
                srcs = idx.get(key(data[j + 0x60:j + 0x60 + n]))
                if not srcs:
                    res["payload not on disc"] += 1
                    continue
                s = best_source(srcs, data[j:j + 0x60])
                res["payload == disc; header diffs: " + (", ".join(header_diff(s[2], data[j:j + 0x60])) or "none")] += 1
                c, d = j + 0x60 + n, rec(s[0])
                dc = s[1] + 0x60 + n
                if is_packet(data, c) and is_packet(d, dc):  # texture half + CLUT half
                    dt = (dbp(q(data, j + 0x10)) - dbp(q(d, s[1] + 0x10))) & 0x3FFF
                    dcl = (dbp(q(data, c + 0x10)) - dbp(q(d, dc + 0x10))) & 0x3FFF
                    reloc[dt == dcl] += 1
                    bases[dt] += 1
    print(f"{len(dumps)} dumps, {sum(res.values())} texture packets received by the GS")
    for what, n in sorted(res.items()):
        print(f"  {n:6d}  {what}")
    print(f"  texture+CLUT packets: same DBP delta for both halves {reloc[True]}, different {reloc[False]}")
    print("  most common bases:", ", ".join(f"{b:#x} ({n})" for b, n in bases.most_common(6)))


def cmd_replay(index, dump, state):
    idx = pickle.load(open(index, "rb"))
    vram = gsdump.gsbin_vram(p2s.read_member(state, "GS.bin"))
    gs = gsdump.parse(dump)
    data = gs["data"]
    last, writers, st = {}, [], {}
    for r in gsdump.records(gs):
        if r[1] != "xfer":
            continue
        p, end = r[4], r[4] + r[3]
        while p + 16 <= end:
            w0, w1 = struct.unpack_from("<2I", data, p)
            nloop, flg, nreg = w0 & 0x7FFF, (w1 >> 26) & 3, (w1 >> 28) & 0xF or 16
            rl = q(data, p + 8)
            p += 16
            if flg == 0:
                for _ in range(nloop):
                    for i in range(nreg):
                        if (rl >> (4 * i)) & 0xF == 0x0E:
                            st[data[p + 8]] = q(data, p)
                        p += 16
                continue
            if flg == 1:
                p += (nloop * nreg * 8 + 15) & ~15
                continue
            n = nloop * 16
            pay = data[p:p + n]
            srcs = idx.get(key(pay))
            wid = len(writers)
            writers.append(srcs[0][0] if srcs else None)
            bb, tp, tr = st.get(0x50, 0), st.get(0x51, 0), st.get(0x52, 0)
            b, bw, psm = dbp(bb), (bb >> 48) & 0x3F, (bb >> 56) & 0x3F
            dx, dy, w, h = (tp >> 32) & 0x7FF, (tp >> 48) & 0x7FF, tr & 0xFFF, (tr >> 32) & 0xFFF
            for y in range(h if bw else 0):
                for x in range(w):
                    i = y * w + x
                    if psm == 0x14 and (i >> 1) < n:
                        a, nib = pa4(b, bw, dx + x, dy + y)
                        last[(a, nib)] = (wid, (pay[i >> 1] >> 4 * (i & 1)) & 15)
                    elif psm == 0x13 and i < n:
                        a = pa8(b, bw, dx + x, dy + y)
                        last[(a, 0)], last[(a, 1)] = (wid, pay[i] & 15), (wid, pay[i] >> 4)
                    elif psm == 0 and 4 * i + 4 <= n:
                        a = pa32(b, bw, dx + x, dy + y)
                        for k in range(4):
                            last[(a + k, 0)] = (wid, pay[4 * i + k] & 15)
                            last[(a + k, 1)] = (wid, pay[4 * i + k] >> 4)
            p += n
    per, perw = defaultdict(lambda: [0, 0]), defaultdict(lambda: [0, 0])
    for (a, nib), (wid, v) in last.items():
        ok = ((vram[a] >> 4 * nib) & 15) == v
        for t in (per[writers[wid]], perw[wid]):
            t[0] += ok
            t[1] += 1
    print(f"{dump} -> {state}: {len(writers)} image transfers replayed")
    for src, (ok, tot) in sorted(per.items(), key=lambda kv: (kv[0] is None, kv[0] or 0)):
        print(f"  source rec {src}: surviving nibbles {tot}, exact in VRAM {ok} ({ok / tot:.4f})")
    exact = sum(1 for w, (ok, tot) in perw.items() if writers[w] is not None and ok == tot)
    print(f"  transfers with a disc source whose whole surviving footprint is exact: {exact} of "
          f"{sum(1 for w in perw if writers[w] is not None)}")


PSMT4, PSMT8, CT32 = 0x14, 0x13, 0x00


def clut_of(d, c):
    """The CLUT half at c: TRXREG w*h colours (16 or 256), CT32, stored R,G,B,0 in memory."""
    r = regs(d, c)
    if r["psm"] != CT32 or r["w"] * r["h"] not in (16, 256):
        return None
    off = c + 0x60
    return [tuple(d[off + 4 * k:off + 4 * k + 3]) for k in range(r["w"] * r["h"])]


def decode_texture(d, j, clut):
    """PSMT4/PSMT8 texture packet at j with its CLUT -> (w, h, rgb bytes). Even pixel = low nibble."""
    r = regs(d, j)
    w, h, psm = r["w"], r["h"], r["psm"]
    if psm not in (PSMT4, PSMT8) or w * h == 0:
        return None
    pay = d[j + 0x60:j + 0x60 + payload_len(d, j)]
    rgb = bytearray(w * h * 3)
    for i in range(w * h):
        idx = (pay[i >> 1] & 0xF) if psm == PSMT4 and i % 2 == 0 else \
              (pay[i >> 1] >> 4) if psm == PSMT4 else \
              pay[i] if psm == PSMT8 and i < len(pay) else 0
        col = clut[idx] if idx < len(clut) else (0, 0, 0)
        rgb[i * 3:i * 3 + 3] = bytes(col)
    return w, h, bytes(rgb)


def write_png(path, w, h, rgb):
    raw = b"".join(b"\x00" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))
    def chunk(t, dd):
        return struct.pack(">I", len(dd)) + t + dd + struct.pack(">I", zlib.crc32(t + dd) & 0xFFFFFFFF)
    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))
    open(path, "wb").write(png)


def cmd_png(recbin, outprefix):
    d = open(recbin, "rb").read()
    pkts = list(packets(d))
    n = skipped = 0
    for k, j in enumerate(pkts):
        psm = regs(d, j)["psm"]
        if psm not in (PSMT4, PSMT8):
            continue
        want = 16 if psm == PSMT4 else 256  # CLUT colour count must match the texture depth
        c = j + 0x60 + payload_len(d, j)
        clut = clut_of(d, c) if is_packet(d, c) else None
        if (clut is None or len(clut) != want) and k + 1 < len(pkts):
            clut = clut_of(d, pkts[k + 1])
        if clut is None or len(clut) != want:
            skipped += 1  # CLUT not adjacent at the matching depth (PSMT8 atlases store CLUTs elsewhere)
            continue
        dec = decode_texture(d, j, clut)
        if dec:
            w, h, rgb = dec
            write_png(f"{outprefix}_{n:03d}_{w}x{h}.png", w, h, rgb)
            n += 1
    print(f"{recbin}: wrote {n} texture PNGs (skipped {skipped} without a matching-depth adjacent CLUT) "
          f"with prefix {outprefix}_*.png")


def main():
    a = sys.argv[1:]
    if len(a) == 3 and a[0] == "index":
        cmd_index(a[1], a[2])
    elif len(a) == 3 and a[0] == "state":
        cmd_state(a[1], a[2])
    elif len(a) >= 4 and a[0] == "gs":
        cmd_gs(a[1], a[2], a[3:])
    elif len(a) == 4 and a[0] == "replay":
        cmd_replay(a[1], a[2], a[3])
    elif len(a) == 3 and a[0] == "png":
        cmd_png(a[1], a[2])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
