# sprite-stack-city — authoring brief

> Status: `draft`, rewritten 2026-12-03 for the fixed sprite stack, revised 2026-12-05 as the 0.15 release demo (section 0) (docs/spritestacks.md). Engine showcase for the g3d sprite
> stack (a solid built from horizontal slices of art, standing on the ground), in the house of `weather-day`.

| | |
| --- | --- |
| Composition | `spritestack-demo` (`examples/showcase/spritestack_demo.cpp`, `registerSpritestackDemo`) |
| Story mode | `utility` |
| Owner / agent | agent, per user instruction; owner review pending |
| Status | `draft` |
| Runtime target | 24 s (720 frames): 20.5 s of city + a 3.5 s end card laid over the last shot |
| Platform / aspect | 1920x1080, 30 fps, engine demo |
| Voice | none: a utility clip; the labels are the script |
| Audience | someone who makes films with raymotion and wants to see what `g3d::SpriteStack` gives a scene: a whole city built from stacked 2D slices |
| Source material | none outside the engine. The city is generated in code; every number on screen is computed from the city's own layout at draw time. |

## 1b. Mode contract

| | |
| --- | --- |
| Mode | `utility` |
| Goal | be legible in context: show that one `SpriteStack` per building turns a 2D city plan into a solid 3D city with walls and windows that stands on the ground, and which call does each part |
| Proof object | per chapter, a gauge or tag computed from the layout at draw time: the slice count, the building count, the tallest tower's height in slices, the block count, the lit-window share at night |
| Required evidence | spec: no number is typed in. Slice count per tower, building count, tallest height (slices and metres), block count and night-window share are all read from the city structs at draw time |
| Text | one caption card per chapter (title, note, call); gauges top right; API lines on the end card |
| House grammar | brand/utility, as `weather-day`: caption card (title, note, call), gauges, end card, logo, repo line |
| Packaging | end card with the API lines, the raymotion logo prefab and the repo line; no SRT or thumbnail required |

## 1c. Reel / feed cut

n/a: 16:9 only.

## 0. Revision 2026-12-05 (the 0.15 release demo)

The first cut (review stills out/demo-ss/) had these faults, which this revision fixes:

- No proof that a building is slices: the towers simply rose. Chapter 1 now shows the slice art
  itself next to one tower, in sync with the slice being added.
- Chapter 1 ("A plan") already showed the towers rising, so chapters 1 and 2 said the same thing.
- The city was a clump of 12 buildings in the middle of a large empty plane; at the plan view it
  filled a quarter of the frame. The plan now fills the frame: a ring of low-rise stacks, kerbs and
  pavements round the core blocks.
- The night gauge read `windows lit 67% of blocks` (a block share labelled as windows). It now
  counts lit windows over all windows, from the art.
- Night was flat: no light on the street. Lamps light the street at night (point lights or emissive
  heads plus a light pool on the ground), and lit windows glow if the engine has a bloom filter.

### 0b. As built (2026-12-05, where it differs from the plan below)

- The hero is a glass tower (kind 2, 2.8 x 2.8 m, 10.5 m = 84 slices) at plan (3.65, 3.65); its glass rim shows on every slice
  from row 2 to 21 of each 24-slice storey, so the big slice on the sheet shows windows on most frames.
- Core: 16 blocks (four quadrants of four lots) between an avenue (x = 0), a cross street (z = 0) and a ring road at +-10.6 m;
  outside the ring road a ring of 48 low-rise stacks (3.6-6.4 m). 87 SpriteStack objects in all (64 blocks, 18 props, 5 cars).
- The paved plan is one 1024 px DynamicTexture over 44 x 44 m: pavement, a lot under each block, asphalt, kerbs, junctions, lane dashes.
- Slice sheet: the hero's own `paint` is called for all 84 slices at the first draw into one texture; 15 thumbnails (every 6th slice
  and the roof), the amber marker on the thumbnail of the latest slice at or below the one being added, a leader line to the
  big copy of the exact slice being added, and `slice i / n` counted from `sliceMotionAt` (popStart + i x popStagger).
- Night: seven of the eight lamps carry a `Light::point` (the scene allows eight lights, one is the sun) whose intensity follows
  t; the lamp heads are emissive-bright texels. The 3D layer carries `Filter::film(0, 0.35, 70, 0.8)` for a gentle bloom on the
  lit windows; it is on for the whole film so day and night share one tone curve.
- Gauge `windows lit N of M` counts (floor, face, group, tier) window groups over every block with the art's own `windowOn` rule:
  M = 1896, N = 718 at night. `stacks` / `slices` count the SpriteStack objects with slices shown at frame t (87 / 4224 when complete).
- The repo line on the end card was broken in the first cut (its ramp read the wrong clock); it now lands at 2.7 s of the end card.

## 1. One sentence

> This is a film about **a city drawn as 2D slices** that makes the viewer **see that sprite
> stacking turns pictures into solid buildings** by **showing one tower's slice pictures beside
> it as it rises slice by slice, then pulling back to a whole city of stacks (buildings, lamps,
> trees, cars) that goes to night while the labels read the layout's own numbers.**

