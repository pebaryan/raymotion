# popup-book-demo — authoring brief

> Status: `draft` 2026-12-05. The 0.15 release demo for papercraft. The owner asked for "two separate
> reels each to demonstrate the sprite stack and papercraft popup book feature".

| | |
| --- | --- |
| Composition name | `popup-book-demo` (`examples/showcase/popup_book_demo.cpp`, `registerPopupBookDemo`) |
| Story mode | `utility`: a capability demo for `g3d::PopupBook` / `PopupCard` and the paper look, no claims about the world |
| Owner / agent | pebaryan / Claude (built by a Sonnet agent, reviewed by Claude) |
| Status | `draft` |
| Runtime target | 30 s (900 frames) |
| Platform / aspect | 1920x1080, 30 fps, engine demo (same house as `spritestack-demo`, `crowd-demo`) |
| Voice | none: a utility clip; the caption cards are the script |
| Audience | people who make films with raymotion. Afterwards they can say: "a pop-up book is one call per spread; turning `turn` opens and closes every mechanism, and the glue holds because the poses are solved, not keyed". |
| Source material | none outside the engine. Every number on screen is read from the book at draw time. |

## 1b. Mode contract

| | |
| --- | --- |
| Mode | `utility` |
| Goal | be legible in context: one book, three mechanisms, each shown working and measured |
| Proof object | per chapter, the mechanism's own fold or glue lines traced in amber on the paper plus live gauges: open angle (`spreadOpen`), worst glue error over the spread's parts (`glueEdges`, mm), and for the pull tab the flap angle (`flapAngle`) |
| Required evidence | spec: no number typed in; each gauge is computed from the book at draw time |
| Text | one caption card per chapter (title, note, call); gauges top right; API lines on the end card |
| House grammar | brand/utility, as `spritestack-demo`: caption card bottom-left, gauges top-right, end card, logo, repo line |
| Packaging | end card with API lines, raymotion logo prefab and repo line; thumbnail candidate listed; no SRT |

## 1c. Reel / feed cut

n/a: 16:9 only, like the other release demos.

## 1. One sentence

> This is a film about **a pop-up book on a desk** that makes the viewer **see that every pop-up
> is solved from the page angle** by **turning one value, `turn`, through three spreads (a house
> that is a parallel fold, trees that are v-folds under a floating cloud, and a pull tab that
> raises a sun) while the glue error stays at zero on screen.**

## 2. One-line argument

> One number turns the pages; every piece stands, folds flat and stays glued because its pose is
> geometry, not animation.

## 3. Chapters

**Staging rule (from the PopupBook review, 2026-12-05):** a parallel fold (the house) lies flat when a spread is open at 180 degrees, so each spread is shown standing at about 90 degrees, like a card: the book holds at `turn` = 0.5, 1.5, 2.5 (the leaf being turned stands upright as the backdrop and the previous spread is hidden behind it). A leaf turn is then turn k+0.5 to k+1.5 (1.8 s, eased). Use `fan` 3-4 degrees (a pull tab needs about 3; see docs/papercraft.md, Pop-up books). Gauges show `spreadOpen(i)` (about 88-90 degrees while held).

One continuous shot over a desk; chapters are beats, not cuts. The camera eases between three
framings (the closed book, three-quarter over the open spread, closer on the mechanism).

