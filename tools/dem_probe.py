"""Heights from a folder of Terrarium PNG tiles, decoded independently of the C++ (stdlib only: zlib + a PNG reader).

    python tools/dem_probe.py assets/data/geo/vienna/dem 14 48.2753 16.3350      zoom lat lon: bilinear height (m)
    python tools/dem_probe.py FOLDER Z --pixel X Y PX PY                         one pixel of tile X/Y

Terrarium: metres = R * 256 + G + B / 256 - 32768. Samples sit at pixel centres; between them the height is bilinear.
Used to record the numbers that tests/geodata_tests.cpp checks the C++ reader against.
"""
import math
import os
import sys
import zlib


def read_png(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    pos = 8
    idat = b""
    w = h = depth = ctype = interlace = 0
    while pos < len(data):
        n = int.from_bytes(data[pos:pos + 4], "big")
        kind = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + n]
        pos += 12 + n
        if kind == b"IHDR":
            w, h, depth, ctype, _, _, interlace = (int.from_bytes(body[0:4], "big"), int.from_bytes(body[4:8], "big"),
                                                   body[8], body[9], body[10], body[11], body[12])
        elif kind == b"IDAT":
            idat += body
    if depth != 8 or ctype not in (2, 6) or interlace:
        raise ValueError("only 8-bit RGB or RGBA, not interlaced (got depth %d, type %d)" % (depth, ctype))
    bpp = 3 if ctype == 2 else 4
    raw = zlib.decompress(idat)
    stride = w * bpp
    rows = []
    prev = bytearray(stride)
    p = 0
    for _ in range(h):
        ft = raw[p]
        line = bytearray(raw[p + 1:p + 1 + stride])
        p += 1 + stride
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if ft == 1:
                line[i] = (line[i] + a) & 255
            elif ft == 2:
                line[i] = (line[i] + b) & 255
            elif ft == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif ft == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                pr = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 255
        rows.append(line)
        prev = line
    return w, h, bpp, rows


def terrarium(rows, bpp, x, y):
    r, g, b = rows[y][x * bpp:x * bpp + 3]
    return r * 256.0 + g + b / 256.0 - 32768.0


def merc(lon, lat):
    x = (lon + 180.0) / 360.0
    y = (1.0 - math.asinh(math.tan(math.radians(lat))) / math.pi) / 2.0
    return x, y


def height(folder, z, lat, lon):
    cache = {}

    def px(gx, gy):
        size = 256
        tx, ty = gx // size, gy // size
        if (tx, ty) not in cache:
            w, h, bpp, rows = read_png(os.path.join(folder, str(z), str(tx), "%d.png" % ty))
            cache[(tx, ty)] = (rows, bpp)
        rows, bpp = cache[(tx, ty)]
        return terrarium(rows, bpp, gx % size, gy % size)

    span = (1 << z) * 256
    mx, my = merc(lon, lat)
    gx, gy = mx * span - 0.5, my * span - 0.5
    fx, fy = math.floor(gx), math.floor(gy)
    tx, ty = gx - fx, gy - fy
    v = [[px(fx + i, fy + j) for i in range(2)] for j in range(2)]
    top = v[0][0] + (v[0][1] - v[0][0]) * tx
    bot = v[1][0] + (v[1][1] - v[1][0]) * tx
    return top + (bot - top) * ty


if __name__ == "__main__":
    if "--pixel" in sys.argv:
        folder, z = sys.argv[1], int(sys.argv[2])
        x, y, qx, qy = [int(v) for v in sys.argv[4:8]]
        w, h, bpp, rows = read_png(os.path.join(folder, str(z), str(x), "%d.png" % y))
        print("%.4f" % terrarium(rows, bpp, qx, qy))
    else:
        print("%.4f" % height(sys.argv[1], int(sys.argv[2]), float(sys.argv[3]), float(sys.argv[4])))
