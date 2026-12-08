#!/usr/bin/env python3
"""Tekken 4 sound banks, samples and SPU2 voices, read from the user's disc (docs/specs/sound.md).

Usage (in Docker, repo at /work, disc at /game):
    docker/dev.sh python3 -I tools/sound/t4snd.py banks  <iso>
    docker/dev.sh python3 -I tools/sound/t4snd.py wav    <iso> <bank> <sample> <out.wav>
    docker/dev.sh python3 -I tools/sound/t4snd.py voices <iso> <SPU2.bin>
    docker/dev.sh python3 -I tools/sound/t4snd.py streams <iso> <SPU2.bin>
    docker/dev.sh python3 -I tools/sound/t4snd.py streamwav <iso> <rec> <byte_off> <secs> <out.wav>

`banks`   lists the bank descriptor table in the program, the DATA.BIN record that holds each bank (matched
          by size) and checks the bank's sample table against the PS-ADPCM end flags in the record.
`wav`     decodes one sample of one bank to a mono 16-bit WAV (write it under build/: it is game data).
`voices`  lists the keyed-on SPU2 voices in a PCSX2 save's SPU2.bin member (extract it first, e.g. with
          host python3 `zipfile`) and maps each start address to a bank and sample.
`streams` finds the SPU2 stream rings (music, voice) in the stream records and prints the disc offsets.
`streamwav` decodes `secs` seconds of a music record (stereo, 0x200-byte L/R block interleave, sound.md §5)
          from byte offset `byte_off` to a 16-bit stereo WAV (write it under build/: it is game data).

Facts only: every constant here is documented, with how it was found, in docs/specs/sound.md.
"""
import os
import struct
import sys
import wave

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "re"))
from t4re import image  # noqa: E402

SECTOR = 2048
DATA_BIN_LBA = 401            # docs/formats/data_bin.md
INDEX = 0x00313390            # DATA.BIN index: 1,121 records of 16 bytes
INDEX_COUNT = 1121
BANK_TABLE = 0x0031B190       # bank descriptors, 16 bytes each
BANK_COUNT = 55
SPU_RAM_OFF = 0x10004         # sound RAM inside a PCSX2 SPU2.bin member
SPU_RAM_SIZE = 0x200000
VOICE_BASE = (0x210214, 0x2121D4)  # voice records of core 0 and core 1 in SPU2.bin
VOICE_SIZE = 0x108
STREAM_RECORDS = (4, 276, 277, 278)

FILTERS = ((0, 0), (60, 0), (115, -52), (98, -55), (122, -60))


def records(prog):
    out = []
    for i in range(INDEX_COUNT):
        lba, size, _check, _lo, hi = struct.unpack("<IIIHH", prog.bytes_at(INDEX + 16 * i, 16))
        out.append((lba, size, hi))
    return out


def read_record(iso, recs, n):
    lba, size, hi = recs[n]
    if hi != 0xFFFF:
        raise ValueError("record %d is not stored raw" % n)
    with open(iso, "rb") as f:
        f.seek((DATA_BIN_LBA + lba) * SECTOR)
        return f.read(size)


def banks(prog):
    out = []
    for i in range(BANK_COUNT):
        ptr, size, kind, first, count = struct.unpack("<IIHHI", prog.bytes_at(BANK_TABLE + 16 * i, 16))
        samples = [struct.unpack("<IHBB", prog.bytes_at(ptr + 8 * k, 8)) for k in range(count)]
        out.append(dict(index=i, table=ptr, size=size, kind=kind, first=first, samples=samples))
    return out


def bank_records(recs, size):
    return [n for n, (_lba, s, hi) in enumerate(recs) if size and s == size and hi == 0xFFFF]


def ends_before_next(data, b):
    """How many samples end (end flag in one of the two frames before the next sample's start)."""
    offs = [e[0] for e in b["samples"]] + [b["size"]]
    return sum(1 for k in range(len(b["samples"])) if any(
        offs[k + 1] - d >= offs[k] and data[offs[k + 1] - d + 1] & 1 for d in (16, 32)))


