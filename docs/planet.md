# planet:: a whole Earth and a street in one scene

`rmtn/planet.hpp`, `src/engine/planet.cpp`, tests in `tests/planet_tests.cpp`, example
`examples/scripts/planet_scale.as`. This is item S1 of the 0.16 space-to-street plan
(`docs/space-street-plan.md`): the scale layer that the atmosphere (S2), tiles (S3), OpenStreetMap (S5)
and the descent (S7) stand on.

## The problem

A `float` has 24 bits of mantissa, about seven digits. On a planet 6 371 000 m across a float position
is good to 0.5 m: a 1 m cube on the surface, with its corners stored as planet coordinates, would
jump by half its own size. And a depth buffer cannot hold 0.05 m and 10 000 km together: with a 0.05 m
near plane, one step of a 24-bit depth buffer is about 20 m at 4 km.

## The model

- **Units and axes.** Metres. Positions are `double`: `planet::DVec3` in ECEF (origin at the
  planet's centre, +x through longitude 0 latitude 0, +y through longitude 90 east, +z through the north
  pole) and `planet::Geo { lon, lat, alt }` (degrees, degrees, metres above the surface).
- **Surface.** `planet::radius` = 6 371 000 m, the same sphere the 0.14 volumetric clouds and the spectrum
  sea use (a `static_assert` ties them together). `Shape::WGS84` selects the ellipsoid (a = 6 378 137 m,
  f = 1/298.257223563, geodetic latitude, altitude above the ellipsoid) for `toEcef`, `toGeo`, `enu`,
  `Camera::at` and `World::shape`. The test ground and the horizon maths are always the sphere, so WGS84 is a
  conversion option, not yet a rendering one.
- **Conversions.** `toEcef(Geo)`, `toGeo(DVec3)` (round trip under 2e-9 m at the equator, the poles, the
  antimeridian and 20 000 km up; both shapes), `enu(Geo)` (the frame there: `east`, `north`, `up`, `origin`),
  `pose(frame, heading, pitch, roll)` (heading clockwise from north, pitch up, roll positive = right side down).
- **Camera.** `planet::Camera { position (ECEF), forward, up, fov }`, from `Camera::at(geo, heading,
  pitch, roll, fov)`, `Camera::lookAt(eye, target, up, fov)` or `Camera::orbit(target, distance, heading,
  elevation, fov)` (the camera `distance` metres from a surface point, on the side `heading`, `elevation`
  degrees up: 90 looks straight down).

## Camera-relative rendering

Each frame the camera's position is subtracted **in double**, and only the difference goes to the GPU as a
float. `planet::World` does it:

```cpp
auto world = planet::World::create();
world->camera = [](int t) { return planet::Camera::orbit({ 16.37, 48.21, 0.5 }, dist(t), 180, elev(t), 40); };
auto scene = std::make_shared<g3d::Scene>();
world->attach(*scene);                              // Scene::relative + Scene::logDepth
world->addGround(*scene);                           // the Earth, true size
g3d::Object3D* spot = world->place(*scene, { 16.37, 48.21, 0 });     // an anchor: a group at a place
spot->add(g3d::Geometry::box(1, 1, 1), {})->position = { 0, 0.5f, 0 };
```

- The scene's coordinates are the **render frame**: origin at the camera, axes of the place below it:
  +x east, +y up, -z north. That is the ordinary g3d world, so the hemisphere light, `sky`, fog, `Water`
  and the clouds (which put the planet's centre at y = -R) keep their meaning; the planet's centre is at
  `(0, -(R + altitude), 0)` (`View::centre()`). The axes turn as the camera moves over the globe; only
  objects far from the camera notice.
- `World::camera` is a `std::function<Camera(int t)>`, pure in t. `World::view(t)` gives the `View` of a
  frame: `point(ecef)` is `(ecef - camera) . axes` in double, then cast to float; `direction`, `toEcef`.
- An **anchor** is a group `Object3D` made by `World::place(scene, Placement, bound)` (or with a function of
  t). Each frame its position is the double-precision offset from the camera and its rotation turns its
  axes to the place's: x east, y up, -z north at heading 0 (`Placement::heading` turns it clockwise,
  `pitch` nose up, `roll` right side down). Put the things that stand there in it, in metres. Its children keep
  small float coordinates, so a vertex of the cube is the same number whether the cube is in Vienna or
  Sydney. `World::move(anchor, placement)` assigns a static anchor's place from a script's per-frame code.
- The hook is `Scene::relative(t, scene, camera)`, run by `render()` after `Scene::up`, the camera's `up` and
  the lights' `up`, before the objects' `up`. It sets the camera (position `(0,0,0)`, target, up, fov,
  near, far), every anchor and the sun. Leave an anchor's own `position` and `rotation` to it; animate its
  children. `g3d::project(camera, ...)` and `cameraAt` see the camera after the hook, so label code should run
  after a render, or use `World::view(t).point(...)` with the camera from `scene.camera`.
- `World::cameraRelative = false` is a diagnostic: the origin is the planet's centre and the axes ECEF's,
  every position a float of its absolute coordinates. It is what rendering without this module does, and
  the tests use it to show the defect.

### Near and far planes

`planet::planes(camera, nearest, reach)`: near is `nearest` (default 0.05 m: the closest thing that must
draw), far is the horizon distance `sqrt(|p|^2 - R^2)` times 1.02 plus 100 m, or `reach` (the farthest
anchor plus its `bound`) if that is farther. Surface past the horizon is hidden by the planet, so it needs
no depth range. 3 m up: 0.05 to 6 400 m. 40 000 km up: 0.05 to 4.7e7 m. With logarithmic depth the ratio
far / near costs nothing.

## The depth scheme: logarithmic depth

`Scene::logDepth` (set by `World::logDepth`, on by default in a world): the lit and g-buffer programs write
`gl_FragDepth = log2(1 + w) / log2(1 + far)` per fragment, with `w = 1 / gl_FragCoord.w` the view distance
along the axis. Relative depth resolution is then constant: a 24-bit buffer holds about 1 part in 1e6 at
any distance, 3 mm at 3 km, 1 m at 1 000 km. The test puts two 4 km layers 0.5 m apart, 6 km from a camera 3 km
up, with the limb 195 km away in the same frame: 0 pixels of the lower layer show through the upper one; with
the ordinary depth buffer 7 000 do.

**Why not reversed-Z.** Reversed-Z with a floating-point depth buffer needs `glClipControl` (OpenGL 4.5 or
`ARB_clip_control`). The vendored raylib is built on an OpenGL 3.3 core loader without it, and Mesa's llvmpipe on CI
is 4.5 but the dev drivers differ. Logarithmic depth works on every 3.3 context.

**How.** The lit and g-buffer fragment programs are compiled twice, the second time with `#define LOG_DEPTH`
(`WRITE_LOG_DEPTH()` at the top of `main`); `renderBody` switches to the variant a scene asks for
(`useLogDepth`), which recompiles the two programs the first time and at each switch between a log-depth
scene and an ordinary one (a few hundred ms). The shadow (`depth`) program is unchanged: its ortho projection
has no use for it. A scene that does not set `logDepth` runs the same programs as before.

**Limits** (in a log-depth scene):
- Passes that read the depth buffer as a linear one are wrong: depth of field, ink lines, volumetric clouds
  (`Scene::clouds`), aerial perspective, volumetric fog, water refraction, the rainbow, wet-ground
  reflections. S2 changes the cloud and aerial passes to decode it.
- Particles, splats and precipitation test against the buffer with ordinary depth: they do not occlude
  correctly against lit objects.
- The lit program loses early-z (it writes depth), so a very heavy scene pays some fill rate.
- Orthographic cameras ignore it.

## Shadows

The shadow pass is untouched: the light's orthographic box is built in the render frame, so it follows the
camera as long as the light's `target` does. With `World::sun` (the unit vector to the sun, ECEF) and
`World::sunLight` (the index of a scene light) the hook sets that light: the box is centred where the
camera looks if that is the ground within 8 x `shadowExtent`, else on the ground under the camera; the
light shines from `target + towardsSun x max(10, 4 x extent)`. The ground mesh receives shadows and casts
none. Only that light follows: a shadowing light you place yourself keeps the scene-frame position you
gave it, which is relative to the camera. Test: a 1 m cube on the ground at (120.5 E, 25.2 S) casts a
shadow with luma 85 against 192 lit; with the light left at the render origin the same pixels read 192.

## The test ground

`World::addGround(scene, GroundOptions)`: a sphere at true size as **one polar mesh**: 72 segments round a
centre, rings from 0.5 m out to the antipode, each 1.12 times wider than the last (11 000 vertices, one
call). Its vertices are floats relative to the centre, so the ground under the camera does not jitter; the
centre follows the camera (`follow`) or stays at `centre`. Colours per vertex from `colour(lon, lat)`; the
default is Natural Earth 110m land and sea with ice at the poles, painted on first use. A cell is wider than
a pixel's worth of detail past a few kilometres, so near ground is one flat colour and coasts are soft:
imagery, terrain and tiles with their own origins are S3. The ground repaints its colours when the centre
moves (11 000 lookups), and with the default colours shares one geometry between scenes, so a script that
rebuilds its scene every frame does not upload a mesh each time.

## Script keys

On `Scene3D` (they assign, so a `Scene3D.up` or a `draw` may call them every frame; see `docs/scripting.md`):
`planetCamera(lon, lat, altitude, heading, pitch, roll, fov)`, `planetOrbit(lon, lat, altitude, distance,
heading, elevation, fov)`, `planetDepth(logarithmic)`, `planetNearest(metres)`, `planetSun(subsolarLon,
subsolarLat, light)`, `planetGround(follow, lon, lat)`, `planetPlace(lon, lat, altitude, heading, pitch,
roll)` (returns the anchor `Object3D`), `planetMove(anchor, ...)`. See `examples/scripts/planet_scale.as`.
The air (S2, below): `planetAtmosphere(on, rayleigh, mie, exposure)`, `planetStars(stars, milkyWay)`, `planetSunDisc(radius, glare)`,
`planetMoon(on, lon, lat, radius)`, `planetNightLights(strength, image)`, `planetSea(glint, wind)`,
`planetClouds(far, cover, seed, height, fadeFrom, fadeTo)`, `planetCloudLayer(on, cover, base, top, shadows)`. See `examples/scripts/planet_orbit.as`.

