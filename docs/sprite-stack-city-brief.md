# sprite-stack-city — authoring brief

> Status: `draft`, rewritten 2026-12-03 for the fixed sprite stack (docs/spritestacks.md). Engine showcase for the g3d sprite
> stack (a solid built from horizontal slices of art, standing on the ground), in the house of `weather-day`.

| | |
| --- | --- |
| Composition | `spritestack-demo` (`examples/showcase/spritestack_demo.cpp`, `registerSpritestackDemo`) |
| Story mode | `utility` |
| Owner / agent | agent, per user instruction; owner review pending |
| Status | `draft` |
| Runtime target | 24 s (720 frames): ~20 s of city + a 4 s end card laid over the last shot |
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

## 1. One sentence

> This is a film about **a city drawn as 2D slices** that makes the viewer **see that sprite
> stacking turns slices of art into solid buildings with walls and windows** by **building
> every tower out of 60 to 210 slices, rising floor by floor, then flying the camera from a plan view to the isometric angle and down to street level while
> the labels read the layout's own numbers.**

## 2. One-line argument

> The city is a stack of slices: each building is N horizontal slices of art whose rims are the walls,
> it stands on the ground with nothing tipped, and every number on screen is the layout's own.

## 3. Chapters

Film time in seconds (frames at 30 fps in brackets). One continuous shot: chapters are beats
inside it, not cuts. The camera eases from a plan view to the isometric angle (chapter 2) and drops to street level at the end of chapter 3.

