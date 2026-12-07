#!/usr/bin/env python3
"""VU1 micro-mode toolkit: disassembler, interpreter, VIF1 unpacker and GIF (PATH1) reader.

A research tool for the J5 renderer specs (docs/specs/stage_vertex_pipeline.md,
docs/specs/character_render.md). It reads microcode and data from a PCSX2 save state's
vu1MicroMem.bin / vu1Memory.bin or from VIF streams found in EE RAM; it contains no program code.

Model (written from the public VU architecture, not from any emulator's source):
- VF registers hold raw 32-bit words, so FTOI/ITOF/MTIR and stores see integer bits.
- Float arithmetic is IEEE single computed exactly then rounded toward zero, denormals flushed,
  overflow clamped to +/-max (the VU has no inf/NaN). EFU results (ERLENG, EATAN*) are computed
  in double, so they may differ from the hardware in the last bits.
- Timing: one instruction pair per cycle; FMAC and lower-pipe vector writes are ready 4 cycles
  after issue and readers stall on them (interlock). MAC and clip flags become visible 4 cycles
  after the op that set them; DIV writes Q 7 cycles after issue, EFU ops write P after their
  latency; WAITQ/WAITP stall. Branches have one delay slot; the E bit ends after the next pair.

Usage:
    vu1.py disasm <vu1MicroMem.bin> [start_hex [end_hex]]
"""
import math
import struct
import sys

MAXF = struct.unpack('<f', struct.pack('<I', 0x7F7FFFFF))[0]
FIELDS = 'xyzw'


def bits_to_f(b):
    e = (b >> 23) & 0xFF
    if e == 0:
        return -0.0 if b >> 31 else 0.0
    if e == 0xFF:  # the VU treats exponent 255 as a normal number; clamp
        return -MAXF if b >> 31 else MAXF
    return struct.unpack('<f', struct.pack('<I', b))[0]


def f_to_bits(x):
    """Round toward zero to single precision; flush denormals; clamp overflow."""
    if x != x:
        x = MAXF
    if x == 0.0:
        return 0x80000000 if math.copysign(1.0, x) < 0 else 0
    if abs(x) >= MAXF:
        return 0xFF7FFFFF if x < 0 else 0x7F7FFFFF
    try:
        b = struct.unpack('<I', struct.pack('<f', x))[0]
    except OverflowError:
        return 0xFF7FFFFF if x < 0 else 0x7F7FFFFF
    if (b & 0x7F800000) == 0x7F800000:
        return 0xFF7FFFFF if x < 0 else 0x7F7FFFFF
    if abs(struct.unpack('<f', struct.pack('<I', b))[0]) > abs(x):
        b -= 1  # one ulp toward zero (same sign, smaller magnitude)
    if (b & 0x7F800000) == 0:
        return b & 0x80000000
    return b


def rtz(x):
    return bits_to_f(f_to_bits(x))


def s16(v):
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def sext(v, n):
    v &= (1 << n) - 1
    return v - (1 << n) if v >> (n - 1) else v


def dest_str(d):
    return ''.join(FIELDS[i] for i in range(4) if d >> (3 - i) & 1)


def dmask(d):
    return [bool(d >> (3 - i) & 1) for i in range(4)]


# ---------------------------------------------------------------- decoding

UPPER_BC = {0x00: 'add', 0x04: 'sub', 0x08: 'madd', 0x0C: 'msub', 0x10: 'max', 0x14: 'mini',
            0x18: 'mul'}
UPPER_MAIN = {0x1C: 'mulq', 0x1D: 'maxi', 0x1E: 'muli', 0x1F: 'minii', 0x20: 'addq', 0x21: 'maddq',
              0x22: 'addi', 0x23: 'maddi', 0x24: 'subq', 0x25: 'msubq', 0x26: 'subi',
              0x27: 'msubi', 0x28: 'add', 0x29: 'madd', 0x2A: 'mul', 0x2B: 'max', 0x2C: 'sub',
              0x2D: 'msub', 0x2E: 'opmsub', 0x2F: 'mini'}
UPPER_SP_BC = {0x00: 'adda', 0x04: 'suba', 0x08: 'madda', 0x0C: 'msuba', 0x18: 'mula'}
UPPER_SP = {0x10: 'itof0', 0x11: 'itof4', 0x12: 'itof12', 0x13: 'itof15', 0x14: 'ftoi0',
            0x15: 'ftoi4', 0x16: 'ftoi12', 0x17: 'ftoi15', 0x1C: 'mulaq', 0x1D: 'abs',
            0x1E: 'mulai', 0x1F: 'clip', 0x20: 'addaq', 0x21: 'maddaq', 0x22: 'addai',
            0x23: 'maddai', 0x24: 'subaq', 0x25: 'msubaq', 0x26: 'subai', 0x27: 'msubai',
            0x28: 'adda', 0x29: 'madda', 0x2A: 'mula', 0x2C: 'suba', 0x2D: 'msuba',
            0x2E: 'opmula', 0x2F: 'nop'}
