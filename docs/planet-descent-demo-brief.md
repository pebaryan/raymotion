# planet-descent-demo — authoring brief

> Status: `draft` 2026-12-12. The 0.16 release demo for space-to-street (S8). Per the owner's rule,
> every release gets one short demo reel per headline feature. Sibling of `spritestack-demo` and
> `popup-book-demo` (`docs/popup-book-demo-brief.md`).

| | |
| --- | --- |
| Composition name | `planet-descent-demo` (script film `examples/scripts/planet_descent_demo.as`, so it shows the script path a user would take) |
| Story mode | `utility`: a capability demo of `planetSpaceToStreet`, no claims about the world beyond what the data says |
| Owner / agent | pebaryan / Claude |
| Status | `draft` |
| Runtime target | 36 s (1080 frames) |
| Platform / aspect | 1920x1080, 30 fps, engine demo (16:9 only, like the other release demos) |
| Voice | none: a utility clip; caption cards and the scale readout are the script |
| Audience | people who make films with raymotion. Afterwards they can say: "one call flies from orbit to a street, the picture moves at one speed on a log scale of altitude, and the data layer changes under the camera without a cut". |
| Source material | none outside the engine and its bundled data: Natural Earth 50m (public domain), the Vienna sample (OSM, ODbL, terrain credits in `assets/data/geo/vienna/ATTRIBUTION.md`), optional global colour and heights from `python tools/fetch_geo.py earth` (`assets/data/geo/ATTRIBUTION.md`) |

## 1b. Mode contract

| | |
| --- | --- |
| Mode | `utility` |
| Goal | be legible in context: one unbroken move across seven orders of magnitude, with the scale shown, not claimed |
| Proof object | the **scale readout**: altitude (m or km), ground resolution (m per pixel at the centre) and the data layer in use, all read from the camera at draw time, beside a **log-altitude ruler** whose ticks (one per decade) pass the marker at an even rate, which is the constant-perceived-speed property made visible |
| Required evidence | spec: no number typed in; every readout value is computed from the flight at draw time |
| Text | one caption card per chapter (title, note, call); readout top-right; API line on the end card |
| House grammar | brand/utility, as `spritestack-demo`: caption card bottom-left, readout top-right, end card, logo, repo line |
| Packaging | end card, raymotion logo prefab, repo line; "(c) OpenStreetMap contributors" (drawn by the engine once the city is in view); thumbnail candidate listed; no SRT |

## 1c. Reel / feed cut

n/a: 16:9 only.

## 1. One sentence

> This is a film about **one camera move from orbit to a street in Vienna** that makes the viewer
> **see that the zoom has no seams** by **a log-altitude ruler whose decades pass at an even rate
> while the readout hands from 50m country data to terrain to OpenStreetMap buildings under the camera.**

## 2. One-line argument

> One call flies seven orders of magnitude at one perceived speed, and each data layer takes over
> from the one above it without a cut.

## 3. Chapters

One continuous shot (`u` from 0 to 1 over the flight); chapters are scale bands, not cuts. Sun low
on the limb at the start so the terminator and night lights read from orbit.

| # | Time (s) | Chapter | On-screen text | Visual action | Proof object | Sound cue |
| --- | --- | --- | --- | --- | --- | --- |
| 0 | 0.0-6.0 | Orbit | `Orbit` / `16 000 km up: the whole disc, night lights, one terminator` / `planetSpaceToStreet("Vienna", u)` | the disc on black with stars; sunrise across the limb; the camera starts to fall | readout `alt 16 000 km`, `res` in km/px, layer `Natural Earth 110m coast`; ruler marker at the top | low pad; no wind (no air) |
| 1 | 6.0-13.0 | Region | `Region` / `rivers and borders drawn from data, names fade in by scale` / `planetLines · planetLabels` | north-up Europe; borders, the Danube, country then city names fade in; the sky thickens | readout `alt` falling through 1 000 km to 100 km, layer `Natural Earth 50m + terrain` | pad up a step; wind begins as air appears |
| 2 | 13.0-20.0 | Cloud | `Cloud` / `the camera passes through the weather layer` / `planetAtmosphere · clouds` | the descent through the cloud deck: shake, speed lines, haze; the ground resolves below | readout `alt` 10 km to 1 km, `res` under 10 m/px; layer changes to `terrain + OSM drape` at the moment the drape appears | wind loudest at about 260 m |
| 3 | 20.0-28.0 | City | `City` / `buildings extruded from OpenStreetMap, lamps and lit windows` / `planetCity` | over Vienna: buildings, the canal, parks, street names following the road; the camera turns to the street bearing | readout `alt` 1 km to 20 m, `res` about 0.5 m/px; layer `OSM 3D city`; credit `(c) OpenStreetMap contributors` | wind falls; pad resolves toward the end |
| 4 | 28.0-31.5 | Street | none (readout only) | the camera lands at 2 m on the street and holds | readout `alt 2 m`, `res` about 1 mm/px; ruler at the bottom, a full lap of decades behind it | near silence, a soft chord |
| 5 | 31.5-36.0 | End card | `ONE CALL. SEVEN ORDERS OF MAGNITUDE.` + API line | the final frame dims under a scrim; the API line arrives, then logo, then repo line | none (packaging) | pad resolves |

