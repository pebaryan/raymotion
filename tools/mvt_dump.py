"""An independent Mapbox Vector Tile decoder (Python, no dependencies) used to cross-check the C++ reader.

    python tools/mvt_dump.py assets/data/geo/vienna/vienna.pmtiles 15 17846 11300        counts per layer
    python tools/mvt_dump.py FILE.pmtiles Z X Y --features LAYER                          every feature of a layer

It shares only the PMTiles directory code with the rest of the tools (pmtiles_lib.py); the protobuf and the
geometry commands are decoded here from the specification
(https://github.com/mapbox/vector-tile-spec/tree/master/2.1).
"""
import gzip
import struct
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pmtiles_lib as pm  # noqa: E402


def varint(buf, pos):
    r = 0
    s = 0
    while True:
        b = buf[pos]
        pos += 1
        r |= (b & 0x7F) << s
        if b < 0x80:
            return r, pos
        s += 7


def fields(buf):
    """Yields (field number, wire type, value) of one protobuf message."""
    pos = 0
    while pos < len(buf):
        key, pos = varint(buf, pos)
        num, wt = key >> 3, key & 7
        if wt == 0:
            v, pos = varint(buf, pos)
        elif wt == 2:
            n, pos = varint(buf, pos)
            v = buf[pos:pos + n]
            pos += n
        elif wt == 1:
            v = buf[pos:pos + 8]
            pos += 8
        elif wt == 5:
            v = buf[pos:pos + 4]
            pos += 4
        else:
            raise ValueError("wire type %d" % wt)
        yield num, wt, v


def zigzag(n):
    return (n >> 1) ^ -(n & 1)


def geometry(cmds):
    """-> list of parts; each part a list of (x, y); a polygon ring is closed by repeating its first point."""
    parts, cur = [], None
    x = y = 0
    i = 0
    while i < len(cmds):
        c = cmds[i]
        i += 1
        cid, count = c & 7, c >> 3
        for _ in range(count):
            if cid in (1, 2):
                x += zigzag(cmds[i])
                y += zigzag(cmds[i + 1])
                i += 2
                if cid == 1:
                    cur = [(x, y)]
                    parts.append(cur)
                else:
                    cur.append((x, y))
            elif cid == 7:
                cur.append(cur[0])
    return parts


def decode(data):
    layers = {}
    for num, wt, lay in fields(data):
        if num != 3:
            continue
        name, extent, keys, vals, feats = "", 4096, [], [], []
        for n2, w2, v2 in fields(lay):
            if n2 == 1:
                name = v2.decode("utf-8")
            elif n2 == 2:
                feats.append(v2)
            elif n2 == 3:
                keys.append(v2.decode("utf-8"))
            elif n2 == 4:
                val = None
                for n3, w3, v3 in fields(v2):
                    val = {1: lambda: v3.decode("utf-8"), 2: lambda: v3, 3: lambda: v3, 4: lambda: v3,
                           5: lambda: v3, 6: lambda: zigzag(v3), 7: lambda: bool(v3)}[n3]()
                    if n3 == 2: val = struct.unpack("<f", v3)[0]
                    if n3 == 3: val = struct.unpack("<d", v3)[0]
                vals.append(val)
            elif n2 == 5:
                extent = v2
        out = []
        for f in feats:
            gtype, tags, geom, fid = 0, [], [], None
            for n3, w3, v3 in fields(f):
                if n3 == 1:
                    fid = v3
                elif n3 == 2:
                    p = 0
                    while p < len(v3):
                        t, p = varint(v3, p)
                        tags.append(t)
                elif n3 == 3:
                    gtype = v3
                elif n3 == 4:
                    p = 0
                    while p < len(v3):
                        t, p = varint(v3, p)
                        geom.append(t)
            props = {keys[tags[k]]: vals[tags[k + 1]] for k in range(0, len(tags), 2)}
            out.append({"id": fid, "type": gtype, "props": props, "parts": geometry(geom)})
        layers[name] = {"extent": extent, "features": out}
    return layers


def load_tile(path, z, x, y):
    p = pm.PMTiles(path)
    raw = p.tile(z, x, y)
    if raw is None:
        raise SystemExit("no tile %d/%d/%d" % (z, x, y))
    return decode(gzip.decompress(raw) if raw[:2] == b"\x1f\x8b" else raw)


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    layers = load_tile(sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4]))
    if "--features" in sys.argv:
        want = sys.argv[sys.argv.index("--features") + 1]
        for i, f in enumerate(layers[want]["features"]):
            print(i, f["type"], f["props"], f["parts"][:2] if len(f["parts"]) > 1 else f["parts"])
    else:
        for name, lay in layers.items():
            kinds = {}
            for f in lay["features"]:
                kinds[f["type"]] = kinds.get(f["type"], 0) + 1
            pts = sum(len(p) for f in lay["features"] for p in f["parts"])
            rings = [r for f in lay["features"] if f["type"] == 3 for r in f["parts"]]
            outer = sum(1 for r in rings if sum(r[i][0] * r[i + 1][1] - r[i + 1][0] * r[i][1] for i in range(len(r) - 1)) > 0)
            print("%-10s extent %d  features %4d  by type %s  vertices %d  rings %d outer %d" % (name, lay["extent"], len(lay["features"]), kinds, pts, len(rings), outer))
