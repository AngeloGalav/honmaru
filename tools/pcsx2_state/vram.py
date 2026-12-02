#!/usr/bin/env python3
"""GS VRAM addressing (swizzle), byte-exact against PCSX2 save-state captures.

Verified 2026-12-03: every HostToLocalBus upload in a character-select gs dump
reconstructs at 100 % in the save-state VRAM with this addressor (PSMT4 and
PSMCT32 uploads, DBW 1..6, sizes 8x2 .. 360x671). The model is PCSX2's
GSOffset::pixelAddressZeroXRaw + PAHelper (GSTables.cpp tables), in units of
8/trbpp bytes — half-bytes for PSMT4, bytes for PSMT8, words for PSMCT32:

    pa(x, y) = (bp << (psx + psy - 5))
             + ((y & ~(pageH - 1)) * (bw >> (psx - 6))) << psx     # page rows
             + col[y & (pageH - 1)]                                # block + y in page
             + row[y & 7][x]                                       # x in page

    PSMT4:   byte = pa >> 1,  nibble = pa & 1     (WritePixel4: shift = (addr&1)<<2)
    PSMT8:   byte = pa
    PSMCT32: byte = pa * 4

bp (TBP0 / DBP / FBP / CBP) is in 256-byte blocks for every PSM; bw (TBW/FBW/DBW)
is in 64-pixel units, converted to pages with bw >> (psx - 6). PSMT8/PSMT4 pick
their row table by y & 7 ({0,1,6,7} -> the y=0 table, {2,3,4,5} -> the y=2 one);
PSMCT32 has a single row table.

Usage: vram.py <vram.bin> frame   (FRAME_1 640x480 CT32 -> build/.../vram_frame.rgba)
"""
import struct
import sys