One idea per chapter: 0 the planet, 1 data drawn at region scale, 2 weather, 3 a city built from
data, 4 the same camera at human scale, 5 packaging.

### 3b. Reveal map (text-only cue map)

No voice. Anchors are flight events (u thresholds, the altitude passing a band edge). Cards lead
the change they name by 0.20-0.40 s; the readout and ruler enter before the first card and stay.
One entrance at a time; every unit holds at least 0.8 s. At `t = 0` only the planet and the
readout frame are visible.

| Scene | Unit | Anchor | Visual start | Lands | Hold |
| --- | --- | --- | --- | --- | --- |
| 0 | the disc, no text | film start | 0.0 | 0.0 | 0.8 |
| 0 | readout and ruler | disc settled | 0.8 | 1.1 | whole film |
| 0 | card `Orbit` | camera starts to fall (2.0 s) | 1.7 | 2.0 | to 5.6 |
| 1 | card `Region` | borders and rivers fade in (about 6.3 s) | 5.9 | 6.3 | to 12.6 |
| 1 | name labels | by scale, engine-driven (S6) | engine | engine | engine |
| 2 | card `Cloud` | the cloud deck is reached (about 13.3 s) | 12.9 | 13.3 | to 19.6 |
| 3 | card `City` | the first buildings stand (about 20.3 s) | 19.9 | 20.3 | to 27.6 |
| 3 | OSM credit | engine, automatic | engine | engine | engine |
| 4 | readout flashes the final altitude | the camera lands (28.0 s) | 28.0 | 28.3 | to 31.4 |
| 5 | end title | 31.5 s | 31.5 | 31.9 | to 36.0 |
| 5 | API line, logo, repo line, one at a time | title in | 32.3 / 33.0 / 33.6 | +0.3 | to 36.0 |

The chapter times above are targets: they are re-derived from the flight's own leg times
(`Flight::keyTime`) once the film runs, and the brief is updated in the same change.

## 4. Script

Voice: none. The caption texts above are the script (cards hold 5.5-7.5 s for under 20 words:
well under 2.5 words/s).

## 5. Sources and claims

| Claim / number | Value used | Source | On-screen? | Exact or illustrative? |
| --- | --- | --- | --- | --- |
| altitude, ground resolution, layer | read from the camera and the tile levels at draw time | the engine (`Flight::at`, tiles) | readout | exact (computed) |
| coastlines, borders, rivers, names | as drawn | Natural Earth 50m (110m at orbit) | the picture | exact data, generalised |
| Vienna buildings, roads, water, parks | as drawn | OpenStreetMap contributors, ODbL, the bundled sample | the picture + credit | exact data inside the 2 km square; the ring beyond is a procedural suburb, labelled `illustrative` in the end-card note |
| global colour and heights | the pictures of `fetch_geo.py earth`, when present | Natural Earth I; AWS Terrain Tiles z5 | the picture | stylised colour, coarse heights |
| clouds, wind, night lights | procedural | the engine | the picture | illustrative (not real weather) |

The reel says "illustrative" on the Cloud card note: `clouds are procedural, not today's weather`.

## 6. Visual system

