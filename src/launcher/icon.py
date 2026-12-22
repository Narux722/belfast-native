r"""Draws the icon of "Azur Lane.exe" and of the game's window: an anchor over the sea, made for this project. icon.ico is in the
repository; this is to make it again.

  python -I src\launcher\icon.py
"""
import math
import struct
import zlib
from pathlib import Path

SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)
SKY, DEEP, SEA, FOAM, WHITE = (38, 74, 122), (18, 32, 60), (40, 132, 176), (126, 200, 224), (245, 248, 252)


def segment(x, y, ax, ay, bx, by):
    """Distance to a segment."""
    t = max(0, min(1, ((x - ax) * (bx - ax) + (y - ay) * (by - ay)) / ((bx - ax) ** 2 + (by - ay) ** 2)))
    return math.hypot(x - ax - t * (bx - ax), y - ay - t * (by - ay))


def triangle(x, y, *p):
    s = [(p[i - 1][0] - p[i][0]) * (y - p[i][1]) - (p[i - 1][1] - p[i][1]) * (x - p[i][0]) for i in range(3)]
    return all(v >= 0 for v in s) or all(v <= 0 for v in s)


def anchor(x, y):
    x = abs(x - 0.5)  # both halves are the same
    if abs(math.hypot(x, y - 0.21) - 0.066) < 0.027 or segment(x, y, 0, 0.29, 0, 0.80) < 0.036 or segment(x, y, 0, 0.39, 0.145, 0.39) < 0.030:
        return True
    r, angle = math.hypot(x, y - 0.50), math.degrees(math.atan2(y - 0.50, x))
    return abs(r - 0.295) < 0.036 and angle > 14 or triangle(x, y, (0.215, 0.600), (0.395, 0.655), (0.325, 0.475))


def color(x, y):
    """The color at a point of the unit square, or None outside."""
    dx, dy = max(0, abs(x - 0.5) - 0.29), max(0, abs(y - 0.5) - 0.29)
    if math.hypot(dx, dy) > 0.20:
        return None
    if anchor(x, y):
        return WHITE
    crest = 0.66 + 0.022 * math.sin(x * 4 * math.pi + 0.6)
    if y > crest:
        return FOAM if y < crest + 0.022 else tuple(round(a + (b - a) * (y - crest) / 0.4) for a, b in zip(SEA, DEEP))
    return tuple(round(a + (b - a) * y) for a, b in zip(DEEP, SKY))


def draw(size, fine=4):
    rows = []
    for j in range(size):
        row = bytearray()
        for i in range(size):
            hits = [c for k in range(fine * fine) if (c := color((i + (k % fine + 0.5) / fine) / size, (j + (k // fine + 0.5) / fine) / size))]
            n = len(hits)
            row += bytes([*(round(sum(c[q] for c in hits) / n) if n else 0 for q in range(3)), round(255 * n / fine ** 2)])
        rows.append(bytes(row))
    return rows


def png(rows):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    n = len(rows)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", n, n, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(b"".join(b"\0" + r for r in rows), 9)) + chunk(b"IEND", b""))


def bitmap(rows):
    """As the old icons are, which every program reads: BGRA from the bottom up, and a mask that isn't used."""
    n = len(rows)
    pixels = b"".join(bytes(v for i in range(0, 4 * n, 4) for v in (r[i + 2], r[i + 1], r[i], r[i + 3])) for r in reversed(rows))
    return struct.pack("<IiiHHIIiiII", 40, n, 2 * n, 1, 32, 0, len(pixels), 0, 0, 0, 0) + pixels + bytes((n + 31) // 32 * 4 * n)


def main():
    images = [(n, (png if n == 256 else bitmap)(draw(n))) for n in SIZES]
    head, body, at = struct.pack("<HHH", 0, 1, len(images)), b"", 6 + 16 * len(images)
    for n, d in images:
        head += struct.pack("<BBBBHHII", n % 256, n % 256, 0, 0, 1, 32, len(d), at + len(body))
        body += d
    Path(__file__).with_name("icon.ico").write_bytes(head + body)


if __name__ == "__main__":
    main()