LOWER_40 = {0x30: 'iadd', 0x31: 'isub', 0x32: 'iaddi', 0x34: 'iand', 0x35: 'ior'}
LOWER_40SP = {0x30: 'move', 0x31: 'mr32', 0x34: 'lqi', 0x35: 'sqi', 0x36: 'lqd', 0x37: 'sqd',
              0x38: 'div', 0x39: 'sqrt', 0x3A: 'rsqrt', 0x3B: 'waitq', 0x3C: 'mtir', 0x3D: 'mfir',
              0x3E: 'ilwr', 0x3F: 'iswr', 0x40: 'rnext', 0x41: 'rget', 0x42: 'rinit',
              0x43: 'rxor', 0x64: 'mfp', 0x68: 'xtop', 0x69: 'xitop', 0x6C: 'xgkick',
              0x70: 'esadd', 0x71: 'ersadd', 0x72: 'eleng', 0x73: 'erleng', 0x74: 'eatanxy',
              0x75: 'eatanxz', 0x76: 'esum', 0x78: 'esqrt', 0x79: 'ersqrt', 0x7A: 'ercpr',
              0x7B: 'waitp', 0x7C: 'esin', 0x7D: 'eatan', 0x7E: 'eexp'}
LOWER_OP = {0x00: 'lq', 0x01: 'sq', 0x04: 'ilw', 0x05: 'isw', 0x08: 'iaddiu', 0x09: 'isubiu',
            0x10: 'fceq', 0x11: 'fcset', 0x12: 'fcand', 0x13: 'fcor', 0x14: 'fseq', 0x15: 'fsset',
            0x16: 'fsand', 0x17: 'fsor', 0x18: 'fmeq', 0x1A: 'fmand', 0x1B: 'fmor', 0x1C: 'fcget',
            0x20: 'b', 0x21: 'bal', 0x24: 'jr', 0x25: 'jalr', 0x28: 'ibeq', 0x29: 'ibne',
            0x2C: 'ibltz', 0x2D: 'ibgtz', 0x2E: 'iblez', 0x2F: 'ibgez'}
EFU_LAT = {'esadd': 11, 'ersadd': 18, 'eleng': 18, 'erleng': 24, 'eatanxy': 54, 'eatanxz': 54,
           'esum': 12, 'esqrt': 12, 'ersqrt': 18, 'ercpr': 12, 'esin': 29, 'eatan': 54,
           'eexp': 44}


class Up:
    __slots__ = ('op', 'dest', 'ft', 'fs', 'fd', 'bc', 'kind', 'raw')


def dec_upper(w):
    u = Up()
    u.raw = w
    u.dest = (w >> 21) & 0xF
    u.ft = (w >> 16) & 0x1F
    u.fs = (w >> 11) & 0x1F
    u.fd = (w >> 6) & 0x1F
    u.bc = w & 3
    op = w & 0x3F
    if op >= 0x3C:
        sp = ((w >> 6) & 0x1F) << 2 | (w & 3)
        base = sp & ~3
        if base in UPPER_SP_BC and sp < 0x1C:
            u.op, u.kind = UPPER_SP_BC[base], 'acc_bc'
        else:
            u.op = UPPER_SP.get(sp, f'?up{sp:#x}')
            u.kind = 'acc' if u.op.endswith(('a', 'aq', 'ai')) or u.op in (
                'adda', 'suba', 'madda', 'msuba', 'mula', 'opmula') else 'sp'
            if u.op in ('mulaq', 'addaq', 'maddaq', 'subaq', 'msubaq'):
                u.kind = 'acc_q'
            elif u.op in ('mulai', 'addai', 'maddai', 'subai', 'msubai'):
                u.kind = 'acc_i'
            elif u.op in ('adda', 'suba', 'madda', 'msuba', 'mula', 'opmula'):
                u.kind = 'acc_v'
    else:
        base = op & ~3
        if op < 0x1C:
            u.op, u.kind = UPPER_BC[base], 'bc'
        else:
            u.op = UPPER_MAIN.get(op, f'?up{op:#x}')
            if u.op.endswith('q') and u.op != 'opmsub':
                u.kind = 'q'
            elif u.op in ('maxi', 'muli', 'minii', 'addi', 'maddi', 'subi', 'msubi'):
                u.kind = 'i'
            else:
                u.kind = 'v'
    return u


def fmt_upper(u):
    d = dest_str(u.dest)
    bc = FIELDS[u.bc]
    k, op = u.kind, u.op
    if op == 'nop':
        return 'nop'
    if k == 'bc':
        return f'{op}{bc}.{d} vf{u.fd:02d}, vf{u.fs:02d}, vf{u.ft:02d}{bc}'
    if k == 'acc_bc':
        return f'{op}{bc}.{d} ACC, vf{u.fs:02d}, vf{u.ft:02d}{bc}'
    if k == 'q':
        return f'{op}.{d} vf{u.fd:02d}, vf{u.fs:02d}, Q'
    if k == 'i':
        return f'{op}.{d} vf{u.fd:02d}, vf{u.fs:02d}, I'
    if k == 'v':
        return f'{op}.{d} vf{u.fd:02d}, vf{u.fs:02d}, vf{u.ft:02d}'
    if k == 'acc_q':
        return f'{op}.{d} ACC, vf{u.fs:02d}, Q'
    if k == 'acc_i':
        return f'{op}.{d} ACC, vf{u.fs:02d}, I'
    if k == 'acc_v':
        return f'{op}.{d} ACC, vf{u.fs:02d}, vf{u.ft:02d}'
    if op == 'clip':
        return f'clipw.xyz vf{u.fs:02d}, vf{u.ft:02d}w'
    return f'{op}.{d} vf{u.ft:02d}, vf{u.fs:02d}'


