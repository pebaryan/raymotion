"""A small PMTiles v3 / MBTiles toolkit for tools/fetch_geo.py (Python standard library only).

- read a PMTiles archive from a file or an https URL (HTTP range requests; nothing else is downloaded)
- cut a bounding box and a zoom range out of it into a new, small archive (PMTiles or MBTiles)
- Terrarium tile helpers

PMTiles v3: https://github.com/protomaps/PMTiles/blob/main/spec/v3/spec.md . Directories and tiles
may be gzip or uncompressed (brotli and zstd archives are refused with a clear message).
"""
import gzip
import json
import math
import os
import sqlite3
import struct
import urllib.request

USER_AGENT = "raymotion-fetch-geo/1.0 (offline data tool)"
HEADER_LEN = 127
COMPRESSION = {0: "unknown", 1: "none", 2: "gzip", 3: "brotli", 4: "zstd"}
TILE_TYPE = {0: "unknown", 1: "mvt", 2: "png", 3: "jpeg", 4: "webp", 5: "avif"}


# ---------------------------------------------------------------- tile ids (Hilbert curve)
def _rotate(n, x, y, rx, ry):
    if ry == 0:
        if rx == 1:
            x = n - 1 - x
            y = n - 1 - y
        x, y = y, x
    return x, y


def zxy_to_tileid(z, x, y):
    if z > 31:
        raise ValueError("zoom too large")
    acc = ((1 << (z * 2)) - 1) // 3
    n = 1 << z
    d = 0
    s = n // 2
    tx, ty = x, y
    while s > 0:
        rx = 1 if (tx & s) > 0 else 0
        ry = 1 if (ty & s) > 0 else 0
        d += s * s * ((3 * rx) ^ ry)
        tx, ty = _rotate(n, tx, ty, rx, ry)
        s //= 2
    return acc + d


