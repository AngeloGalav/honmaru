#!/usr/bin/env python3
"""Parse a PCSX2 .gs frame dump (uncompressed, after zstd -d).

Layout (PCSX2 GSDump.cpp / GSDump.h):
  u32 0xFFFFFFFF | u32 header_size | GSDumpHeader(36) | serial | screenshot RGBA
  | GS freeze state (state_size) | GSPrivRegSet (0x2000)
  then records:
    0: u8 path, u32 size, data        (memory -> GS transfer, i.e. HOST upload)
    2: u32 size                       (PATH3 FIFO read marker, no data)
    3: GSPrivRegSet (0x2000), u8 1, u8 field   (VSync)

Usage: gsdump.py <file.gs> [command]
  info      header, freeze prefix hexdump, record summary
  records   every record with offset
  transfers dump each transfer payload to build/.../xfer_NNNN.bin
"""
import struct
import sys

GSREG_NAMES = {
    0x00: 'PRIM', 0x01: 'RGBAQ', 0x02: 'ST', 0x03: 'UV', 0x04: 'XYZF2', 0x05: 'XYZ2',
    0x06: 'TEX0_1', 0x07: 'TEX0_2', 0x08: 'CLAMP_1', 0x09: 'CLAMP_2', 0x0A: 'FOG',
    0x0C: 'XYZF3', 0x0D: 'XYZ3', 0x14: 'TEX1_1', 0x15: 'TEX1_2', 0x16: 'TEX2_1',
    0x17: 'TEX2_2', 0x18: 'XYOFFSET_1', 0x19: 'XYOFFSET_2', 0x1A: 'PRMODECONT',
    0x1B: 'PRMODE', 0x1C: 'TEXCLUT', 0x22: 'SCANMSK', 0x34: 'MIPTBP1_1', 0x35: 'MIPTBP1_2',
    0x36: 'MIPTBP2_1', 0x37: 'MIPTBP2_2', 0x3B: 'TEXA', 0x3D: 'FOGCOL', 0x3F: 'TEXFLUSH',
    0x40: 'SCISSOR_1', 0x41: 'SCISSOR_2', 0x42: 'ALPHA_1', 0x43: 'ALPHA_2', 0x44: 'DIMX',
    0x45: 'DTHE', 0x46: 'COLCLAMP', 0x47: 'TEST_1', 0x48: 'TEST_2', 0x49: 'PABE',
    0x4A: 'FBA_1', 0x4B: 'FBA_2', 0x4C: 'FRAME_1', 0x4D: 'FRAME_2', 0x4E: 'ZBUF_1',
    0x4F: 'ZBUF_2', 0x50: 'BITBLTBUF', 0x51: 'TRXPOS', 0x52: 'TRXREG', 0x53: 'TRXDIR',
    0x54: 'HWREG', 0x60: 'SIGNAL', 0x61: 'FINISH', 0x62: 'LABEL',
}


def parse(path):
    data = open(path, 'rb').read()
    off = 0
    (fake,) = struct.unpack_from('<I', data, off); off += 4
    (hdr_size,) = struct.unpack_from('<I', data, off); off += 4
    (ver, state_size, ser_off, ser_size, crc, sw, sh, ss_off, ss_size) = struct.unpack_from('<9I', data, off)
    off += 36
    serial = data[off + ser_off - 36: off + ser_off - 36 + ser_size].decode()
    hdr_end = 8 + hdr_size
    freeze_off = hdr_end
    regs_off = freeze_off + state_size
    return dict(data=data, ver=ver, state_size=state_size, crc=crc, serial=serial,
                sw=sw, sh=sh, freeze_off=freeze_off, regs_off=regs_off,
                stream_off=regs_off + 0x2000)


def records(d):
    data = d['data']
    off = d['stream_off']
    n = len(data)
    out = []
    while off < n:
        tag = data[off]; off += 1
        if tag == 0:
            idx = data[off]; off += 1
            (size,) = struct.unpack_from('<I', data, off); off += 4
            out.append((off - 6, 'xfer', idx, size, off))
            off += size
        elif tag == 2:
            (size,) = struct.unpack_from('<I', data, off); off += 4
            out.append((off - 5, 'fifo', None, size, None))
        elif tag == 3:
            field = data[off + 0x2000 + 1]
            out.append((off - 1, 'vsync', None, field, off))
            off += 0x2000 + 2
        else:
            out.append((off - 1, 'BAD', tag, None, None))
            return out
    return out


