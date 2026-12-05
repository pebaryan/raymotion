"""Offline data for raymotion's geo:: and planet:: (S4 of 0.16). Run once, by hand, with network access.
Nothing at render time touches the network; the renderer reads the files this writes.

Python standard library only (urllib, gzip, sqlite3, struct): there is nothing to install.

    python tools/fetch_geo.py ne10                      Natural Earth 1:10m into assets/data/geo/*-10m.geojson
    python tools/fetch_geo.py dem --bbox W,S,E,N --zoom 8-12 [--out DIR]
                                                        Terrarium DEM tiles (AWS Terrain Tiles) as DIR/z/x/y.png
    python tools/fetch_geo.py osm --bbox W,S,E,N --zoom 0-15 [--source URL_OR_FILE] [--out FILE]
                                                        an OpenStreetMap vector extract (PMTiles or MBTiles)
    python tools/fetch_geo.py cut SOURCE.pmtiles --bbox W,S,E,N --out FILE
                                                        the same, from a PMTiles file you already have
    python tools/fetch_geo.py city NAME                 dem + osm for a named place (vienna, or --bbox/--name)
    python tools/fetch_geo.py info FILE.pmtiles         what is in an archive
    python tools/fetch_geo.py licences                  the licence and attribution of every source

Where things go (gitignored, except assets/data/geo/vienna/, which ships with the repo):
    assets/data/geo/countries-10m.geojson ... cities-10m.geojson   geo:: picks them up when present
    assets/data/geo/downloads/       the raw Natural Earth files
    assets/data/geo/dem/<name>/      Terrarium tiles
    assets/data/geo/osm/<name>.pmtiles   vector extracts

Idempotent: a file that is already there is not fetched again (--force fetches it anew). Requests carry a
generic User-Agent and nothing else about you. The OSM extract is read from the Protomaps daily planet build
(https://build.protomaps.com) with HTTP range requests, so only the tiles you ask for are downloaded.
"""
import argparse
import datetime
import os
import sys
import urllib.error
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import pmtiles_lib as pm  # noqa: E402

ROOT = os.path.dirname(HERE)
GEO = os.path.join(ROOT, "assets", "data", "geo")
UA = pm.USER_AGENT

NE_URL = "https://raw.githubusercontent.com/nvkelso/natural-earth-vector/v5.1.2/geojson/ne_%sm_%s.geojson"
NE_PARTS = ["admin_0_countries", "land", "lakes", "rivers_lake_centerlines", "populated_places_simple"]
TERRARIUM_URL = "https://s3.amazonaws.com/elevation-tiles-prod/terrarium/%d/%d/%d.png"
PROTOMAPS_BUILD = "https://build.protomaps.com/%s.pmtiles"

PLACES = {
    # name: (west, south, east, north) of a ~2 x 2 km patch, and the DEM box (a wider one)
    "vienna": {"bbox": (16.3616, 48.2015, 16.3885, 48.2195), "dem": (16.18, 48.09, 16.58, 48.33)},
}

LICENCES = {
    "ne": ("Natural Earth", "Public domain. No permission needed; credit is kind: \"Made with Natural Earth.\"\n"
           "    https://www.naturalearthdata.com/about/terms-of-use/"),
    "dem": ("Terrain Tiles on AWS (Terrarium encoding)",
            "Open data on the AWS Open Data programme. Each source needs its own credit; required text:\n"
            "    ArcticDEM terrain data DEM(s) were created from DigitalGlobe, Inc., imagery and funded under National\n"
            "    Science Foundation awards 1043681, 1559691, and 1542736; Australia terrain data (c) Commonwealth of\n"
            "    Australia (Geoscience Australia) 2017; Austria terrain data (c) offene Daten Oesterreichs - Digitales\n"
            "    Gelaendemodell (DGM) Oesterreich; Canada terrain data contains information licensed under the Open\n"
            "    Government Licence - Canada; Europe terrain data produced using Copernicus data and information funded\n"
            "    by the European Union - EU-DEM layers; Global ETOPO1 terrain data U.S. National Oceanic and Atmospheric\n"
            "    Administration; Mexico terrain data source: INEGI, Continental relief, 2016; New Zealand terrain data\n"
            "    Copyright 2011 Crown copyright (c) Land Information New Zealand and the New Zealand Government;\n"
            "    Norway terrain data (c) Kartverket; United Kingdom terrain data (c) Environment Agency copyright and/or\n"
            "    database right 2015; United States 3DEP (formerly NED) and global GMTED2010 and SRTM terrain data\n"
            "    courtesy of the U.S. Geological Survey.\n"
            "    https://github.com/tilezen/joerd/blob/master/docs/attribution.md"),
    "osm": ("OpenStreetMap, as Protomaps basemap tiles",
            "(c) OpenStreetMap contributors. The data is under the Open Database Licence (ODbL) 1.0: you must credit\n"
            "    \"(c) OpenStreetMap contributors\" and, if you publish a changed database, share it alike. A picture made\n"
            "    from it (a render, a film) is a Produced Work: credit, no share-alike.\n"
            "    https://www.openstreetmap.org/copyright   https://opendatacommons.org/licenses/odbl/1-0/\n"
            "    The tiles are the Protomaps basemap schema (https://docs.protomaps.com/basemaps/layers), built daily\n"
            "    from OSM at https://maps.protomaps.com/builds . Please keep your use of the build server to extracts."),
}