## Tests and numbers (dev GPU, `raymotion_planet_tests`, 15 s)

| check | measured | bound |
|---|---|---|
| geodetic <-> ECEF round trip, 12 places incl. poles, antimeridian, 20 000 km up | 1.1e-9 m (sphere), 1.9e-9 m (WGS84) | 1 mm |
| ENU frames: orthonormal, east/north/up point where they say | 1.7e-16 | 1e-12 |
| anchor 1 m from a camera 6 371 km out: camera-relative error | 2.4e-8 m | 1e-6 m |
| the same in float, subtracted in float | off by up to 0.43 m | must exceed 0.1 m |
| 1 m cube at 2.5 m, 10 frames of 0.9 mm: edge vs the edge projected in double | 0.12 px | 0.5 px |
| frame-to-frame deviation from the expected motion | 0.14 px | 0.5 px |
| the same with `cameraRelative = false` | 27 px off | must exceed 5 px |
| two layers 0.5 m apart from 3 km, limb in frame: lower layer showing through | 0 px | 0 px |
| the same with ordinary depth | 7 046 px | must exceed 500 px |
| limb row | 80 (expected 80.0) | 4 px |
| shadow of a cube near the camera: shadowed luma / lit luma | 0.44 | 0.6 |
| the same with the light not following | 1.00 | must exceed 0.85 |
| Earth from 20 000 km: disc pixels / a perfect disc | 26 307 / 26 790 | 10% |

The edge is measured to a fraction of a pixel from the coverage of the edge pixels at 4x supersampling (the
sub-pixel positions are what the 0.5 px bound needs; whole-pixel edges cannot show motion of 0.1 px a frame).
Stills go to `out/planet/` when the tests run.

## S2: the air (`Scene::atmosphere`)

Item S2 of the plan. Turn it on with `scene.atmosphere.enabled = true` (script: `planetAtmosphere`) on a scene
that has a `planet::World` and a ground; the S1 look is unchanged while it is off.

**Model.** Single scattering, Rayleigh + Mie + ozone with the Hillaire coefficients (Rayleigh 5.80/13.56/33.1e-6
per m, Mie 3.996e-6 scatter, 4.40e-6 extinction, g = 0.76, scale heights 8 km and 1.2 km, ozone tent 25 km +/- 15
km, air to 80 km). The sun's transmittance is a lazily baked 256 x 64 RGBA32F table (Bruneton's parametrisation,
`planet::air::transmittanceTable`, built on the first frame, about 160 ray steps per texel on the CPU). A
full-screen pass after the scene (`drawAtmosphere`, before aerial perspective) integrates each pixel's ray in
two stretches round its closest approach to the planet with geometric steps (20 + 20), so it needs no shell mesh
and is the same code from 2 m and from 40 000 km. It adds the scattered light between the camera and the opaque
surface (aerial perspective, with the surface dimmed by the view transmittance), draws the sky where the ray
leaves, and from orbit gives the limb glow, the blue rim and the orange terminator. All sphere work is done in
altitude form because a float holds 6371 km to only half a metre. The depth it needs is decoded from the log
depth (`z = (1 + far)^d - 1`); so are the cloud march, the cloud upsample and aerial perspective now.

**Calibration.** The tone map is `1 - exp(-L x exposure x gain x tint)`, `gain = 6` and `tint = (1, 1, 1.55)`
(`planet::air::kSkyGain`, `kSkyTint`), set so that a camera 2 m up at noon sees `Sky::at(12)` to within 4
levels in the worst channel of the frame mean (101,138,202 against 105,138,199). The gain and tint apply in
proportion to the ray's optical depth, so a surface seen through little air (a nadir view) keeps a physical
share of its own light and the horizon has no seam. `World::feedAtmosphere` also sets `Scene::sky` from the same
model (hidden, `show = false`) so the rest of the scene (ambient, fog tint) agrees with it.

**Earth mode.** `GroundOptions::earth` (default on) makes the ground a lit-shader surface: land/sea/ice come from
a lazily painted 4096 x 2048 equirectangular texture (`planet::air::earthAlbedo`: Natural Earth 110m land, climate
bands by latitude with noise, shallow shelf, sea in the alpha) looked up per pixel with the mip level from the
pixel footprint. This removes the S1 ground's faint diagonal banding (the colour was per vertex). Normals are the
sphere's own, the sun is tinted by the Kasten-Young air mass, the sea has a Cox-Munk sun glint (roughness from
the weather's wind when it is set, else `seaWind`, default 6 m/s) and a darker deep-water colour, and the
dark side carries the **night lights**: Natural Earth populated places splatted by population plus a
deterministic scatter of towns on land (`rnd01`), fading in across the terminator and dimmed by cloud;
`Atmosphere::lightsImage` replaces them with a user equirectangular picture (its luminance).

**Space.** The stars are points on cube faces (magnitude-sized, deterministic) with a Milky Way band, faded out
as the sky's own luminance rises (gone by the time the sun is a few degrees up); the sun is a disc (`sunSize`,
default 0.27 degrees) with glare, and an optional Moon (`World::moon` gives the direction, `Atmosphere::moon`
draws it).

**Clouds.** From far away the clouds are a shell at `cloudHeight` (2 km) painted from a rank-equalised 2048 x
1024 cover map (the share of the globe under cloud is `cloudCover`) plus shader noise for detail, lit by the same
sun, and the lit ground receives their shadow by projecting along the sun ray to the shell. Between
`farCloudsFrom` (150 km) and `farCloudsTo` (60 km) of camera altitude they cross-fade into the volumetric clouds
(`Scene::clouds`); the volumetric march is skipped above 150 km. In planet mode the volumetric layer follows the
camera's place on the globe (`Frame::pattern`) and its base and top are heights above the sphere.

**Cost (1080p, the dev GPU, `raymotion render` of `planet_orbit.as`, 140 frames spread over the whole fall, PNG
writing included).** 0.52 s a frame with everything on, 0.16 s a frame with the atmosphere, both cloud layers and
night lights off: 0.36 s a frame more. The volumetric clouds in the last 150 km are probably a large part (preview quality
would be cheaper); the split between the atmosphere pass and the clouds was not timed separately. The table, the Earth and the cover maps are built once
(on the first frame; their time was not measured on its own).

**Limits.** No multiple scattering (the sky is a little too dark at twilight and the shadow side of the Earth
has no blue-hour glow beyond the ambient term); the sky gain and tint are fitted to the preset, not derived;
the air is spherical though the ground may be WGS84 elsewhere; the volumetric clouds' pattern scale (0.82 of one
world metre per pattern metre) is a compromise so that they do not stretch with latitude; the far clouds are a
procedural cover, not a weather record (label them illustrative); the night lights are dimmed under cloud by one
factor only; there is no aurora; Natural Earth 110m omits many small
towns, which the scatter only roughly stands in for. Logarithmic depth is needed (and is the default) above a
few kilometres. Without a window system the checks are skipped like the S1 ones.