| Element | Decision |
| --- | --- |
| Palette | ink `#f2f4ff` (text), sub `#b4bfcc` (notes), amber `#ffd27a` (the API call and the ruler marker), teal `#3ad6c5` (readout numbers); scrim `rgba(12,16,22,0.86)`. The picture is the engine's own colour. |
| Type | `fonts::ui` bold and regular, as `spritestack-demo`: card title 60, note 28, call 26 (amber), readout number 52, label 24; end card title 96 |
| CJK | n/a |
| Margins / safe area | 64 px; card bottom-left; readout top-right 380 px wide; ruler along the right edge under the readout; the horizon, the disc and the street never sit under the card at the review stills |
| Caption box | x 64, y 740-1016, w 760; at most 4 lines |
| HUD / persistent frame | the readout and the ruler, in from 0.8 s to the end card |
| Motion grammar | one continuous camera (the flight's own path, nothing added); cards fade 0.3 s; the ruler marker rides the log altitude; the layer name cross-fades over 0.4 s at a handover |
| Motif | the log-altitude ruler: one tick per decade, amber marker |
| Charts / maps | the ruler is the only chart: log10 of altitude in metres, 10^7 to 10^0, tick labels `10 000 km`, `1 000 km`, ... `1 m` |
| Text performance | cards only, no karaoke; one text layer at a time |
| Brand kit | raymotion logo prefab and repo line on the end card, as the other demos |

**Density rule:** one idea per screen. The readout has three lines; the card has one title and one note.

### 6b. Metaphor map

| Claim | Visual metaphor | Mapping | Animated change |
| --- | --- | --- | --- |
| the zoom is at one perceived speed | a log ruler | each tick is a power of ten of altitude; the marker is the camera | ticks pass the marker at an even rate over the whole film |
| the data layer changes under the camera | the readout's layer line | one line of text names the data in use at the camera's ground resolution | it cross-fades at each handover: 110m, 50m, terrain, drape, OSM 3D |
| scale becomes human | resolution units | `res` goes from km/px through m/px to mm/px | the unit changes as the number passes 1 |

## 7. Audio plan

| Element | Decision |
| --- | --- |
| Voice | none |
| Score | `procgen::Score`-style pad generated in `c.assets`, a step up in harmony per chapter, resolving on the end card |
| Wind | `assets::spaceToStreetWind` from the same path (air density times speed), at the film's flight length |
| Ducking | pad down 6 dB while wind is above 0.5 of its peak |
| SFX | a soft tick when a layer name cross-fades (five), a low swell at the cloud deck, a bell on landing (28.0 s) |
| Silence | orbit has no wind: there is no air, and the silence is the point |
| Loudness | normalised mix under -3 dBFS true peak; logged in QC |

## 7b. Scenario coherence

| Quantity | Value | Fits / depends on | Source or assumption |
| --- | --- | --- | --- |
| flight length | 36 s film, descent over about 28 s | `JourneyOptions`, `seconds` | the prefab's own timing (`Flight::keyTime`) |
| start altitude | about 16 000 km | the ruler's top decade | `planet_flight.hpp` |
| end altitude | 2 m | the ruler's bottom decade | `planet_flight.hpp` |
| ground resolution | altitude x tan(fov / 2) x 2 / frame height | the readout | computed from the camera |
| layer boundaries | the tile level and data zoom in use | the readout's layer line | read from the tile set |

## 8. Asset plan

| Asset | Generated / committed | Where | Fallback if missing |
| --- | --- | --- | --- |
| Score, SFX, wind | `assets()` into `out/script-assets/` | `planet-descent-demo-*.wav` | regenerated; `list` never touches them |
| Vienna DEM and vector tiles | committed | `assets/data/geo/vienna/` | the descent ends on the procedural ground; the readout says so |
| Global colour and heights | optional download | `assets/data/geo/earth/` (`fetch_geo.py earth`) | the old procedural look, still a valid film |
| Fonts | lazy in the script draw call | engine font dir | `list` works from any directory |

**Clean-machine test:** `raymotion list` from another directory lists `planet-descent-demo` with
no GL and no wavs; with `earth/` absent the film still renders and the brief's stills are
re-reviewed for that look.

## 9. Cue map

| Frame | Picture event | Sound event | Source of truth |
| --- | --- | --- | --- |
| 24 | readout and ruler in | pad starts | chapter table |
| 60 | card `Orbit`, camera starts to fall | none (no air) | chapter table |
| about 190 | borders and rivers fade in, card `Region` | wind begins | flight (`u` at the region leg) |
| about 400 | cloud deck, card `Cloud` | swell | `Flight::keyTime` |
| about 610 | buildings stand, card `City`, OSM credit | wind falls | `Flight::keyTime` |
| 840 | landing, readout final | bell | chapter table |
| 945 | end card | pad resolves | chapter table |

Times marked "about" are re-measured from the flight and written back here.

## 10. Still frames to review

| Frame | Chapter | What must be true |
| --- | --- | --- |
| 15 | 0 | the disc only, readout frame, no text yet |
| 90 | 0 | disc, terminator, night lights, card `Orbit`, readout 16 000 km |
| 240 | 1 | borders and the Danube visible, names fade-in, readout layer line reads 50m |
| 420 | 2 | in the cloud: shake and lines, haze, text readable over the cloud |
| 560 | 2 | clear of the cloud, the data square and the suburb ring seen from above |
| 700 | 3 | buildings, canal, street names, credit visible |
| 850 | 4 | at the street, readout `2 m`, `mm/px` |
| 1000 | 5 | end card complete |
| from MP4 | all | one encoded frame per chapter |

Plus a frame in the middle of each layer handover. Thumbnail candidate: frame 560 (the city
from the cloud base), tested at 320x180.

## 10b. Scene review ledger

| Scene | Review asset | Reveal / sync notes | Approved? | Re-render |
| --- | --- | --- | --- | --- |
| 0-5 | 2-3 stills each from the final build | | | |

## 11. Acceptance checks

- [ ] Muted, the move from orbit to street is legible from the images and the readout.
- [ ] Every chapter has its proof object (readout, ruler) at the stated frames.
- [ ] Readout numbers are computed at draw time; none is typed in.
- [ ] The ruler ticks pass the marker at an even rate (measured from the readout over the film).
- [ ] No frame shows the camera in the ground or a roof; no black or missing tile at any sweep frame.
- [ ] One entrance at a time, leads 0.20-0.40 s, holds >= 0.8 s.
- [ ] The OSM credit shows from the first frame with OSM data in view.
- [ ] `list` works from another directory with assets absent; the film renders with `earth/` absent.
- [ ] Final MP4 ffprobe'd (1920x1080@30, 36 s), full decode, loudness and true peak logged, frames extracted from the MP4, `tools/qc_sweep.py` run and every flag answered.
- [ ] Authoredness >= 22 and Craft >= 13; QC in `docs/planet-descent-demo-qc.md`.

## 12. Risks / non-goals

- **Risks:** the readout needs the camera's altitude and the tile level, which the script API does not
  expose yet (the build adds one small query, `planetReadout`, and a test for it); render time at
  1080p (block and street frames cost 1.5 to 2 s each, so the reel takes about 40 minutes); the
  noisy rim round the data square from 3 km; the look of the cloud at sunset.
- **Non-goals:** not a travel film, no claims about Vienna beyond the data; not a weather forecast.
- **Out of scope:** the aircraft chase mode and `planetChase`, other cities, rain and snow (shown by the
  0.14 reel).

## 13. Approval

| Gate | Reviewer | Date | Result |
| --- | --- | --- | --- |
| Brief | owner | | |
| Stills | | | |
| Draft | | | |
| Final QC | | | |

## 12b. As built (2026-12-13, `examples/scripts/planet_descent_demo.as`)

Where the film differs from the brief above:

- **No cloud chapter.** The prefab picks the clearest cloud seed near Vienna, so the camera passes no visible
  cloud at cover 0.34 or at 0.75 (stills 420-540). Chapter 2 is therefore `Ground`: terrain, then the OSM tiles,
  take over from the map data with no cut. The proof object is the readout's layer line, not weather. The
  end card still says the clouds are procedural.
- **Chapter times** are the cards' frames (51-168 Orbit, 177-378 Region, 387-588 Ground, 597-828 City), set from
  measured heights above the ground: 5 007 km at frame 90, 357 km at 240, 93 km at 330, 23.8 km at 420, 6.3 km
  at 500, 2.8 km at 540, 669 m at 620. The descent is front-loaded: the readout is already at 5 000 km at 3 s.
- **Altitude is height above the ground** below 100 km (`planetAltitude` returns the flight's `agl`; the first
  build read 176 m at the street because Vienna is 170 m above the sphere), above the sphere higher up.
- **The ruler's pace is steady, not exact:** about 0.007 decades a frame from orbit to 93 km, 0.007 to 4.7 km,
  0.010 to 0.011 in the last 300 frames. The brief's "even rate" is softened to "steady".
- **Layer line:** it changes by rule of resolution and height (`planetLayer`), with no cross-fade, and no layer
  tick sounds; only the bell at the landing and a low swell at 12.6 s are in the score.
- **Sun** is 14 degrees at azimuth 100, so the windows are not lit; the City card says nothing about them.
- **New script queries:** `Scene3D.planetAltitude()`, `planetResolution(pixelHeight)`, `planetLayer(pixelHeight)`.
- **Defects seen and not fixed (engine, for the QC):** a noisy speckled rim round the Vienna data square from
  about 6 km (frame 500); a thin straight dotted red line crossing the ground north-south west of the city
  (frames 420-540); a smeared band at the north pole on the first frame; the first frame already carries labels
  and borders, so it is not sparse.
- `still` and `render` now open a hidden window (`src/engine/cli.cpp`) so a build or render does not take
  the foreground.
- 2026-12-15: the film calls `planetSpaceToStreet("Vienna", u, 28, 0, 0, -1000, 14, 100)` with no heading workaround; the engine's roof clearance is now continuous and the data-edge rim is fixed (see QC section 13).