| # | Time (s) | Chapter | On-screen text | Visual action | Proof object | Sound cue |
| --- | --- | --- | --- | --- | --- | --- |
| 0 | 0.0-3.0 | Cover | none until 0.8 s, then card `A book` | closed book on a wooden desk under a warm lamp; the printed cover reads `A DAY OUT`; the cover lifts until it stands upright (turn 0 to 0.5 over 1.0-3.0 s, eased) | the closed book is thick at the free edge (the fan) and thin at the spine: the flattened pop-ups are inside | soft pad; paper swish on the turn |
| 1 | 3.0-9.0 | Parallel fold | `Parallel fold` / `the house is a box glued to both pages: a four-bar linkage` / `addStep(Step{dA, dB}) · windows` | spread 0 settles open: a house (a step with windows cut in the top/front) stands; the camera eases closer | amber trace on the step's four fold lines; gauges `open N°` (spreadOpen(0)) and `glue 0.00 mm` (worst over the spread's parts) | pad; a soft tick when the house is fully up |
| 2 | 9.0-16.5 | V-fold | `V-fold` / `trees glued across the spine at two angles; the cloud floats on two supports` / `addVFold · addLayer` | leaf 1 turns (9.0-10.8 s): the house folds flat into the closing spread on the left while spread 1 opens: three v-fold trees of different sizes and a floating cloud layer | amber trace on one tree's centre fold; gauges `open N°` (spreadOpen(1)) and `glue N mm` | swish on the turn; pad moves up a step |
| 3 | 16.5-24.0 | Pull tab | `Pull tab` / `a slider and a link turn the sun on its pivot` / `addPull · flapAngle(part, stroke)` | leaf 2 turns (16.5-18.3 s): spread 2 opens on a seaside print; at 19.0-22.0 s the pull tab slides out and the sun flap rises over the sea, then holds | amber trace on the link; gauges `stroke N mm` (pulls[0]) and `sun N°` (flapAngle) | a slide sound with the stroke; a bell when the sun is up |
| 4 | 24.0-30.0 | End card | `ONE SPINE. EVERY FOLD SOLVED.` + API lines | the book stays open on spread 2, dimmed under the scrim; lines arrive one at a time; logo; repo line | none (packaging) | pad resolves |

One idea per chapter: 0 it is a real book, 1 a box fold, 2 v-folds and a layer, 3 a pull mechanism,
4 packaging.

### 3b. Reveal map (text-only cue map)

No voice. Anchors are book events (a leaf starts to turn, a spread reaches 90 degrees, the stroke
starts). Cards lead the change they name by 0.20-0.40 s; gauges and traces follow their card by at
least 0.6 s. One entrance at a time; every unit holds at least 0.8 s.

| Scene | Unit | Anchor | Visual start | Lands | Hold |
| --- | --- | --- | --- | --- | --- |
| 0 | the shot, no text | film start | 0.0 | 0.0 | 0.8 |
| 0 | card `A book` | cover starts to lift (1.0 s) | 0.7 | 1.0 | to 2.8 |
| 1 | card `Parallel fold` | spread 0 passes 90 degrees | 2.9 | 3.2 | to 8.6 |
| 1 | gauges (open, glue) | card in | 3.8 | 4.1 | to 8.6 |
| 1 | amber trace on the step's folds | house fully up | 4.6 | 4.9 | to 8.6 |
| 2 | card `V-fold` | leaf 1 starts to turn (9.0 s) | 8.7 | 9.0 | to 16.1 |
| 2 | gauges | spread 1 passes 90 degrees | 10.2 | 10.5 | to 16.1 |
| 2 | amber trace on a tree's centre fold | spread 1 open | 11.2 | 11.5 | to 16.1 |
| 3 | card `Pull tab` | leaf 2 starts to turn (16.5 s) | 16.2 | 16.5 | to 23.6 |
| 3 | gauges (stroke, sun) | stroke starts (19.0 s) | 18.7 | 19.0 | to 23.6 |
| 3 | amber trace on the link | stroke starts | 19.3 | 19.6 | to 23.6 |
| 4 | end card title | 24.0 s | 24.0 | 24.4 | to 30.0 |
| 4 | API lines, one at a time | title in | 24.8 / 25.4 / 26.0 | +0.3 | to 30.0 |
| 4 | logo, then repo line | last line in | 26.8 / 27.2 | +0.3 | to 30.0 |

## 4. Script

Voice: none. The caption texts above are the script (cards hold 5.5-7 s for under 20 words: well
under 2.5 words/s).

## 5. Sources and claims

No claims about the world. Every number is the book's own: `spreadOpen(i)`, the worst
`glueEdges` distance over spread i's parts in millimetres (2 decimals), `pulls[0]` in mm,
`flapAngle` in degrees, all computed at draw time.