# --- raw tables from PCSX2 GSTables.cpp ---
BLOCK32 = [
    [0, 1, 4, 5, 16, 17, 20, 21],
    [2, 3, 6, 7, 18, 19, 22, 23],
    [8, 9, 12, 13, 24, 25, 28, 29],
    [10, 11, 14, 15, 26, 27, 30, 31],
]
BLOCK4 = [
    [0, 2, 8, 10],
    [1, 3, 9, 11],
    [4, 6, 12, 14],
    [5, 7, 13, 15],
    [16, 18, 24, 26],
    [17, 19, 25, 27],
    [20, 22, 28, 30],
    [21, 23, 29, 31],
]
COL32 = [
    [0, 1, 4, 5, 8, 9, 12, 13],
    [2, 3, 6, 7, 10, 11, 14, 15],
    [16, 17, 20, 21, 24, 25, 28, 29],
    [18, 19, 22, 23, 26, 27, 30, 31],
    [32, 33, 36, 37, 40, 41, 44, 45],
    [34, 35, 38, 39, 42, 43, 46, 47],
    [48, 49, 52, 53, 56, 57, 60, 61],
    [50, 51, 54, 55, 58, 59, 62, 63],
]
COL4 = [
    [0, 8, 32, 40, 64, 72, 96, 104, 2, 10, 34, 42, 66, 74, 98, 106,
     4, 12, 36, 44, 68, 76, 100, 108, 6, 14, 38, 46, 70, 78, 102, 110],
    [16, 24, 48, 56, 80, 88, 112, 120, 18, 26, 50, 58, 82, 90, 114, 122,
     20, 28, 52, 60, 84, 92, 116, 124, 22, 30, 54, 62, 86, 94, 118, 126],
    [65, 73, 97, 105, 1, 9, 33, 41, 67, 75, 99, 107, 3, 11, 35, 43,
     69, 77, 101, 109, 5, 13, 37, 45, 71, 79, 103, 111, 7, 15, 39, 47],
    [81, 89, 113, 121, 17, 25, 49, 57, 83, 91, 115, 123, 19, 27, 51, 59,
     85, 93, 117, 125, 21, 29, 53, 61, 87, 95, 119, 127, 23, 31, 55, 63],
    [192, 200, 224, 232, 128, 136, 160, 168, 194, 202, 226, 234, 130, 138, 162, 170,
     196, 204, 228, 236, 132, 140, 164, 172, 198, 206, 230, 238, 134, 142, 166, 174],
    [208, 216, 240, 248, 144, 152, 176, 184, 210, 218, 242, 250, 146, 154, 178, 186,
     212, 220, 244, 252, 148, 156, 180, 188, 214, 222, 246, 254, 150, 158, 182, 190],
    [129, 137, 161, 169, 193, 201, 225, 233, 131, 139, 163, 171, 195, 203, 227, 235,
     133, 141, 165, 173, 197, 205, 229, 237, 135, 143, 167, 175, 199, 207, 231, 239],
    [145, 153, 177, 185, 209, 217, 241, 249, 147, 155, 179, 187, 211, 219, 243, 251,
     149, 157, 181, 189, 213, 221, 245, 253, 151, 159, 183, 191, 215, 223, 247, 255],
    [256, 264, 288, 296, 320, 328, 352, 360, 258, 266, 290, 298, 322, 330, 354, 362,
     260, 268, 292, 300, 324, 332, 356, 364, 262, 270, 294, 302, 326, 334, 358, 366],
    [272, 280, 304, 312, 336, 344, 368, 376, 274, 282, 306, 314, 338, 346, 370, 378,
     276, 284, 308, 316, 340, 348, 372, 380, 278, 286, 310, 318, 342, 350, 374, 382],
    [321, 329, 353, 361, 257, 265, 289, 297, 323, 331, 355, 363, 259, 267, 291, 299,
     325, 333, 357, 365, 261, 269, 293, 301, 327, 335, 359, 367, 263, 271, 295, 303],
    [337, 345, 369, 377, 273, 281, 305, 313, 339, 347, 371, 379, 275, 283, 307, 315,
     341, 349, 373, 381, 277, 285, 309, 317, 343, 351, 375, 383, 279, 287, 311, 319],
    [448, 456, 480, 488, 384, 392, 416, 424, 450, 458, 482, 490, 386, 394, 418, 426,
     452, 460, 484, 492, 388, 396, 420, 428, 454, 462, 486, 494, 390, 398, 422, 430],
    [464, 472, 496, 504, 400, 408, 432, 440, 466, 474, 498, 506, 402, 410, 434, 442,
     468, 476, 500, 508, 404, 412, 436, 444, 470, 478, 502, 510, 406, 414, 438, 446],
    [385, 393, 417, 425, 449, 457, 481, 489, 387, 395, 419, 427, 451, 459, 483, 491,
     389, 397, 421, 429, 453, 461, 485, 493, 391, 399, 423, 431, 455, 463, 487, 495],
    [401, 409, 433, 441, 465, 473, 497, 505, 403, 411, 435, 443, 467, 475, 499, 507,
     405, 413, 437, 445, 469, 477, 501, 509, 407, 415, 439, 447, 471, 479, 503, 511],
]
COL8 = [
    [0, 4, 16, 20, 32, 36, 48, 52, 2, 6, 18, 22, 34, 38, 50, 54],
    [8, 12, 24, 28, 40, 44, 56, 60, 10, 14, 26, 30, 42, 46, 58, 62],
    [33, 37, 49, 53, 1, 5, 17, 21, 35, 39, 51, 55, 3, 7, 19, 23],
    [41, 45, 57, 61, 9, 13, 25, 29, 43, 47, 59, 63, 11, 15, 27, 31],
    [96, 100, 112, 116, 64, 68, 80, 84, 98, 102, 114, 118, 66, 70, 82, 86],
    [104, 108, 120, 124, 72, 76, 88, 92, 106, 110, 122, 126, 74, 78, 90, 94],
    [65, 69, 81, 85, 97, 101, 113, 117, 67, 71, 83, 87, 99, 103, 115, 119],
    [73, 77, 89, 93, 105, 109, 121, 125, 75, 79, 91, 95, 107, 111, 123, 127],
    [128, 132, 144, 148, 160, 164, 176, 180, 130, 134, 146, 150, 162, 166, 178, 182],
    [136, 140, 152, 156, 168, 172, 184, 188, 138, 142, 154, 158, 170, 174, 186, 190],
    [161, 165, 177, 181, 129, 133, 145, 149, 163, 167, 179, 183, 131, 135, 147, 151],
    [169, 173, 185, 189, 137, 141, 153, 157, 171, 175, 187, 191, 139, 143, 155, 159],
    [224, 228, 240, 244, 192, 196, 208, 212, 226, 230, 242, 246, 194, 198, 210, 214],
    [232, 236, 248, 252, 200, 204, 216, 220, 234, 238, 250, 254, 202, 206, 218, 222],
    [193, 197, 209, 213, 225, 229, 241, 245, 195, 199, 211, 215, 227, 231, 243, 247],
    [201, 205, 217, 221, 233, 237, 249, 253, 203, 207, 219, 223, 235, 239, 251, 255],
]
BLOCK8 = BLOCK32  # PCSX2 _blockTable8 == _blockTable32

