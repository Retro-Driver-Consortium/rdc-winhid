# SPDX-License-Identifier: GPL-2.0-or-later
"""Draw the four in-use status icons from the white ones (record 0013, 14.5).

The pad's upper surface and the screen's face are filled green from their
middle; the stick and stylus pictures get a green background in place of the
white one.  Run with --check to compare the tracked files with what this draws.
"""
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
WHITE, GREEN = (255, 255, 255), (0, 255, 0)
# name: where to start filling, in sixteenths, or None for every white pixel
SOURCES = {"pad": (8, 6), "stick": None, "screen": (8, 6), "stylus": None}


def images(data):
    for index in range(struct.unpack_from("<H", data, 4)[0]):
        offset = struct.unpack_from("<I", data, 6 + 16 * index + 12)[0]
        width, height, _, bits = struct.unpack_from("<iiHH", data, offset + 4)
        colours = struct.unpack_from("<I", data, offset + 32)[0] or 1 << bits
        yield offset, width, height // 2, bits, colours


def draw(data, seed):
    out = bytearray(data)
    for offset, width, height, bits, colours in images(data):
        start = offset + 40
        palette = [tuple(data[start + 4 * i:start + 4 * i + 3]) for i in range(colours)]
        green = palette.index(GREEN)
        pixels = start + 4 * colours
        row = (width * bits + 31) // 32 * 4
        mask = pixels + row * height
        mask_row = (width + 31) // 32 * 4

        def place(x, y):
            at = pixels + row * (height - 1 - y) + x * bits // 8
            return at, 4 if bits == 4 and not x % 2 else 0

        def white(x, y):
            at, shift = place(x, y)
            clear = data[mask + mask_row * (height - 1 - y) + x // 8] >> (7 - x % 8) & 1
            return not clear and palette[data[at] >> shift & ((1 << bits) - 1)] == WHITE

        if seed is None:
            area = [(x, y) for y in range(height) for x in range(width) if white(x, y)]
        else:
            area, todo = set(), [(seed[0] * width // 16, seed[1] * height // 16)]
            while todo:
                x, y = todo.pop()
                if (x, y) not in area and 0 <= x < width and 0 <= y < height and white(x, y):
                    area.add((x, y))
                    todo += [(x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)]
        if not area:
            raise SystemExit("nothing to fill")
        for x, y in area:
            at, shift = place(x, y)
            keep = ~(((1 << bits) - 1) << shift) & 255
            out[at] = out[at] & keep | green << shift
    return bytes(out)


def main():
    check = sys.argv[1:] == ["--check"]
    for name, seed in SOURCES.items():
        wanted = draw((HERE / ("status-%s.ico" % name)).read_bytes(), seed)
        target = HERE / ("status-%s-inuse.ico" % name)
        if not check:
            target.write_bytes(wanted)
        elif not target.is_file() or target.read_bytes() != wanted:
            raise SystemExit("%s differs from what the script draws" % target.name)
    print("in-use status icons %s" % ("match" if check else "written"))


if __name__ == "__main__":
    main()