## 6. Visual system

| Element | Decision |
| --- | --- |
| Set | a wooden desk (warm brown, a plain procedural grain), a warm key light from upper left as a desk lamp, soft shadows; the book is about 0.40 x 0.28 m open; nothing else on the desk except a pencil for scale (optional) |
| Paper | the engine's paper look (fibre, cut edges, ink); covers dark teal board; pages cream; pieces in a small print palette: brick red house, two greens for trees, white cloud, yellow sun, blue sea |
| Prints | printed by code on the pages: the cover title `A DAY OUT`, a lawn and path under the house, a hill line under the trees, a sea and horizon under the sun; plain shapes, no clip art |
| Type | the house grammar of `spritestack-demo`: `fonts::ui` bold/regular, card title 60, note 28, call 26 (amber), gauge number 52, label 24; end card title 96 |
| Overlay colours | ink `#f2f4ff`, sub `#b4bfcc`, amber `#ffd27a` (traces and calls), teal `#3ad6c5` (gauge numbers) on scrim `rgba(12,16,22,0.86)` |
| Margins | 64 px; card bottom-left; gauges top-right 380 px wide; the book never sits under the card or gauges at the review stills |
| Motion grammar | one continuous camera, eased; leaf turns 1.8 s, eased in and out; nothing jumps; traces draw on over 0.4 s |
| Motif | the amber line on the fold or link that is doing the work |

### 6b. Metaphor map

| Claim | Metaphor | Mapping | Animated change |
| --- | --- | --- | --- |
| a box pop-up is a four-bar linkage | the house | the two pages, the wall and the top are the four bars; the folds are the joints (traced) | the house rises from flat to a standing box as the spread opens |
| a v-fold stands because of two glue angles | a tree | the centre fold is where two cones meet (traced) | the tree rises from flat and stays glued (glue gauge) |
| a pull tab is a slider-crank | the sun | stroke -> link -> flap angle (gauges) | the sun climbs as the stroke grows |

## 7. Audio plan

| Element | Decision |
| --- | --- |
| Voice | none |
| Score | `procgen::Score`-style pad generated in `c.assets` (the same family as `spritestack-demo`), a step up in harmony per chapter, resolving on the end card |
| SFX | paper swish on each leaf turn (filtered noise burst, 0.4 s), a soft tick when a pop-up is fully up, a slide for the pull stroke, a bell when the sun is up |
| Loudness | as the other demos: normalised mix under -3 dBFS true peak; logged in QC |

## 7b. Scenario coherence

| Quantity | Value | Fits / depends on | Source or assumption |
| --- | --- | --- | --- |
| book size | 0.20 m page width, 0.14 m page depth (default card size) | camera framing, piece sizes | engine defaults |
| fan | about 2 degrees | closed book thickness at the free edge (about 5 mm) | `PopupBook::fan` |
| spread open when flat | 180 - (N-1) x fan | open gauge at rest (about 176 degrees for 3 spreads) | formula in docs/papercraft.md |
| glue error | 0.00 mm shown | test limit 0.1 mm | `glueEdges` |

## 8. Asset plan

| Asset | Generated / committed | Where | Fallback if missing |
| --- | --- | --- | --- |
| Score + SFX | `c.assets` | `out/popup-book-demo-assets/score.wav` | regenerated; `list` never touches it |
| Prints, wood | lazy, procedural in code | code | n/a |
| Fonts | lazy in draw callbacks | engine font dir | `list` works from any directory |

**Clean-machine test:** `raymotion list` from another directory lists `popup-book-demo` without GL or the wav.

## 9. Cue map

