# 3D rendering quality plan (proposed for 0.18)

Status: **R0 to R7 built** (2026-12-23), on local branch `v0.18-render`. Written by Claude from an audit on
2026-12-22 that the owner asked for. Version 0.18 and opt-in are agreed; the scope and speed decisions at the end are still open.

Goal: a photorealistic quality level for `g3d` scenes, chosen per scene, with every existing composition
rendering as it does today.

## Audit

Read from `src/engine/scene3d.cpp`, `filters.cpp`, `render.cpp` and `include/rmtn/scene3d.hpp`, with one
test plate (`out/audit/plate.cpp`, `plate.png`, `plate-dim.png`; local, not tracked). It covers the general
3D path. The planet, ocean and cloud renderers were not audited one by one.

| Item | Today | Gap |
| --- | --- | --- |
| Frame format | the lit shader gamma-encodes and clamps to RGBA8 | highlights are lost before any post-processing |
| Image lighting | equirectangular PNG/JPG/`.hdr`; blur by mip level; Karis BRDF approximation | no irradiance or specular prefilter |
| Direct light | normalised Blinn-Phong, constant specular colour | no GGX, no Fresnel; 8 lights |
| Material maps | base colour, normal, glTF metallic-roughness | no occlusion or emissive map |
| Occlusion | none (a baked share of light in impostor normal maps only) | no contact darkening |
| Shadows | atlas, 1024 px per tile, 3x3 filter | no cascades, no distance-dependent softness |
| Reflections | sky/environment; planar on water; screen-space on wet ground | nothing else reflects the scene |
| Tone mapping, bloom | `Filter::film`, a 2D filter after the clamp | works on reconstructed highlights |
| Depth of field | gather blur on RGBA8 | bright points do not form bokeh |
| Anti-aliasing | 2x supersampling by default, box filter on encoded values | averaging is not in linear light |
| Motion blur | sub-frame accumulation in a float target, off by default | only motion read through `frameTime` blurs |
| Atmosphere | sky, height fog, volumetric shafts, clouds | none found that blocks this plan |

Seen on the plate:

- A bright sun turns the ground and the white boxes flat white.
- Spheres and boxes show no darkening where they meet the ground.
- The spheres show angular bright patches. The likely cause is the mip blur of the environment; **not yet
  confirmed**.
- The ground, at roughness 0.35, reflects none of the objects on it.

## Rules

1. **Opt-in.** A new `Scene::quality` (name to settle), default `Classic`. In `Classic` the pixels of
   existing tests and films do not change. Each step is checked against stills taken before it.
2. A frame stays a pure function of `t`. No temporal anti-aliasing, no exposure that adapts over frames.
   Jitter, where needed, is hashed from the pixel.
3. A scene still composites over 2D content (`background = BLANK`), so the float target keeps alpha.
4. Every new option has a script binding, a test that can fail, and an off/on still in its review.

## Steps

| # | Step | Contents | Done when |
| --- | --- | --- | --- |
| R0 | Baseline | the test plate as a tracked test composition; stills of existing 3D showcases; frame times | the stills and times are recorded |
| R1 | Linear HDR | RGBA16F scene target; one resolve pass with exposure and ACES; every scene shader writes linear (lit, water, particles, splats, lines, sky, clouds) | a value of 4.0 and one of 1.0 differ after tone mapping; `Classic` unchanged |
| R2 | HDR post | bloom and depth of field on the float image; supersample resolve in linear light | a small bright source blooms and makes a disc out of focus |
| R3 | Image lighting | prefiltered specular mips (GGX) and diffuse irradiance, computed once per environment; animated skies need a cheap update | the angular patches are gone; a white sphere in a white environment reads white |
| R4 | Materials | GGX + Smith + Schlick Fresnel; energy balance between diffuse and specular; occlusion and emissive maps | a roughness ramp matches a reference render by eye and in highlight width |
| R5 | Occlusion | screen-space ambient occlusion on indirect light only | contact and gap darkening on the plate, none on open ground |
| R6 | Shadows | cascades for directional lights; contact-hardening soft shadows | sharp at the contact, soft far off, stable under a moving camera |
| R7 | Reflections | the wet-ground ray march for any material, fading to the environment | the plate's ground reflects the spheres; no smearing at screen edges |
| R8 | Release | `docs/rendering.md`, bindings, one demo reel per headline feature | QC as AGENTS.md requires |