class Lo:
    __slots__ = ('op', 'dest', 'ft', 'fs', 'fd', 'imm11', 'imm15', 'imm5', 'imm24', 'imm12',
                 'fsf', 'ftf', 'raw')


def dec_lower(w):
    lo = Lo()
    lo.raw = w
    lo.dest = (w >> 21) & 0xF
    lo.ft = (w >> 16) & 0x1F
    lo.fs = (w >> 11) & 0x1F
    lo.fd = (w >> 6) & 0x1F
    lo.imm11 = sext(w, 11)
    lo.imm15 = ((w >> 10) & 0x7800) | (w & 0x7FF)
    lo.imm5 = sext(w >> 6, 5)
    lo.imm24 = w & 0xFFFFFF
    lo.imm12 = ((w >> 10) & 0x800) | (w & 0x7FF)
    lo.fsf = (w >> 21) & 3
    lo.ftf = (w >> 23) & 3
    top = w >> 25
    if top == 0x40:
        op = w & 0x3F
        if op >= 0x3C:
            sp = ((w >> 6) & 0x1F) << 2 | (w & 3)
            lo.op = LOWER_40SP.get(sp, f'?lo40sp{sp:#x}')
        else:
            lo.op = LOWER_40.get(op, f'?lo40{op:#x}')
    else:
        lo.op = LOWER_OP.get(top, f'?lo{top:#x}')
    return lo


def fmt_lower(lo, pc):
    op, d = lo.op, dest_str(lo.dest)
    t, s, dd = lo.ft, lo.fs, lo.fd
    if op in ('iadd', 'isub', 'iand', 'ior'):
        return f'{op} vi{dd:02d}, vi{s:02d}, vi{t:02d}'
    if op == 'iaddi':
        return f'iaddi vi{t:02d}, vi{s:02d}, {lo.imm5}'
    if op in ('iaddiu', 'isubiu'):
        return f'{op} vi{t:02d}, vi{s:02d}, {lo.imm15:#x}'
    if op == 'lq':
        return f'lq.{d} vf{t:02d}, {lo.imm11}(vi{s:02d})'
    if op == 'sq':
        return f'sq.{d} vf{s:02d}, {lo.imm11}(vi{t:02d})'
    if op == 'ilw':
        return f'ilw.{d} vi{t:02d}, {lo.imm11}(vi{s:02d})'
    if op == 'isw':
        return f'isw.{d} vi{t:02d}, {lo.imm11}(vi{s:02d})'
    if op in ('lqi', 'lqd'):
        return f'{op}.{d} vf{t:02d}, (vi{s:02d}{"++" if op == "lqi" else "--"})'
    if op in ('sqi', 'sqd'):
        return f'{op}.{d} vf{s:02d}, (vi{t:02d}{"++" if op == "sqi" else "--"})'
    if op in ('move', 'mr32'):
        return f'{op}.{d} vf{t:02d}, vf{s:02d}'
    if op in ('div', 'rsqrt'):
        return f'{op} Q, vf{s:02d}{FIELDS[lo.fsf]}, vf{t:02d}{FIELDS[lo.ftf]}'
    if op == 'sqrt':
        return f'sqrt Q, vf{t:02d}{FIELDS[lo.ftf]}'
    if op == 'mtir':
        return f'mtir vi{t:02d}, vf{s:02d}{FIELDS[lo.fsf]}'
    if op == 'mfir':
        return f'mfir.{d} vf{t:02d}, vi{s:02d}'
    if op == 'mfp':
        return f'mfp.{d} vf{t:02d}, P'
    if op in ('xtop', 'xitop'):
        return f'{op} vi{t:02d}'
    if op == 'xgkick':
        return f'xgkick vi{s:02d}'
    if op in EFU_LAT:
        return f'{op} P, vf{s:02d}' + (FIELDS[lo.fsf] if op in ('esin', 'eatan', 'eexp', 'esqrt',
                                                                 'ersqrt', 'ercpr') else '')
    if op in ('fcand', 'fcor', 'fceq', 'fcset'):
        return f'{op} vi01, {lo.imm24:#x}'
    if op in ('fmand', 'fmor', 'fmeq'):
        return f'{op} vi{t:02d}, vi{s:02d}'
    if op in ('fsand', 'fsor', 'fseq', 'fsset'):
        return f'{op} vi{t:02d}, {lo.imm12:#x}'
    if op == 'fcget':
        return f'fcget vi{t:02d}'
    if op in ('b', 'bal'):
        tgt = pc + 1 + lo.imm11
        return f'{op} ' + (f'vi{t:02d}, ' if op == 'bal' else '') + f'L_{tgt:04x}'
    if op in ('jr', 'jalr'):
        return f'{op} ' + (f'vi{t:02d}, ' if op == 'jalr' else '') + f'vi{s:02d}'
    if op in ('ibeq', 'ibne'):
        return f'{op} vi{t:02d}, vi{s:02d}, L_{pc + 1 + lo.imm11:04x}'
    if op in ('ibltz', 'ibgtz', 'iblez', 'ibgez'):
        return f'{op} vi{s:02d}, L_{pc + 1 + lo.imm11:04x}'
    if op in ('waitq', 'waitp'):
        return op
    if op == 'ilwr':
        return f'ilwr.{d} vi{t:02d}, (vi{s:02d})'
    if op == 'iswr':
        return f'iswr.{d} vi{t:02d}, (vi{s:02d})'
    return op


