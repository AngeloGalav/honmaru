#!/usr/bin/env python3
"""Find the framebuffer (FBP, FBW) in a save's GS.bin that matches its Screenshot.png.

Brute-forces PSMCT32, FBW in {5, 10}, every 9-bit FBP, top-aligned and centered y.
Result 2026-12-07: no match on any Dec-6 save - the hardware renderer does not
mirror the rendered framebuffer into the saved VRAM, so this stays a probe, not a
tool. Usage: gs_fb_match.py <save.p2s>
"""
import struct
import sys
import zipfile

sys.path.insert(0, 'tools/pcsx2_state')
from vram import _OFF32, _OFF8  # row/col tables

def png_rgb(path):
    d = open(path, 'rb').read()
    import zlib
    pos = 8
    idat = b''
    w = h = depth = ctype = None
    while pos < len(d):
        ln = struct.unpack('>I', d[pos:pos + 4])[0]
        typ = d[pos + 4:pos + 8]
        data = d[pos + 8:pos + 8 + ln]
        if typ == b'IHDR':
            w, h, depth, ctype = struct.unpack('>IIBB', data[:10])
        elif typ == b'IDAT':
            idat += data
        pos += 12 + ln
    raw = zlib.decompress(idat)
    ch = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
    stride = w * ch
    out = bytearray(w * h * 3)
    prev = bytearray(stride)
    p = 0
    for y in range(h):
        f = raw[p]; p += 1
        line = bytearray(raw[p:p + stride]); p += stride
        if f == 1:
            for i in range(ch, stride):
                line[i] = (line[i] + line[i - ch]) & 255
        elif f == 2:
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 255
        elif f == 3:
            for i in range(stride):
                a = line[i - ch] if i >= ch else 0
                line[i] = (line[i] + ((a + prev[i]) >> 1)) & 255
        elif f == 4:
            for i in range(stride):
                a = line[i - ch] if i >= ch else 0
                b = prev[i]
                c = prev[i - ch] if i >= ch else 0
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 255
        for x in range(w):
            o = (y * w + x) * 3
            if ch >= 3:
                out[o:o + 3] = line[x * ch:x * ch + 3]
            else:
                out[o:o + 3] = bytes([line[x * ch]] * 3)
        prev = line
    return w, h, bytes(out)


def main(p2s):
    z = zipfile.ZipFile(p2s)
    gs = z.read('GS.bin')
    vram = gs[0x1A9:0x1A9 + 0x400000]
    import io, tempfile, os
    png = z.read('Screenshot.png')
    tmp = tempfile.NamedTemporaryFile(suffix='.png', delete=False)
    tmp.write(png); tmp.close()
    sw, sh, shot = png_rgb(tmp.name)
    os.unlink(tmp.name)
    print('shot', sw, sh)

    col32 = _OFF32.col  # 32 entries for y&31
    row_a = _OFF32.row_a
    mask = (512 << 11) - 1  # words

    results = []
    cands = []
    for fbw in (5, 10):
        W = fbw * 64
        H = 448 if fbw == 10 else 224
        scale = 640 // W
        for yoff in (0, 16):
            # pass 1: coarse 5x5 grid
            xs = list(range(8, W - 8, W // 5))
            ys = list(range(8, H - 8, H // 5))
            ROW = [row_a[x] for x in xs]
            COL = [col32[y & 31] for y in ys]
            YPAGE = [(((y & ~31) * fbw) << 6) for y in ys]
            SO = [[((y * scale + yoff) * sw + x * scale) * 3 for x in xs] for y in ys]
            for fbp in range(0, 512):  # FBP is 9 bits
                b0 = fbp << 6
                err = 0
                for i in range(len(ys)):
                    base = (b0 + YPAGE[i]) & mask
                    so = SO[i]
                    for j in range(len(xs)):
                        pa = (base + COL[i] + ROW[j]) * 4
                        s = so[j]
                        err += abs(vram[pa] - shot[s]) + abs(vram[pa + 1] - shot[s + 1]) + abs(vram[pa + 2] - shot[s + 2])
                cands.append((err, fbw, fbp, yoff))
    cands.sort()
    # pass 2: refine the best 400 with a 13x13 grid
    for e0, fbw, fbp, yoff in cands[:400]:
        W = fbw * 64
        H = 448 if fbw == 10 else 224
        scale = 640 // W
        xs = list(range(6, W - 4, max(1, (W - 10) // 13)))
        ys = list(range(6, H - 4, max(1, (H - 10) // 13)))
        err = n = 0
        for y in ys:
            base = (((fbp << 6) + (((y & ~31) * fbw) << 6)) & mask) + col32[y & 31]
            sy = y * scale + yoff
            for x in xs:
                pa = (base + row_a[x]) * 4
                so = (sy * sw + x * scale) * 3
                err += abs(vram[pa] - shot[so]) + abs(vram[pa + 1] - shot[so + 1]) + abs(vram[pa + 2] - shot[so + 2])
                n += 1
        results.append((err / (n * 3), fbw, fbp, yoff))
    results.sort()
    for e, fbw, fbp, yoff in results[:15]:
        print(f'err {e:8.2f}  FBW {fbw} ({fbw*64}px)  FBP {fbp:#x} (byte {fbp*256:#x})  yoff {yoff}')


if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else 'saves/ko_match1')
