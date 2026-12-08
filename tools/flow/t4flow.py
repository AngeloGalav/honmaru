#!/usr/bin/env python3
"""Tekken 4 game flow: fonts, text, menus, modes, character/stage tables and save-state probes, read from the
user's disc (docs/specs/text.md, menus.md, modes.md, saves.md).

Usage (in Docker, repo at /work, disc at /game):
    docker/dev.sh python3 -I tools/flow/t4flow.py fonts   <iso> <outdir> [palette]
    docker/dev.sh python3 -I tools/flow/t4flow.py text    <iso> <record>
    docker/dev.sh python3 -I tools/flow/t4flow.py strings <iso>
    docker/dev.sh python3 -I tools/flow/t4flow.py menu    <iso>
    docker/dev.sh python3 -I tools/flow/t4flow.py options <iso>
    docker/dev.sh python3 -I tools/flow/t4flow.py chars   <iso>
    docker/dev.sh python3 -I tools/flow/t4flow.py stages  <iso>
    docker/dev.sh python3 -I tools/flow/t4flow.py slots   <iso> [eeMemory.bin]
    docker/dev.sh python3 -I tools/flow/t4flow.py survey  <iso> <lo>-<hi>
    docker/dev.sh python3 -I tools/flow/t4flow.py layout  <iso> <record> <block>
    docker/dev.sh python3 -I tools/flow/t4flow.py state   <iso> <eeMemory.bin>

`fonts`   prints the nine font descriptors and writes PNGs of the record-1 atlases (fonts 1-5, with one of the 25
          colour palettes) and of the program's own glyph sets (fonts 6-8). Write them under build/: game data.
`text`    dumps a DATA.BIN text record (a block directory of strings), icon codes shown as {F0xx}.
`strings` prints the program's name tables (characters, menu items, BGM list).
`menu`    prints the main-menu table; `options` the options pages and the bytes each item edits.
`chars`   prints the select table (select slot -> costume files) and the per-file table with record numbers.
`stages`  prints the arcade stage candidate lists and the Story ladders.
`slots`   prints the 120 resource slots with the record each fixed slot resolves to.
`survey`  lists records in a range with their block directories (TIM2 sizes, 2DL/CAPT blocks, text).
`layout`  prints the sprites of a 2DL layout block.
`state`   reads an EE RAM dump of a PCSX2 save state (extract eeMemory.bin first, with host python3 `zipfile`):
          mode/sub-mode, game kind, fighters' files, arcade ladder, text queue, option bytes.

Facts only: every constant here is documented, with how it was found, in the specs above.
"""
import os
import struct
import sys
import zlib

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "re"))
from t4re import image  # noqa: E402

SECTOR = 2048
DATA_BIN_LBA = 401
INDEX = 0x00313390            # DATA.BIN index (record r at INDEX + 16 r); row v of the game's table = record v-1
INDEX_COUNT = 1121
RESOLVER = 0x00309760         # 71 rows {s32 a, s32 b, s32 type, s32 self}
SLOTS = 0x002C1148            # 120 resource slots, 0x54 bytes
FONT_DESC = 0x0031F1D8        # 9 font descriptors, 8 bytes
LEAD_TABLE = 0x0030F9D0       # 128 bytes: row index for bytes 0x80-0xFF (0 = single byte)
PROGRAM_FONTS = (0x002BD100, 0x002BD130, 0x002BD160)  # fonts 6, 7, 8
MAIN_MENU = 0x0030D4C8        # 11 items, 0x1C bytes
OPTION_PAGES = 0x002B9DF0     # 15 pages, 0x18 bytes
OPTIONS_BLOCK = 0x0036C2B8    # options / progress block (RAM)
SELECT = 0x002BA620           # 21 select slots, 12 bytes
FILES = 0x0030E100            # 112 character files, 0x1C bytes
SHORT_NAMES = 0x0031A5C8      # 25 pointers
FULL_NAMES = 0x0031A760       # 25 pointers
BGM_LIST = 0x00313030         # {u32 id, char *name} pairs
STAGE_CAND = 0x0030F2D0       # 7 x {count, int *stages}
STORY = 0x002B8E60            # 23 x 0x38
ARCADE_FIXED = 0x003566D8     # {count, ptr} of 3-byte {slot, select, costume mask}
MOVIES = 0x0031D690           # 28 x 16 bytes; movie m = record 47 + m
TEXT_QUEUE = 0x01CD07A0
MODE = 0x00357D38
SUB = 0x00357D44
GAME_KIND = 0x002A8BF8
PLAYER_FILE = 0x003578A0
LADDER_STAGES = 0x0036C578
LADDER_OPPS = 0x0036C5A0