def say(*a):
    print(*a, flush=True)


def licence(key):
    name, text = LICENCES[key]
    say("  licence  [%s]\n    %s" % (name, text))


def get(url, dest, force=False):
    if os.path.exists(dest) and os.path.getsize(dest) > 0 and not force:
        return False
    os.makedirs(os.path.dirname(dest), exist_ok=True)
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    with urllib.request.urlopen(req, timeout=120) as r:
        data = r.read()
    tmp = dest + ".part"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, dest)
    return True


def parse_bbox(text):
    w, s, e, n = [float(v) for v in text.split(",")]
    if not (-180 <= w < e <= 180 and -85.06 <= s < n <= 85.06):
        raise SystemExit("--bbox west,south,east,north in degrees (west < east, south < north, within Web Mercator)")
    return w, s, e, n


def parse_zoom(text, default):
    if not text:
        return default
    a, _, b = text.partition("-")
    return int(a), int(b or a)


# ---------------------------------------------------------------- Natural Earth 1:10m
def cmd_ne10(args):
    down = os.path.join(GEO, "downloads", "ne10")
    made = 0
    for part in NE_PARTS:
        dest = os.path.join(down, "ne_10m_%s.geojson" % part)
        if get(NE_URL % (10, part), dest, args.force):
            say("fetched %s (%.1f MB)" % (os.path.basename(dest), os.path.getsize(dest) / 1e6))
            made += 1
        else:
            say("have    %s" % os.path.basename(dest))
    outs = [os.path.join(GEO, n + "-10m.geojson") for n in ("countries", "land", "lakes", "rivers", "cities")]
    if made or args.force or not all(os.path.exists(o) for o in outs):
        import make_geo_data
        make_geo_data.main(down, GEO, "10")
    else:
        say("have    the five *-10m.geojson files (use --force to build them again)")
    licence("ne")


# ---------------------------------------------------------------- DEM
def cmd_dem(args):
    bbox = parse_bbox(args.bbox)
    z0, z1 = parse_zoom(args.zoom, (8, 12))
    out = args.out or os.path.join(GEO, "dem", args.name or "region")
    got = have = 0
    for z in range(z0, z1 + 1):
        for x, y in pm.tiles_in_bbox(*bbox, z):
            dest = os.path.join(out, str(z), str(x), "%d.png" % y)
            try:
                if get(TERRARIUM_URL % (z, x, y), dest, args.force):
                    got += 1
                else:
                    have += 1
            except urllib.error.HTTPError as e:
                say("  z%d/%d/%d: %s (skipped)" % (z, x, y, e))
    say("DEM tiles in %s: %d fetched, %d already there" % (out, got, have))
    say("  use:  world.planetDem(\"%s\", \"terrarium\");" % os.path.relpath(out, ROOT).replace("\\", "/"))
    licence("dem")


# ---------------------------------------------------------------- OSM vector extract
def latest_build():
    today = datetime.date.today()
    for back in range(0, 10):
        d = (today - datetime.timedelta(days=back)).strftime("%Y%m%d")
        url = PROTOMAPS_BUILD % d
        req = urllib.request.Request(url, method="HEAD", headers={"User-Agent": UA})
        try:
            with urllib.request.urlopen(req, timeout=60):
                return url
        except urllib.error.HTTPError:
            continue
    raise SystemExit("no Protomaps build found in the last ten days; pass --source with a URL or a .pmtiles file")


