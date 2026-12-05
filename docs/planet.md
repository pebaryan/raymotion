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

## Limits and what comes next

- The ground is a sphere and one polar mesh (S3: tiles, terrain, imagery, cracks, skirts).
- No atmosphere: from the ground the sky is the background (S2).
- Log depth: the limits above; the clouds, aerial perspective and depth of field need a decode (S2).
- Double precision stops at the scene boundary: lights, `Water`, `Clouds` and fields are float and live in the
  render frame. Anything that needs a world position over a large area (a flight path) takes `View::local`.
- Floats still bound the **extent of one object**: an anchor's children should be a few kilometres at most
  (a vertex 6 000 km from the anchor is good to 0.5 m). Big surfaces carry their own origin, as the ground does.