def disasm(micro, start=0, end=None):
    n = len(micro) // 8
    end = n if end is None else end
    words = struct.unpack_from(f'<{2 * n}I', micro)
    targets = set()
    for pc in range(n):
        lw, uw = words[2 * pc], words[2 * pc + 1]
        if not uw >> 31:
            lo = dec_lower(lw)
            if lo.op in ('b', 'bal', 'ibeq', 'ibne', 'ibltz', 'ibgtz', 'iblez', 'ibgez'):
                targets.add(pc + 1 + lo.imm11)
    out = []
    for pc in range(start, end):
        lw, uw = words[2 * pc], words[2 * pc + 1]
        if pc in targets:
            out.append(f'L_{pc:04x}:')
        up = fmt_upper(dec_upper(uw))
        flags = ''.join(c for c, b in (('I', 31), ('E', 30), ('M', 29), ('D', 28), ('T', 27))
                        if uw >> b & 1)
        if uw >> 31:
            lo = f'loi {bits_to_f(lw):g}'
        elif lw == 0x8000033C:
            lo = 'nop'
        else:
            lo = fmt_lower(dec_lower(lw), pc)
        out.append(f'  {pc:04x}  {uw:08x} {lw:08x}  {("[" + flags + "] ") if flags else ""}'
                   f'{up:<40s} {lo}')
    return out


# ---------------------------------------------------------------- interpreter