def cmd_osm(args):
    bbox = parse_bbox(args.bbox)
    z0, z1 = parse_zoom(args.zoom, (0, 15))
    out = args.out or os.path.join(GEO, "osm", (args.name or "extract") + ".pmtiles")
    if os.path.exists(out) and not args.force:
        say("have    %s (use --force to cut it again)" % out)
        licence("osm")
        return
    source = getattr(args, "source", None) or getattr(args, "cut_from", None) or latest_build()
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    tiles, src = pm.cut(source, bbox, z0, z1, args.margin, say)
    if not tiles:
        raise SystemExit("no tiles in that box and zoom range")
    meta = dict(src.metadata)
    meta["attribution"] = "(c) OpenStreetMap contributors (ODbL 1.0); Protomaps basemap schema"
    meta["extract"] = {"bbox": list(bbox), "zoom": [z0, z1], "source": os.path.basename(source.split("?")[0])}
    h = src.header
    if out.endswith(".mbtiles"):
        fmt = {1: "pbf", 2: "png", 3: "jpg", 4: "webp"}.get(h.tile_type, "pbf")
        pm.write_mbtiles(out, tiles, meta, fmt)
        n = len(tiles)
    else:
        n, _ = pm.write_pmtiles(out, tiles, bbox, meta, h.tile_comp, h.tile_type)
    say("wrote %s: %d tiles, %.2f MB" % (out, n, os.path.getsize(out) / 1e6))
    licence("osm")


def cmd_info(args):
    p = pm.PMTiles(args.file)
    h = p.header
    say("%s: PMTiles v3, %s tiles, tile compression %s, zoom %d..%d, bounds %.4f,%.4f,%.4f,%.4f, %d tiles" % (
        args.file, pm.TILE_TYPE.get(h.tile_type), pm.COMPRESSION.get(h.tile_comp), h.min_zoom, h.max_zoom,
        h.min_lon, h.min_lat, h.max_lon, h.max_lat, h.addressed))
    for k in ("attribution", "name", "version", "extract"):
        if k in p.metadata:
            say("  %s: %s" % (k, p.metadata[k]))


def cmd_city(args):
    spec = PLACES.get((args.name or "").lower())
    if args.bbox:
        spec = {"bbox": parse_bbox(args.bbox), "dem": parse_bbox(args.dem_bbox) if args.dem_bbox else None}
    if not spec:
        raise SystemExit("city: give a known name (%s) or --name X --bbox W,S,E,N" % ", ".join(PLACES))
    name = args.name or "city"
    dem_box = spec["dem"] or (spec["bbox"][0] - 0.1, spec["bbox"][1] - 0.07, spec["bbox"][2] + 0.1, spec["bbox"][3] + 0.07)
    args.bbox = ",".join(str(v) for v in dem_box)
    args.zoom = "8-12"
    cmd_dem(args)
    args.bbox = ",".join(str(v) for v in spec["bbox"])
    args.zoom = "0-15"
    args.out = None
    cmd_osm(args)


def cmd_licences(_):
    for key in ("ne", "dem", "osm"):
        licence(key)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)

    def common(p, bbox=False):
        p.add_argument("--force", action="store_true", help="fetch or write again even if the file exists")
        p.add_argument("--name", help="a name for the output folder or file")
        p.add_argument("--out", help="output folder (dem) or file (osm, cut)")
        if bbox:
            p.add_argument("--bbox", help="west,south,east,north in degrees")
            p.add_argument("--zoom", help="a zoom or a range, e.g. 8-12")

    common(sub.add_parser("ne10"))
    common(sub.add_parser("dem"), True)
    p = sub.add_parser("osm")
    common(p, True)
    p.add_argument("--source", help="a PMTiles file or https URL (default: the newest Protomaps build)")
    p.add_argument("--margin", type=int, default=0, help="extra tiles round the box at every zoom")
    p = sub.add_parser("cut")
    common(p, True)
    p.add_argument("cut_from", help="the PMTiles file to cut from (local path or URL)")
    p.add_argument("--margin", type=int, default=0)
    p = sub.add_parser("city")
    common(p, True)
    p.add_argument("--source")
    p.add_argument("--margin", type=int, default=0)
    p.add_argument("--dem-bbox", help="a wider box for the DEM")
    p = sub.add_parser("info")
    p.add_argument("file")
    sub.add_parser("licences")
    args = ap.parse_args()
    if args.cmd == "cut":
        args.source = None
        args.cmd = "osm"
    {"ne10": cmd_ne10, "dem": cmd_dem, "osm": cmd_osm, "city": cmd_city, "info": cmd_info, "licences": cmd_licences}[args.cmd](args)


if __name__ == "__main__":
    main()