**Round 2 changes.** *Far clouds:* white (warm only when the sun is low, from the sun's transmittance), a blue
shadow side, and translucent: the alpha ramps over a wide part of the cover range (`cloudAlpha`), the noise is
squeezed north-south so it streaks along the parallels (both in the baked cover map and in the shader detail),
and the cover is patchy (the stills use 0.38). *Coasts:* the shelf tint is a faint, uneven mix of a dark teal
(0.6 at most, modulated by noise), not a constant-width bright band. *Twilight:* the ground is lit by the upper
air from 18 degrees of solar depression to the terminator (deep blue far into the night, orange at the edge
of day, scaled by the air's optical depth so no air means no twilight) and the night lights fade in across the
same band. *Low sun:* the sky's blue boost and gain depend on the sun's elevation (a 3 degree sun gives an
orange horizon and a blue-violet zenith; noon is unchanged, 4 levels off the preset). Stills: `out/s2/`
(`banding_s1_vs_s2.png`, and `banding_s1_vs_s2_stretched.png`, the same crops normalised per image, show the S1
rings against the S2 smooth ramp; the S2 steps left are 8-bit quantisation of the light gradient).
**Round 3 changes.** *Twilight* is now a thin warm strip within about 3 degrees of solar depression, falling
as `exp(-d / 1.6)` through cool blue-grey to nothing at 18 degrees (a smooth curve, no step), scaled to 0.16 of
the sun's light so it stays far darker than the day side; the night lights come on from about 4 degrees of
depression, so they read against it. The *air-mass tint* of the sun on the ground is gentle above a sun 14
degrees up (`pow(T, 0.3)`; the full Kasten-Young tint only near the terminator). *Volumetric clouds in planet
mode* are lit by the air: the sun colour is the sun's transmittance (lifted so a low sun keeps its brightness
and only loses blue), and the ambient (zenith, horizon, haze) is the atmosphere's own sky, with the horizon
averaged with the sun's side at dusk. This applies below a sun 30 degrees up and fades to the old preset
colours by 55 degrees (`Atmosphere::Frame::sky`, `cloudFrame`), so noon clouds are bit-identical to before
(PSNR inf on the sky region of `street_noon.png` against the previous build). The clouds at 3 degrees are an
orange-brown a little darker and muddier than a photograph's pink undersides.

### S2 tests (`raymotion_planet_tests`, all in about 6 s at 480 x 270)

| check | measured | bound | with the feature broken |
|---|---|---|---|
| limb from 400 km: peak blue / half-peak height / black above | 246 / 32.6 km / 71 km | peak > 110, 5 to 45 km, < 100 km | no air (rayleigh = mie = 0): peak blue 10 |
| terminator from 36 000 km: land R/B near it vs near noon | 1.45 vs 1.32 | at least 1.05 x noon | no air: 1.33 vs 1.49 (must be < 0.95 x noon) |
| night lights: changed pixels on the day side / dark side | 0 of 39 774 / 538 of 6 800 | 0 / > 150 | terminator ignored (`compare = 1`): 2 681 on the day side |
| 2 m sky at noon vs `Sky::at(12)`, worst channel | 4 (101,138,202 vs 105,138,199) | 32 | a quarter of the Rayleigh: 60 |
| stars: pixels changed with the sun 52 deg up / 6 deg down / 40 deg down | 0 / 51 601 / 54 546 | 0 / - / > 150 | no fade (`compare = 3`): 9 971 in daylight |
| descent 400 km to 2 m, 70 frames: worst second difference of mean luma | 4.9 | 6 | no cross-fade of the cloud layers: 21.6 |
| clouds with log depth: box under the cloud / box above it | pure red (255,14,19) / hidden (86,90,98, the cloud's own) | red, not green | depth read as an ordinary one (`compare = 4`): the far box shows (26,249,49) |

The descent check skips the frames inside the cloud layer (1.2 to 4.2 km), where the camera flies into real cloud. Stills go to `out/planet/` when the tests run.
## S3: the surface (`planet::tiles`)

`planet::tiles::addTiles(world, scene, options)` replaces the polar ground mesh with a quadtree of tiles over the
sphere. It works from orbit down to a street, with terrain heights and, if you give it some, your own imagery.
`planetGround` still works and is cheaper when you want a smooth globe.

### Model

- **Cube sphere.** Six faces (+X, -X, +Y, -Y, +Z, -Z), each split as a quadtree with the equal-angle mapping.
  Tile `(face, level, x, y)` is a 32 x 32 grid of quads. Level 17 is a tile 76 m wide, its grid 2.4 m.
- **One origin per tile.** Each tile has a double-precision ECEF origin (the centre of its bounding sphere) and float
  vertices relative to it, so a vertex is good to a few millimetres at any level. A frame places the tile objects
  with `View::point(origin)`, as S1 does for anchors.
- **Selection is a pure function of the camera.** A tile splits while `err * K / d > pixelError`, where
  `K = viewportHeight / (2 tan(fov / 2))`, `d` is the distance to the tile's bounding sphere, and `err` is the
  tile's sag below the sphere plus a term for the relief inside it (from a 9 x 9 sample of the tile's heights:
  a quarter of a grid segment, or half the height range if that is less). `d` is made monotone down the tree (a child is never
  treated as closer than its parent), so a tile that splits never merges back at the same camera. Tiles behind the
  camera, outside the view cone and past the horizon are dropped. `select(camera, options)` returns the list; the
  same camera always gives the same list.
- **Geomorphing.** Every vertex carries its position and normal in this tile and in its parent's coarser grid. The
  vertex shader blends them with `morph = smoothstep(D_self, D_parent, d)`, where `D = err * K / pixelError` is the
  distance at which that tile would split. The tile is at its parent's shape at the moment the parent hands over,
  and at its own shape once it is `D_self` from the camera, so a split does not pop.
- **Skirts.** Each tile has a vertical skirt on every edge, shifted down along the radius by twice the largest
  height mismatch measured between this tile's edge and the coarser grids it meets (strides of 4 and 8), plus 0.2 % of the tile size.
  This hides the T-junction cracks between tiles of different levels, with no stitching of index buffers.
- **Mesh slots.** A `Geometry` is never freed until shutdown, so the layer keeps a global pool of slots with
  fixed topology and rewrites the vertex data of a slot when a tile is built into it. A slot also owns a
  256 x 256 picture (`DynamicTexture`, uploaded once per tile through its new `version` field).
- **Far plane.** The layer tells the world the highest ground (`maxHeight`, default 9 000 m), so the far plane
  clears mountains over the horizon.

### Imagery

- **Default: procedural.** With atmosphere on, tiles use the S2 earth material (land mask, coasts, sea, clouds,
  lights) in a tile mode (`Material::earthTile`). It adds: biome colours by latitude and height (grass, scrub,
  rock, desert), grey-brown rock on steep slopes and above the treeline, white snow above a latitude-dependent snowline (3.0 km at 47 N) that slides off faces steeper than about 40 degrees; the snow edge widens with the pixel size, and the rock and olive scrub bands by height fade out beyond about 12 to 50 km so a coarse mesh does not show its facets as dark rims. Seen from under 40 km, the colour thresholds move out six times, so the far ground keeps its colour and relief, a bumped
  normal from derivatives, a sharper coast with a wobble, and fine detail whose octaves fade out by the pixel's
  footprint (full detail below 1.5 km per pixel, gone above 6 km, the biome fades between 6 and 30 km, and the
  global map is untouched beyond 5 to 20 km per pixel, so the orbit view equals S2). The large octaves are
  direction-based; the small ones use the tile's own metre coordinates, so they are periodic and do not swim.
- **Your own raster.** `rasterXyz("folder")` reads `folder/z/x/y.png` (or `.jpg`) Web Mercator tiles. It samples a
  256 x 256 picture per tile, with alpha as coverage (the procedural colour shows where the raster has none).
  MBTiles and PMTiles rasters are read by `rasterArchive` (S4).
- With atmosphere off, tiles use flat vertex colours from the same colour function.

### Terrain

`Terrain(TerrainOptions)` gives metres above the sphere at `(lon, lat, resolution)`:
the first DEM source that covers the place, else the procedural relief, times `heightScale`, then the sea clamp.

- `demXyz(folder, DemEncoding::Terrarium | MapboxRgb)`: `folder/z/x/y.png`, Web Mercator, 256 or 512 pixels.
  Terrarium: `R * 256 + G + B / 256 - 32768`. Mapbox-RGB: `-10000 + (R * 65536 + G * 256 + B) * 0.1`.
  The zoom follows the wanted resolution; a missing tile falls back to a coarser zoom, then to "not covered".
  Heights are bilinear between pixel centres. Caches are LRU and shared between layers.
- `demAscii("grid.asc")`: an ESRI ASCII grid in degrees (`ncols`, `nrows`, `xllcorner` or `xllcenter`, `yllcorner` or
  `yllcenter`, `cellsize`, `NODATA_value`), bilinear between cell centres. A NODATA cell is "not covered".
- Procedural fallback: relief over the land mask. Mountain ranges come from a ridged multifractal (each octave is a crease pattern, weighted by the one before, so high ground carries the detail and valley floors stay smooth), from 40 km down to 10 m wavelengths, inside a low-frequency mask that leaves plains as plains. In the ranges the valleys sit at a few hundred metres and the peaks reach 3 to 4.5 km, with a soft foot so a range rises from the plain over tens of kilometres. Measured over the 3 x 2 degree box 24 to 27 E, 46 to 48 N, 15.1 % of the land (9 095 of 60 300 samples at 0.01 degree) lies above the snowline; median height 1 378 m, 95th percentile 3 786 m. It is deterministic and pure.
  The height does not depend on the resolution asked for, except for tiles whose grid spacing is over 60 km (orbit), which drop the octaves below 2.5 spacings so a single vertex cannot spike (tiles of different levels have to agree where they meet; an earlier version cut octaves by resolution and left walls of hundreds of metres at level changes). It is an illustration, not a survey.
- No download code. You give folders and files you already have.

### Script keys

On `Scene3D`: `planetTerrain(heightScale = 1, procedural = true, seed = 1)`, `planetDem(folder, encoding =
"terrarium")` (or `"mapbox"`), `planetDemAscii(path)`, `planetRaster(folder)`, then `planetTiles(pixelError = 3,
maxLevel = 17)`, which adds the layer (once per scene). The first four stage options and must come before
`planetTiles`; a missing folder or file is an error that names the path. `planetHeight(lon, lat)` returns the
terrain height there in metres, for placing a camera above ground: `planetCamera` takes metres above the sphere,
so a camera at 2 m over Vienna is under the hill. See `examples/scripts/planet_terrain.as`.

### Per-frame cost (1080p, 4x supersampled 480 x 270 test frames, dev GPU)

Tile selection and morph values are cheap (a quadtree walk of a few hundred nodes). Building a tile costs about
1 to 2 ms of CPU (mesh, parent grid, normals, 256 x 256 colour picture) and is paid once per tile, then it sits in a cache of up
to 1 800 tiles. A camera that moves builds a few tiles per frame; the first frame of a view builds them all.

| camera | tiles drawn | built on the first frame | first frame | later frames |
|---|---|---|---|---|
| orbit, 12 000 km | 6 | 6 | 1 071 ms (includes shader compile and GL start-up) | 5.2 ms |
| 10 km up | 69 | 69 | 95 ms | 6.2 ms |
| 2 m up | 298 | 249 | 320 ms | 8.9 ms |

The times include rendering and read-back at 1920 x 1080 through `frameOf(..., 4)`. They are one machine's numbers.

### S3 tests (`raymotion_planet_tests`, about 14 s)

| check | measured | bound | with the feature broken |
|---|---|---|---|
| Terrarium DEM, zoom 8: 195 points at pixel centres vs the formula | worst 0.0039 m | 0.02 m | read one pixel off: 43 m; decoded as Mapbox: 905 752 m |
| the same, between pixel centres (bilinear) | 0.117 m | 0.15 m | |
| Mapbox-RGB DEM, zoom 7, pixel centres | 0.049 m | 0.06 m | |
| ASCII grid, 100 cell centres; NODATA cell and outside covered | 0.0049 m; 0, 0 | 0.02 m | one cell off: 58.8 m |
| a level 12 tile's 81 vertices vs the formula | worst 0.164 m | 0.5 m | DEM read one pixel off: 41.6 m |
| selection from 2 km: same camera twice, with two other cameras between | identical; 399 tiles, levels 1 to 16 | identical | |
| background-coloured pixels in a ground-filled frame, heights 1 000 km to 100 m (7 heights), pixel error 3 | 0 in every frame | 0 | |
| the same at pixel error 12 (coarser tiles, more level changes) | 0 | 0 | skirts off: 285 pixels (103 at 10 km, 72 at 100 km, 74 at 3 km) |
| slow descent 9 km to 6 km, 40 frames: pixels changing by more than 14 levels of luma between frames | worst 0.140 %, mean 0.080 % | worst < 0.3 % | geomorph off: worst 0.371 %, mean 0.243 % (must be > 2x and > 2.5x) |
| Earth from 12 000 km, tiles against the polar ground | mean difference 0.19 of 765; 6 pixels differ by more than 60; disc 60 175 against 60 175 px | 6; 600; 2 % | |
| procedural height at 10, 160 and 2560 m resolution against 4x coarser, 780 points | worst 0.000 m | 0.01 m | octaves cut by resolution: 2940 m (must be > 100 m) |
| ground detail, luma spread over the lower third at 10 km / at 2 m | tiles 5.81 / 2.44, polar ground 0.56 / 0.23 | > 1.5 and > 3x the polar ground (the fine-detail amplitude was halved in round 2) | |

The crack frames are rendered on a magenta background, pitched down just far enough that every ray meets the ground.
The stills go to `out/s3/`. The pop check is a bound on how much of the frame changes, and a descent changes the
image anyway, so its numbers are small but not zero.

## Limits and what comes next

- The ground is a sphere and one polar mesh unless the scene calls `planetTiles` (S3, above).
  The limits of the tiles are under "S3 limits" below.
- The atmosphere is single scattering, fitted to the noon preset (see the S2 limits). Sunset volumetric clouds
  now have grey-blue undersides and warm edges (S7); the air is still single scattering.
- Log depth: the atmosphere and clouds decode it (S2); depth of field, ink, fog, water refraction and particles
  still assume ordinary depth.
- Double precision stops at the scene boundary: lights, `Water`, `Clouds` and fields are float and live in the
  render frame. Anything that needs a world position over a large area (a flight path) takes `View::local`.
- Floats still bound the **extent of one object**: an anchor's children should be a few kilometres at most
  (a vertex 6 000 km from the anchor is good to 0.5 m). Big surfaces carry their own origin, as the ground does.

### S3 limits

- Imagery: procedural, XYZ PNG/JPG folders, or PMTiles/MBTiles of pictures (S4).
- The procedural large-scale noise is direction-based but the fine noise is per tile and per cube face, so the fine
  detail is discontinuous across the twelve cube-face edges (it is not visible at street scale, but a close crop
  at a face edge shows the change).
- The coast unmix (estimating land and sea colours to sharpen the shoreline) is approximate near the poles.
- Procedural heights are illustrative: ridged ranges with rounded crests, no rivers cutting valleys, no true cliffs.
  Use a DEM for real mountains. Heights in a range region run from about 0.3 to 4 km, 0 to 0.5 km on plains.
- A DEM's own edge is a cliff down to the procedural ground unless the DEM tapers to the same height.
- Sea is flat (`clampSea`): negative heights are 0.
- (Fixed in S7: tiles split four times earlier.) From high up (about 80 km) the outline where a range meets the plain followed the coarse tile grid, so the
  mountain patches had polygonal edges.
- The cost figures above were measured before the round 4 terrain shaping; the round 4 run measured 5.3 ms a frame
  at orbit, 69 tiles at 10 km and 297 tiles and 10.3 ms a frame at 2 m.
- Tile builds are on the render thread: a fast camera move over new ground pays 1 to 2 ms per new tile in that frame,
  and the first frame of a view pays for all of them (50 to 80 ms).
- `planetCamera` takes metres above the sphere, not above the ground: use `planetHeight` for a camera or a
  `planetPlace` anchor near the ground, or it ends up under the hill.
- Water bodies, roads and buildings from vector tiles are flat paint on the ground (S4); S5 builds the 3D city.

## S4: data at every scale

What ships, what is fetched, and how the engine reads it. Nothing touches the network at render time: the data is
files, fetched once by hand with `tools/fetch_geo.py` (Python standard library only, idempotent, a generic
User-Agent, prints each source's licence).

### What is bundled (exact sizes)

| Path | Bytes | Licence |
|---|---|---|
| `assets/data/geo/*-110m.geojson` (S1 data) | as before | Natural Earth, public domain |
| `assets/data/geo/{countries,land,lakes,rivers,cities}-50m.geojson` | 1 719 187 + 1 136 890 + 369 615 + 473 962 + 218 701 = 3 918 355 | Natural Earth, public domain |
| `assets/data/geo/vienna/vienna.pmtiles` (30 tiles, zoom 0..15) | 3 293 521 | ODbL 1.0, credit "(c) OpenStreetMap contributors" |
| `assets/data/geo/vienna/dem/` (53 Terrarium PNG tiles, zoom 8..14) | 5 200 431 | AWS Terrain Tiles; for Austria "(c) offene Daten Oesterreichs - DGM Oesterreich", plus EU-DEM and SRTM credits |
| `tests/data/geo/` (three small fixtures for the tests) | 491 520 + 86 016 + 71 647 | the same OSM and test pictures |

The Vienna sample (OSM plus DEM) is 8 493 952 bytes, under the 10 MB budget. The 10m Natural Earth files (about
25 MB), larger DEMs and other cities are fetched, not shipped (`.gitignore`). The credit text is in
`assets/data/geo/ATTRIBUTION.md` and `assets/data/geo/vienna/ATTRIBUTION.md`.

### Three scales and the cross-fade

`geo::Detail { M110, M50, M10 }`; `geo::countries(Detail)`, `land`, `lakes`, `rivers`, `cities` (the plain
`geo::land()` is still 110m). `geo::detailFor(metresPerPixel)` gives the scale pair and the weight: 110m below
6 km a pixel is replaced by 50m, which gives way to 10m below 1.5 km a pixel when the 10m files are present (else 50m
stays). Each change is a half octave of ground resolution wide, smoothstepped. The blend is of coverage, not of
outlines: `geo::coverage(geometry, box, w, h)` rasterises polygons to a share per cell, and `(1 - w) a + w b` of two
scales never opens a gap inside land that both have (two layers drawn one over the other dip to 0.75).

### The planet's coast

Tiles used to read their coast from the 4096 x 2048 map the atmosphere paints (110m, blurred about 10 km). Now each
tile finer than 9 km a texel (`TileOptions::coast`, default `Auto`) carries a 256 x 256 picture whose alpha is the land
share from Natural Earth at the scale `detailFor` gives for the tile's texel size (picture mode 3 in the earth shader;
colour still comes from the global map, with fallback colours for an island the global map lacks). From orbit every
tile is coarser than that, so the S3 look is untouched (a test compares 129 600 pixels and finds them identical).
`CoastScale::{Global, Auto, M110, M50, M10}`; script `planetCoast("auto")`.

### Archives and vector tiles

`geo::vt` (`rmtn/geo_vt.hpp`): `openArchive(path)` reads **PMTiles v3** (header, root and leaf directories, run
lengths, Hilbert ids; gzip) and **MBTiles** (a minimal SQLite b-tree reader: the `tiles` table, overflow pages, TMS row
flip; no dependency). Brotli and zstd tiles and view-based MBTiles layouts are refused with a message. `vt::decode`
reads Mapbox Vector Tiles (zigzag, geometry commands, tag tables, polygon rings by signed area) and
`vt::classify` maps the Protomaps basemap v4 and OpenMapTiles schemas to one set of kinds (water, park, landuse, rail,
road class, building with height). `planet::tiles::rasterArchive` draws picture archives as imagery, and
`rasterVector` draws vector tiles flat (`vt::render`): the ground-draped debug picture of the data. Imagery now also
splits the tile tree until a texel is about a pixel, so a raster stays sharp, and the vector drape draws nothing
coarser than zoom 14 (`Style::minZoom`).

### Fetching more

    python tools/fetch_geo.py ne10                       Natural Earth 1:10m (used automatically when present)
    python tools/fetch_geo.py dem --bbox W,S,E,N --zoom 8-14
    python tools/fetch_geo.py osm --bbox W,S,E,N         an OSM extract read by HTTP range from a Protomaps build
    python tools/fetch_geo.py cut BIG.pmtiles --bbox ... a smaller extract of an archive you already have
    python tools/fetch_geo.py city vienna                dem + osm for a named place
    python tools/fetch_geo.py info FILE.pmtiles | licences

### S4 tests

`raymotion_geodata_tests` (no window, a few seconds) and the `coast` and `s4` checks of `raymotion_planet_tests`. Each
guard is run again with the defect put in and must then fail.

- MVT: a tile built by hand (every wire type, a hole) and a bundled Vienna tile against counts and coordinates from
  an independent Python decoder (`tools/mvt_dump.py`). Without the zigzag sign or with every ring outer, the same
  checks fail. Water polygons rendered from the tile cover 100.04% of their area.
- PMTiles: 30 of 30 present tiles found and 0 of 13 absent ones; the same lookup with x and y swapped finds 1 of 30;
  80 of 80 ids in a two-leaf archive with a run and a gap. MBTiles equals the PMTiles bytes for four tiles; with the TMS row
  unflipped the tile is not found. Raster tiles equal the PNG file byte for byte.
- 110m against 50m: 4.31% of the land cells over Europe differ (11.60% with the 50m mask moved 0.7 degrees); land area
  ratio 0.9958. The worst 2-degree block is the Lofoten coast (110m draws the fjords as a straight shore).
- Cross-fade (Austria, 181 steps): worst pixel change between steps 0.022, no gap inside land (lowest coverage 1.000), area
  change per step at most 0.025%. A hard switch changes a pixel by 1.000; drawn over each other the interior falls to 0.750.
- DEM: Stephansplatz 171.58 m, Kahlenberg 480.98 m, Neue Donau 157.33 m, all equal to the independent decoder
  (`tools/dem_probe.py`) to 0.0000 m and within the real heights' tolerance; read one pixel to the side, 479.86 m.
- Planet (GL): in the Adriatic from 330 km, a rendered pixel classified sea or land agrees with the 50m polygons at 99.7% with
  the 50m coast, 95.5% with the 110m coast and 95.5% with the global map. Dalmatia's islands appear. The Dalmatia tile picture agrees
  with 50m at 99.9% (92.3% for the 110m picture). In the Vienna drape, buildings are warm, water is blue, and the view
  without the vector layers differs everywhere.

Stills in `out/s4/`: `region_110m_330km.png` and `region_50m_330km.png` (before and after), `border_crossfade_austria.png`
(110m, the half blend and 50m), `vienna_draped_1500m.png` and `vienna_draped_280m.png` (the vector debug render over the DEM and an
enlarged crop), `script_planet_data_*.png` (the example).

### S4 limits

- The Vienna archive holds only the 2 km patch at full detail; the drape stops at its edge. The DEM sample ends the same way: its edge is a
  cliff down to the procedural ground.
- The drape is flat paint, not geometry (S5 builds buildings from the same tiles). Labels, icons and `pois` are not drawn.
- Vector style is fixed colours (`geo::vt::Style`); schemas other than Protomaps v4 and OpenMapTiles are not mapped.
- MBTiles in the deduplicated view layout, Brotli and zstd archives, and WebP and AVIF pictures are refused.
- Coast detail follows Natural Earth: at 10 m a pixel it is still the 1:10m shoreline (about 100 m features), not a survey.

## S5: the street (`planet::street`)

Buildings, roads, water, parks, trees and lamps built from the same OpenStreetMap vector tiles that S4 drapes flat, standing on the
S3 terrain. `include/rmtn/planet_street.hpp`, `src/engine/planet_street.cpp` (the model of one tile, on the CPU),
`src/engine/planet_street_layer.cpp` (the objects). Data: `assets/data/geo/vienna/vienna.pmtiles` (Protomaps v4, z0-15, 2 x 2 km of the
Innere Stadt) and its Terrarium DEM. Map data (c) OpenStreetMap contributors, ODbL.

### Model

- One data tile (z15 for the sample: 815 m a side) is one unit. It is built the first frame the camera comes within `Options::radius`
  (4.5 km) of it and its tile is in the view cone (or the camera is within 400 m), on the render thread; the CPU model and the GPU
  meshes are cached for the process, keyed by archive, zoom, options and terrain. Nothing is built at prepare time. A tile is about 0.08 s of CPU
  (see Cost); a camera path therefore pays a little each time a new tile enters the cone, never per frame.
- A tile's geometry is in its own metric frame (x east, y up, -z north, from the tile's centre; the curvature folded into y as
  -d^2/2R) and placed by the world like a `World::place` object, so floats stay below a millimetre at street level.
