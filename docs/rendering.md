# 3D rendering quality

A `g3d` scene renders in one of two levels. `Classic` is the default and draws as raymotion always has.
`Cinematic` is chosen per scene and keeps light brighter than white, then maps it to the picture with a filmic
(ACES) curve.

```cpp
scene->quality = g3d::Scene::Quality::Cinematic;
scene->exposure = -1;              // stops: -1 halves the light
scene->bloom = 0.25f;
scene->ambientOcclusion = 1;
scene->shadowSoftness = 4;         // degrees
scene->screenReflections = 1;
scene->lights[0].cascades = 4;     // directional lights
```

Every setting except `quality` is zero (off) by default.

## Settings

| C++ | Script method | JSON key | What it does | Level |
| --- | --- | --- | --- | --- |
| `quality` | `quality("cinematic")` | `quality` | the level | |
| `exposure` | `exposure(stops)` | `exposure` | light added before the curve, in stops | Cinematic |
| `bloom` | `bloom(strength)` | `bloom` | glow from what is above white after exposure | Cinematic |
| `ambientOcclusion`, `occlusionRadius` | `ambientOcclusion(strength, radius)` | `ambientOcclusion`, `occlusionRadius` | darkens sky and environment light in creases and contacts; lamps and sun are not dimmed | Cinematic |
| `shadowSoftness` | `shadowSoftness(degrees)` | `shadowSoftness` | shadows sharp at the contact, softer with distance from it | Cinematic |
| `Light::cascades`, `cascadeDistance` | `shadowCascades(light, count, distance)` | on a light: `cascades`, `cascadeDistance` | a sun's shadow map split along the view, so far shadows keep their detail | both |
| `screenReflections` | `screenReflections(strength)` | `screenReflections` | smooth surfaces mirror the picture itself, over the environment | Cinematic |
| `Material::occlusionMap` | `occlusionMap(file)` | `occlusionMap` | red channel dims sky and environment light | both |
| `Material::emissiveMap`, `emissiveStrength` | `emissiveMap(file)`, `emissiveStrength(times)` | same names | masks and scales `emissive`; above 1 it blooms in Cinematic | both |

`Cinematic` also changes, with no setting of its own:

- **Materials:** GGX highlights with Fresnel, and rough metals keep their brightness.
- **Image lighting:** each environment is prefiltered on the GPU, so reflections blur correctly with roughness.
  A procedural sky is filtered again every frame.
- **Depth of field** averages linear light, so bright points open into discs.
- **The curve applies to everything in the scene**, unlit and emissive colours too: a flat colour comes out a
  little different from `Classic`. `background` and the 2D drawn round the scene are untouched.

Planet ground and `cutPaper` scenes always draw as `Classic`.

## What it costs

Measured on 2026-12-24 at 1920x1080 on one machine (RTX 5060 Ti), with other programs running; treat
differences under 1 ms as noise. Milliseconds added per frame:

| | Test plate (glossy) | Rainy porch (rough) |
| --- | --- | --- |
| Cinematic alone | 0.5 | 1.3 |
| Ambient occlusion | 5.8 | 5.4 |
| Screen reflections | 9.1 | 0.4 |
| All together (with bloom, soft shadows, 4 cascades), against Classic | 17.0 | 12.8 |
| Depth of field (aperture 1.2) | 48 | not measured |

Depth of field takes about four times as many samples in `Cinematic` as it did, which is what makes the discs
smooth; on the test plate that part costs about 27 ms.

## Hardware

3D needs OpenGL 3.3 and array textures. The lighting shader reads 15 textures, within the 16 that OpenGL guarantees;
`raymotion_scene3d_tests` fails if it grows past that. If it does not build on a GPU, the render stops with an error
instead of drawing unlit shapes.

One family is refused outright: NVIDIA's GeForce 8 to 300 chips (NV50 to NVAF) under the open `nouveau` driver. On a
GeForce 9400 the shader links but hangs the GPU when it draws, until the machine is restarted. 2D films still render
there. macOS has not been tried.

## Limits

- **Screen reflections** show only what is on screen, need an environment, and do not work with `logDepth`. What a
  nearer object hides cannot be mirrored, which leaves small stepped slivers beside it, and a faint dotted rim can
  show near a contact. Glossy objects close together mirror one another in thin bands at their sides.
- **Ambient occlusion** leaves out grass, particles, transparent things and water. Thickness comes from back faces,
  so an open sheet is assumed to be a quarter of `occlusionRadius` thick.
- **Soft shadows** stop widening at 24 shadow-map texels and carry per-pixel noise.
- **Cascades** change sharpness without blending from one to the next.
- **Depth of field** works from the picture alone: where a sharp object stands in front of a blurred edge, such as a
  horizon, the edge dips beside it.
- **Not checked:** shimmer or flicker under a moving camera, and comparison with a reference renderer.
- **macOS:** the lit shader declares more textures (23) than macOS allows in one shader (16). It was already over
  the limit before 0.18 (20), and no 3D scene has been rendered on a Mac to see what happens.

## Examples

- `examples/scripts/render_demos.cpp`: `cinematic-light-demo`, `materials-demo`, `grounding-demo`.
- `examples/scripts/render_plate.cpp`: the test plate.
- `tools/render_baseline.py`: stills before and after a renderer change, compared pixel by pixel.