def decode_tex0(v):
    return dict(TBP0=v & 0x3FFF, TBW=(v >> 14) & 0x3F, PSM=(v >> 20) & 0x3F,
                TW=(v >> 26) & 0xF, TH=(v >> 30) & 0xF, TCC=(v >> 34) & 1,
                TFX=(v >> 35) & 3, CBP=(v >> 37) & 0x3FFF, CPSM=(v >> 51) & 0xF,
                CSM=(v >> 55) & 1, CSA=(v >> 56) & 0x1F, CLD=(v >> 61) & 7)


def decode_tex2(v):
    return dict(PSM=(v >> 20) & 0x3F, CBP=(v >> 37) & 0x3FFF, CPSM=(v >> 51) & 0xF,
                CSM=(v >> 55) & 1, CSA=(v >> 56) & 0x1F, CLD=(v >> 61) & 7)


def decode_frame(v):
    return dict(FBP=v & 0x1FF, FBW=(v >> 16) & 0x3F, PSM=(v >> 24) & 0x3F,
                FBMSK=(v >> 32) & 0xFFFFFFFF)


def decode_zbuf(v):
    return dict(ZBP=v & 0x1FF, PSM=(v >> 24) & 0x3F, ZMSK=(v >> 30) & 1)


def decode_bitbltbuf(v):
    return dict(SBP=v & 0x3FFF, SBW=(v >> 16) & 0x3F, SPSM=(v >> 24) & 0x3F,
                DBP=(v >> 32) & 0x3FFF, DBW=(v >> 48) & 0x3F, DPSM=(v >> 56) & 0x3F)


def decode_trxpos(v):
    return dict(SSAX=v & 0x7FF, SSAY=(v >> 16) & 0x7FF, DSAX=(v >> 32) & 0x7FF,
                DSAY=(v >> 48) & 0x7FF)


def decode_trxreg(v):
    return dict(RRW=v & 0xFFF, RRH=(v >> 32) & 0xFFF)


def decode_test(v):
    return dict(ATE=v & 1, ATST=(v >> 1) & 7, AREF=(v >> 4) & 0xFF,
                AFAIL=(v >> 12) & 3, DATE=(v >> 14) & 1, DATM=(v >> 15) & 1,
                ZTE=(v >> 16) & 1, ZTST=(v >> 17) & 3)


def decode_scissor(v):
    return dict(SCAX0=v & 0x7FF, SCAX1=(v >> 16) & 0x7FF, SCAY0=(v >> 32) & 0x7FF,
                SCAY1=(v >> 48) & 0x7FF)


def decode_texclut(v):
    return dict(CBW=v & 0x3F, COU=(v >> 6) & 0x3F, COV=(v >> 12) & 0x3FF)


# A save-state GS.bin block is: u32 version, register prefix, 4 MB VRAM, register
# suffix (0x54 bytes). Verified 2026-12-03: VRAM starts at 0x1A9 — uploads land at
# DBP*256 exactly from there (see vram.py).
GSBIN_VRAM_OFF = 0x1A9


def gsbin_vram(gs_bytes):
    """Return the 4 MB VRAM image from a save-state GS.bin block."""
    return gs_bytes[GSBIN_VRAM_OFF:GSBIN_VRAM_OFF + 0x400000]