## 2. One-line argument

> A building here is a stack of pictures: show the pictures, add them one by one, and a solid city
> stands on the ground, day or night.

## 3. Chapters

Film time in seconds (frames at 30 fps). One continuous shot; chapters are beats inside it.

| # | Time (s) | Chapter | On-screen text | Visual action | Proof object | Sound cue |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | 0.0-7.0 (0-210) | "Slices" | `Slices` / `one building is a stack of pictures, drawn bottom to top` / `stack->paint(i, n, slice) · popIn` | close three-quarter view of ONE hero tower (about 72-100 slices, fills the right half of the frame); it rises slice by slice from 0.6 s to about 5 s; nothing else built yet (the ground plan is visible, empty) | **the slice sheet**: a panel on the left showing the hero tower's slice pictures as a vertical strip of thumbnails (every k-th slice, bottom at the bottom, drawn from the same art as the stack), a marker on the slice being added this frame, and a counter `slice i / n` computed from popStart + i x popStagger | tick per added thumbnail row |
| 2 | 7.0-14.0 (210-420) | "A city" | `A city` / `every building, lamp, tree and car is its own stack` / `one SpriteStack per object · Scene::add` | the camera pulls up and back to the isometric angle; the rest of the city rises around the hero (staggered, about 4 s); props pop; cars start to drive; the low-rise ring fills the frame edge | gauges: `stacks N` (count of SpriteStack objects in the scene, read at draw time) and `slices N` (sum of their slice counts) | pad swells; a low kick when the city stands complete |
| 3 | 14.0-20.5 (420-615) | "Night" | `Night` / `a second set of pictures: the same stacks, windows lit` / `stack->variant` | dusk then night (variant 1 then 2); windows light; street lamps light pools on the street; the camera drops to street level from 17.0 s | gauge `windows lit N of M` (lit window texel groups over all window groups, from the layout and the art rule) | pad to minor; a bell per lit block |
| 4 | 20.5-24.0 (615-720) | End card | `ONE CITY. EVERYTHING A STACK.` + API lines | the street shot dims under a scrim; lines one at a time; logo; repo line | none (packaging) | the pad resolves |

One idea per chapter: 1 a building is slices, 2 a city of them, 3 variants (night), 4 packaging.

### 3b. Reveal map (text-only cue map)

Cards lead the change they name by 0.20-0.40 s; readouts follow their card by at least 0.6 s; one
entrance at a time; holds of at least 0.8 s.

| Scene | Unit | Anchor (beat) | Visual start | Lands | Hold |
| --- | --- | --- | --- | --- | --- |
| 1 | the shot, empty plan, no text | film start | 0.0 | 0.0 | 0.4 |
| 1 | card `Slices` | the hero's first slice (0.6 s) | 0.3 | 0.6 | to 6.6 |
| 1 | slice sheet panel + counter | card in | 1.0 | 1.3 | to 6.6 |
| 2 | card `A city` | the camera starts to pull back (7.0 s) | 6.8 | 7.1 | to 13.6 |
| 2 | gauges `stacks`, `slices` | first neighbour rises | 7.8 | 8.1 | to 13.6 |
| 3 | card `Night` | dusk starts (14.0 s) | 13.8 | 14.1 | to 16.8 |
| 3 | gauge `windows lit` | first window lights | 14.6 | 14.9 | to 20.1 |
| 4 | end card | 20.5 s | 20.5 | 20.9 | to 24.0 |

The night card leaves at 16.8 s so the street-level shot is clear of the card.

## 4. Script

Voice: none. The caption texts in the chapter table are the script (under 20 words a card).

## 5. Sources and claims

| Claim / number | Value used | Source | On-screen? | Exact or illustrative? |
| --- | --- | --- | --- | --- |
| slice i / n | popStart + i x popStagger against the frame | the hero stack's own pop settings | counter | exact |
| stacks in the scene | count of SpriteStack objects | the scene, read at draw time | gauge | exact |
| total slices | sum of their `slices` | the scene | gauge | exact |
| windows lit N of M | lit window groups / window groups | the layout's lit rule (`litShare`, block lit flags) evaluated over the art | gauge | exact |

No claims about the world; nothing to source beyond the code.

## 6. Visual system

| Element | Decision |
| --- | --- |
| Palette | ink `#f2f4ff`, sub `#b4bfcc`, amber `#ffd27a`, teal `#3ad6c5` on scrim `rgba(12,16,22)`; day sky slate, night sky near-black; tower walls warm greys, roofs darker, windows amber at night — one colour per idea |
| Type | `fonts::ui(true/false)` bold/regular (Inter); card title 60, note 28, call 26; gauge number 52, label 24, unit 26; end card 96 — same scale as `weather-day` |
| Margins / safe area | 64 px margins; caption card bottom-left 186 px tall; gauges top-right, 380 px wide, 112 px pitch |
| HUD / persistent frame | none beyond the caption card and gauges; the motif is the slice edge, visible at every silhouette |
| Motion grammar | card in/out 0.4 s ease; gauges rise 0.4 s; towers rise floor by floor (popDur 10, stagger 100 / slices, so each takes about 100 frames); no turntable; camera starts close on the hero (chapter 1), pulls back to isometric over chapter 2 and drops to street level over 17.0-19.5 s |
| Motif | the slice as wall: the facade of every tower is the rims of its slices |