- Tile cuts: polygons are clipped to the exact tile box and a wall along the cut belongs to no building (the neighbour clips the same
  footprint at the same line), so a building across a cut is drawn once, open at the cut by one wall's width of nothing. Hashes use the
  feature id, so the two halves agree on their random choices.

### What the tiles hold (the Protomaps v4 schema, measured on the sample)

`buildings` has `kind` (`building`, `building_part`), `kind_detail`, `height`, `min_height`. Of the 692 buildings in the Stephansplatz tile 653 carry
`height`; 39 get an estimate. The tiles carry no `building:levels`, no roof shape, no colour. The code reads `height`, `render_height`, then
`building:levels` / `levels` x `Options::floorHeight` (3.2 m), and `min_height` for parts, plus `roof_shape` / `roof:shape` if a schema has them
(tested with hand-made tiles; the real sample has none). Other layers read: `roads` (`kind`, `kind_detail`, `is_bridge`, `is_tunnel`, `layer`,
`oneway`), `water` (`kind`, `kind_detail`), `landuse` (`kind`), `pois` (`street_lamp`, `tree`; the sample has few).

### Buildings

- Walls are extruded from the footprint to `base + height`, `base` the lowest ground under the footprint (corners, edge points every 4 m and an
  interior grid). Each wall vertex reaches the terrain's height at its own place less 0.12 m, so a building on a slope has its facade
  down to the ground at every point instead of floating. A part with `min_height` starts at `base + min_height`.
