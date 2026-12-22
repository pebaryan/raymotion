# Space to street release plan (0.16)

Status: **approved 2026-12-05** with all eight items. Owner: Vienna for the demo city; bundle Natural Earth 50m and one small OSM + DEM sample (under 10 MB) with a downloader script for the rest; support the user's own raster tiles. Release order (set 2026-11-19, amended 2026-11-20 and
2026-12-05): leftovers (0.13), weather and water (0.14), papercraft (0.15), **space to street (this plan)**, then
the backlog: speaking characters, audio and subtitles, natural disasters, human character animation.

The owner's framing: one continuous shot "like a sim from a spaceship to a flight sim", improving how immersive
space travel feels; the 0.14 weather and water must hold up along the way. Reference: the vmap (Flutter) promo,
a smooth zoom from the globe to a street.

## What exists already

- `globe::` (rmtn/globe.hpp): a **unit** sphere mesh with CPU raster maps (`Map`, `Field`), clouds and storms
  painted into a texture, routes, `globe::look(camera, place, distance)`. No atmosphere, no level of detail;
  one texture for the whole planet, so it goes soft below a few hundred kilometres.
- `geo3d::` (rmtn/geo3d.hpp): marks, extrusions, choropleths and flows on a globe or map surface, with a
  globe<->map morph.
- `geo::` data: Natural Earth **110m** only (countries, land, lakes, rivers, cities; about 400 KB).
  Projections (14), `Projection::fly` (2D fly-to).
- `city::` (rmtn/city.hpp): CityJSON models in local metres, plants, lamps, `along`/`trail`.
- `g3d::Sky` (ground view: gradient, sun, stars), fog incl. height fog, tilt-shift.
- 0.14: volumetric clouds already ray-marched as a shell round a 6 371 km planet; `g3d::Water` reaching the
  horizon; one weather state; rain/snow at scale; lightning.

What's missing:
- Scale: everything is float32 in one space. A planet in metres (6.4e6) and a street in centimetres
  cannot share it; the depth buffer cannot cover 1 m to 40 000 km either.
- Space: no atmosphere seen from outside (limb glow, blue haze, sunset terminator), no night-side lights,
  no sun glint on the sea, a starfield only as a sky picture.
- Surface detail: one texture for the planet; no terrain height; no tiles.
- Data: nothing finer than 110m; no OpenStreetMap; no buildings outside CityJSON samples.
- Motion: no camera move that keeps the perceived speed constant from 40 000 km to 2 m.
- Labels: no collision or fade by scale.

## Rules for every item

- Frames are pure functions of `t`; the camera path is a pure function of `t` too.
- Data is loaded lazily at draw time and cached per tile; no network at render time. Tools that fetch data
  run once, offline, and write files the comp reads (and each file's licence and attribution is recorded).
- Every item has tests that fail on the visible defect, and renders reviewed by eye from orbit, from an
  aircraft and from the street.
- New GL tests go into a new `raymotion_planet_tests` executable (`LABELS gl SKIP_RETURN_CODE 77`), small
  frames, under 60 s on the dev GPU.

## S1. Scale: double precision and a camera-relative world

- A `planet::` world in **double** metres (geocentric, WGS84 sphere or ellipsoid). Each frame the camera's
  position is subtracted in double, and only then cast to float for the GPU (camera-relative rendering).
- Depth: logarithmic depth (or reversed-Z with a float depth buffer if the GL context has it) so one frame can
  hold a building 10 m away and the planet's limb 3 000 km away without z-fighting.
- Tiles carry their own origin (double), so their vertices stay small floats.
- **Tests:** a cube 1 m across placed on the surface at 6 371 km from the centre renders without jitter (frame to
  frame vertex positions stable to 1 px at 1 m distance); z-fight count on two coplanar-ish layers 0.5 m apart
  seen from 3 km stays zero.

## S2. Space: the planet seen from orbit

- **Atmosphere:** single-scattering Rayleigh + Mie in a shader (precomputed transmittance table, baked lazily),
  the same model seen from space (limb glow, blue rim, red terminator) and from the ground (it replaces or
  feeds `g3d::Sky`, so the sky colour on the street matches the haze seen from orbit). Aerial perspective on
  terrain and buildings by distance.
- **Night side:** city lights (from Natural Earth populated places, plus a procedural spread by population;
  a user raster can replace it), fading in across the terminator.
- **Sea:** sun glint (specular on a smooth sphere, rougher with wind from the weather state), ocean colour.
- **Stars and sun:** a star field as points (magnitude-sized, a Milky Way band) drawn in the camera-relative
  sky, not a texture; a sun disc with a soft glare; optional moon.
- **Clouds:** the 0.14 volumetric shell, seen from orbit with its shadows on the ground, and flown through on
  the way down.
- **Tests:** limb radiance profile (bright thin rim, falls to black within the expected height), terminator
  colour (red/orange band), sky colour at noon from the ground within a tolerance of the current `Sky` preset,
  night lights only on the dark side.

## S3. The planet's surface: tiles and terrain

- A cube-sphere quadtree of tiles, split by screen-space error, with skirts so no cracks show between levels;
  levels cross-fade (geomorph) instead of popping.
- **Imagery:** by default procedural from data (land/sea from Natural Earth masks, biome colours by latitude
  and height, snow on peaks); optionally the user's own offline raster tiles (MBTiles/PMTiles raster, XYZ PNG
  folders).
