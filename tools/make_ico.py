#!/usr/bin/env python3
"""Writes a Windows .ico from a square RGBA PNG, for the programs' icon:

    tools/make_ico.py assets/icon.png emucasiocalc.ico

The PNG is the one --export-icon saves. It is scaled down by averaging to the
sizes Windows uses; each is stored as a 32-bit bitmap.
"""
import struct
import sys
import zlib

SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)


def read_png(path):
    """(side, rows of RGBA bytes) of a square 8-bit RGBA PNG, not interlaced."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        sys.exit(f"{path}: not a PNG")
    pos, idat, header = 8, b"", None
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat += body
        pos += 12 + length
    if not header or header[0] != header[1] or header[2:4] != (8, 6) or header[6]:
        sys.exit(f"{path}: needs a square 8-bit RGBA PNG without interlacing")
    side = header[0]
    raw = zlib.decompress(idat)
    stride = side * 4
    rows, above = [], bytearray(stride)
    for y in range(side):
        start = y * (stride + 1)
        kind, row = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        if kind:  # undo the row's filter
            for i in range(stride):
                left = row[i - 4] if i >= 4 else 0
                up = above[i]
                corner = above[i - 4] if i >= 4 else 0
                if kind == 1:
                    add = left
                elif kind == 2:
                    add = up
                elif kind == 3:
                    add = (left + up) // 2
                else:  # Paeth: the neighbour nearest to left + up - corner
                    p = left + up - corner
                    add = min((left, up, corner), key=lambda v: abs(p - v))
                row[i] = (row[i] + add) & 0xFF
        rows.append(bytes(row))
        above = row
    return side, rows


def scale(side, rows, size):
    """Rows of (r, g, b, a) at size x size: the average of each block, colours
    weighted by their alpha."""
    out = []
    for y in range(size):
        y0 = y * side // size
        y1 = max((y + 1) * side // size, y0 + 1)
        line = []
        for x in range(size):
            x0 = x * side // size
            x1 = max((x + 1) * side // size, x0 + 1)
            r = g = b = a = 0
            for row in rows[y0:y1]:
                block = row[x0 * 4:x1 * 4]
                alphas = block[3::4]
                a += sum(alphas)
                r += sum(c * w for c, w in zip(block[0::4], alphas))
                g += sum(c * w for c, w in zip(block[1::4], alphas))
                b += sum(c * w for c, w in zip(block[2::4], alphas))
            n = (y1 - y0) * (x1 - x0)
            if a:
                line.append(((r + a // 2) // a, (g + a // 2) // a, (b + a // 2) // a, (a + n // 2) // n))
            else:
                line.append((0, 0, 0, 0))
        out.append(line)
    return out


def bitmap(size, pixels):
    """An icon image: a BITMAPINFOHEADER (twice the height, for the mask),
    BGRA rows bottom up, then a 1-bit mask of the transparent pixels."""
    header = struct.pack("<IiiHHIIiiII", 40, size, size * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    colour = b"".join(bytes((b, g, r, a)) for row in reversed(pixels) for r, g, b, a in row)
    mask_stride = (size + 31) // 32 * 4
    mask = bytearray()
    for row in reversed(pixels):
        bits = bytearray(mask_stride)
        for x, p in enumerate(row):
            if not p[3]:
                bits[x // 8] |= 0x80 >> (x % 8)
        mask += bits
    return header + colour + bytes(mask)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    side, rows = read_png(sys.argv[1])
    images = [bitmap(s, scale(side, rows, s)) for s in SIZES]
    offset = 6 + 16 * len(SIZES)
    out = bytearray(struct.pack("<HHH", 0, 1, len(SIZES)))
    for size, image in zip(SIZES, images):
        # a side of 256 is written as 0
        out += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(image), offset)
        offset += len(image)
    for image in images:
        out += image
    with open(sys.argv[2], "wb") as f:
        f.write(out)


if __name__ == "__main__":
    main()