- Heights that are tagged are exact (tested). Untagged: `9.5 + 11.5 h + min(8, area / 450)` metres, `h` in [0, 1) a hash of the feature id, so the same
  footprint always gets the same height. This is an estimate and the model counts it (`TileModel::buildingsEstimated`).
  A building part is drawn in place of its parent outline when the parts cover 60 % or more of it.
- Roofs: flat by default. `roof_shape` gabled / hipped / pyramidal is used where a footprint is a near-rectangle (a bounding box in its
  own long axis that the footprint fills 90 %, 4 to 22 m across) or convex with at most 8 corners; any other footprint falls back to flat. A tall
  slender convex shaft (over 45 m, under 700 m^2) is given a pyramid on a plain shaft: that is what a spire is in these tiles. `Options::estimatedRoofs`
  also gives about 70 % of untagged rectangles a gabled or hipped roof, a guess and off by default. Courtyard holes are kept; a hole cut by a tile edge is dropped.
- Windows: a 4 x 4 facade picture in the wall uv (one window every 2.4 m, one floor every `floorHeight`, so floors follow the height). At
  night the same walls are drawn again 3.5 cm out with a lit-window picture (alpha = 1 - a fixed random number per window) at an `alphaCutoff` of
  (1 - share): `Options::litShare` (0.45) of the windows, a fixed set, the same each frame, fading in as the sun sets. Narrow edges and spires have none.

### Roads, rails, water, parks, lamps

- Roads are triangle ribbons draped on the terrain at 2.5 to 5 m vertex spacing, miter-joined, at a width and lift by class (motorway 14 m / 15 cm,
  primary 12 / 14, secondary 10 / 12, tertiary 8 / 10, minor 6.5 / 8, service 3.8 / 6, pedestrian 6 / 6.5, footway 2.2 / 4 ... ). The lift is the layer bias: it is larger the
  more important the road, so a crossing never draws two roads at one height, and every road is above the ground mesh. Major roads carry white edge lines and a
  centre line (dashed 3 m / 6 m, left out on one-way roads) 3.5 cm above their road. Rail is a ballast strip and two thin rails; tram is rails
  only. Bridges are straight decks between the ground at their ends with side faces. Tunnels and underground lines are skipped.
- No z-fighting: the layers are separated by 1 to 10 cm and the depth is logarithmic (a 24-bit log depth resolves under 1 mm at 150 m and 3 mm at 1 km). Tested by the
  road area that survives the ground (see tests); the separation is the fix, the log depth is what makes the separation enough.
- Water polygons become `g3d::WaterBody` objects, one per polygon piece per tile, re-placed each frame camera-relative (the planet's frame moves with the camera
  but a body's waves must not: `WaterBody::anchor`, a shader `bodyShift`). The Danube Canal is not in the 10 m DEM, so `streetTerrain` carves water polygons into it (1.5 m
  under the water level for rivers, 1 m for ponds; the level is the 25th percentile of the river's edge heights less 0.4 m). The nearest piece is drawn first: the scene
  draws one planar reflection a frame, at the first body's level, and pieces within 0.3 m of it share that level. For the sky in the reflection enable the scene
  `sky` (the example does): the water otherwise reflects the ambient sky colour times the ambient light, which is dark.
  The water's refraction reads the depth picture; with `Scene::logDepth` that picture is logarithmic and `refrWorld` in the lit shader now decodes it (before this the water
  of every body looked flat and dull under log depth).
- Parks: the landuse polygons (park, garden, grass, playground, cemetery, meadow ...) make a 256 x 256 coverage mask per tile that drives a `g3d::Field` lawn (fades out at 40 to 85 m,
  blades under 12 m cast shadows); trees stand on a jittered 11 m grid at 38 % in parks over 1 200 m^2 and at the `pois` trees. A tree is flora's oak or birch up to 28 m, the reduced
  model to 140 m and a lumpy ball beyond, with the screen-door cross-fade between levels. At most 2 500 a tile.