- **Terrain:** heights from offline DEM tiles (Terrarium/Mapbox-RGB PNG tiles, or a GeoTIFF/ASC grid), with
  a small bundled sample region; elsewhere a coarse global height grid (a few MB at most).
- **Tests:** no crack pixels along a tile seam at every level from 1 000 km to 100 m (background colour count
  in a band round seams = 0); level changes do not pop (per-pixel change between consecutive frames of a slow
  descent below a bound); terrain heights match the DEM at sample points.

## S4. Data at every scale

- Natural Earth **50m** bundled (a few MB); **10m** via a fetch tool (tools/fetch_geo.py) into `assets/data/geo/`
  (gitignored), used when present. `geo::` picks the scale by the camera's ground resolution and cross-fades.
- **OpenStreetMap offline:** a reader for **PMTiles** (single file) and **MBTiles** (SQLite) vector tiles
  (Mapbox Vector Tile protobuf: decode in our own small reader, no new heavy dependency). Layers: water, land
  use, parks, roads, rail, buildings (height or levels), place names.
- A small bundled OSM extract for the demo city (ODbL; attribution recorded and shown), and a tool to cut
  an extract for any city from a downloaded PMTiles file.
- **Tests:** the reader decodes a known tile to the known feature counts and coordinates; the 50m and 110m
  coastlines agree within tolerance; switching scale keeps a country's outline continuous.

## S5. The street: buildings, roads, parks from OSM

- Building extrusion from footprints (height, `building:levels`, roof shapes where tagged: flat, gabled,
  hipped), with windows procedurally on walls (like the sprite-stack and city looks), lit at night.
- Roads as ribbons with widths by class, markings on major roads; water polygons as `g3d::Water`; parks with
  `flora::` grass and trees; street lamps along roads at night.
- Ties to the weather state: wet streets, rain and snow, fog.
- **Tests:** extruded heights equal tagged heights; no z-fighting between road layers; buildings stand on the
  terrain (base within 0.2 m of the ground at every corner).

## S6. Labels with collision and fade

- Country, region, city, district and street labels, chosen by scale, placed in screen space each frame with
  priorities, collision rejection and fade in/out by scale (pure in t: a label's opacity is a function of the
  camera's scale, not of history).
- Street labels follow the road on screen.
- **Tests:** no two drawn labels overlap at any frame of a test descent; a label's opacity is the same whether
  the frame is rendered alone or in sequence.

## S7. The flight: one move from orbit to the street

- A scale-aware camera path (van Wijk and Nuij's "smooth and efficient zooming and panning"): the perceived
  speed is constant on a log scale of altitude, so the zoom neither crawls in space nor rushes at the end.
- Flight feel: the horizon tilts and the camera banks on turns, slight shake through cloud, speed lines or
  motion blur on the descent, the sky turns from black to blue as the atmosphere thickens, wind sound rising
  with density x speed (procedural, through the score helpers).
- An aircraft prefab view mode (cockpit or chase camera over terrain) so the same world serves flight shots.
- `planet::flyTo(camera, from, to, u)` and a keyframe list (orbit -> region -> city -> street), plus a
  `space-to-street` prefab that takes a place name or lon/lat.
- **Tests:** perceived speed (screen-space flow at the centre) within a band across the whole descent; the
  camera never goes below the terrain (checked at every frame of a test path); the path is pure in u.

## S8. Bindings, prefabs, docs, demo reel

- Script bindings for the planet, tiles, data sources, labels and the fly path; examples
  (`planet_orbit.as`, `planet_descent.as`, `osm_city.as`).
- docs/planet.md (scales, data sources and licences, attribution, limits), README bullets, docs/scripting.md.
- The release demo reel (one per headline feature, per the owner): one shot from orbit (night side, sunrise
  across the limb) down through the 0.14 clouds and rain to a street in the bundled city, with the scale
  readout (altitude, ground resolution, data scale in use) as the proof object.
- **Attribution:** "© OpenStreetMap contributors" whenever OSM data is on screen (automatic, can be placed).

## Open questions for the owner

1. **Demo place:** which city for the bundled OSM extract and the reel (needs to be small, e.g. one district
   of about 2 x 2 km)? Jakarta, Vienna (both used in earlier films), or another?
2. **Data in the repo:** bundle Natural Earth 50m (a few MB) and one small OSM + DEM sample (target under 10 MB
   together), and fetch 10m / larger extracts by tool into gitignored folders. Acceptable?
3. **Satellite-like imagery:** procedural by default (no licence issues). Should we also support the user's own
   raster tiles (yes in this plan), or skip it?
4. **Scope:** all eight items, or ship S1-S3 + S7 first (orbit to aircraft height) and S4-S6 (street data) as a
   follow-up?