def tileid_to_zxy(tileid):
    z = 0
    acc = 0
    while True:
        count = 1 << (z * 2)
        if tileid < acc + count:
            break
        acc += count
        z += 1
    t = tileid - acc
    x = y = 0
    s = 1
    n = 1 << z
    while s < n:
        rx = 1 & (t // 2)
        ry = 1 & (t ^ rx)
        x, y = _rotate(s, x, y, rx, ry)
        x += s * rx
        y += s * ry
        t //= 4
        s *= 2
    return z, x, y


# ---------------------------------------------------------------- varints and directories
def read_varint(buf, pos):
    result = 0
    shift = 0
    while True:
        b = buf[pos]
        pos += 1
        result |= (b & 0x7F) << shift
        if b < 0x80:
            return result, pos
        shift += 7


def write_varint(value):
    out = bytearray()
    while True:
        b = value & 0x7F
        value >>= 7
        if value:
            out.append(b | 0x80)
        else:
            out.append(b)
            return bytes(out)


def parse_directory(buf):
    """-> list of (tile_id, offset, length, run_length)."""
    n, pos = read_varint(buf, 0)
    ids, runs, lengths, offsets = [], [], [], []
    last = 0
    for _ in range(n):
        d, pos = read_varint(buf, pos)
        last += d
        ids.append(last)
    for _ in range(n):
        v, pos = read_varint(buf, pos)
        runs.append(v)
    for _ in range(n):
        v, pos = read_varint(buf, pos)
        lengths.append(v)
    for i in range(n):
        v, pos = read_varint(buf, pos)
        if v == 0 and i > 0:
            offsets.append(offsets[i - 1] + lengths[i - 1])
        else:
            offsets.append(v - 1)
    return list(zip(ids, offsets, lengths, runs))


def serialize_directory(entries):
    out = bytearray(write_varint(len(entries)))
    last = 0
    for e in entries:
        out += write_varint(e[0] - last)
        last = e[0]
    for e in entries:
        out += write_varint(e[3])
    for e in entries:
        out += write_varint(e[2])
    prev_end = None
    for i, e in enumerate(entries):
        if i > 0 and e[1] == entries[i - 1][1] + entries[i - 1][2]:
            out += write_varint(0)
        else:
            out += write_varint(e[1] + 1)
    return bytes(out)


def decompress(data, kind):
    if kind in (0, 1):
        return data
    if kind == 2:
        return gzip.decompress(data)
    raise RuntimeError("this archive uses %s compression, which this tool cannot read; "
                       "use a gzip build (the Protomaps daily builds are gzip)" % COMPRESSION.get(kind, kind))


# ---------------------------------------------------------------- reading
class Source:
    """Bytes of a local file or an https URL, by range."""

    def __init__(self, where):
        self.where = where
        self.remote = where.startswith("http://") or where.startswith("https://")
        self.requests = 0
        self.bytes = 0
        if not self.remote:
            self.f = open(where, "rb")

    def read(self, offset, length):
        self.requests += 1
        self.bytes += length
        if not self.remote:
            self.f.seek(offset)
            return self.f.read(length)
        req = urllib.request.Request(self.where, headers={
            "User-Agent": USER_AGENT, "Range": "bytes=%d-%d" % (offset, offset + length - 1)})
        with urllib.request.urlopen(req, timeout=120) as r:
            data = r.read()
        if len(data) != length:
            raise RuntimeError("short read from %s: wanted %d bytes, got %d (does the server support ranges?)"
                               % (self.where, length, len(data)))
        return data


class Header:
    def __init__(self, b):
        if b[:7] != b"PMTiles" or b[7] != 3:
            raise RuntimeError("not a PMTiles version 3 archive")
        (self.root_off, self.root_len, self.meta_off, self.meta_len, self.leaf_off, self.leaf_len,
         self.data_off, self.data_len, self.addressed, self.entries, self.contents) = struct.unpack_from("<11Q", b, 8)
        (self.clustered, self.internal_comp, self.tile_comp, self.tile_type, self.min_zoom, self.max_zoom) = struct.unpack_from("<6B", b, 96)
        (self.min_lon, self.min_lat, self.max_lon, self.max_lat) = [v / 1e7 for v in struct.unpack_from("<4i", b, 102)]
        self.center_zoom = b[118]
        (self.center_lon, self.center_lat) = [v / 1e7 for v in struct.unpack_from("<2i", b, 119)]


class PMTiles:
    def __init__(self, where):
        self.src = Source(where)
        raw = self.src.read(0, 16384)
        self.header = Header(raw[:HEADER_LEN])
        h = self.header
        self.root = parse_directory(decompress(raw[h.root_off:h.root_off + h.root_len], h.internal_comp))
        self.leaves = {}
        self.metadata = {}
        if h.meta_len:
            try:
                self.metadata = json.loads(decompress(self.src.read(h.meta_off, h.meta_len), h.internal_comp))
            except Exception:
                self.metadata = {}

    def _leaf(self, off, length):
        key = (off, length)
        if key not in self.leaves:
            h = self.header
            self.leaves[key] = parse_directory(decompress(self.src.read(h.leaf_off + off, length), h.internal_comp))
        return self.leaves[key]

    def find(self, tileid):
        """-> (offset, length) in the tile data, or None."""
        entries = self.root
        for _ in range(4):
            lo, hi = 0, len(entries) - 1
            hit = None
            while lo <= hi:
                mid = (lo + hi) // 2
                if entries[mid][0] <= tileid:
                    hit = mid
                    lo = mid + 1
                else:
                    hi = mid - 1
            if hit is None:
                return None
            e = entries[hit]
            if e[3] > 0:
                if tileid < e[0] + e[3]:
                    return e[1], e[2]
                return None
            entries = self._leaf(e[1], e[2])
        return None

    def tile(self, z, x, y):
        """The tile's stored bytes (still compressed as the archive says), or None."""
        loc = self.find(zxy_to_tileid(z, x, y))
        if loc is None:
            return None
        return self.src.read(self.header.data_off + loc[0], loc[1])


# ---------------------------------------------------------------- geography
def lonlat_to_tile(lon, lat, z):
    n = 1 << z
    lat = max(-85.0511287798, min(85.0511287798, lat))
    x = int((lon + 180.0) / 360.0 * n)
    y = int((1.0 - math.asinh(math.tan(math.radians(lat))) / math.pi) / 2.0 * n)
    return max(0, min(n - 1, x)), max(0, min(n - 1, y))


def tiles_in_bbox(west, south, east, north, z):
    x0, y1 = lonlat_to_tile(west, south, z)
    x1, y0 = lonlat_to_tile(east, north, z)
    return [(x, y) for x in range(x0, x1 + 1) for y in range(y0, y1 + 1)]


def tile_bounds(z, x, y):
    n = 1 << z
    west = x / n * 360.0 - 180.0
    east = (x + 1) / n * 360.0 - 180.0
    north = math.degrees(math.atan(math.sinh(math.pi * (1 - 2 * y / n))))
    south = math.degrees(math.atan(math.sinh(math.pi * (1 - 2 * (y + 1) / n))))
    return west, south, east, north


# ---------------------------------------------------------------- writing
def write_pmtiles(path, tiles, bounds, metadata, tile_comp=2, tile_type=1):
    """tiles: dict (z, x, y) -> bytes (stored form, compressed as `tile_comp` says). bounds: west, south, east, north."""
    items = sorted((zxy_to_tileid(*k), v) for k, v in tiles.items())
    data = bytearray()
    entries = []
    seen = {}
    for tid, blob in items:
        if blob in seen:
            off, ln = seen[blob]
        else:
            off, ln = len(data), len(blob)
            data += blob
            seen[blob] = (off, ln)
        if entries and entries[-1][0] + entries[-1][3] == tid and entries[-1][1] == off and entries[-1][2] == ln:
            e = entries[-1]
            entries[-1] = (e[0], e[1], e[2], e[3] + 1)
        else:
            entries.append((tid, off, ln, 1))
    root = gzip.compress(serialize_directory(entries), mtime=0)
    meta = gzip.compress(json.dumps(metadata, separators=(",", ":")).encode("utf-8"), mtime=0)
    zooms = [k[0] for k in tiles]
    root_off = HEADER_LEN
    meta_off = root_off + len(root)
    leaf_off = meta_off + len(meta)
    data_off = leaf_off
    clustered = 1
    minlon, minlat, maxlon, maxlat = bounds
    hdr = bytearray(b"PMTiles") + bytes([3])
    hdr += struct.pack("<11Q", root_off, len(root), meta_off, len(meta), leaf_off, 0, data_off, len(data),
                       len(items), len(entries), len(seen))
    hdr += struct.pack("<6B", clustered, 2, tile_comp, tile_type, min(zooms), max(zooms))
    hdr += struct.pack("<4i", int(minlon * 1e7), int(minlat * 1e7), int(maxlon * 1e7), int(maxlat * 1e7))
    hdr += struct.pack("<B2i", min(max(zooms), 14), int((minlon + maxlon) / 2 * 1e7), int((minlat + maxlat) / 2 * 1e7))
    assert len(hdr) == HEADER_LEN, len(hdr)
    with open(path, "wb") as f:
        f.write(hdr)
        f.write(root)
        f.write(meta)
        f.write(data)
    return len(items), len(entries)


def write_mbtiles(path, tiles, metadata, tile_format):
    if os.path.exists(path):
        os.remove(path)
    db = sqlite3.connect(path)
    db.execute("CREATE TABLE metadata (name text, value text)")
    db.execute("CREATE TABLE tiles (zoom_level integer, tile_column integer, tile_row integer, tile_data blob)")
    db.execute("CREATE UNIQUE INDEX tile_index ON tiles (zoom_level, tile_column, tile_row)")
    for k, v in metadata.items():
        if not k.startswith("_"):
            db.execute("INSERT INTO metadata VALUES (?, ?)", (k, v if isinstance(v, str) else json.dumps(v)))
    db.execute("INSERT INTO metadata VALUES ('format', ?)", (tile_format,))
    for (z, x, y), blob in tiles.items():
        db.execute("INSERT INTO tiles VALUES (?, ?, ?, ?)", (z, x, (1 << z) - 1 - y, blob))
    db.commit()
    db.close()


# ---------------------------------------------------------------- cutting
def cut(source, bbox, min_zoom, max_zoom, margin_tiles=0, log=print):
    """Reads every tile that touches `bbox` (west, south, east, north) at zooms min_zoom..max_zoom from `source`
    (a PMTiles path or URL). Returns (tiles, pm), tiles a dict (z, x, y) -> stored bytes."""
    pm = PMTiles(source)
    h = pm.header
    log("source: %s  zoom %d..%d  tiles %s  compression %s" % (
        source, h.min_zoom, h.max_zoom, TILE_TYPE.get(h.tile_type), COMPRESSION.get(h.tile_comp)))
    west, south, east, north = bbox
    tiles = {}
    for z in range(max(min_zoom, h.min_zoom), min(max_zoom, h.max_zoom) + 1):
        want = tiles_in_bbox(west, south, east, north, z)
        n = 1 << z
        if margin_tiles:
            xs = [t[0] for t in want]
            ys = [t[1] for t in want]
            want = [(x, y) for x in range(max(0, min(xs) - margin_tiles), min(n - 1, max(xs) + margin_tiles) + 1)
                    for y in range(max(0, min(ys) - margin_tiles), min(n - 1, max(ys) + margin_tiles) + 1)]
        got = 0
        for x, y in want:
            blob = pm.tile(z, x, y)
            if blob is not None:
                tiles[(z, x, y)] = blob
                got += 1
        log("  z%-2d %3d of %3d tiles" % (z, got, len(want)))
    log("read %d requests, %.1f MB from the source" % (pm.src.requests, pm.src.bytes / 1e6))
    return tiles, pm


def terrarium_pixel_height(r, g, b):
    return r * 256.0 + g + b / 256.0 - 32768.0
