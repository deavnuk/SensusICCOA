"""Draws the launcher icons of SensusICCOA, with nothing but the standard library.

  python tools/icons.py <folder>    writes app_pane.png, icon.png, mini.png, tile.png

The picture is an ICCOA CarLink screen: a dark rounded tile with a phone on it, its picture
spilling over the edges in the three colours of the protocol's own badge. Nothing of the
car or of any maker is in it."""
import struct
import sys
import zlib
from pathlib import Path

BG = (0x16, 0x1A, 0x2E)
RING = (0x35, 0xE0, 0xC8)
PHONE = (0xE8, 0xF4, 0xFF)
GLASS = (0x27, 0x35, 0x5A)
GLASS2 = (0x3E, 0x5C, 0x9A)


def canvas(n):
    return [[(0, 0, 0, 0) for _ in range(n)] for _ in range(n)]


def blend(px, x, y, rgb, a=1.0):
    h, w = len(px), len(px[0])
    if not (0 <= x < w and 0 <= y < h) or a <= 0:
        return
    r, g, b, oa = px[y][x]
    na = a + oa * (1 - a)
    if na <= 0:
        return
    clamp = lambda v: 0 if v < 0 else 255 if v > 255 else int(v)
    px[y][x] = (
        clamp((rgb[0] * a + r * oa * (1 - a)) / na),
        clamp((rgb[1] * a + g * oa * (1 - a)) / na),
        clamp((rgb[2] * a + b * oa * (1 - a)) / na),
        clamp(na * 255),
    )


def rounded(px, x0, y0, x1, y1, radius, rgb, a=1.0, edge=1.0):
    """a filled rounded rectangle; edge is the width, in pixels, of the soft border"""
    for y in range(int(y0), int(y1)):
        for x in range(int(x0), int(x1)):
            cx, cy = x + 0.5, y + 0.5
            dx = max(x0 + radius - cx, cx - (x1 - radius), 0.0)
            dy = max(y0 + radius - cy, cy - (y1 - radius), 0.0)
            d = (dx * dx + dy * dy) ** 0.5
            if d > radius:
                continue
            cov = 1.0 if d <= radius - edge else max(0.0, (radius - d) / max(edge, 1e-6))
            blend(px, x, y, rgb, a * cov)


def draw(n):
    px = canvas(n)
    s = n / 100.0

    # the tile itself
    rounded(px, 0, 0, n, n, 22 * s, BG, 1.0)
    # a thin ring, the colour of the protocol's own badge
    rounded(px, 0, 0, n, n, 22 * s, RING, 0.0)

    # the phone: a rounded slab, tilted by drawing it as a rectangle with a shade
    rounded(px, 26 * s, 14 * s, 74 * s, 86 * s, 9 * s, PHONE, 1.0)
    rounded(px, 31 * s, 20 * s, 69 * s, 76 * s, 6 * s, GLASS, 1.0)
    # the picture on it: two bands of colour
    for y in range(int(30 * s), int(66 * s)):
        t = (y - 30 * s) / max(1.0, 36 * s)
        c = tuple(int(GLASS2[i] * (1 - t) + RING[i] * t) for i in range(3))
        for x in range(int(34 * s), int(66 * s)):
            blend(px, x, y, c, 1.0)
    # the home bar
    rounded(px, 44 * s, 79 * s, 56 * s, 83 * s, 2 * s, GLASS2, 1.0)
    # two rings above it, as the centre screen and the driver display
    for cx, cy, r in ((50 * s, 8 * s, 4 * s), (50 * s, 93 * s, 3 * s)):
        for y in range(int(cy - r), int(cy + r) + 1):
            for x in range(int(cx - r), int(cx + r) + 1):
                d = ((x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2) ** 0.5
                if d <= r:
                    blend(px, x, y, RING, 0.85)
    return px


def write_png(path, px):
    h, w = len(px), len(px[0])
    raw = bytearray()
    for row in px:
        raw.append(0)
        for r, g, b, a in row:
            raw += bytes((r, g, b, a))

    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(raw), 9))
    png += chunk(b"IEND", b"")
    Path(path).write_bytes(png)


SIZES = (("icon.png", 84), ("app_pane.png", 84), ("mini.png", 80), ("tile.png", 176))


def main(folder):
    folder = Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    for name, n in SIZES:
        write_png(folder / name, draw(n))
    print("icons in %s: %s" % (folder, ", ".join(n for n, _ in SIZES)))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
