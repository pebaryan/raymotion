"""Builds the small tile archives that tests/geodata_tests.cpp reads (tests/data/geo/), from the bundled Vienna sample.

    python tools/make_geo_fixtures.py

  mini-vector.mbtiles   four vector tiles (z0, z8, z14, z15) in an MBTiles file with 1 KB pages, so that every tile
                        is stored on a chain of overflow pages; rows are TMS (flipped) as the MBTiles spec says
  mini-raster.mbtiles   one Terrarium PNG tile (z8, 4096-byte pages)
  mini-raster.pmtiles   the same picture in a PMTiles archive (uncompressed tiles, type png)
"""
import os
import sqlite3
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import pmtiles_lib as pm  # noqa: E402

ROOT = os.path.dirname(HERE)
OUT = os.path.join(ROOT, "tests", "data", "geo")
VIENNA = os.path.join(ROOT, "assets", "data", "geo", "vienna")


def mbtiles(path, tiles, fmt, name, page_size):
    if os.path.exists(path):
        os.remove(path)
    db = sqlite3.connect(path)
    db.execute("PRAGMA page_size=%d" % page_size)
    db.execute("CREATE TABLE metadata (name text, value text)")
    db.execute("CREATE TABLE tiles (zoom_level integer, tile_column integer, tile_row integer, tile_data blob)")
    db.execute("CREATE UNIQUE INDEX tile_index ON tiles (zoom_level, tile_column, tile_row)")
    for k, v in (("name", name), ("format", fmt), ("minzoom", str(min(t[0] for t in tiles))),
                 ("maxzoom", str(max(t[0] for t in tiles))),
                 ("attribution", "test fixture cut from the bundled Vienna sample")):
        db.execute("INSERT INTO metadata VALUES (?, ?)", (k, v))
    for (z, x, y), blob in sorted(tiles.items()):
        db.execute("INSERT INTO tiles VALUES (?, ?, ?, ?)", (z, x, (1 << z) - 1 - y, blob))
    db.commit()
    db.close()


def main():
    os.makedirs(OUT, exist_ok=True)
    src = pm.PMTiles(os.path.join(VIENNA, "vienna.pmtiles"))
    vec = {}
    for z, x, y in ((0, 0, 0), (8, 139, 88), (14, 8937, 5681), (15, 17874, 11362)):
        vec[(z, x, y)] = src.tile(z, x, y)
    mbtiles(os.path.join(OUT, "mini-vector.mbtiles"), vec, "pbf", "mini vector", 1024)
    with open(os.path.join(VIENNA, "dem", "8", "139", "88.png"), "rb") as f:
        png = f.read()
    raster = {(8, 139, 88): png}
    mbtiles(os.path.join(OUT, "mini-raster.mbtiles"), raster, "png", "mini raster", 4096)
    pm.write_pmtiles(os.path.join(OUT, "mini-raster.pmtiles"), raster, (15.0, 47.5, 16.5, 48.5), {"name": "mini raster"},
                     tile_comp=1, tile_type=2)
    for n in sorted(os.listdir(OUT)):
        print("%-24s %8d bytes" % (n, os.path.getsize(os.path.join(OUT, n))))


if __name__ == "__main__":
    main()