Order: R0, R1, R2, R3, R4, R5, R6, R7, R8. R1 comes first because R2, R3, R4 and R7 build on it. R6 and R7
are the two to drop if the release has to be smaller.

Status, 2026-12-24: R0-R7 are committed on `v0.18-render`. For R8, `docs/rendering.md`, the bindings and the three
demo reels are built; their QC reviews (`docs/*-demo-qc.md`) say revise or approve after the owner watches. 0.18 is
not released.

## R0: the baseline

`python tools/render_baseline.py save --bin <build>` writes one still and its time for 38 compositions (14
built in, 22 scripts, the two test plates of `examples/scripts/render_plate.cpp`); `check` compares a new
render with them. Stills stay in `out/render-baseline/`, because they depend on the GPU.

- With the renderer unchanged, all 38 match with no pixel different, and a one-level change to one pixel is
  reported.
- Slowest stills on the owner's machine, from a cold process: `osm_city` 45-48 s, `planet_descent` 27-29 s,
  `far-and-near` 21 s, `weather-day` 18 s, `flora` 17 s, `flora_forest` 15 s, `forest_light` 13 s. Most of the
  rest take under 3.5 s. These include start-up and asset generation, so they are not frame rates.
- Not covered: one frame per composition only (40% of its duration), and no motion blur or `--ss` variants.

## R1 as built

`Scene::quality = Cinematic` and `Scene::exposure`; `Classic` is the default. It differs from the step table
above: the shaders still write gamma-encoded colour, now without the clip at 1, and the last pass turns it back
to linear before exposure and ACES. So blending behaves as in `Classic`, and only the clamps changed.

- The procedural sky is floating point in this mode, and its sun disc is 8 times white (1.4 in `Classic`).
- Depth of field runs before the curve, on the floating-point picture (it still averages encoded values).
- Planet ground and cutPaper scenes stay `Classic`.
- Everything else in the scene goes through the curve, unlit and emissive colours too: porch_rain's windows
  turn from orange to a duller yellow. R4 (emissive strength) is where that is answered.
- Not yet handled: PNG/JPG environments are 8-bit, and their white maps to about 90% grey at exposure 0.

## R2 as built

- `Scene::bloom` (0 by default): only light above white after exposure glows, through a chain of up to six
  halved floating-point images whose first is half the composition's resolution.
- Cinematic depth of field averages linear light and takes about 256 samples instead of 64.
- The last pass tone-maps each supersampled pixel and averages them in linear light.
- Limits: bokeh discs show a scalloped edge and a faint central dot at a 34 px radius; emissive colours stop at
  white, so lamps do not bloom until R4; a very small bright source may shimmer in motion (not checked, stills
  only).

## R3 as built

- Cinematic only. Each environment is prefiltered on the GPU into one 256 x 128, 16-bit float texture: GGX at
  roughness 0.25, 0.5, 0.75 and 1 (128 samples), then irradiance in the last level. A procedural sky is redone
  every frame; other environments once.
- Lit surfaces take reflection and soft light from it, and what is mirrored is no longer also diffused.
- The angular patches on the plate are gone, so the mip blur was their cause. A white matte sphere in a white
  environment matches the background.
- Limits: water, particles and fog still read the plain mips; rough metals lose some energy (R4); render cost not
  measured.
- Found while doing it, not caused by it and not verified on a Mac: the lit shader declares 21 textures (20
  before R3), and macOS allows 16 per shader.

## R4 as built