def freeze_regs(data, freeze_off):
    """Decode the GS freeze register prefix (GSState::Freeze order)."""
    off = freeze_off
    (ver,) = struct.unpack_from('<I', data, off); off += 4
    order = ['PRIM', 'PRMODECONT', 'TEXCLUT', 'SCANMSK', 'TEXA', 'FOGCOL', 'DIMX',
             'DTHE', 'COLCLAMP', 'PABE', 'BITBLTBUF', 'TRXDIR', 'TRXPOS', 'TRXREG', 'TRXREG_OBS']
    regs = {}
    for name in order:
        (v,) = struct.unpack_from('<Q', data, off); off += 8
        regs[name] = v
    for ctx in (1, 2):
        for name in ['XYOFFSET', 'TEX0', 'TEX1', 'CLAMP', 'MIPTBP1', 'MIPTBP2',
                     'SCISSOR', 'ALPHA', 'TEST', 'FBA', 'FRAME', 'ZBUF']:
            (v,) = struct.unpack_from('<Q', data, off); off += 8
            regs[f'{name}_{ctx}'] = v
    return ver, regs


def print_freeze(path):
    d = parse(path)
    ver, r = freeze_regs(d['data'], d['freeze_off'])
    print(f'freeze version {ver}')
    t1 = decode_tex0(r['TEX0_1']); t2 = decode_tex0(r['TEX0_2'])
    for n, t in (('TEX0_1', t1), ('TEX0_2', t2)):
        print(f"{n}: TBP0={t['TBP0']:#x}(+{t['TBP0']*256:#x}) TBW={t['TBW']} PSM={t['PSM']} "
              f"{1 << t['TW']}x{1 << t['TH']} TFX={t['TFX']} CBP={t['CBP']:#x}(+{t['CBP']*256:#x}) "
              f"CPSM={t['CPSM']} CSA={t['CSA']} CLD={t['CLD']}")
    for n in ('TEX2_1', 'TEX2_2'):
        if n in r:
            t = decode_tex2(r[n])
            print(f"{n}: PSM={t['PSM']} CBP={t['CBP']:#x}(+{t['CBP']*256:#x}) CPSM={t['CPSM']}")
    for n in ('FRAME_1', 'FRAME_2'):
        f = decode_frame(r[n])
        print(f"{n}: FBP={f['FBP']:#x}(+{f['FBP']*256:#x}) FBW={f['FBW']} PSM={f['PSM']}")
    for n in ('ZBUF_1', 'ZBUF_2'):
        z = decode_zbuf(r[n])
        print(f"{n}: ZBP={z['ZBP']:#x}(+{z['ZBP']*256:#x}) PSM={z['PSM']}")
    b = decode_bitbltbuf(r['BITBLTBUF'])
    p = decode_trxpos(r['TRXPOS'])
    g = decode_trxreg(r['TRXREG'])
    print(f"BITBLTBUF: SBP={b['SBP']:#x} SBW={b['SBW']} SPSM={b['SPSM']} "
          f"DBP={b['DBP']:#x} DBW={b['DBW']} DPSM={b['DPSM']}")
    print(f"TRXPOS: src=({p['SSAX']},{p['SSAY']}) dst=({p['DSAX']},{p['DSAY']}) "
          f"TRXREG={g['RRW']}x{g['RRH']} TRXDIR={r['TRXDIR'] & 3}")
    tc = decode_texclut(r['TEXCLUT'])
    print(f"TEXCLUT: CBW={tc['CBW']} COU={tc['COU']} COV={tc['COV']}")
    for n in ('TEST_1', 'TEST_2'):
        t = decode_test(r[n])
        print(f"{n}: ATE={t['ATE']} ATST={t['ATST']} AREF={t['AREF']} ZTE={t['ZTE']} ZTST={t['ZTST']}")


AD_NAMES = {0x50: 'BITBLTBUF', 0x51: 'TRXPOS', 0x52: 'TRXREG', 0x53: 'TRXDIR',
            0x1C: 'TEXCLUT', 0x3B: 'TEXA', 0x06: 'TEX0_1', 0x07: 'TEX0_2'}