class VU1:
    MEMQ = 1024  # VU1 data memory, quadwords

    def __init__(self, micro, data=None):
        self.micro = micro
        n = len(micro) // 8
        w = struct.unpack_from(f'<{2 * n}I', micro)
        self.code = [(dec_upper(w[2 * i + 1]), w[2 * i], w[2 * i + 1]) for i in range(n)]
        self.lcache = {}
        self.mem = bytearray(data if data is not None else bytes(self.MEMQ * 16))
        self.vf = [[0, 0, 0, 0] for _ in range(32)]
        self.vf[0] = [0, 0, 0, 0x3F800000]
        self.vi = [0] * 16
        self.acc = [0, 0, 0, 0]
        self.i = 0.0
        self.q = 0.0
        self.p = 0.0
        self.cyc = 0
        self.ready = {}           # (reg, field) -> cycle
        self.mac_hist = [(-10, 0)]
        self.clip_ops = []        # (time, 6-bit judgement)
        self.clip_base = 0
        self.q_pend = None        # (time, value)
        self.p_pend = None
        self.top = 0
        self.tpc = 0
        self.kicks = []           # list of (addr, gif packet bytes parsed)
        self.trace = None

    # memory helpers
    def rq(self, a):
        a &= self.MEMQ - 1
        return list(struct.unpack_from('<4I', self.mem, a * 16))

    def wq(self, a, vals, d=0xF):
        a &= self.MEMQ - 1
        cur = self.rq(a)
        for k in range(4):
            if d >> (3 - k) & 1:
                cur[k] = vals[k] & 0xFFFFFFFF
        struct.pack_into('<4I', self.mem, a * 16, *cur)

    # flags
    def mac_at(self, c):
        v = 0
        for t, m in self.mac_hist:
            if t <= c:
                v = m
            else:
                break
        return v

    def clip_at(self, c):
        v = self.clip_base
        for t, j in self.clip_ops:
            if t <= c:
                v = ((v << 6) | j) & 0xFFFFFF
        return v

    def _settle(self):
        c = self.cyc
        keep = []
        for t, j in self.clip_ops:
            if t <= c - 8:
                self.clip_base = ((self.clip_base << 6) | j) & 0xFFFFFF
            else:
                keep.append((t, j))
        self.clip_ops = keep
        if len(self.mac_hist) > 16:
            self.mac_hist = self.mac_hist[-16:]
        if self.q_pend and self.q_pend[0] <= c:
            self.q = self.q_pend[1]
            self.q_pend = None
        if self.p_pend and self.p_pend[0] <= c:
            self.p = self.p_pend[1]
            self.p_pend = None

    def fv(self, r, k):
        return bits_to_f(self.vf[r][k])

    def need(self, regs):
        t = self.cyc
        for r, d in regs:
            if r == 0:
                continue
            for k in range(4):
                if d >> (3 - k) & 1:
                    t = max(t, self.ready.get((r, k), 0))
        if t > self.cyc:
            self.cyc = t
            self._settle()

    def wvf(self, r, vals, d, lat=4):
        if r == 0:
            return
        for k in range(4):
            if d >> (3 - k) & 1:
                self.vf[r][k] = vals[k] & 0xFFFFFFFF
                self.ready[(r, k)] = self.cyc + lat

    # upper execution: returns pending writes (applied after lower reads)
    def upper(self, u):
        op, k, d = u.op, u.kind, u.dest
        if op == 'nop':
            return None
        fs, ft = u.fs, u.ft
        a = [self.fv(fs, j) for j in range(4)]
        bcv = self.fv(ft, u.bc)
        if k in ('bc', 'acc_bc'):
            b = [bcv] * 4
        elif k in ('q', 'acc_q'):
            b = [self.q] * 4
        elif k in ('i', 'acc_i'):
            b = [self.i] * 4
        else:
            b = [self.fv(ft, j) for j in range(4)]
        base = op
        for suf in ('q', 'i'):
            if k in ('q', 'acc_q', 'i', 'acc_i') and base.endswith(suf):
                base = base[:-1]
        if base == 'minii':
            base = 'mini'
        accv = [bits_to_f(x) for x in self.acc]
        res = None
        to_acc = k.startswith('acc')
        setmac = True
        if base in ('add', 'adda'):
            res = [rtz(a[j] + b[j]) for j in range(4)]
        elif base in ('sub', 'suba'):
            res = [rtz(a[j] - b[j]) for j in range(4)]
        elif base in ('mul', 'mula'):
            res = [rtz(a[j] * b[j]) for j in range(4)]
        elif base in ('madd', 'madda'):
            res = [rtz(accv[j] + rtz(a[j] * b[j])) for j in range(4)]
        elif base in ('msub', 'msuba'):
            res = [rtz(accv[j] - rtz(a[j] * b[j])) for j in range(4)]
        elif base == 'max':
            res = [max(a[j], b[j]) for j in range(4)]
            setmac = False
        elif base == 'mini':
            res = [min(a[j], b[j]) for j in range(4)]
            setmac = False
        elif base == 'opmula':
            res = [rtz(a[1] * b[2]), rtz(a[2] * b[0]), rtz(a[0] * b[1]), 0.0]
            to_acc = True
        elif base == 'opmsub':
            res = [rtz(accv[0] - rtz(a[1] * b[2])), rtz(accv[1] - rtz(a[2] * b[0])),
                   rtz(accv[2] - rtz(a[0] * b[1])), 0.0]
        elif base == 'abs':
            res = [abs(x) for x in a]
            setmac = False
            return ('vf', ft, [f_to_bits(x) for x in res], d, False)
        elif base.startswith('ftoi'):
            sh = int(base[4:])
            out = []
            for x in a:
                v = x * (1 << sh)
                v = int(v)  # truncate toward zero
                v = max(-0x80000000, min(0x7FFFFFFF, v))
                out.append(v & 0xFFFFFFFF)
            return ('vf', ft, out, d, False)
        elif base.startswith('itof'):
            sh = int(base[4:])
            raw = self.vf[fs]
            out = [f_to_bits(sext(raw[j], 32) / (1 << sh)) for j in range(4)]
            return ('vf', ft, out, d, False)
        elif base == 'clip':
            w = abs(self.fv(ft, 3))
            j = 0
            for n_, x in enumerate(a[:3]):
                if x > w:
                    j |= 1 << (2 * n_)
                if x < -w:
                    j |= 1 << (2 * n_ + 1)
            return ('clip', j)
        else:
            raise NotImplementedError(op)
        bits = [f_to_bits(x) for x in res]
        mac = 0
        if setmac:
            for j in range(4):
                if d >> (3 - j) & 1:
                    if bits[j] & 0x7FFFFFFF == 0:
                        mac |= 1 << (3 - j)
                    if bits[j] >> 31:
                        mac |= 1 << (7 - j)
        if to_acc:
            return ('acc', None, bits, d, setmac, mac)
        return ('vf', u.fd, bits, d, setmac, mac)

    def upper_reads(self, u):
        if u.op == 'nop':
            return []
        r = [(u.fs, 0xF if u.kind not in ('sp',) else u.dest)]
        if u.kind in ('bc', 'acc_bc'):
            r.append((u.ft, 8 >> u.bc))
        elif u.kind in ('v', 'acc_v'):
            r.append((u.ft, 0xF))
        elif u.op == 'clip':
            r.append((u.ft, 1))
        return r

    def lower_reads(self, lo):
        op = lo.op
        if op in ('sq', 'sqi', 'sqd', 'move', 'mr32', 'mtir', 'esadd', 'ersadd', 'eleng',
                  'erleng', 'eatanxy', 'eatanxz', 'esum'):
            return [(lo.fs, 0xF)]
        if op in ('div', 'rsqrt'):
            return [(lo.fs, 8 >> lo.fsf), (lo.ft, 8 >> lo.ftf)]
        if op in ('sqrt',):
            return [(lo.ft, 8 >> lo.ftf)]
        if op in ('esin', 'eatan', 'eexp', 'esqrt', 'ersqrt', 'ercpr'):
            return [(lo.fs, 8 >> lo.fsf)]
        return []

    def run(self, pc, max_pairs=2_000_000):
        end_after = False
        delay_target = None
        npairs = 0
        while True:
            npairs += 1
            if npairs > max_pairs:
                raise RuntimeError('VU1 runaway')
            u, lw, uw = self.code[pc]
            ibit = uw >> 31
            lo = None
            if not ibit:
                lo = self.lcache.get(pc)
                if lo is None:
                    lo = self.lcache[pc] = dec_lower(lw)
            # stalls
            self._settle()
            reads = self.upper_reads(u) + (self.lower_reads(lo) if lo else [])
            self.need(reads)
            if lo is not None and lo.op == 'waitq' and self.q_pend:
                self.cyc = max(self.cyc, self.q_pend[0])
                self._settle()
            if lo is not None and lo.op == 'waitp' and self.p_pend:
                self.cyc = max(self.cyc, self.p_pend[0])
                self._settle()
            if lo is not None and lo.op in ('div', 'sqrt', 'rsqrt') and self.q_pend:
                self.cyc = max(self.cyc, self.q_pend[0])
                self._settle()
            if lo is not None and lo.op in EFU_LAT and self.p_pend:
                self.cyc = max(self.cyc, self.p_pend[0])
                self._settle()
            if self.trace:
                self.trace(self, pc, u, lo)
            upw = self.upper(u)
            next_pc = pc + 1
            branch = None
            if lo is not None:
                branch = self.lower(lo, pc)
            elif ibit:
                pass
            if upw:
                if upw[0] == 'clip':
                    self.clip_ops.append((self.cyc + 4, upw[1]))
                elif upw[0] == 'acc':
                    _, _, bits, d, setmac, mac = upw
                    for j in range(4):
                        if d >> (3 - j) & 1:
                            self.acc[j] = bits[j]
                    if setmac:
                        self.mac_hist.append((self.cyc + 4, mac))
                else:
                    if len(upw) == 6:
                        _, r, bits, d, setmac, mac = upw
                        if setmac:
                            self.mac_hist.append((self.cyc + 4, mac))
                    else:
                        _, r, bits, d, _ = upw
                    self.wvf(r, bits, d)
            if ibit:
                self.i = bits_to_f(lw)
            self.cyc += 1
            if end_after:
                self.tpc = next_pc if delay_target is None else delay_target
                return
            if uw >> 30 & 1:
                end_after = True
            if delay_target is not None:
                next_pc = delay_target
                delay_target = None
            if branch is not None:
                delay_target = branch
            pc = next_pc

    def lower(self, lo, pc):
        op = lo.op
        vi = self.vi
        t, s, d = lo.ft, lo.fs, lo.fd

        def wvi(r, v):
            if r:
                vi[r] = v & 0xFFFF

        if op == 'nop' or op == 'waitq' or op == 'waitp':
            return None
        if op == 'iadd':
            wvi(d, vi[s] + vi[t])
        elif op == 'isub':
            wvi(d, vi[s] - vi[t])
        elif op == 'iand':
            wvi(d, vi[s] & vi[t])
        elif op == 'ior':
            wvi(d, vi[s] | vi[t])
        elif op == 'iaddi':
            wvi(t, vi[s] + lo.imm5)
        elif op == 'iaddiu':
            wvi(t, vi[s] + lo.imm15)
        elif op == 'isubiu':
            wvi(t, vi[s] - lo.imm15)
        elif op == 'lq':
            self.wvf(t, self.rq(vi[s] + lo.imm11), lo.dest)
        elif op == 'sq':
            self.wq(vi[t] + lo.imm11, self.vf[s], lo.dest)
        elif op == 'lqi':
            self.wvf(t, self.rq(vi[s]), lo.dest)
            wvi(s, vi[s] + 1)
        elif op == 'lqd':
            wvi(s, vi[s] - 1)
            self.wvf(t, self.rq(vi[s]), lo.dest)
        elif op == 'sqi':
            self.wq(vi[t], self.vf[s], lo.dest)
            wvi(t, vi[t] + 1)
        elif op == 'sqd':
            wvi(t, vi[t] - 1)
            self.wq(vi[t], self.vf[s], lo.dest)
        elif op == 'ilw':
            q = self.rq(vi[s] + lo.imm11)
            k = [j for j in range(4) if lo.dest >> (3 - j) & 1][0]
            wvi(t, q[k])
        elif op == 'isw':
            self.wq(vi[s] + lo.imm11, [vi[t]] * 4, lo.dest)
        elif op == 'ilwr':
            q = self.rq(vi[s])
            k = [j for j in range(4) if lo.dest >> (3 - j) & 1][0]
            wvi(t, q[k])
        elif op == 'iswr':
            self.wq(vi[s], [vi[t]] * 4, lo.dest)
        elif op == 'move':
            self.wvf(t, list(self.vf[s]), lo.dest)
        elif op == 'mr32':
            v = self.vf[s]
            self.wvf(t, [v[1], v[2], v[3], v[0]], lo.dest)
        elif op == 'mtir':
            wvi(t, self.vf[s][lo.fsf])
        elif op == 'mfir':
            self.wvf(t, [sext(vi[s], 16) & 0xFFFFFFFF] * 4, lo.dest)
        elif op == 'mfp':
            self.wvf(t, [f_to_bits(self.p)] * 4, lo.dest)
        elif op == 'div':
            a, b = self.fv(s, lo.fsf), self.fv(t, lo.ftf)
            if b == 0:
                v = math.copysign(MAXF, a) * math.copysign(1, b) if a != 0 else 0.0
            else:
                v = rtz(a / b)
            self.q_pend = (self.cyc + 7, v)
        elif op == 'sqrt':
            self.q_pend = (self.cyc + 7, rtz(math.sqrt(abs(self.fv(t, lo.ftf)))))
        elif op == 'rsqrt':
            a, b = self.fv(s, lo.fsf), math.sqrt(abs(self.fv(t, lo.ftf)))
            self.q_pend = (self.cyc + 13, rtz(a / b) if b else MAXF)
        elif op in EFU_LAT:
            x, y, z, w = (self.fv(s, j) for j in range(4))
            f = self.fv(s, lo.fsf)
            if op == 'erleng':
                r = x * x + y * y + z * z
                v = 1 / math.sqrt(r) if r > 0 else MAXF
            elif op == 'eleng':
                v = math.sqrt(x * x + y * y + z * z)
            elif op == 'esadd':
                v = x * x + y * y + z * z
            elif op == 'ersadd':
                r = x * x + y * y + z * z
                v = 1 / r if r else MAXF
            elif op == 'esum':
                v = x + y + z + w
            elif op == 'eatanxy':
                v = math.atan(y / x) if x else math.copysign(math.pi / 2, y)
            elif op == 'eatanxz':
                v = math.atan(z / x) if x else math.copysign(math.pi / 2, z)
            elif op == 'eatan':
                v = math.atan(f)
            elif op == 'esqrt':
                v = math.sqrt(abs(f))
            elif op == 'ersqrt':
                v = 1 / math.sqrt(abs(f)) if f else MAXF
            elif op == 'ercpr':
                v = 1 / f if f else MAXF
            elif op == 'esin':
                v = math.sin(f)
            elif op == 'eexp':
                v = math.exp(-f)
            self.p_pend = (self.cyc + EFU_LAT[op], rtz(v))
        elif op == 'xtop':
            wvi(t, self.top)
        elif op == 'xitop':
            wvi(t, self.itop if hasattr(self, 'itop') else 0)
        elif op == 'xgkick':
            self.kicks.append(vi[s])
            self.on_kick(vi[s])
        elif op == 'fmand':
            wvi(t, self.mac_at(self.cyc) & vi[s])
        elif op == 'fmor':
            wvi(t, self.mac_at(self.cyc) | vi[s])
        elif op == 'fmeq':
            wvi(t, int((self.mac_at(self.cyc) & 0xFFFF) == vi[s]))
        elif op == 'fcand':
            wvi(1, int(bool(self.clip_at(self.cyc) & lo.imm24)))
        elif op == 'fcor':
            wvi(1, int(((self.clip_at(self.cyc) | lo.imm24) & 0xFFFFFF) == 0xFFFFFF))
        elif op == 'fceq':
            wvi(1, int(self.clip_at(self.cyc) == lo.imm24))
        elif op == 'fcset':
            self.clip_base = lo.imm24
            self.clip_ops = []
        elif op == 'fcget':
            wvi(t, self.clip_at(self.cyc) & 0xFFF)
        elif op == 'b':
            return pc + 1 + lo.imm11
        elif op == 'bal':
            wvi(t, pc + 2)
            return pc + 1 + lo.imm11
        elif op == 'jr':
            return vi[s]
        elif op == 'jalr':
            tgt = vi[s]
            wvi(t, pc + 2)
            return tgt
        elif op == 'ibeq':
            return pc + 1 + lo.imm11 if vi[t] == vi[s] else None
        elif op == 'ibne':
            return pc + 1 + lo.imm11 if vi[t] != vi[s] else None
        elif op == 'ibltz':
            return pc + 1 + lo.imm11 if s16(vi[s]) < 0 else None
        elif op == 'ibgtz':
            return pc + 1 + lo.imm11 if s16(vi[s]) > 0 else None
        elif op == 'iblez':
            return pc + 1 + lo.imm11 if s16(vi[s]) <= 0 else None
        elif op == 'ibgez':
            return pc + 1 + lo.imm11 if s16(vi[s]) >= 0 else None
        else:
            raise NotImplementedError(f'{op} at {pc:#x}')
        return None

    def on_kick(self, addr):
        pass


