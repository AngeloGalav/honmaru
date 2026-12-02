"""Loading the game program from a disc image or the main ELF.

Adapted from GT3 Revisited's tools/re (MIT, see THIRD-PARTY-NOTICES.md): CORE.GT3 replaced by a PS2 ELF.

Supported inputs:
  * an ISO9660 disc image: the boot ELF named by SYSTEM.CNF (`BOOT2 = cdrom0:\\SLUS_203.28;1`) is loaded
  * the main ELF itself (e.g. SLUS_203.28)
  * a raw program image, loaded at --base (default 0x00100000)

The program image covers the file-backed PT_LOAD segments, laid out from the lowest one's address. BSS is not part
of the image (analysis.Analysis finds it from the start-up code). `Program.text_end` is set from the ELF's `.text`
section header when it has one.
"""
import os
import re
import struct
import zlib

SECTOR = 2048
DEFAULT_BASE = 0x00100000
DEFAULT_ENTRY = 0x00100008


class Iso:
    """Minimal ISO9660 reader: enough to find files in the root directory.

    `base_sector` is the image sector that is the file system's sector 0 (0, or the start of a dual-layer image's
    second file system); offsets given to _read are relative to it."""

    def __init__(self, path, base_sector=0):
        self.path = path
        self.base_sector = base_sector
        self.f = open(path, "rb")
        pvd = self._read(16 * SECTOR, SECTOR)
        if pvd[1:6] != b"CD001":
            raise ValueError("not an ISO9660 image")
        self.volume_sectors = struct.unpack_from("<I", pvd, 80)[0]
        root = pvd[156:156 + 34]
        self.root_lba, self.root_size = struct.unpack_from("<I", root, 2)[0], struct.unpack_from("<I", root, 10)[0]

    def _read(self, off, size):
        self.f.seek(self.base_sector * SECTOR + off)
        return self.f.read(size)

    def root_entries(self):
        data = self._read(self.root_lba * SECTOR, self.root_size)
        pos = 0
        while pos < len(data):
            n = data[pos]
            if n == 0:  # records do not cross sector boundaries
                pos = (pos // SECTOR + 1) * SECTOR
                continue
            lba = struct.unpack_from("<I", data, pos + 2)[0]
            size = struct.unpack_from("<I", data, pos + 10)[0]
            nlen = data[pos + 32]
            name = data[pos + 33:pos + 33 + nlen].decode("ascii", "replace").split(";")[0]
            yield name, lba, size
            pos += n

    def find(self, name):
        for n, lba, size in self.root_entries():
            if n.upper() == name.upper():
                return lba, size
        return None

    def read_file(self, name):
        hit = self.find(name)
        if not hit:
            raise FileNotFoundError(name)
        return self._read(hit[0] * SECTOR, hit[1])


def iso_layers(path):
    """The image's file systems: the first and, on a dual-layer image, the second, whose primary volume descriptor is
    the sector where the first's volume ends."""
    layers = [Iso(path)]
    end = layers[0].volume_sectors
    if end >= 16 and layers[0]._read(end * SECTOR, 6)[1:6] == b"CD001":
        try:
            layers.append(Iso(path, end - 16))
        except (ValueError, struct.error):
            pass
    return layers


class Program:
    """The unpacked game program: bytes mapped at `base`."""

    def __init__(self, data, base=DEFAULT_BASE, entry=DEFAULT_ENTRY, source=""):
        self.data = bytes(data)
        self.base = base
        self.entry = entry
        self.end = base + len(self.data)
        self.source = source

    def contains(self, addr):
        return self.base <= addr < self.end

    def u32(self, addr):
        o = addr - self.base
        return struct.unpack_from("<I", self.data, o)[0]

    def u16(self, addr):
        return struct.unpack_from("<H", self.data, addr - self.base)[0]

    def bytes_at(self, addr, n):
        o = addr - self.base
        return self.data[o:o + n]

    def cstring(self, addr, limit=512):
        o = addr - self.base
        if o < 0 or o >= len(self.data):
            return None
        e = self.data.find(b"\0", o, o + limit)
        if e < 0:
            return None
        return self.data[o:e]


def parse_elf(raw):
    """A Program from a 32-bit little-endian MIPS ELF: file-backed PT_LOAD segments from the lowest address."""
    if raw[:4] != b"\x7fELF" or raw[4] != 1 or raw[5] != 1:
        raise ValueError("not a 32-bit little-endian ELF")
    entry, phoff, shoff = struct.unpack_from("<III", raw, 0x18)
    phentsize, phnum, shentsize, shnum, shstrndx = struct.unpack_from("<HHHHH", raw, 0x2A)
    segs = []
    for k in range(phnum):
        p_type, off, vaddr, _paddr, filesz, _memsz = struct.unpack_from("<IIIIII", raw, phoff + k * phentsize)
        if p_type == 1 and filesz:
            segs.append((vaddr, raw[off:off + filesz]))
    if not segs:
        raise ValueError("ELF has no file-backed PT_LOAD segment")
    lo = min(v for v, _ in segs)
    hi = max(v + len(b) for v, b in segs)
    if hi - lo > 0x02000000:
        raise ValueError("ELF segments out of range")
    img = bytearray(hi - lo)
    for v, b in segs:
        img[v - lo:v - lo + len(b)] = b
    prog = Program(img, base=lo, entry=entry)
    prog.text_end = None
    prog.sections = {}
    if shoff and shnum and shstrndx < shnum:
        sh = [struct.unpack_from("<IIIIII", raw, shoff + k * shentsize) for k in range(shnum)]
        strtab_off = sh[shstrndx][4]
        for name_off, _t, _flags, addr, _off, size in sh:
            e = raw.find(b"\0", strtab_off + name_off)
            name = raw[strtab_off + name_off:e].decode("latin-1")
            if name:
                prog.sections[name] = (addr, size)
        if ".text" in prog.sections:
            a, n = prog.sections[".text"]
            prog.text_end = a + n
    return prog


def boot_elf_name(layers):
    """The boot ELF's file name from SYSTEM.CNF (`BOOT2 = cdrom0:\\NAME;1`)."""
    for iso in layers:
        if iso.find("SYSTEM.CNF"):
            for line in iso.read_file("SYSTEM.CNF").decode("latin-1").splitlines():
                m = re.match(r"\s*BOOT2?\s*=\s*cdrom0?:\\?(.+?)(;\d+)?\s*$", line, re.I)
                if m:
                    return m.group(1).split("\\")[-1]
    raise FileNotFoundError("SYSTEM.CNF with a BOOT2 line")


def vol_files(layers):
    """Asset archive listing. GT3 Revisited reads GT3.VOL here; Tekken 4's TEKKEN/DATA.BIN format is not known yet
    (plan J2), so there is nothing to list."""
    return iter(())


def parse_vol_toc(layers):
    return []


def load(path, base=DEFAULT_BASE):
    """Load a Program from an ISO, an ELF or a raw image. Returns (program, archive entries)."""
    with open(path, "rb") as f:
        f.seek(0x8001)
        is_iso = f.read(5) == b"CD001"
    if is_iso:
        layers = iso_layers(path)
        name = boot_elf_name(layers)
        for iso in layers:
            if iso.find(name):
                prog = parse_elf(iso.read_file(name))
                break
        else:
            raise FileNotFoundError(name)
        prog.source = "%s:%s" % (os.path.basename(path), name)
        return prog, parse_vol_toc(layers)
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] == b"\x7fELF":
        prog = parse_elf(data)
    else:
        prog = Program(data, base=base)
        prog.text_end = None
    prog.source = os.path.basename(path)
    return prog, []