def pick_record(iso, recs, b):
    """The bank's record: among the raw records of the bank's size, the first whose data fits the sample table
    best (sizes are not unique: bank 51's 0x10000 matches four unrelated records). Returns (record, data)."""
    best = None
    for n in bank_records(recs, b["size"]):
        data = read_record(iso, recs, n)
        score = ends_before_next(data, b)
        if best is None or score > best[0]:
            best = (score, n, data)
    return (best[1], best[2]) if best else (None, None)


def decode(data, off, nframes=None):
    """PS-ADPCM from `off`: up to and including the first frame with the end flag, or `nframes` frames
    (streams have no end flag, sound.md §5.1). Returns (pcm, frames, flags)."""
    pcm, h1, h2, a, flags = [], 0, 0, off, 0
    while a + 16 <= len(data):
        head, flags = data[a], data[a + 1]
        shift, f = head & 15, head >> 4
        k0, k1 = FILTERS[f] if f < 5 else (0, 0)
        for i in range(28):
            nib = (data[a + 2 + i // 2] >> (4 * (i & 1))) & 15
            s = ((nib - 16 if nib >= 8 else nib) << 12) >> shift if shift <= 12 else 0
            s += (h1 * k0 + h2 * k1 + 32) >> 6
            s = max(-32768, min(32767, s))
            pcm.append(s)
            h2, h1 = h1, s
        a += 16
        if flags & 1:
            break
        if nframes is not None and len(pcm) // 28 >= nframes:
            break
    return pcm, (a - off) // 16, flags


def rate(pitch):
    return round(pitch * 48000 / 4096)


def cmd_banks(iso):
    prog, _ = image.load(iso)
    recs = records(prog)
    for b in banks(prog):
        rs = bank_records(recs, b["size"])
        check = ""
        if rs and b["samples"]:
            n, data = pick_record(iso, recs, b)
            ends = ends_before_next(data, b)
            check = "  record %d:" % n
            loops = sum(1 for s in b["samples"] if decode(data, s[0])[2] & 2)
            check += " end flag before next: %d/%d, looping: %d" % (ends, len(b["samples"]), loops)
        rates = sorted({rate(s[1]) for s in b["samples"]})
        print("bank %2d kind %d first %3d count %3d size %#8x table %#x records %s rates %s%s" % (
            b["index"], b["kind"], b["first"], len(b["samples"]), b["size"], b["table"], rs or "-", rates, check))


def cmd_wav(iso, bank, sample, out):
    prog, _ = image.load(iso)
    recs = records(prog)
    b = banks(prog)[bank]
    n, data = pick_record(iso, recs, b)
    if n is None:
        sys.exit("bank %d has no record" % bank)
    off, pitch, b2, b3 = b["samples"][sample]
    pcm, frames, flags = decode(data, off)
    with wave.open(out, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate(pitch))
        w.writeframes(struct.pack("<%dh" % len(pcm), *pcm))
    print("bank %d (record %d) sample %d: offset %#x, pitch %#x = %d Hz, %d frames, %d samples (%.2f s), "
          "last flags %d, bytes 6/7 = %d/%d -> %s" % (bank, n, sample, off, pitch, rate(pitch), frames,
                                                     len(pcm), len(pcm) / rate(pitch), flags, b2, b3, out))


def voices(spu):
    out = []
    for core in (0, 1):
        for v in range(24):
            w = struct.unpack_from("<16I", spu, VOICE_BASE[core] + VOICE_SIZE * v)
            out.append(dict(voice=24 * core + v, level=w[9], phase=w[10], pitch=w[11], sa=w[12], lsa=w[13],
                            na=w[14]))
    return out


def cmd_voices(iso, spu_path):
    prog, _ = image.load(iso)
    recs = records(prog)
    spu = open(spu_path, "rb").read()
    ram = spu[SPU_RAM_OFF:SPU_RAM_OFF + SPU_RAM_SIZE]
    # where each bank sits in sound RAM: search 64 bytes taken from inside its first sample
    placed = []
    for b in banks(prog):
        n, data = pick_record(iso, recs, b)
        if n is None:
            continue
        rs = [n]
        probe = data[0x40:0x80]
        at = ram.find(probe)
        if at >= 0 and ram[at - 0x40:at + 0x400 - 0x40] == data[:0x400]:
            placed.append((at - 0x40, b, rs))
            print("bank %2d (records %s) loaded at sound RAM byte %#x" % (b["index"], rs, at - 0x40))
    for v in voices(spu):
        if v["phase"] == 0:
            continue
        sa = 2 * v["sa"]
        where = "-"
        for base, b, rs in placed:
            if base <= sa < base + b["size"]:
                rel = sa - base
                hit = [k for k, s in enumerate(b["samples"]) if s[0] == rel]
                where = "bank %d +%#x sample %s" % (b["index"], rel, hit[0] if hit else "?")
        print("v%02d level %#06x phase %d pitch %#06x (%5d Hz) SA %#07x LSA %#07x NA %#07x  %s" % (
            v["voice"], v["level"], v["phase"], v["pitch"], rate(v["pitch"]), v["sa"], v["lsa"], v["na"], where))


def cmd_streams(iso, spu_path):
    prog, _ = image.load(iso)
    recs = records(prog)
    spu = open(spu_path, "rb").read()
    ram = spu[SPU_RAM_OFF:SPU_RAM_OFF + SPU_RAM_SIZE]
    datas = {n: read_record(iso, recs, n) for n in STREAM_RECORDS}
    for v in voices(spu):
        if v["phase"] == 0 or v["pitch"] not in (0x759, 0xEB2):
            continue
        base = 2 * v["sa"]
        for a in range(base, base + 0x400, 0x80):
            hit = "-"
            for n, d in datas.items():
                i = d.find(ram[a:a + 0x40])
                if i >= 0:
                    hit = "record %d offset %#x" % (n, i)
                    break
            print("v%02d ring byte %#07x -> %s" % (v["voice"], a, hit))


def cmd_streamwav(iso, rec, off, secs, out):
    """Music records: stereo PS-ADPCM as 0x200-byte blocks alternating L, R (sound.md §5.2). Each
    channel is one continuous encode split into blocks, so the ADPCM history runs across blocks."""
    prog, _ = image.load(iso)
    recs = records(prog)
    data = read_record(iso, recs, rec)
    if data is None:
        sys.exit("record %d not found" % rec)
    hz = rate(0xEB2)  # 44,086 Hz: the pitch v40/v41 play the music rings at (sound.md §5.2)
    nframes = int(secs * hz) // 28 + 2
    chans = []
    for c in (0, 1):
        # stitch this channel's blocks into one buffer so decode() runs the history across them
        buf = bytearray()
        a = off + 0x200 * c
        while len(buf) < nframes * 16 and a + 0x200 <= len(data):
            buf += data[a:a + 0x200]
            a += 0x400
        pcm, _, _ = decode(bytes(buf), 0, nframes)
        chans.append(pcm)
    n = min(len(chans[0]), len(chans[1]))
    inter = [s for pair in zip(chans[0][:n], chans[1][:n]) for s in pair]
    with wave.open(out, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(hz)
        w.writeframes(struct.pack("<%dh" % len(inter), *inter))
    print("record %d from %#x: %.2f s stereo at %d Hz -> %s" % (rec, off, n / hz, hz, out))


def main(argv):
    if len(argv) < 3:
        sys.exit(__doc__)
    cmd, iso = argv[1], argv[2]
    if cmd == "banks":
        cmd_banks(iso)
    elif cmd == "wav" and len(argv) == 6:
        cmd_wav(iso, int(argv[3], 0), int(argv[4], 0), argv[5])
    elif cmd == "voices" and len(argv) == 4:
        cmd_voices(iso, argv[3])
    elif cmd == "streams" and len(argv) == 4:
        cmd_streams(iso, argv[3])
    elif cmd == "streamwav" and len(argv) == 7:
        cmd_streamwav(iso, int(argv[3], 0), int(argv[4], 0), float(argv[5]), argv[6])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv)