# ---------------------------------------------------------------- GIF packets


def gif_parse(read_qword, addr, maxq=1024):
    """Walk a GIF packet (PACKED/REGLIST) starting at qword `addr`.

    read_qword(a) -> 16 bytes. Returns a list of primitives:
    {'prim': int|None, 'regs': [...], 'nloop': n, 'data': [16-byte qwords...], 'eop': bool}.
    """
    out = []
    a = addr
    for _ in range(64):
        tag = read_qword(a)
        a += 1
        w0, w1, regs = struct.unpack('<IIQ', tag)
        nloop = w0 & 0x7FFF
        eop = (w0 >> 15) & 1
        pre = (w1 >> 14) & 1
        prim = (w1 >> 15) & 0x7FF
        flg = (w1 >> 26) & 3
        nreg = (w1 >> 28) & 0xF or 16
        rl = [(regs >> (4 * i)) & 0xF for i in range(nreg)]
        if flg == 0:
            nq = nloop * nreg
        elif flg == 1:
            nq = (nloop * nreg + 1) // 2
        else:
            nq = nloop
        data = [read_qword(a + j) for j in range(nq)]
        a += nq
        out.append({'prim': prim if pre else None, 'regs': rl, 'nloop': nloop, 'flg': flg,
                    'data': data, 'eop': eop, 'tag': tag})
        if eop or a - addr > maxq:
            break
    return out