KINDS = {0: "ARCADE", 1: "attract fight", 2: "STORY BATTLE", 3: "VS BATTLE", 4: "TEAM BATTLE", 5: "TIME ATTACK",
         6: "SURVIVAL", 7: "PRACTICE", 8: "TRAINING", 9: "TEKKEN FORCE", 10: "attract/theater fight",
         11: "OPTIONS (menu only)", 12: "THEATER (menu only)"}


class Disc:
    def __init__(self, iso):
        self.prog = image.load(iso)[0]
        self.iso = iso

    def u32(self, a):
        return self.prog.u32(a)

    def s(self, a):
        if not a or not self.prog.contains(a):
            return None
        c = self.prog.cstring(a)
        return c.decode("cp932", "replace") if c is not None else None

    def record(self, n):
        lba, size, _chk, _lo, hi = struct.unpack("<IIIHH", self.prog.bytes_at(INDEX + 16 * n, 16))
        with open(self.iso, "rb") as f:
            f.seek((DATA_BIN_LBA + lba) * SECTOR)
            d = bytearray(f.read(size))
        if hi != 0xFFFF:
            for i in range(min(size // 4, 1024)):
                w = struct.unpack_from("<I", d, 4 * i)[0]
                struct.pack_into("<I", d, 4 * i, ((hi - 1) - w) & 0xFFFFFFFF)
        return bytes(d)

    def row(self, k, f):
        """The resolver: (kind k, file f) -> index row (= record + 1)."""
        a, _b, t, _ = struct.unpack("<iiii", self.prog.bytes_at(RESOLVER + 16 * k, 16))
        base, stride = {0: (0, 1), 1: (0x3E0, 4), 2: (0x140, 6), 3: (0x77, 3)}.get(t, (None, 1))
        if base is None:
            return {4: 0x456, 5: 0x44E, 6: 0x44C}[t] + f
        return base + a + stride * f

    def names(self, table, n=25):
        return [self.s(self.u32(table + 4 * i)) for i in range(n)]


def blocks(d):
    if len(d) < 16:
        return None
    n = struct.unpack_from("<I", d, 0)[0]
    if not 1 <= n <= 64:
        return None
    out = []
    for i in range(n):
        o, s = struct.unpack_from("<II", d, 4 + 8 * i)
        if o + s > len(d) or o < 4 + 8 * n:
            return None
        out.append((o, s))
    return out


def tim2(b):
    """First picture of a TIM2 container: (w, h, psm, pixels, clut bytes)."""
    total, clut_sz, img_sz, hdr, _ncol, _fmt, _mip, _ct, psm, w, h = struct.unpack_from("<IIIHHBBBBHH", b, 16)
    img = b[16 + hdr:16 + hdr + img_sz]
    clut = b[16 + hdr + img_sz:16 + hdr + img_sz + clut_sz]
    return w, h, psm, img, clut


def write_png(path, w, h, rgba):
    raw = b"".join(b"\0" + bytes(rgba[y * w * 4:(y + 1) * w * 4]) for y in range(h))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def show_text(b):
    out, i = [], 0
    while i < len(b):
        c = b[i]
        if c == 0xF0 and i + 1 < len(b):
            out.append("{F0%02X}" % b[i + 1])
            i += 2
            continue
        if 0x81 <= c <= 0x9F or 0xE0 <= c <= 0xEF:
            try:
                out.append(b[i:i + 2].decode("cp932"))
            except UnicodeDecodeError:
                out.append("{%02X%02X}" % (c, b[i + 1]))
            i += 2
            continue
        out.append(chr(c) if 32 <= c < 127 or c == 10 else "{%02X}" % c)
        i += 1
    return "".join(out)


def cmd_fonts(disc, outdir, pal_index):
    print("font  widths*   adv  line  glyph_w glyph_h")
    for i in range(9):
        p, adv, line, gw, gh = struct.unpack("<IBBBB", disc.prog.bytes_at(FONT_DESC + 8 * i, 8))
        print("%d     %08x  %3d  %4d  %7d %7d" % (i, p, adv, line, gw, gh))
    d = disc.record(1)
    bl = blocks(d)
    pals = []
    for o, _s in bl[2:]:
        _w, _h, _psm, _img, clut = tim2(d[o:])
        pals.append([clut[4 * k:4 * k + 4] for k in range(16)])
    pal = pals[pal_index]
    os.makedirs(outdir, exist_ok=True)
    for b, name in ((0, "rec1_fonts2-5"), (1, "rec1_font1")):
        w, h, _psm, img, _clut = tim2(d[bl[b][0]:])
        px = bytearray()
        for y in range(h):
            for x in range(w):
                byte = img[(y * w + x) // 2]
                v = (byte >> 4) if (x & 1) == 0 else (byte & 15)
                r, g, bb, a = pal[v]
                px += bytes((r, g, bb, 255 if a else 0))
        path = os.path.join(outdir, "%s_pal%d.png" % (name, pal_index))
        write_png(path, w, h, px)
        print("wrote", path, "%dx%d" % (w, h))
    for fid, a in zip((6, 7, 8), PROGRAM_FONTS):
        rowq, gh, stride, base, clutp, _idx = (disc.u32(a + 0x18), disc.u32(a + 0x1C), disc.u32(a + 0x20),
                                               disc.u32(a + 0x24), disc.u32(a + 0x28), disc.u32(a + 0x2C))
        gw = rowq * 4
        n = max(struct.unpack("<%dH" % (44 * 0xC0), disc.prog.bytes_at(disc.u32(a + 0x2C), 44 * 0xC0 * 2))) + 1
        cpal = [disc.prog.bytes_at(clutp + 4 * k, 4) for k in range(16)]
        cols = 16
        W, H = cols * gw, ((n + cols - 1) // cols) * gh
        px = bytearray(W * H * 4)
        for g in range(n):
            src = disc.prog.bytes_at(base + g * stride, stride)
            ox, oy = (g % cols) * gw, (g // cols) * gh
            for y in range(gh):
                for x in range(gw):
                    v = src[y * rowq * 2 + x // 2]
                    v = (v & 15) if (x & 1) == 0 else (v >> 4)
                    r, gg, bb, _a = cpal[v]
                    o = ((oy + y) * W + ox + x) * 4
                    px[o:o + 4] = bytes((r, gg, bb, 255 if v else 0))
        path = os.path.join(outdir, "program_font%d.png" % fid)
        write_png(path, W, H, px)
        print("wrote", path, "%d glyphs %dx%d" % (n, gw, gh))


def cmd_text(disc, n):
    d = disc.record(n)
    bl = blocks(d)
    if not bl:
        print("record %d has no block directory" % n)
        return
    for i, (o, s) in enumerate(bl):
        b = d[o:o + s]
        end = b.find(b"\x05\r\n")
        print("[%d] %s%s" % (i, show_text(b[:end if end >= 0 else len(b)]), "" if end >= 0 else " (no 05 0D 0A)"))


def cmd_strings(disc):
    short, full = disc.names(SHORT_NAMES), disc.names(FULL_NAMES)
    for i in range(25):
        print("name %2d %-10s %s" % (i, short[i], full[i]))
    out = []
    for i in range(0, 200, 2):
        idv, p = disc.u32(BGM_LIST + 4 * i), disc.u32(BGM_LIST + 4 * i + 4)
        if idv > 200 or not disc.prog.contains(p):
            break
        out.append("%d:%s" % (idv, disc.s(p)))
    print("BGM list:", " | ".join(out))


def cmd_menu(disc):
    print("item name                     kind  2pads  +6  ids (first = record-6 description index)")
    for i in range(11):
        a = MAIN_MENU + 0x1C * i
        kind, two, x6 = disc.prog.bytes_at(a + 4, 1)[0], disc.prog.bytes_at(a + 5, 1)[0], \
            struct.unpack("<H", disc.prog.bytes_at(a + 6, 2))[0]
        ids = struct.unpack("<5i", disc.prog.bytes_at(a + 8, 20))
        print("%2d   %-24s %3d (%s) %d  %2d  %s" % (i, disc.s(disc.u32(a)), kind, KINDS.get(kind, "?"), two, x6, ids))


def cmd_options(disc):
    for pg in range(15):
        a = OPTION_PAGES + 0x18 * pg
        items, cnt = disc.u32(a), disc.prog.bytes_at(a + 4, 1)[0]
        print("page %2d (%d items)" % (pg, cnt))
        for i in range(cnt):
            it = items + 0x18 * i
            tgt, fn, dflt, label, shape, choices = [disc.u32(it + 4 * k) for k in range(6)]
            where = "+0x%02X" % (tgt - OPTIONS_BLOCK) if OPTIONS_BLOCK <= tgt < OPTIONS_BLOCK + 0x100 else "-"
            print("   %-24s block %-6s default %2d choices %2d type %d" % (
                disc.s(label), where, dflt, (shape >> 8) & 0xFF, shape & 0xFF))


def cmd_chars(disc):
    short = disc.names(SHORT_NAMES)
    print("select slot -> costume files")
    for c in range(21):
        p, mx, _cnt, x8, _xa = struct.unpack("<IhHHH", disc.prog.bytes_at(SELECT + 12 * c, 12))
        files = [disc.u32(p + 4 * k) for k in range(max(mx, 0))]
        nm = struct.unpack("<I", disc.prog.bytes_at(FILES + 0x1C * x8 + 4, 4))[0]
        print("  c=%2d %-10s files %s" % (c, short[nm], files))
    print("file  c  costume name        unlock  records (model = 321+6n)")
    for f in range(0x70):
        c, cos, nm, _a, _b, _d, story, fn = struct.unpack("<HHIiiiiI", disc.prog.bytes_at(FILES + 0x1C * f, 0x1C))
        unlock = {0x001E2C88: "always", 0x001E2C80: "never", 0x001EC350: "progress"}.get(fn, "%x" % fn)
        print("%4d %2d  %d       %-10s  %-8s %d..%d  story %d" % (f, c, cos, short[nm], unlock, 319 + 6 * f,
                                                                324 + 6 * f, story))


def list_at(disc, a, el):
    n, p = disc.u32(a), disc.u32(a + 4)
    return [tuple(disc.prog.bytes_at(p + el * i, el)) for i in range(n)] if n < 64 else None


def cmd_stages(disc):
    for i in range(7):
        n, p = disc.u32(STAGE_CAND + 8 * i), disc.u32(STAGE_CAND + 8 * i + 4)
        print("arcade slot %d candidates %s" % (i, [disc.u32(p + 4 * k) for k in range(n)]))
    print("arcade fixed opponents {slot, select, costume mask}:", list_at(disc, ARCADE_FIXED, 3))
    print("story ladders (index = file table +0x14):")
    for k in range(23):
        a = STORY + 0x38 * k
        print("  %2d fights %d opponents %s stages %s excluded %s" % (
            k, disc.u32(a), list_at(disc, a + 0x20, 3), list_at(disc, a + 0x28, 3),
            [x[0] for x in list_at(disc, a + 0x30, 1)]))
    print("movies (movie m = record 47+m):")
    for m in range(28):
        print("  movie %2d record %d" % (m, 47 + m))


def cmd_slots(disc, ee_path=None):
    """Slot kinds come from the program; file numbers are set at run time, so they are read from an EE dump
    when one is given (slots 0-56 are the stage and fighter slots, re-pointed per match)."""
    ee = open(ee_path, "rb").read() if ee_path else None
    for s in range(120):
        sid, k = struct.unpack("<hh", disc.prog.bytes_at(SLOTS + 0x54 * s, 4))
        link = struct.unpack("<i", disc.prog.bytes_at(SLOTS + 0x54 * s + 0x24, 4))[0]
        f = struct.unpack_from("<i", ee, SLOTS + 0x54 * s + 0x14)[0] if ee else \
            struct.unpack("<i", disc.prog.bytes_at(SLOTS + 0x54 * s + 0x14, 4))[0]
        t = struct.unpack("<i", disc.prog.bytes_at(RESOLVER + 16 * k + 8, 4))[0]
        fixed = t == 0 or s >= 57
        r = disc.row(k, max(f, 0)) - 1
        print("slot %3d kind %2d type %d file %3d link %3d %s" % (s, k, t, f, link,
                                                                ("record %d" % r) if fixed or ee else "(per match)"))


def describe(d, depth=0):
    if d[:4] == b"TIM2":
        w, h, psm, _i, _c = tim2(d)
        return "TIM2x%d %dx%d psm%d" % (struct.unpack_from("<H", d, 6)[0], w, h, psm)
    if d[:4] == b"2DL ":
        return "2DL(%d sprites)" % struct.unpack_from("<I", d, 0x28)[0]
    if d[:4] == b"CAPT":
        return "CAPT"
    bl = blocks(d)
    if depth > 0 and (d.endswith(b"\x05\r\n") or b"\x05\r\n\xab" in d):
        return "text"
    if bl and depth < 1:
        return "dir[" + ", ".join(describe(d[o:o + s], 1) for o, s in bl[:8]) + (" ...%d" % len(bl) if len(bl) > 8 else "") + "]"
    return "%s(%d)" % (d[:4].hex(), len(d))


def cmd_survey(disc, lo, hi):
    for n in range(lo, hi + 1):
        d = disc.record(n)
        if d:
            print(n, len(d), describe(d))


def cmd_layout(disc, n, b):
    d = disc.record(n)
    o, s = blocks(d)[b]
    x = d[o:o + s]
    if x[:4] != b"2DL ":
        print("not a 2DL block")
        return
    print("magic %r version %r date %r" % (x[:8], x[8:16], x[16:0x28].split(b"\0")[0]))
    count = struct.unpack_from("<I", x, 0x28)[0]
    offs = struct.unpack_from("<%dI" % count, x, 0x30)
    for i, off in enumerate(offs):
        e = x[off:off + 0x100]
        tex = struct.unpack_from("<I", e, 0x54)[0]
        m = struct.unpack_from("<16f", e, 0x10)
        v = [struct.unpack_from("<4f4f2I", e, 0x90 + 0x40 * k) for k in range(2)]
        print("sprite %2d tex %2d z %8.1f  (%7.1f,%7.1f) uv(%g,%g) -> (%7.1f,%7.1f) uv(%g,%g) rgba %s" % (
            i, tex, m[14], v[0][0], v[0][1], v[0][8] / 16, v[0][9] / 16, v[1][0], v[1][1], v[1][8] / 16,
            v[1][9] / 16, tuple(round(c * 255) for c in v[0][4:8])))


def cmd_state(disc, path):
    ee = open(path, "rb").read()

    def u(a, fmt="<I"):
        return struct.unpack_from(fmt, ee, a)[0]
    short = disc.names(SHORT_NAMES)
    mode = struct.unpack_from("<3I", ee, MODE)
    sub = struct.unpack_from("<3I", ee, SUB)
    kind = u(GAME_KIND)
    print("mode cur/pend/prev %s  sub %s  game kind %d (%s)" % (mode, sub, kind, KINDS.get(kind, "?")))
    for p in range(2):
        f = u(PLAYER_FILE + 4 * p, "<i")
        nm = struct.unpack("<I", disc.prog.bytes_at(FILES + 0x1C * f + 4, 4))[0] if 0 <= f < 0x70 else None
        print("player %d file %d (%s) model record %d" % (p, f, short[nm] if nm is not None else "?", 321 + 6 * f))
    st = struct.unpack_from("<i", ee, SLOTS + 0x14)[0]
    print("stage loaded %d (records %d..%d)" % (st, 991 + 4 * st, 994 + 4 * st))
    print("ladder stages", struct.unpack_from("<9i", ee, LADDER_STAGES))
    opps = [struct.unpack_from("<2i", ee, LADDER_OPPS + 8 * i) for i in range(8)]
    print("ladder opponents", ["%s/%d" % (short[struct.unpack("<I", disc.prog.bytes_at(
        FILES + 0x1C * disc.u32(disc.u32(SELECT + 12 * c) + 4 * cos) + 4, 4))[0]], cos) for c, cos in opps])
    p = TEXT_QUEUE + 8
    while True:
        skip, x, y, pri = struct.unpack_from("<HhhH", ee, p)
        if skip == 0:
            break
        print("text queue: x=%d y=%d prio=%04x font=%d colour=%d alpha=%d %r" % (
            x, y, pri, ee[p + 8], ee[p + 9], ee[p + 10], ee[p + 11:p + 2 * skip].split(b"\0")[0].decode("cp932")))
        p += 2 * skip
    print("options block +0x00..+0x33:", ee[OPTIONS_BLOCK:OPTIONS_BLOCK + 0x34].hex(" "))


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    cmd, iso = argv[1], argv[2]
    disc = Disc(iso)
    if cmd == "fonts" and len(argv) in (4, 5):
        cmd_fonts(disc, argv[3], int(argv[4]) if len(argv) == 5 else 6)
    elif cmd == "text" and len(argv) == 4:
        cmd_text(disc, int(argv[3], 0))
    elif cmd == "strings":
        cmd_strings(disc)
    elif cmd == "menu":
        cmd_menu(disc)
    elif cmd == "options":
        cmd_options(disc)
    elif cmd == "chars":
        cmd_chars(disc)
    elif cmd == "stages":
        cmd_stages(disc)
    elif cmd == "slots" and len(argv) in (3, 4):
        cmd_slots(disc, argv[3] if len(argv) == 4 else None)
    elif cmd == "survey" and len(argv) == 4:
        lo, hi = (int(x) for x in argv[3].split("-"))
        cmd_survey(disc, lo, hi)
    elif cmd == "layout" and len(argv) == 5:
        cmd_layout(disc, int(argv[3]), int(argv[4]))
    elif cmd == "state" and len(argv) == 4:
        cmd_state(disc, argv[3])
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