| Frame | Picture event | Sound event | Source of truth |
| --- | --- | --- | --- |
| 30-90 | cover lifts (turn 0 to 1) | swish at 30 | chapter table |
| ~120 | house fully up | tick | spreadOpen(0) crosses 170 |
| 270-324 | leaf 1 turns | swish at 270 | chapter table |
| ~330 | trees up | tick | spreadOpen(1) crosses 170 |
| 495-549 | leaf 2 turns | swish at 495 | chapter table |
| 570-660 | pull stroke | slide | chapter table |
| 660 | sun up | bell | stroke reaches its end |
| 720 | end card | pad resolves | chapter table |

## 10. Still frames to review

| Frame | Chapter | What must be true |
| --- | --- | --- |
| 15 | 0 | closed book, cover print upright and readable, fan visible at the free edge, no text yet |
| 60 | 0 | cover mid-turn, the house starting to rise from flat, no piece through a page |
| 180 | 1 | house standing, windows cut through, amber trace on the folds, gauges read open about 90 and glue 0.00 |
| 297 | 2 | leaf 1 mid-turn: the house folding on the left, trees rising on the right, nothing through a leaf |
| 420 | 2 | trees and floating cloud up, trace on a tree's centre fold |
| 522 | 3 | leaf 2 mid-turn |
| 640 | 3 | the sun up over the sea, tab pulled out, link traced, gauges stroke/sun |
| 800 | 4 | end card complete over the dimmed book |
| from MP4 | all | one encoded frame per chapter |

Thumbnail candidate: frame 420 (trees and cloud up), tested at 320x180.

## 10b. Scene review ledger

| Scene | Review asset | Reveal / sync notes | Approved? | Re-render |
| --- | --- | --- | --- | --- |
| 0-4 | 2-3 stills each from the final build | | | |

## 11. Acceptance checks

- [ ] Muted, the three mechanisms are legible from the images.
- [ ] Every chapter has its proof object (trace + live gauges) at the stated frames.
- [ ] No piece passes through a leaf at any review frame or mid-turn still; no z-fighting on pages.
- [ ] Prints upright and unmirrored on every page that shows.
- [ ] Gauges computed at draw time; glue reads 0.00 mm (or the true value, if not, then fix the book).
- [ ] One entrance at a time, leads 0.20-0.40 s, holds >= 0.8 s.
- [ ] `list` works from another directory with assets absent.
- [ ] Final MP4 ffprobe'd (1920x1080@30, 30 s), full decode, loudness/true peak logged, frames extracted from the MP4, `tools/qc_sweep.py` run and every flag answered.
- [ ] Authoredness >= 22 and Craft >= 13; QC in `docs/popup-book-demo-qc.md`.

## 12. Risks / non-goals

- **Risks:** z-fighting where two leaves meet on a pile (the fan should prevent it); pieces in a
  closed spread poking out of the free edge; shadow acne on the cream pages (use the P2 shadow
  settings); render time of the paper look at 1080p.
- **Non-goals:** not a children's story, no characters, no real place.
- **Out of scope:** papercraft models and origami (shown in the examples); nested v-folds beyond
  what the spreads need.

## 12b. As built (2026-12-05, `examples/showcase/popup_book_demo.cpp`)

Where the film differs from the brief above:

- **Holds.** Spread 0 and spread 2 are held at turn 0.5 and 2.5 (open 88 and 90 degrees) as the staging rule says, but
  **spread 1 is held at turn 1.7 (open about 120 degrees)**, not 1.5. A v-fold stands on its bisector: at 90 degrees
  its centre fold leans 45 degrees towards the reader and, from the usual camera, the tree is seen end-on (the script
  example's "squashed tent"). At 120 degrees the trees stand tall. Leaf 1 therefore turns 0.5 -> 1.7 (9.0-10.8 s) and leaf
  2 turns 1.7 -> 2.5 (16.5-18.3 s). During each hold `turn` breathes by +-0.022 (about +-4 degrees) so the gauges are alive.
- **Fan 3.5 degrees**, page colour lightened, cover print `A DAY OUT` with a gilt frame, sun and house.
- **House:** a box (dA 0.035, dB 0.065) with two windows cut in the WALL (hole `s` is negative: down from the wall's top),
  not in the roof; frames and flower boxes are printed around the holes. The print is symmetric about the door, so the
  strip's u direction does not matter.
- **Trees (revised after review):** three v-folds with alphaA = alphaB = phiA = phiB = 60 degrees. phi = alpha is the only setting
  that lies flat inside the closed book (with phi > alpha the centre fold swings out past the spine; it showed as a green
  wedge beside the closed pile). At the 120-degree hold the centre fold stands about 81 degrees from the spine, so each fir is
  upright, with the fold as its straight left edge (the amber trace sits on tree 0's fold). The two panels are mirror images
  across the page bisector and both open towards +x, so the trees are placed at x = 0.056, 0.084, 0.110 (the closed footprint of a
  fold of length L reaches L/2 to the left of its apex, so L is 0.110, 0.075, 0.095 and the apexes stay inside the page) and the
  tree camera sits to the right (x 0.20) and far back (0.66 m, fov 24) to see into the V and to cut perspective shear.
- **Cloud (revised):** supports 4.5 mm wide, wall 0.07 m (plate lower), x 0.134-0.200; the supports are printed with colour
  stops measured off the lit render (sky at the plate, haze band, green hills, meadow at the foot, each darker than the page
  because the posts face the lamp) so they all but vanish; the plate is white and scalloped. The backdrop's hills were pushed
  down to the spine edge so the plate hangs in clear sky.
- **Sky gradients:** `gradV` now draws 160 bands (the sunset 220, the sea 90) instead of 14-18; no banding is visible in the
  sweep frames.
- **Camera:** during the three holds (4.3-8.6 s house, 11.4-16.2 s trees, 19.6-23.4 s sun) the camera orbits +4.5, -4.0 and +4.0
  degrees about the target and rises 3.5%, as `sin(pi * smoothstep)`, so it is back on its keyframe with zero speed at both ends.
  Traces use the same camera function, so they stay on their folds.
- **Pull tab:** the pivot is at (0.10, 0.065); the flap is an arm and a rayed disc; `flapAngle` falls from 218 to 120
  degrees as the stroke goes 0 -> 38 mm, so the gauge shows the **swing** (flapAngle at 0 minus flapAngle at the stroke, 0 to 93
  degrees), not the raw angle. The sea print puts the sky strip near the spine, so the sun crosses the horizon as it swings.
- **Trace.** Amber lines are the book's own fold points (`Sheet::foldPoint` through `sheetMatrix` and `spreadFrame`),
  projected with `g3d::project` from the same camera function the scene uses. Spread 0: the step's three folds with a pin at
  each end (the fourth joint of the linkage, the spine, is hidden behind the box). Spread 1: tree 0's centre fold (thick) and
  its two glue lines (thin). Spread 2: the link, with pins. They are 2D overlays, so they ignore occlusion; each is only
  shown while its mechanism is in clear view.
- **Lamp and desk:** warm directional key (extent 0.45 m, bias 0.0015) from the upper left, a faint cool fill, and a warm
  bounce from below (the undersides of turning leaves would be black without it); a plank desk drawn once into a dynamic
  texture, fog to the background colour.
- **Cards.** Card 0 leaves at 2.4 s so it does not overlap card 1 (the brief's 2.8 s did). End card: API lines every 0.4 s
  from 24.8 s, logo at 26.8 s, repo line at 27.2 s.
- **Review frames used:** 15, 60, 90, 180, 270, 292 (frame 297 lands exactly when leaf 1, at about 26 degrees, is edge-on to
  the camera and shows as a hairline; it is not a defect of the book), 315, 420, 495, 522, 550, 640, 660, 880.
- Not done here: `tools/qc_sweep.py`, the muted/with-sound drafts, and `docs/popup-book-demo-qc.md` (QC is the reviewer's).

## 13. Approval

| Gate | Reviewer | Date | Result |
| --- | --- | --- | --- |
| Brief | owner | | requested "papercraft popup book" demo 2026-12-05; brief by Claude |
| Stills | | | |
| Draft | | | |
| Final QC | | | |
