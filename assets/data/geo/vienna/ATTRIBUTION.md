# Vienna sample (about 2 x 2 km, Innere Stadt and its surroundings)

Bounds 16.3616, 48.2015 to 16.3885, 48.2195 (west, south, east, north).

- `vienna.pmtiles` (3 293 521 bytes, 30 tiles, zoom 0 to 15): OpenStreetMap vector tiles in the Protomaps basemap
  schema (v4.15.2), cut from the Protomaps daily planet build of 2026-12-05 with `tools/fetch_geo.py city vienna`.
  Credit: **(c) OpenStreetMap contributors.** Licence: Open Database Licence 1.0
  (https://www.openstreetmap.org/copyright, https://opendatacommons.org/licenses/odbl/1-0/). A render or film made from
  it is a Produced Work: credit, no share-alike. If you publish a changed copy of the data itself, share it alike.
- `dem/` (53 Terrarium PNG tiles, 5 200 431 bytes, zoom 8 to 14): elevation from the AWS Terrain Tiles
  (https://github.com/tilezen/joerd/blob/master/docs/attribution.md). For Austria the source is "(c) offene Daten
  Oesterreichs - Digitales Gelaendemodell (DGM) Oesterreich"; coarser tiles also draw on Copernicus EU-DEM ("produced
  using Copernicus data and information funded by the European Union - EU-DEM layers") and SRTM/GMTED2010
  (courtesy of the U.S. Geological Survey). `python tools/fetch_geo.py licences` prints the full text.

Total 8 493 952 bytes. Other cities and larger areas: `python tools/fetch_geo.py city NAME --bbox ...`.
