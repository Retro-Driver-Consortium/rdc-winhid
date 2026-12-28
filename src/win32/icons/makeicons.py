#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Draw the program icons.

    python makeicons.py [OUTDIR]    (default: beside this script)

Each ICO holds a 32 x 32 and a 16 x 16 image, the 32-pixel one first, in the
16 VGA colours with a 1-bit transparency mask, so that Windows 3.0 and NT 3.1
can load it. Our own drawings. Only the Python standard library is used.
"""
import struct
import sys
from pathlib import Path

# The VGA palette in its standard order.
VGA = [(0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0), (0, 0, 128),
       (128, 0, 128), (0, 128, 128), (192, 192, 192), (128, 128, 128),
       (255, 0, 0), (0, 255, 0), (255, 255, 0), (0, 0, 255), (255, 0, 255),
       (0, 255, 255), (255, 255, 255)]
# One letter a colour; '.' is transparent.
K, MAROON, GREEN, OLIVE, NAVY, PURPLE, TEAL, SILVER = range(8)
GREY, RED, LIME, YELLOW, BLUE, MAGENTA, CYAN, WHITE = range(8, 16)


class Canvas:
    def __init__(self, size):
        self.n = size
        self.p = [[None] * size for _ in range(size)]

    def dot(self, c, x, y):
        if 0 <= x < self.n and 0 <= y < self.n:
            self.p[y][x] = c

    def rect(self, c, x0, y0, x1, y1):
        """Filled rectangle, both corners included."""
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.dot(c, x, y)

    def box(self, fill, x0, y0, x1, y1, edge=K):
        self.rect(edge, x0, y0, x1, y1)
        self.rect(fill, x0 + 1, y0 + 1, x1 - 1, y1 - 1)

    def line(self, c, x0, y0, x1, y1):
        dx, dy = abs(x1 - x0), -abs(y1 - y0)
        sx, sy = (1 if x1 > x0 else -1), (1 if y1 > y0 else -1)
        err = dx + dy
        while True:
            self.dot(c, x0, y0)
            if (x0, y0) == (x1, y1):
                return
            twice = 2 * err
            if twice >= dy:
                err += dy
                x0 += sx
            if twice <= dx:
                err += dx
                y0 += sy

    def poly(self, fill, points, edge=K):
        """Filled polygon with its edge drawn over it; integer arithmetic."""
        pairs = list(zip(points, points[1:] + points[:1]))
        for y in range(self.n):
            cross = sorted(x1 + (y - y1) * (x2 - x1) / (y2 - y1)
                           for (x1, y1), (x2, y2) in pairs
                           if min(y1, y2) <= y < max(y1, y2))
            for a, b in zip(cross[::2], cross[1::2]):
                for x in range(self.n):
                    if a <= x <= b:
                        self.p[y][x] = fill
        if edge is not None:
            for (x1, y1), (x2, y2) in pairs:
                self.line(edge, x1, y1, x2, y2)

    def disc(self, c, x0, y0, x1, y1):
        """Filled ellipse inside the rectangle, both corners included."""
        w, h = x1 - x0 + 1, y1 - y0 + 1
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                dx, dy = 2 * (x - x0) + 1 - w, 2 * (y - y0) + 1 - h
                if dx * dx * h * h + dy * dy * w * w <= w * w * h * h:
                    self.dot(c, x, y)

    def oval(self, fill, x0, y0, x1, y1, edge=K):
        self.disc(edge, x0, y0, x1, y1)
        self.disc(fill, x0 + 1, y0 + 1, x1 - 1, y1 - 1)

    def art(self, x, y, rows):
        """Hand-placed pixels: a letter a colour, a space leaves what is there."""
        code = dict(zip('KmgoNpTSDRLYBFCW', range(16)))
        for j, row in enumerate(rows):
            for i, ch in enumerate(row):
                if ch != ' ':
                    self.dot(None if ch == '.' else code[ch], x + i, y + j)


def image(grid):
    """Pack one bottom-up 4-bit DIB with a DWORD-aligned AND mask."""
    size = len(grid)
    xor_stride = (size * 4 + 31) // 32 * 4
    and_stride = (size + 31) // 32 * 4
    xor = bytearray()
    mask = bytearray()
    for row in reversed(grid):
        packed = bytearray(xor_stride)
        clear = bytearray(and_stride)
        for x, colour in enumerate(row):
            if colour is None:
                clear[x // 8] |= 0x80 >> (x % 8)
            else:
                packed[x // 2] |= colour << (0 if x % 2 else 4)
        xor.extend(packed)
        mask.extend(clear)
    header = struct.pack('<IiiHHIIiiII', 40, size, size * 2, 1, 4, 0,
                         len(xor) + len(mask), 0, 0, 0, 0)
    palette = b''.join(bytes((b, g, r, 0)) for r, g, b in VGA)
    return header + palette + xor + mask


def icon(draw):
    """An ICO file: the 32-pixel image first, then the 16-pixel one."""
    images = []
    for size in (32, 16):
        canvas = Canvas(size)
        draw[size](canvas)
        images.append((size, image(canvas.p)))
    offset = 6 + 16 * len(images)
    directory = struct.pack('<HHH', 0, 1, len(images))
    for size, data in images:
        directory += struct.pack('<BBBBHHII', size, size, 16, 0, 1, 4, len(data), offset)
        offset += len(data)
    return directory + b''.join(data for _, data in images)


def setup32(c):
    # a mouse rising out of the box
    c.poly(OLIVE, [(2, 17), (8, 13), (25, 13), (30, 17), (23, 20), (4, 20)])
    c.oval(SILVER, 9, 3, 21, 23)
    c.line(K, 10, 10, 20, 10)
    c.line(K, 15, 4, 15, 10)
    c.line(WHITE, 11, 8, 11, 7)
    c.line(WHITE, 12, 6, 13, 5)
    c.line(WHITE, 11, 12, 11, 16)
    c.rect(TEAL, 11, 6, 13, 9)
    c.line(CYAN, 11, 6, 11, 8)
    c.line(K, 15, 2, 17, 0)
    c.line(K, 17, 0, 22, 0)
    c.poly(YELLOW, [(2, 17), (22, 17), (22, 30), (2, 30)])
    c.rect(OLIVE, 3, 27, 21, 29)
    c.poly(OLIVE, [(22, 17), (30, 14), (30, 26), (22, 30)])
    c.line(WHITE, 3, 18, 20, 18)
    c.box(WHITE, 6, 20, 18, 25)
    c.line(TEAL, 8, 22, 16, 22)
    c.line(GREY, 8, 23, 13, 23)


def setup16(c):
    c.poly(OLIVE, [(1, 8), (4, 6), (12, 6), (14, 8)])
    c.art(4, 0, ['  KKKK  ',
                 ' KTKSSK ',
                 'KTTKSSSK',
                 'KTTKSSSK',
                 'KKKKKKKK',
                 'KWSSSSDK',
                 'KWSSSSDK',
                 'KWSSSSDK'])
    c.box(YELLOW, 1, 8, 11, 15)
    c.rect(OLIVE, 2, 13, 10, 14)
    c.poly(OLIVE, [(11, 8), (14, 6), (14, 13), (11, 15)])
    c.rect(WHITE, 3, 10, 9, 11)


def settings32(c):
    # a touch pad with its two buttons, and a gear
    c.box(SILVER, 1, 9, 24, 30)
    c.line(WHITE, 2, 10, 23, 10)
    c.line(WHITE, 2, 10, 2, 29)
    c.line(GREY, 23, 11, 23, 29)
    c.line(GREY, 3, 29, 23, 29)
    c.box(TEAL, 4, 12, 21, 23)
    c.line(CYAN, 6, 14, 6, 17)
    c.line(CYAN, 6, 14, 9, 14)
    c.box(SILVER, 4, 25, 12, 28)
    c.box(SILVER, 13, 25, 21, 28)
    c.line(WHITE, 5, 26, 11, 26)
    c.line(WHITE, 14, 26, 20, 26)
    # the gear
    c.art(16, 1, ['      KKK      ',
                  '  KK  KYK  KK  ',
                  ' KYYKKKYKKKYYK ',
                  ' KYYYYYYYYYYYK ',
                  '  KYYYYYYYYYK  ',
                  '  KYYYKKKYYYK  ',
                  'KKKYYK...KYYKKK',
                  'KYYYYK...KYYooK',
                  'KKKYYK...KYoKKK',
                  '  KYYYKKKYooK  ',
                  '  KYYYYYYoooK  ',
                  ' KYYYYYYooooK ',
                  ' KYoKKKoKKKooK ',
                  '  KK  KoK  KK  ',
                  '      KKK      '])


def settings16(c):
    c.box(SILVER, 0, 4, 12, 15)
    c.box(TEAL, 2, 6, 10, 11)
    c.line(K, 1, 13, 11, 13)
    c.line(K, 6, 13, 6, 14)
    c.art(7, 0, ['    K    ',
                 ' KKKYKKK ',
                 ' KYYYYYK ',
                 ' KYKKKYK ',
                 'KYYK.KYoK',
                 ' KYKKKoK ',
                 ' KYYYooK ',
                 ' KKKoKKK ',
                 '    K    '])


ICONS = {
    'setup.ico': {32: setup32, 16: setup16},
    'settings.ico': {32: settings32, 16: settings16},
}


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent
    out.mkdir(parents=True, exist_ok=True)
    for name in sorted(ICONS):
        (out / name).write_bytes(icon(ICONS[name]))
        print(name)


if __name__ == '__main__':
    main()