- Cinematic lit surfaces use GGX with Smith visibility and Schlick Fresnel in place of Blinn-Phong, give back the
  single-bounce loss on rough metals, and widen highlights under a pixel to limit shimmer.
- `Material::occlusionMap`, `emissiveMap` and `emissiveStrength` (both quality levels; script methods and JSON keys).
- Checked: rough white metal in white reads 230 against a 231 background; highlight narrows from 27 to 9 pixels
  from roughness 0.6 to 0.3. Not compared against a reference renderer, which the step table asked for.
- Seen: rough gold is much brighter and paler than before; highlights in general are stronger.
- Not done: glTF models do not bring their own occlusion or emissive maps (nor their normal or roughness maps,
  as before). Two more textures on the lit shader, 23 declared against macOS's 16.

## R5 as built

- `Scene::ambientOcclusion` (0 by default) and `occlusionRadius` (0.5 world units); script
  `ambientOcclusion(strength, radius)`, JSON `ambientOcclusion` / `occlusionRadius`. Cinematic only.
- Opaque depth is drawn ahead, occlusion computed at composition resolution (24 samples, 4 x 4 blur) and applied
  to sky and environment light only.
- Checked: the floor at a box's foot goes from 205 to 177, open floor stays 204. Subtle on the porch scene.
- Limits: grass, particles, transparent things and water neither cast nor receive it; it costs a second draw of
  the opaque geometry (not timed); stills only, so flicker under a moving camera is not checked.
- Seen, older than this step: a stair-stepped edge on the plate's boxes, probably shadow resolution (R6).

## R6 as built

- `Scene::shadowSoftness` (degrees, 0 by default, Cinematic): a blocker search and a wider filter, so an edge is
  sharp at its contact and softens with height. Affects every shadowing light.
- `Light::cascades` and `cascadeDistance` (directional, either quality, 0 by default): up to four maps fitted to
  the view, rounded to whole texels. The smallest map that holds a point is used, in the air march too.
- Script `shadowSoftness(degrees)`, `shadowCascades(light, count, distance)`; JSON `shadowSoftness`, `cascades`,
  `cascadeDistance`.
- Checked: a plate 5 up has an 11-pixel edge and one 0.3 up stays sharp; a shadow 30 units from the light's
  target appears with cascades and not without.
- Limits: the soft edge is capped at 24 texels, so it stops widening; it is sampled with per-pixel noise. Stability
  under a moving camera (the step's "done when") is by construction and **not checked in motion**; the change of
  sharpness between cascades is not blended.

## R7 as built

- `Scene::screenReflections` (0..1, 0 by default; script `screenReflections(strength)`, same JSON key). Cinematic.
- Smooth opaque surfaces (fading out from roughness 0.2 to 0.6) are drawn a second time; a screen-space ray
  replaces the environment reflection where it finds the picture, blurred with distance and roughness.
- Checked: a mirror floor shows the red box on it; open floor and a rough floor are unchanged. On the plate the
  floor reflects spheres and boxes.
- Limits: only what is on screen can be mirrored; needs an environment; ragged edges remain where reflections
  cross shadows and at some outlines; not with `logDepth`; the second draw is not timed; not checked in motion.

## Risks

- **R1 is the widest change.** Several shaders encode their own output, and line art, unlit colours, toon,
  hatch and cut paper expect colours to come through exactly. Those styles stay outside tone mapping, or
  get exposure 0 and no curve.
- **Cost.** Float targets at 2x supersampling, occlusion and reflections add GPU time and memory. CI renders
  with software GL, where some suites already take a long time.
- **Animated environments** (time of day, weather) re-run the prefilter in R3 each time the sky changes.

## To decide

1. **Version:** 0.18, after 0.17 ships, or later in the backlog (natural disasters, human animation).
2. **Scope:** R0-R8, or stop after R5 and take shadows and reflections later.
3. **Target:** real-time-game look at today's render speed, or the best picture even if a frame takes much
   longer. This changes the choices in R5-R7.
4. **Default:** whether new scenes should eventually default to the new quality level.
