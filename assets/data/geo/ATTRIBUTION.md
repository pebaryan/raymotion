# Bundled geographic data

| Files | What | Source | Licence |
|---|---|---|---|
| `*-110m.geojson` | countries, land, lakes, rivers, populated places | Natural Earth 1:110m, converted by `tools/make_geo_data.py` | public domain |
| `*-50m.geojson` | the same at 1:50m (3.92 MB) | Natural Earth 1:50m, `python tools/make_geo_data.py 50` | public domain |
| `*-10m.geojson` | the same at 1:10m, **not shipped** (gitignored) | `python tools/fetch_geo.py ne10` | public domain |
| `vienna/` | one OpenStreetMap + terrain sample of Vienna (8.49 MB) | see `vienna/ATTRIBUTION.md` | ODbL 1.0, and the terrain credits there |

Natural Earth is in the public domain (https://www.naturalearthdata.com/about/terms-of-use/); a credit is kind:
"Made with Natural Earth."