def uploads(d):
    """Walk the record stream, track A_D register state, and list HOST image uploads."""
    data = d['data']
    state = {}
    out = []
    for r in records(d):
        if r[1] != 'xfer':
            continue
        off, size = r[4], r[3]
        end = off + size
        w0, w1 = struct.unpack_from('<2I', data, off)
        nloop = w0 & 0x7FFF
        flg = (w1 >> 26) & 3
        nreg = (w1 >> 28) & 0xF or 16
        if flg in (2, 3):
            out.append(('image', off + 16, size - 16, dict(state)))
            continue
        regs = struct.unpack_from('<Q', data, off + 8)[0]
        reglist = [(regs >> (4 * i)) & 0xF for i in range(nreg)]
        p = off + 16
        for _ in range(nloop):
            for reg in reglist:
                if p + 8 > len(data):  # truncated packet at end of dump
                    return out
                val = struct.unpack_from('<Q', data, p)[0]
                p += 16
                if reg == 0x0E:  # A_D packed: DATA u64 at byte 0, ADDR u8 at byte 8
                    addr = data[p - 16 + 8]
                    state[addr] = val
    return out


def main():
    path = sys.argv[1]
    cmd = sys.argv[2] if len(sys.argv) > 2 else 'info'
    d = parse(path)
    if cmd == 'regs':
        print_freeze(path)
        return
    if cmd == 'uploads':
        for _, off, size, st in uploads(d):
            bb = st.get(0x50, 0)
            b = decode_bitbltbuf(bb)
            tp = decode_trxpos(st.get(0x51, 0))
            tr = decode_trxreg(st.get(0x52, 0))
            print(f'@{off:#x} size={size:#x} SBP={b["SBP"]:#x} SBW={b["SBW"]} SPSM={b["SPSM"]} '
                  f'DBP={b["DBP"]:#x}(+{b["DBP"]*16:#x}) DBW={b["DBW"]} DPSM={b["DPSM"]} '
                  f'{tr["RRW"]}x{tr["RRH"]}')
    if cmd == 'info':
        print(f"serial={d['serial']} crc={d['crc']:08x} state_version={d['ver']} "
              f"state_size={d['state_size']:#x} screen={d['sw']}x{d['sh']}")
        print(f"freeze@{d['freeze_off']:#x} regs@{d['regs_off']:#x} stream@{d['stream_off']:#x}")
        rs = records(d)
        nx = sum(1 for r in rs if r[1] == 'xfer')
        nv = sum(1 for r in rs if r[1] == 'vsync')
        tot = sum(r[3] for r in rs if r[1] == 'xfer')
        print(f"records={len(rs)} transfers={nx} ({tot} bytes) vsyncs={nv}")
        for r in rs:
            if r[1] == 'xfer':
                print(f"  @{r[0]:#09x} xfer path={r[2]} size={r[3]}")
            elif r[1] == 'vsync':
                print(f"  @{r[0]:#09x} vsync field={r[3]}")
            else:
                print(f"  @{r[0]:#09x} fifo size={r[3]}")
    elif cmd == 'freeze':
        pre = d['data'][d['freeze_off']:d['freeze_off'] + d['state_size'] - 0x400000]
        for i in range(0, len(pre), 16):
            row = pre[i:i + 16]
            print(f'{i:04x}', ' '.join(f'{b:02x}' for b in row))
    elif cmd == 'privregs':
        r = d['data'][d['regs_off']:d['regs_off'] + 0x2000]
        def u64(o): return struct.unpack_from('<Q', r, o)[0]
        names = [(0x00, 'PMODE'), (0x10, 'SMODE1'), (0x20, 'SMODE2'), (0x60, 'SYNCV'),
                 (0x70, 'DISPFB1'), (0x80, 'DISPLAY1'), (0x90, 'DISPFB2'), (0xa0, 'DISPLAY2'),
                 (0xb0, 'EXTBUF'), (0xc0, 'EXTDATA'), (0xe0, 'BGCOLOR'),
                 (0x1000, 'CSR'), (0x1010, 'IMR'), (0x1040, 'BUSDIR'), (0x1070, 'SIGLBLID')]
        for o, n in names:
            print(f'{n:10s} {u64(o):#018x}')
    elif cmd == 'transfers':
        import os
        outdir = os.path.dirname(path) or '.'
        i = 0
        for r in records(d):
            if r[1] == 'xfer':
                i += 1
                fn = f'{outdir}/xfer_{i:04d}.bin'
                open(fn, 'wb').write(d['data'][r[4]:r[4] + r[3]])
                print(f'{fn} path={r[2]} size={r[3]}')


if __name__ == '__main__':
    main()