def packed_vertices(prim):
    """Decode ST/RGBAQ/XYZF2 PACKED loops into vertex dicts."""
    verts = []
    regs = prim['regs']
    n = len(regs)
    for i in range(prim['nloop']):
        v = {}
        for j, r in enumerate(regs):
            q = prim['data'][i * n + j]
            w = struct.unpack('<4I', q)
            if r == 0x2:
                v['s'], v['t'], v['q'] = (bits_to_f(w[0]), bits_to_f(w[1]), bits_to_f(w[2]))
                v['st_bits'] = w[:3]
            elif r == 0x1:
                v['rgba'] = tuple(x & 0xFF for x in w)
            elif r in (0x4, 0x5):
                v['x'] = w[0] & 0xFFFF
                v['y'] = w[1] & 0xFFFF
                if r == 0x4:
                    v['z'] = (w[2] >> 4) & 0xFFFFFF
                    v['f'] = (w[3] >> 4) & 0xFF
                else:
                    v['z'] = w[2]
                v['adc'] = (w[3] >> 15) & 1
        verts.append(v)
    return verts


# ---------------------------------------------------------------- VIF1


class Vif1:
    """Minimal VIF1: STCYCL, OFFSET, BASE, ITOP, MSCAL/MSCALF/MSCNT, FLUSH*, UNPACK (no MASK)."""

    def __init__(self, vu):
        self.vu = vu
        self.cl = self.wl = 4
        self.base = 0
        self.ofst = 0
        self.tops = 0
        self.dbf = 0
        self.itops = 0
        self.mscal_log = []
        self.on_mscal = None

    def run(self, words):
        i = 0
        n = len(words)
        while i < n:
            c = words[i]
            cmd = (c >> 24) & 0x7F
            imm = c & 0xFFFF
            num = (c >> 16) & 0xFF
            i += 1
            if cmd == 0x00 or cmd in (0x10, 0x11, 0x13, 0x05, 0x06):
                continue  # NOP, FLUSHE, FLUSH, FLUSHA, MARK, MSKPATH3
            if cmd == 0x01:
                self.cl, self.wl = imm & 0xFF, (imm >> 8) & 0xFF
            elif cmd == 0x02:
                self.ofst = imm & 0x3FF
                self.dbf = 0
                self.tops = self.base
            elif cmd == 0x03:
                self.base = imm & 0x3FF
            elif cmd == 0x04:
                self.itops = imm & 0x3FF
            elif cmd in (0x14, 0x15, 0x17):
                addr = imm if cmd == 0x14 else None
                self.mscal(addr)
            elif cmd == 0x20:  # STMASK
                i += 1
            elif cmd in (0x30, 0x31):  # STROW / STCOL
                i += 4
            elif cmd == 0x4A:  # MPG
                nn = num or 256
                i += nn * 2
            elif cmd in (0x50, 0x51):  # DIRECT / DIRECTHL
                nq = imm or 65536
                i += nq * 4
            elif cmd & 0x60 == 0x60:
                i = self.unpack(c, words, i)
            else:
                raise NotImplementedError(f'VIF cmd {c:#010x}')
        return i

    def mscal(self, addr):
        vu = self.vu
        vu.top = self.tops
        vu.itop = self.itops
        if addr is None:  # MSCNT: continue where the last program ended
            addr = getattr(vu, 'tpc', 0)
        self.mscal_log.append((addr, self.tops))
        if self.on_mscal:
            self.on_mscal(addr, self.tops)
        vu.run(addr)
        self.dbf ^= 1
        self.tops = self.base + (self.ofst if self.dbf else 0)

    def unpack(self, c, words, i):
        vn = (c >> 26) & 3
        vl = (c >> 24) & 3
        usn = (c >> 14) & 1
        flg = (c >> 15) & 1
        num = ((c >> 16) & 0xFF) or 256
        addr = c & 0x3FF
        if flg:
            addr += self.tops
        elem_bits = [32, 16, 8, 5][vl]
        ncomp = vn + 1
        if vl == 3:  # V4-5
            ncomp, elem_bits = 1, 16
        total_bits = elem_bits * ncomp * num
        nwords = (total_bits + 31) // 32
        raw = struct.pack(f'<{nwords}I', *words[i:i + nwords])
        i += nwords
        cl, wl = self.cl, self.wl
        a = addr
        wcount = 0
        for e in range(num):
            vals = []
            for k in range(ncomp):
                bo = (e * ncomp + k) * elem_bits // 8
                if elem_bits == 32:
                    v = struct.unpack_from('<I', raw, bo)[0]
                elif elem_bits == 16:
                    v = struct.unpack_from('<H', raw, bo)[0]
                    v = v if usn else sext(v, 16) & 0xFFFFFFFF
                else:
                    v = raw[bo]
                    v = v if usn else sext(v, 8) & 0xFFFFFFFF
                vals.append(v)
            if vl == 3 and vn == 3:
                h = vals[0]
                vals = [(h & 0x1F) << 3, ((h >> 5) & 0x1F) << 3, ((h >> 10) & 0x1F) << 3,
                        ((h >> 15) & 1) << 7]
            d = (1 << (4 - len(vals))) - 1
            d = 0xF ^ d if len(vals) < 4 else 0xF
            q = vals + [0] * (4 - len(vals))
            # V2/V3: unwritten fields keep their old content (no MASK/fill); write only given ones
            self.vu.wq(a, q, d)
            wcount += 1
            if cl >= wl:
                if wcount % wl == 0:
                    a += cl - wl + 1
                else:
                    a += 1
            else:
                a += 1  # fill mode not modelled
        return i


def main():
    if len(sys.argv) >= 3 and sys.argv[1] == 'disasm':
        micro = open(sys.argv[2], 'rb').read()
        s = int(sys.argv[3], 16) if len(sys.argv) > 3 else 0
        e = int(sys.argv[4], 16) if len(sys.argv) > 4 else None
        print('\n'.join(disasm(micro, s, e)))
        return 0
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main())