### 6b. Metaphor map

| Claim | Metaphor | Mapping | Animated change |
| --- | --- | --- | --- |
| a building is a volume | stack of horizontal slices | slice i = height band i of the tower, 0.125 m a slice; its rim texels are the wall (windows are rim texels) | slices rise bottom-up, then the finished tower is one solid |
| the city is a plan made solid | the plan position is the object position; heights come from the slices | `Object3D::position = {x, 0, z}`, nothing rotated | towers, props and cars stand on the ground at the isometric and the low angle |

## 7. Audio plan

| Element | Decision |
| --- | --- |
| Voice | none |
| Score | `procgen::Score` pad (detuned saws, minor for night) + per-slice `tick` during the pops + `kick` when the city stands complete + `bell` per lit block at night; generated in `c.assets` |
| Ducking | none (no voice) |
| SFX | tick / kick / bell placed on picture beats from the same chapter table |
| Loudness target | soft limiter like `weather-day`: normalised mix under -3 dBFS |

## 8. Asset plan

| Asset | Generated / committed | Where | Fallback if missing |
| --- | --- | --- | --- |
| Score | `c.assets` (regenerated when absent) | `out/spritestack-demo-assets/city.wav` | `list` still works; render without sound |
| Slice textures | lazy, procedural `DynamicTexture` in code | code | n/a (always present) |
| Fonts | lazy inside draw callbacks | engine font dir | `list` works from any directory |

Clean-machine test: `raymotion list` from any directory must not touch GL or the wav.

## 9. Cue map

| Frame | Picture event | Sound event | Source of truth |
| --- | --- | --- | --- |
| 18-150 | hero tower rises; sheet marker climbs | tick per thumbnail row | hero popStart / popStagger |
| 210 | chapter 2 card; camera pulls back | pad swell | chapter table |
| 234-354 | neighbours rise | ticks, sparse | their popStart |
| ~360 | city complete | kick | last popIn end |
| 420 | dusk (variant 1) | pad to minor | chapter table |
| 450 | night (variant 2) | bells per lit block | layout lit set |
| 510 | camera starts down | | chapter table |
| 615 | end card | pad resolves | chapter table |

## 10. Still frames to review

| Frame | Chapter | What must be true |
| --- | --- | --- |
| 20 | 1 | empty plan, hero's first slices, card landing, no panel yet |
| 90 | 1 | hero half risen; sheet panel shows the thumbnails; the marker sits on the thumbnail of the slice now being added (compare art) |
| 180 | 1 | hero complete, counter `n / n` |
| 300 | 2 | camera mid pull-back, neighbours rising, gauges readable |
| 400 | 2 | isometric, whole city: the plan fills the frame (no large empty plane), cars on the road |
| 470 | 3 | night, windows lit, street lamps lighting the ground, gauge matches |
| 590 | 3 | street level, clear of text |
| 680 | 4 | end card complete |
| from MP4 | all | one encoded frame per chapter |

Thumbnail candidate: frame 470.

## 10b. Scene review ledger

| Scene | Review asset | Reveal / sync notes | Approved? | Re-render |
| --- | --- | --- | --- | --- |
| 1-4 | 2-3 stills each from the final build | | | |

## 11. Acceptance checks

- [ ] `raymotion list` works from any directory; the comp appears.
- [ ] The slice sheet shows the same art as the tower (same colours, windows on the rim rows), and the marker is in sync with the slice being added.
- [ ] The city stands on the ground with no tipping; the plan view fills the frame.
- [ ] Walls with windows on every tower side at 400, 470 and 590; no background inside a tower's silhouette.
- [ ] Every gauge number computed at draw time.
- [ ] Text-only cue map holds: one entrance at a time, 0.2-0.4 s leads, holds >= 0.8 s.
- [ ] End card + logo + repo line; sound via `c.assets`; render has audio.
- [ ] Final MP4 ffprobe'd (1920x1080@30, 24 s), full decode, loudness/true peak logged, frames extracted from the MP4, `tools/qc_sweep.py` run and every flag answered; QC in `docs/sprite-stack-city-qc.md`.

## 12. Risks / non-goals

- Risks: a tower with the pop-in is one wall strip per slice (about 40 000 triangles at 200 slices), 12 towers; the baked art is three variants (day, dusk, night) of about 8 MB for the tallest tower. No glow for lit windows (see docs/spritestacks.md). Font loading must stay lazy.
- Non-goals: not a film about a real city; no real-world claims. No voice, no SRT, no thumbnail.
- Out of scope: papercraft (parked by the owner).

## 13. Approval

| Gate | Reviewer | Date | Result |
| --- | --- | --- | --- |
| Brief | owner | | pending |
| Stills | | | |
| Draft | | | |
| Final QC | | | |