- Lamps: `pois` street lamps where the tile has them, else every 34 m (major) or 42 m (minor) along roads you can drive and promenades, alternate sides, 14 m apart at least, never
  inside a footprint. A lamp is a pole and an emissive head (lit by the night). Real lights: the scene allows 8, so `Options::lampLights` (4, at most 5) point lights follow the nearest lamps
  within 90 m, 22 m range, switched on with the night; they are added after the caller's own lights so the caller's indices (the sun's) hold. The paving is the earth's picture and takes
  no point light, so every lamp also has a light pool: a draped fan of rings (8.5 m, alpha 0.62 to 0) in warm light, blended, with the night's strength.

### Edge of the data

The archive covers a rectangle; past it there is nothing to draw, and a hard square on plain ground reads as a cut-out. Four things soften it, all over metres inside the data's edge:
buildings thin out over `Options::edge` (500 m): the share kept is the smoothstep of the distance to the edge to the power 0.7 (chosen by the feature's hash, so it is stable) and the kept
ones are lowered to 55 % of their height at the very edge; roads narrow to nothing over the same distance; trees and lamps thin the same way; the ground paint (`groundPaint`)
fades its alpha to nothing over 500 m (so the procedural ground shows through); and the DEM (`streetTerrain`) blends to the procedural relief over 1 400 m outside the data. With
`edge = 0` all four are off: the stills `out/s5/edge_hard_3km.png` and `edge_soft_3km.png` are the same camera with and without.


#### The procedural suburb (not data)

Fading to bare green still left a square patch. With `Options::suburbs` (default on; effective when `edge > 0`; script `planetCityLook(..., edge, ...)` with `edge > 0`) the city is **continued by
rule** past the data, for `suburbReach` (2 600 m) metres: a grid of 80 m blocks (tile units, so a block is the same in every tile), each a 4 x 4 lot grid with streets between, a low house
(6 to 9.5 m, rising to 18 m next to the data) in most lots with a garden tree beside it, and a ground tint (street grey, garden green, house footprint tan) under it. The density falls with the distance
from the data's rectangle (Euclidean, so corners are round) and is wobbled by two octaves of value noise (about 1 km and 300 m) so the boundary is irregular rather than square. Everything is a pure
function of the global tile coordinates (`rnd` hashes, no `rand()`); `buildSuburbTile` is tested for being the same twice. **None of it is mapped: it is procedural, `TileModel::procedural` is set and
its houses are counted in `buildingsEstimated`.** In this mode the data tiles are not thinned at their edge (the suburb takes over there). `edge = 0` switches the suburb and every edge softening off: `out/s5/edge_hard_3km.png`

**Districts, not single blocks (round 3).** Whether a block exists is decided by low-frequency noise (about 500 m and 250 m across) against the density, not by a coin per block, so whole
neighbourhoods thin out together and fields lie between them. The density also runs further along five radial roads (fixed bearings 22, 97, 163, 238 and 306 degrees, 380 m wide, up to 30 % of
`suburbReach` further). The data's own ground paint blends toward the suburb's tones over its last 160 m, so there is no colour step at the edge. All of it is deterministic and procedural.
Tests: `streetSuburb` (density by distance; the farthest block over 24 bearings varies by sd 390 m against 51 m with no structure; a block's eastern neighbour is present 0.89 of the time against
0.59 with a coin per block; the same tile twice; nothing 12 tiles out).
and `edge_soft_3km.png` are the same camera with and without. Cost: the suburb adds up to ~1 400 houses a tile and a few dozen tiles (see Cost).
### Weather

The materials are ordinary lit materials, so `Scene::weather` and `Scene::ground` act: wet streets (darker, glossy, puddles in the paving's low spots and rain rings) with `wetness`, snow on roofs and ground with `snowCover`,
fog and haze from the scene fog and the atmosphere. Lit windows and lamp heads are `weathering = false` and stay clean. Nothing is added: a rain or snow state in the scene is all it takes (`out/s5/street_rain_2m.png`).

### Credit

`Scene::credit` (`text`, `enabled`, `x`, `y`, `size`, `color`) draws "(c) OpenStreetMap contributors" at the viewport's bottom right whenever OSM data is on screen: the street layer sets it when a data tile
is in the view cone, and the S4 flat drape sets it when a tile with vector imagery is drawn (`RasterSource::credit()`). Automatic; `Scene3D.planetCredit(false)` or `Scene::credit.enabled = false`
switches it off, and then the caller must show the credit itself (ODbL requires it).

### Round-2 look changes (canal, dusk, rain)

- **Canal.** The rainbow band in the water was a bug in the planet ground's mirror pass: the earth shader's uniforms (`setEarthUniforms`) were not set while `renderReflection` drew the ground, so it fell
  back to the uv-coded vertex colours as albedo. They are now set before and released after the pass; the reflection edge is clamped and faded (no white strip at the frame edge). Banks: where the water cover field
  is above 0.012 the ground paint is stone (0.6 m block jitter, a paler coping at the lip); the carve is one blur with a smoothstep profile. Bridges have a deck with an underside and side faces, 1 m parapets on
  roads of width 5 m or more, abutments at both ends and piers every ~22 m; the line is extended 4 m at each end so the deck meets the road ribbons. Test: `streetWater`.
- **Dusk and night.** `night` follows the sun (`1 - smooth(-7, 3, elevation)`). Up to 6 real lamp lights (`lampLights`, the scene has 8 in all), a draped light pool per lamp (alpha-blended fan, 10.5 m) and a halo of crossed discs
  at each head. `examples/scripts/osm_city.as` sets the sun with a destination-point helper so it sits where the street is lit, with an exposure boost on the atmosphere.
  Stills: `street_2m_dusk.png`, `street_2m_night.png`, `street_dusk_sky.png`, `street_boulevard_dusk.png`, `street_boulevard_night.png`.
- **Night is lit by the lamps (round 3).** The orange flood at dusk and night was the six real lamp lights (range 26 m) overlapping, not an ambient. Now `lampRange` is 12 m and a lamp's intensity 1.7, so a
  pool falls off within about 8 to 12 m. After dark the scene's hemisphere light is blue-grey (`hemisphere(0x24325a, 0x0c0e14)`, ambient about 0.3 in `examples/scripts/osm_city.as`) and the paving takes it
  too: `Atmosphere::groundAmbient` (0 by default, the street layer sets 1) adds the hemisphere light to the earth shader once the sun is down. Dusk uses a cooler, lighter hemisphere and the camera tilts
  up so the blue sky shows between the facades. Test `streetNight`: top-down at night over the street, the linear luma at a lamp's pool (2 m from the pole) against paving at least 20 m from every lamp is
  73 : 1 (must be at least 3 : 1); with a global ambient of 4.0 it is 2.4 : 1 and the check fails.
- **Quay (round 3).** A 14 m wide field along the water lowers the land to a level promenade 1.2 m over the water within about 8 m, with a ramp up to the street; the paint there is stone flags with joints
  and a darker wall band. From a grazing angle this shows as a thin strip, the lawn above it is the park's real ground (`canal_bank_close.png`, `canal_bridge_top.png`).
- **Rain.** Use `{"weatherPreset":"overcast", ..., "weather":{"preset":"rain","wetness":1,"intensity":0.8}}`: the preset supplies the overcast cloud deck, the rain object the wet streets, puddles and trees.
  Stills: `street_rain_2m.png`, `street_rain_boulevard.png`.

### Script keys

`planetCity(archive, buildings = true, roads = true, water = true, parks = true, radius = 6500)`, `planetCityLook(night = -1, litShare = 0.45, lampLights = 6, lamps = true, floorHeight = 3.2, edge = 500, estimatedRoofs = false)`
(night 0..1, or negative to take it from the sun), `planetCredit(on)`. Call them before `planetTiles`; `planetTiles` then wraps the DEM (water carved, edge tapered), paints the ground from the archive if no
`planetRaster` was given, and adds the layer. `planetHeight` uses the carved terrain. `examples/scripts/osm_city.as`.

### Cost (Vienna sample, 1080p, NVIDIA GeForce RTX 5060 Ti: real hardware GL, not software)

`GL_RENDERER` is printed by `RM_STREET_STATS=1` on the layer's first frame. An earlier version of this section said llvmpipe: that was wrong, the renderer was never software.
Measured as the difference of two `raymotion render --draft --mute` runs of 30 and 90 frames at 1920 x 1080 (the camera drifts 0.2 m and 0.05 degrees a frame, so tiles and ground rasters keep being asked for):

| camera | wall time per frame (90 vs 30 frames) |
|---|---|
| 2 m, Kärntner Straße | 0.50 s |
| 300 m over Stephansplatz | 0.46 s |
| 3 km up (suburb on) | 0.46 s |
| 3 km up, `edge = 0` (no suburb) | 0.64 s |

These are **not GPU frame times**. They contain the readback, the x264 encode and, mostly, the S3/S4 ground paint (CPU raster pipeline) of tiles that the drifting camera newly needs; the 3 km frames
without the suburb are no faster, so the suburb is not the cost. Weather off changed nothing measurable. I did not isolate the GPU time; the S3 figure of about 5 ms per frame on the GPU was not re-measured.
The first frame of a process builds the tiles: 42 tiles in 2.8 s at 2 m (suburb on, from `RM_STREET_STATS=1`) and a first still takes about 25 s, almost all of it the ground paint.

### S5 tests (`raymotion_planet_tests`)

| test | what it measures | result | fails when |
|---|---|---|---|
| `streetHeights` | tops of hand-made buildings (height 18, levels 5 x 3.2, height 30 + levels 3, part 24 from 8) and the real tile | 18.000, 16.000, 30.000, 24.000; 653 tagged buildings, all equal to a tag | the tags are ignored: error 2.07 m, 0 tagged |
| `streetOnTerrain` | wall foot to terrain at every footprint corner on a 12 % slope and on the real DEM | 0.120 m (the sink) on the slope, 0.120 m over 8 428 real corners | the centre height only: 3.84 m |
| `streetCuts` | wall quads that coincide between two tiles, and how far their walls overlap | 0 quads and 0.000 m (hand-made and real tiles) | no clip: 224 coincident quads, 25.4 m overlap |
| `streetZFight` | flicker pixels between two frames 0.31 px apart; the dark road area that survives the ground | 0 flicker pixels; 10 222 road pixels lifted | flat on the ground: 4 431 pixels (43 %) |
| `streetCredit` | the changed pixels in the bottom-right strip with the credit on and off; `credit.shown` | 148 px with the city, 134 px with the flat drape only; not shown over the sea | the credit disabled: 0 px |
| `streetSuburb` | blocks present by distance; boundary spread over 24 bearings; district clustering; tile repeatability | 1.00, 0.80, 0.65, 0.06; sd 390 m; 0.89 neighbour | no structure: 51 m; coin per block: 0.59 || `streetWater` | saturated blue pixels in the lower half of the canal reflection frame | 0 (limit 400) | (no break proof) || `streetNight` | linear luma of the pools against paving 20 m from any lamp, night, top-down | 73.1 : 1 (at least 3 : 1) | global ambient 4.0: 2.4 : 1 |
| `streetWater` | saturated blue pixels in the lower half of the canal reflection frame | 0 (limit 400) | no break proof |
| `streetNight` | linear luma of the pools against paving 20 m from any lamp, night, top-down | 73.1 : 1 (at least 3 : 1) | global ambient 4.0: 2.4 : 1 |

### Distance fade (S6 round 2)

The layer used to draw every building of a tile or none (`dist - rad <= radius`), so from 2.9 km the north of the data patch showed flat map paint and the
procedural suburb ended in a straight line where its tiles stopped. Now each building carries a hash in its vertex alpha (`10 + hash % 240`, 0.04 .. 0.98) and the wall,
roof and window materials set `Material::distFadeStart/End` (60 % of `radius` .. `radius`, metres of view depth). The lit, depth and g-buffer programs drop a fragment
when its hash is below `(depth - start) / (end - start)`: the city thins out building by building and is gone at `radius` (default raised from 4500 to 6500 m, the cost
of the extra tiles being the same tile builds the old radius made in a wide view). Past that the ground paint carries it: the suburb's paint tones (street, garden,
lawn, house) are darker than the plain map's pale tones so the paint matches the houses it replaces. What it does not do: buildings are not lowered as they fade,
and a building cut by the contour of the fade is cut by that line (they are small).

### S5 limits

- The sample has no roof shapes, levels, colours or building use: roofs are flat, walls cycle through ten plaster colours by hash,
  Real roofs need a schema that carries them (`roof_shape` is read if present).
- Window and lamp states are fixed pictures and a hash, not a simulation; there are no interiors, signs, cars, people or street furniture other than lamps and trees.
- Lamps beyond the six nearest do not light the scene (the shader's 8 lights); their pools and emissive heads do show. Light pools are draped fans that ignore walls.
- Water: one planar reflection a frame, so a second body at another level (a pond beside the canal) has the sky but not the buildings in it; the canal's shore is a few metres of
  carved slope that the refraction shows as a coloured fringe at grazing angles.
- Trees are the same two species everywhere and only stand in parks and at mapped trees; there are no street trees where the data has none.
- Bridges are straight decks with piers (no arches or trusses), tunnels are skipped, steps and ramps are ribbons on the terrain.
- Footprints are used as the tiles give them (a z15 tile snaps points to 0.2 m: at 2 m walls are straight but corners are slightly off square).
- The sample covers 2 x 2 km. A city larger than the sample needs a larger archive (the layer is not limited to Vienna: any Protomaps v4 or OpenMapTiles archive works, `docs/planet.md` S4).

## S6: labels with collision and fade (`planet::labels`)

`Scene3D.planetLabels(on, language, sizeScale, countries, cities, districts, streets, water, archive, collision)` draws map names over the picture:
countries, cities (capitals first), oceans and seas, and, from the vector tiles of the sample, regions (where the data has them), districts,
lakes, rivers and streets. Every label is placed in screen space every frame from the camera alone. Example: `examples/scripts/planet_labels.as`
(a descent from 12 000 km to 110 m). Code: `include/rmtn/planet_labels.hpp`, `src/engine/planet_labels.cpp`; tests `tests/label_tests.cpp`.

### Sources and the fields they carry

| What | From | Fields used |
|---|---|---|
| Countries, cities | Natural Earth 1:50m (bundled) | countries: `label` (English), `pop`, the largest polygon's extent; cities: `name` (English), `pop`, the capital flag. No local-language names. |
| Oceans, seas | a 20-line table in the code | hand-placed centre points (approximate; labelled by what they are, not by data) |
| Towns, regions, districts | the `places` layer of the archive | `kind` (locality, region, macrohood, neighbourhood), `kind_detail`, `population`, `capital`, `name`, `name:en`, `name:xx` |
| Streets | the `roads` layer | `kind`, `kind_detail`, `is_tunnel`, `is_bridge`, `name`, `name:xx` |
| Lakes, rivers, canals | the `water` layer | `kind` (river, canal, lake, sea), `name`, `name:xx` |

Language: `"local"` is the data's own `name` (what the place calls itself), `"en"` or any other code asks for `name:xx` where the tiles carry it,
falling back to `name`. Natural Earth's names stay English whatever the setting. The bundled font (Inter) draws Latin, Greek and Cyrillic: a name
with any other letter is replaced by `name:en`, then `name`, and the label is left out if neither can be drawn. Where Natural Earth and the tiles
name the same city (Vienna / Wien) they share a group key and at most one is drawn; the tiles' name wins, so over the sample the city shows as
"Wien" and away from it as "Vienna".

### Priorities and windows

Priority (higher wins a collision): country 1000, region 800, capital 700, city 600 (population adds up to 99), ocean 580, sea 560, district 400,
lake 380, river 370, street 300 (majors above minors). Each label has a window on the ground resolution at the label, in metres a pixel:

| Class | On (m/px at the label) | Set by |
|---|---|---|
| Country, ocean, sea | while the shape is 1.15 .. 1.95 times as wide as its spaced name, and until it is 1.5 .. 2.6 screens tall | the polygon's extent in pixels (the largest piece), so a large country goes first |
| Region, country without an extent | regions 3000 .. 400 000 m/px; others 600 .. 120 000 | the data |
| City, capital | below `60 000 * sqrt(pop / 1e7)` m/px (capitals 1.8 times that), fading over the last 30 %; gone below 10 .. 28 m/px | population |
| District | big 90 .. 60 down to 0.3; middle 60 .. 38 down to 0.5; small 18 .. 11 down to 0.6 | `kind` and population |
| Lake | 8000 .. 5000 down to 5 .. 12 | tiles |
| River, canal | 800 .. 500 down to 0.1 .. 0.2 | tiles |
| Street, major | below 7 m/px, full at 5 | `kind` (highway, major road) |
| Street, minor | below 2.4 m/px, full at 1.6 | `kind` |

At the test frame (960 x 540, 40 degrees) one metre a pixel is 742 m of distance, so major streets appear below about 5.2 km and minor ones
below 1.8 km. All sizes are set at 1080 lines and follow the viewport's height (`sizeScale` multiplies them; 8 px at least).

### Fade rules: why nothing flickers

A label's opacity is the product of continuous factors, each a smoothstep of a continuous measure of the current camera:

1. the window above (metres a pixel, or the share of the screen);
2. the horizon: the sine of the camera's elevation seen from the label's place; 0 at or below the horizon, full at 0.003 (about 0.17 degrees) above it;
3. the screen edge: the share of the label's box inside the viewport;
4. shape (streets): the length of the road on screen and how tightly it turns, so a road too short or too curved fades out;
5. the depth picture: the share of the label's sample points hidden behind something nearer;
6. crowding: the label's padded box against higher-priority labels that are themselves visible. The opacity is lowered by
   `smoothstep(0, pad, penetration depth)` weighted by the blocker's own opacity (a blocker barely visible lowers little). A label that is
   visible therefore never overlaps a visible higher-priority one by more than a pixel.

Choosing the measure on purpose: collision is decided by priority and penetration depth, never by arrival order; city and street anchors are
fixed in the world (arc-length spacing along the road), not at the middle of what is on screen, so panning does not move a label's identity.

### Purity

`labels::layout(camera, width, height, options, depth)` is a function of its arguments. The tile and font caches only hold decoded data. No opacity,
placement or choice depends on an earlier frame: a frame rendered alone equals the same frame in a sequence (`purity` test, bit for bit).

### Behind things

- The limb: analytic, per label (the point's angle to the horizon of the sphere); needs no picture.
- Buildings, terrain, anything drawn: a depth test against the frame's depth picture. The renderer reads the opaque depth of the viewport back
  (`Scene::depthPicture`, one `glReadPixels`, logarithmic depth decoded back to metres) before the sky and the labels are drawn; each label has
  up to 7 sample points along it, each checked at 3 x 3 pixels, against its own distance minus a tolerance. It is a depth test, not a ray test.
  A road behind a facade is therefore hidden; one seen through a gap is drawn. Trees count as drawn, so avenues lose some of their street names.

### Streets follow the road

A road is built from the tile lines (chains merged across tiles by name). For every anchor the letters are walked along the projected polyline
(perspective-correct arc length) with their advances, each rotated by the local tangent. The text is upright: if the chord runs right to left (or
downwards on a vertical road) the walk is reversed. A road too short for its text, or turning more than 22 to 38 degrees between neighbouring
letters or more than 70 to 130 degrees in all, fades out. The same name is drawn once in a stretch.

### Typography

Inter Regular and Bold from the repository fonts, one atlas at 64 px drawn scaled. A halo of eight offset stamps in the background colour under the
fill, set to a quiet map style: sentence case for cities and streets, spaced capitals (tracking 0.14 to 0.34 em) for countries, seas, districts and
rivers, bold for capitals, pale blue for water. Cities have a ring or a dot.

### Cost

CPU for the layout with warm caches (960 x 540, from the `cost` test): orbit 0.54 ms, region 1.70 ms, district 1.72 ms, street 2.21 ms a frame.
Drawing is one `DrawTextPro` a letter, nine passes (eight halo stamps and the fill): up to a few thousand glyph draws. When `occlusion` is on, the
viewport's depth is read back each frame; that read stalls the pipeline for the frame and was not timed separately here.

### S6 tests (`raymotion_label_tests`, about 2 s, no window needed)

| Test | Checks | Measured | Broken |
|---|---|---|---|
| `noOverlap` | no two labels with opacity >= 0.35 overlap by more than 1 px, 64 frames from 20 000 km to 50 m | 3156 labels, 130 691 pairs, 0 overlapping | collision off: 4641 labels, 1971 overlapping pairs (worst 9.76 px) |
| `purity` | each label identical, bit for bit, alone vs in a sequence (14 frames) | 396 labels, 0 differ | previous opacity carried: 6 differ, worst alpha difference 0.88 |
| continuity | camera moved by 0.05 % (half a pixel): opacity step | at most 0.080 (Heinestrasse) | |
| `limb` | labels behind the limb are not drawn (3 cameras) | 61 labels hidden by the horizon test | horizon test off: all 61 drawn |
| buildings | a depth picture with a nearer wall over the left half hides the street labels there and none elsewhere | left 30 -> 0, right 21 -> 21 | occlusion off: 30 drawn behind the wall |
| `streets` | letter centres within 3.5 px of the independently decoded, projected road; all upright | 90 labels, 1090 letters, mean 0.48 px, worst 0.86 px, 0 upside down | straight placement: worst 7.32 px; no flip: 4341 letters upside down |
| `scales` | the set changes as designed (see the table printed by the test) | countries at orbit, cities at 300 km, districts at 6 km, streets from 5.2 km (7.1 m/px) down | |
| projection | the label projection equals the camera's | 0.00 px | |

The wall in the building test is a synthetic depth picture (the layout's depth input is a plain array); the real read-back is checked by the stills.

### S6 limits

- The only vector data is the Vienna sample: streets, districts and the river exist only there. Towns, regions and rivers elsewhere need another archive
  (`archive` accepts any Protomaps v4 or OpenMapTiles archive); the sample's tiles contain no `region` places. The Danube itself is not in the sample (only the
  Donaukanal and the Wien river).
- Natural Earth names are English only. Names in scripts the font lacks (CJK, Arabic) fall back to `name:en` or are dropped.
- Ocean and sea positions are a hand-made table, not data.
- Street label geometry changes slightly when the tile zoom changes (the line is simplified differently).
- The depth read-back costs a pipeline stall each frame; `occlusion=false` is not exposed to scripts (it only removes the horizon and depth tests).
- Letters are drawn one by one, so no kerning pairs; the halo is uniform (not a distance field).

## S7b: the region look (whole-Earth files, lines, no data hole)

The descent from 4 s to 12 s was a flat green felt. S7b gives it the real Earth when files are present, and keeps the old look when they are not.

- **`python tools/fetch_geo.py earth`** downloads Natural Earth I (colour, de-shaded) and AWS Terrain Tiles z5 (heights) into `assets/data/geo/earth/` (gitignored; 5.3 MB and 42.3 MB; needs numpy and Pillow). Licences: `assets/data/geo/ATTRIBUTION.md`. The engine uses them when present (`planet::earthdata`); `RM_NO_EARTH_DATA=1` or `earthdata::enable(false)` returns to the fallback look. Colour tints the tile surface at orbit and region scale and fades out below about 150 m a pixel. Heights are DEM, then the global grid, then procedural; the DEM's edge is blended into the global grid over 12 km (`TerrainOptions::seamReach`), so there is no seam.
- **`planet::lines`** (`planet_lines.hpp`): rivers and country borders (Natural Earth 50m, 10m when fetched) as 2D strokes of a fixed pixel width, windowed by ground resolution, horizon, depth and `avoid` bounds (no river line over the city's own water). `planetSpaceToStreet` turns them on; `planetLines(...)` in scripts.
- **No data hole:** `street::Options::drapeMinZoom = 7` (was 13) drapes the coarse vector tiles under the city, and `drapeWater` paints their water (the Danube) past the data's edge.
- **Heading:** north up (`JourneyOptions::startHeading = 0`) through orbit and region; the turn to the street bearing is made over city, block and end (`cityHeading`).
- **Ground noise:** the broad octaves are domain-warped and rotated and lose contrast at region scale (`calm`).
- **Tests** (`raymotion_planet_tests s7bcpu` and `s7b`): global height against an independent PNG decode (skipped without the file); no seam at the DEM edge; river width within a band from 15 to 600 km; data-area luma and saturation against its ring at 15 km. Each has a break proof printed with its numbers.
- **Limits:** no heights south of 85.05 S; heights in half-metre int16; the Natural Earth colour is stylised, not imagery; the lines are an overlay drawn above clouds; lakes come from the existing coast picture; a noisy rim remains round the data square.

## S7: the flight (`planet::Flight`, `planet::spaceToStreet`)

One camera move from orbit to a street, a pure function of `u` in [0, 1] (the film's own time). Nothing carries from frame to frame: any frame can be
rendered alone, and the path is the same on every run. Header: `include/rmtn/planet_flight.hpp`; code: `src/engine/planet_flight.cpp`; tests:
`tests/flight_tests.cpp` (about 2 s, no window).

### Path model

A waypoint is a point on the ground that the camera looks at (`lon`, `lat`), a `distance` back along the view direction, and a view `heading` and `pitch`
(orbit-style, so the target stays in the picture). A leg between two waypoints is a van Wijk and Nuij curve (2003) in the plane through the two targets,
with the distance as the "width" `w` of the view: with `rho` (default sqrt 2) it has the closed form `u(s) = (w0 / rho^2)(cosh r0 tanh(rho s + r0) - sinh r0)`,
`w(s) = w0 cosh r0 / cosh(rho s + r0)`, `r_i = -asinh(b_i)`, and has constant speed in the metric `(rho^2 du / w)^2 + (d ln w)^2 = rho^2` (checked to
1.8e-10). The picture therefore moves at the same speed whether the camera is 16 000 km or 2 m from the ground: zooming is equal steps in the logarithm
of the distance, panning is scaled by it, and a long pan first rises, then falls. A pure zoom (the same target) is `w0 exp(+-rho s)`. A leg that only
turns (same target) has length `max(S, rho * angle / fov)`, so it still takes time.

- The keyframe list is the journey: orbit, region, city, block, street. The legs get their time from their path lengths (the whole film is `seconds`),
  with an ease over `ease` of the film at each end. A join is smoothed by a 33-tap Hann average of the path over `smoothing` of the film, shrinking to
  nothing at the ends, so the corners of the key list leave no kink in speed or bank.
- Orientation is a quaternion in the target's east-north-up frame, slerped between waypoints by the shortest way (so 350 to 10 degrees turns 20, not 340,
  and a look straight down has no gimbal flip), then the camera sits `distance` back along it.
- `Flight::at(u)` is about 0.014 ms.

### Clearance

Below 100 km the camera is lifted so that it is never below `ground + max(minClearance, clearanceFraction * agl)` (defaults 1.2 m and 5 per cent of the
height above ground: the clearance shrinks to a person's height at street level). The ground is the envelope of terrain samples on a ring round the camera
(radius `0.6 agl`, at most 250 m) as a log-sum-exp, and the two are joined by a smooth maximum that is never below either, so the lift is smooth and the
camera does not skim a ridge it is about to cross. Below 2 500 m the street layer's building footprints are asked too (`street::obstacleField`: a roof
counts as ground); at street level the camera is 1.8 m up.

### Feel (all pure in `t` or `u`)

- Bank: `-maxBank tanh(gain a_lat / a_ref)` with `a_ref = sqrt(g^2 + (0.5 v^2 / D)^2)`, from the lateral acceleration of the smoothed path; zero above 120 km,
  full below 20 km, 12 degrees at most. Positive is right side down.
- Shake in cloud: deterministic value noise on yaw, pitch and roll scaled by `cloudDensity` (a smooth bump over the 1 500 to 3 200 m layer times the cover),
  at most 0.28 degrees at amount 1.
- Speed lines: radial streaks drawn on `Scene::overlay`, hashed by `frame / 2`, strongest on the fast descent (no true motion blur: it needs the previous frame).
- Wind: level is `air density * tanh(speed / 250)`; `planet::writeWind` (`assets::spaceToStreetWind`, `assets::flightWind`) synthesises filtered noise from it
  with the `synth.hpp` writer. 0 in orbit, loudest at about 260 m and 190 m/s, nearly silent at the street.
- The sky going from black to blue is the atmosphere's own (S2); it reads in the stills of the example.

### Chase

`planet::chase(track, u, terrain, options)` flies a track (`lon`, `lat` pairs) at `agl` metres above the ground (the ground is a log-sum-exp over 400 m behind to
1 200 m ahead, so the aircraft rises before a ridge), pitch clamped to 30 degrees, roll from the turn rate, the camera `behind` and `above` the aircraft or in
its cockpit and lifted above the ground. `Scene3D.planetChase` moves an `Object3D` to the aircraft.

### The prefab and script keys

`Scene3D.planetSpaceToStreet(place, u, seconds, lon, lat, heading, sunElevation, sunAzimuth, cloudCover, labels, shake, speedLines)` stages everything for one
frame (the scene is rebuilt every frame, so it does) and sets the camera. The place is found in Natural Earth 1:50m (`Wien` is accepted for Vienna) or taken from
`lon`, `lat`; the bundled Vienna DEM, vector tiles and labels are used when the place is inside them, and the suburb and procedural terrain elsewhere. Also
`planetFlight(keys, u, ...)`, `planetFlyTo(...)`, `planetChase(...)`, and `assets::flightWind`, `assets::spaceToStreetWind`. See `docs/scripting.md`.
The far cloud seed is chosen (`planet::clearCloudSeed`) among 24 so that the sky within a few hundred km of the place is clear, because "cover" is a share of the globe
and some places are under cloud in any seed.

### Look debts closed in S7

Before and after stills are in `out/s7/` (1280 x 720, the same camera).

- Region under solid cloud from 700 km: the storm-track weight of the cover map is lower (0.30 to 0.18), and the
  prefab picks a clear seed. `6a_before.png`, `6a_after.png`.
- Sunset volumetric clouds: undersides take the sky's zenith and a desaturated horizon, light that has scattered more than once loses the sun's colour, the
  haze on a cloud is the cool sky between, and only the single-scatter edges are warm. Gated by sun height so noon is unchanged. `6b_before.png`, `6b_after.png`.
- Polygonal range outline from 80 km: tiles split up to four times earlier above 25 to 160 km (ramped in the log of the height; the colours are cut by height contours across the triangles, so the shading error is
  larger than the geometric one). Costs more tiles from far only. `6c_before.png`, `6c_after.png`.
- Stepped suburb boundary from 3 km: the ground's edge is the 0.5 contour of the blocks' on/off values interpolated between block centres through a
  small noise warp. `6d_before.png`, `6d_after.png`.

### Cost

1080p renders of 40 frames in each part of the descent (script scene rebuilt every frame, labels and street city on, the first frame's tile builds included, RTX 5060 Ti):
orbit (u 0.02-0.06) 0.45 s a frame; region (0.20-0.26) 0.66 s; city (0.40-0.46) 0.64 s; block (0.62-0.68) 2.0 s; street (0.94-1.00) 1.5 s.
The whole 720-frame film at 1280 x 720 renders in a few minutes. `Flight::at` costs 0.014 ms, `clearCloudSeed` 24 small cover maps once (cached). The street city
dominates from 3 km down; with `labels = false` the descent is cheaper. The finer far tiles (above 25 km) change `planet` tile counts only there (69 tiles at 10 km and
297 at 2 m are unchanged).

### S7 tests (`raymotion_flight_tests`)

Each is proven to fail with a `debugBreak`: perceived speed within a band (break 1, linear distance: flow spread 54 x against 1.37 x); clearance at every
frame over the procedural range, the Vienna DEM and a 90 m roof (break 3: -916 m, -24.6 m, -38.9 m); purity in `u` (break 6: all 300 frames differ); no
orientation flip (break 2, Euler: 0.77 degrees a frame against 0.19); bank zero on straight legs and the sign of the turn (break 4: 12 degrees on a straight,
break 5: sign agrees 0 of 707).

### S7 limits

- Motion blur is not done: speed lines instead. The wind is synthesised noise, not a recording.
- Obstacle clearance only knows the street layer (Vienna in the bundled data); elsewhere only the terrain and the procedural suburb.
- Natural Earth places have no bundled DEM or streets except Vienna: other places descend to the procedural ground.
- The camera path is a function of `u`; changing `seconds` changes the speed, not the route.
- The cloud seed choice is a heuristic over a coarse cover map; it clears the sky near the place, not along the whole path.
- The data square of the Vienna sample has a visibly noisy rim from 3 km (the tile edge, not the suburb).