GS_MAX_PAGES = 512  # 4 MB / 8 KB


def _px_offset(blockT, colT, x, y):
    """PCSX2 pxOffset(): page/block/column offset in units of 8/trbpp bytes."""
    ch, cw = len(colT), len(colT[0])
    bh, bw = len(blockT), len(blockT[0])
    block_size = ch * cw
    page_width = bw * cw
    page_x = x // page_width
    sub_x = x % page_width
    return (page_x * block_size * bh * bw
            + blockT[y // ch][sub_x // cw] * block_size
            + colT[y % ch][sub_x % cw])


class _Offset:
    """One PSM's addressor. psx/psy are log2 of the page size in pixels."""

    def __init__(self, blockT, colT, page_w, page_h, psx, psy):
        self.psx, self.psy = psx, psy
        self.page_h = page_h
        self.col = [_px_offset(blockT, colT, 0, y) for y in range(page_h)]
        self.row_a = [_px_offset(blockT, colT, x, 0) - self.col[0] for x in range(4096)]
        self.row_b = [_px_offset(blockT, colT, x, 2)
                      - _px_offset(blockT, colT, 0, 2) for x in range(4096)]
        self.two_rows = page_w >= 128

    def pa(self, bp, bw, x, y):
        """Address in units of 8/trbpp bytes (half-bytes / bytes / words)."""
        base = bp << (self.psx + self.psy - 5)
        base += ((y & ~(self.page_h - 1)) * (bw >> (self.psx - 6))) << self.psx
        base &= (GS_MAX_PAGES << (self.psx + self.psy)) - 1
        base += self.col[y & (self.page_h - 1)]
        if self.two_rows and (y & 7) in (2, 3, 4, 5):
            return base + self.row_b[x]
        return base + self.row_a[x]


# PSMT4: half-byte units; PSMT8: byte units; PSMCT32: word units.
_OFF4 = _Offset(BLOCK4, COL4, 128, 128, 7, 7)
_OFF8 = _Offset(BLOCK8, COL8, 128, 64, 7, 6)
_OFF32 = _Offset(BLOCK32, COL32, 64, 32, 6, 5)


def pa4(bp, bw, x, y):
    """PSMT4 pixel -> (byte address, nibble 0=low 1=high). bp in 256-byte blocks."""
    pa = _OFF4.pa(bp, bw, x, y)
    return pa >> 1, pa & 1


def pa8(bp, bw, x, y):
    """PSMT8 pixel -> byte address. bp in 256-byte blocks."""
    return _OFF8.pa(bp, bw, x, y)


def pa32(bp, bw, x, y):
    """PSMCT32 pixel -> byte address. bp in 256-byte blocks."""
    return _OFF32.pa(bp, bw, x, y) * 4


def clut4(vram, cbp, n=16):
    """Read a 4bpp CLUT (n<=16 entries) stored CT32 at CBP: entry i at (i%8, i//8)."""
    return [struct.unpack_from('<I', vram, pa32(cbp, 1, i % 8, i // 8))[0]
            for i in range(n)]


def decode_frame(vram, fbp, fbw, w, h):
    """Decode a PSMCT32 framebuffer region to a list of RGBA u32s."""
    return [struct.unpack_from('<I', vram, pa32(fbp, fbw, x, y))[0]
            for y in range(h) for x in range(w)]


def main():
    vram = open(sys.argv[1], 'rb').read()
    cmd = sys.argv[2] if len(sys.argv) > 2 else 'frame'
    if cmd == 'frame':
        # FRAME_1: FBP=0 FBW=10 PSMCT32, 640x480
        px = decode_frame(vram, 0, 10, 640, 480)
        rgba = b''.join(struct.pack('<I', p) for p in px)
        open('build/pcsx2_dump/vram_frame.rgba', 'wb').write(rgba)
        print('wrote vram_frame.rgba 640x480')


if __name__ == '__main__':
    main()