| # | Time (s) | Chapter | On-screen text | Visual action | Proof object | Sound cue |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | 0.0-6.0 (0-180) | "A plan" | `A plan` card; `N blocks` gauge | top-down-ish view of the flat city plan: blocks and streets, no height yet; towers pop in slice by slice, bottom-up | **block gauge** (block count from the layout); the pop itself is the proof that each tower is slices | a soft pad; tick per slice pop |
| 2 | 6.0-13.0 (180-390) | "The stack" | `The stack` card; `slices/tower` gauge, `tallest N slices (M m)` tag | the camera eases up to the isometric angle; walls and windows read on every face; the stepped towers show their set-backs | **slice gauge** (slices per tower, from the stack structs) and the **tallest tag** (max height, slices and metres from the slice pitch) | pad swells; a low kick when the city stands complete |
| 3 | 13.0-20.0 (390-600) | "Night" | `Night` card; `lit N %` gauge | the sun sets (low, bluish light, sky darkens); windows light up in two beats (dusk, night); the camera drops to street level | **lit-window gauge** (share of lit windows, computed from the layout's lit set at draw time) | pad darkens to a minor; bell per lit block |
| 4 | 20.0-24.0 (600-720) | End card | `ONE CITY. MANY SLICES.` and the API lines | the shot dims under a scrim; the lines come in one at a time; logo and repo line | none (packaging) | the pad resolves |

One idea per chapter: 1 the city starts as a plan, 2 it is a stack of slices, 3 it is a city at
night, 4 packaging. The proof column is never "caption".

### 3b. Reveal map (text-only cue map)

No voice. An anchor is a layout/scene event (a tower's first slice, the camera reaching the
isometric angle, the sun setting). Cards lead the change they name by 0.20-0.40 s; readouts
follow their event by 0.2-0.4 s. Every unit holds at least 0.8 s before the next entrance; one
entrance at a time. Times are film seconds.

| Scene | Unit | Anchor (beat) | Visual start | Lands | Hold |
| --- | --- | --- | --- | --- | --- |
| 1 | the shot itself, no text | film start: the plan, towers popping | 0.0 | 0.0 | 1.2 |
| 1 | card `A plan` | first tower's top slice | 0.4 | 0.8 | to 5.6 |
| 1 | `N blocks` gauge | card in | 0.6 | 1.0 | to 5.6 |
| 2 | card `The stack` | camera starts easing up | 5.8 | 6.2 | to 12.6 |
| 2 | `slices/tower` gauge + `tallest` tag | the camera reaches the isometric angle | 6.4 | 6.8 | to 12.6 |
| 3 | card `Night` | sun starts to set | 12.8 | 13.2 | to 19.6 |
| 3 | `lit N %` gauge | first window lights | 13.4 | 13.8 | to 19.6 |
| 4 | end card | last chapter ends | 20.0 | 20.4 | to 24.0 |

## 4. Script

Voice: none. The caption texts are the script:

| # | Caption text | Frames | Notes |
| --- | --- | --- | --- |
| 1 | `A plan` / `the city starts flat: blocks and streets` / `SpriteStack::popIn`, one stack per building | 12-170 | card + block gauge |
| 2 | `The stack` / `each building is N horizontal slices of art, drawn as one solid that stands on the ground` / `paint(i, n, slice) and the slice rim is the wall` | 174-380 | card + slice gauge + tallest tag |
| 3 | `Night` / `the sun goes down, the windows light and the camera drops to the street` / `SpriteStack::variant and the layout's lit set` | 384-590 | card + lit gauge |
| 4 | `ONE CITY. MANY SLICES.` + API lines | 600-720 | end card |

Cue map: card windows in the chapter table above; gauges enter 0.4 s after their card and hold
to the card's out; end card at 20.0 s.

## 5. Sources and claims

| Claim / number | Value used | Source | On-screen? | Exact or illustrative? |
| --- | --- | --- | --- | --- |
| block count | computed from the layout array | `CITY` blocks table in code | gauge label | exact (layout) |
| slices per tower | tower profile table | `towerSlices(h)` in code | gauge label | exact (layout) |
| tallest tower | max over the layout, slices and metres = slice count x 0.125 m | layout + `slicesFor(h)` (0.125 m a slice) | tag | exact (layout) |
| lit-window share | lit set size / window count | layout's lit windows, read at draw time | gauge label | exact (layout) |

All values are the demo's own layout, computed at draw time — no external claims, nothing to
source beyond the code. No "illustrative" labels needed because no historical/statistical
claim is made.

## 6. Visual system

| Element | Decision |
| --- | --- |
| Palette | ink `#f2f4ff`, sub `#b4bfcc`, amber `#ffd27a`, teal `#3ad6c5` on scrim `rgba(12,16,22)`; day sky slate, night sky near-black; tower walls warm greys, roofs darker, windows amber at night — one colour per idea |
| Type | `fonts::ui(true/false)` bold/regular (Inter); card title 60, note 28, call 26; gauge number 52, label 24, unit 26; end card 96 — same scale as `weather-day` |
| Margins / safe area | 64 px margins; caption card bottom-left 186 px tall; gauges top-right, 380 px wide, 112 px pitch |
| HUD / persistent frame | none beyond the caption card and gauges; the motif is the slice edge, visible at every silhouette |
| Motion grammar | card in/out 0.4 s ease; gauges rise 0.4 s; towers rise floor by floor (popDur 10, stagger 100 / slices, so each takes about 100 frames); no turntable; camera eases from plan view to isometric over chapter 2 and to street level over 16.2-19 s |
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
| 12-170 | chapter 1 card + block gauge; towers pop | ticks per pop | chapter table |
| 180 | chapter 2 card | pad swell | chapter table |
| 192 | gauges + tallest tag | | chapter table |
| ~300 | the city stands complete in daylight | kick | popIn ends (start + 100 frames) |
| 390 | chapter 3 card, sun sets | pad to minor | chapter table |
| 402 | lit gauge | bells per lit block | layout lit set |
| 600 | end card | pad resolves | chapter table |

## 10. Still frames to review

| Frame | Chapter | What must be true |
| --- | --- | --- |
| 30 | 1 | plan view, first tower popping, card + block gauge in safe area, no overlap |
| 240 | 2 | isometric angle reached, walls and windows on every tower side, set-backs on the stepped towers, slice gauge + tallest tag readable |
| 480 | 3 | night sky, windows lit, lit gauge matches the visible lit count (lit blocks only), low light; frame 600: street-level camera |
| 660 | 4 | end card lines in, logo + repo line, scrim over the city |
| from MP4 | all | one encoded frame per chapter extracted from the final MP4 |

## 11. Acceptance checks

- [ ] `raymotion list` works from any directory; the comp appears.
- [ ] The city stands on the ground with no tipping or counter-rotation (stack position = plan position), isometric camera, then a street-level camera.
- [ ] Walls with windows are visible on every tower side at frames 240, 480 and 600; no background shows inside a tower's silhouette.
- [ ] Every gauge number is computed at draw time from the layout (not typed).
- [ ] Text-only cue map holds: one entrance at a time, 0.2-0.4 s leads, holds >= 0.8 s.
- [ ] End card + logo + repo line present; sound generated via `c.assets`; render has audio.
- [ ] Final MP4 ffprobe'd (1920x1080@30, 24 s), decoded fully, loudness/true peak logged, one encoded frame per chapter extracted and reviewed.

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
