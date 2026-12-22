# Bundled geographic data

| Files | What | Source | Licence |
|---|---|---|---|
| `*-110m.geojson` | countries, land, lakes, rivers, populated places | Natural Earth 1:110m, converted by `tools/make_geo_data.py` | public domain |
| `*-50m.geojson` | the same at 1:50m (3.92 MB) | Natural Earth 1:50m, `python tools/make_geo_data.py 50` | public domain |
| `*-10m.geojson` | the same at 1:10m, **not shipped** (gitignored) | `python tools/fetch_geo.py ne10` | public domain |
| `vienna/` | one OpenStreetMap + terrain sample of Vienna (8.49 MB) | see `vienna/ATTRIBUTION.md` | ODbL 1.0, and the terrain credits there |

Natural Earth is in the public domain (https://www.naturalearthdata.com/about/terms-of-use/); a credit is kind:
"Made with Natural Earth."

## The whole Earth (optional, S7b): `earth/` (gitignored, `python tools/fetch_geo.py earth`)

| Files | What | Source | Licence |
|---|---|---|---|
| `earth/colour-8192x4096.jpg` (5.3 MB) | global colour, de-shaded (hill shading removed) | Natural Earth, "Natural Earth I with Shaded Relief and Water" 1:50m (`NE1_50M_SR_W.zip`) | public domain |
| `earth/elevation-8640x4320.png` (42.3 MB) | coarse global heights, whole metres, Terrarium encoding | AWS Terrain Tiles z5 (NOAA ETOPO1, USGS GMTED2010 at that zoom) | public domain; credit as in `vienna/ATTRIBUTION.md` |

The engine uses them when present; a checkout without them looks as before (`RM_NO_EARTH_DATA=1` forces that). The fetch needs numpy and Pillow.
