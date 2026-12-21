# paper-world-demo — authoring brief

> Status: `draft` 2026-12-21. The 0.16 demo reel for the papercraft world (every release gets one short
> reel per headline feature). The owner approved making it on 2026-12-21.

| | |
| --- | --- |
| Composition name | `paper-world-demo` (`examples/scripts/paper_world_demo.as`) |
| Story mode | `utility`: a capability demo, no claims about the real world |
| Owner / agent | pebaryan / Claude |
| Status | `draft` |
| Runtime target | 34 s (1020 frames) |
| Platform / aspect | 1920x1080, 30 fps, engine demo (same house as `planet-descent-demo`) |
| Voice | none: the caption cards are the script |
| Audience | people who make films with raymotion. Afterwards they can say: "each piece of the paper world is one call, and one more call turns any 3D scene into paper". |
| Source material | the engine only. The planet's relief is procedural and labelled so on screen. |

## 1b. Mode contract

| | |
| --- | --- |
| Mode | `utility` |
| Goal | be legible in context: five things, each shown changing |
| Proof object | stage: the pop-up opening with its `open` value; hills: the sheet count climbing 2 to 8; town: paper people walking; forest and planet: the same camera with the look off, then on |
| Required evidence | spec: each gauge is the value handed to the engine call that frame |
| Text | one card per chapter (title, note, call); one gauge top-right |
| House grammar | brand/utility, as `planet-descent-demo` |
| Packaging | end card with the calls, logo, repo line; thumbnail candidate listed; no SRT |

## 1c. Reel / feed cut

n/a: 16:9 only, like the other release demos.

## 1. One sentence

> This is a film about **a world made of paper** that makes the viewer **see that the same cut-paper
> material works from a tabletop stage up to a planet** by **growing the scale chapter by chapter and,
> for scenes not built of paper, switching the look on in front of them.**

## 2. One-line argument

> Paper pieces are one call each, and any other 3D scene becomes paper with one more.

## 3. Chapters

Hard cuts between chapters. One camera move per chapter.

| # | Time (s) | Chapter | On-screen text | Visual action | Proof object | Sound cue |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | 0-6 | Stage | `A stage that opens` | the diorama folds up from flat; slow swing | the pop-up itself; gauge `open N%` | A minor pad; bell when open |
| 2 | 6-12 | Hills | `Hills cut from card` | hills gain sheets one at a time; sun turns, sea slides | gauge `sheets N` | C major; a tick per sheet |
| 3 | 12-18 | Town | `A town of folded paper` | orbit over the town; dolls walk | the walking dolls | D minor |
| 4 | 18-25 | Forest | `Not paper? Make it paper` | a rendered wood; at 21 s the look switches on, same camera path | gauge `paper look off/on` | F major; bell on the switch |
| 5 | 25-30 | Planet | `Up to a planet` | descent over relief; look on at 26.5 s | gauge `paper look off/on`, altitude; label `procedural relief (illustrative)` | G major; bell on the switch |
| 6 | 30-34 | End | `ONE MATERIAL. TABLE TO PLANET.` | scrim over the last planet frame; calls one at a time; logo; repo line | none (packaging) | resolve to C |

### 3b. Reveal map (text-only cue map)

Frame 0 is already moving (the stage starts to open). Cards lead the change they name; one entrance at a
time.

| Scene | Unit | Anchor | Visual start (s) | Lands (s) | Hold to (s) |
| --- | --- | --- | --- | --- | --- |
| 1 | stage | film start | 0.0 | 0.0 | 6.0 |
| 1 | card | walls come up | 0.4 | 0.7 | 5.7 |
| 1 | gauge | card in | 1.4 | 1.7 | 5.7 |
| 2 | card | first new sheet (7.3 s) | 6.3 | 6.6 | 11.7 |
| 2 | gauge | card in | 6.9 | 7.2 | 11.7 |
| 3 | card | cut to town | 12.3 | 12.6 | 17.7 |
| 4 | card | switch (21.0 s) | 18.3 | 18.6 | 24.7 |
| 4 | gauge `off` | card in | 19.3 | 19.6 | to the switch |
| 4 | gauge `on` | switch | 21.0 | 21.0 | 24.7 |
| 5 | card | cut to planet | 25.2 | 25.5 | 29.7 |
| 5 | gauge | card in | 25.7 | 26.0 | 29.7 |
| 6 | title, three calls, logo, repo | 30.0 s | 30.2, 31.0/31.4/31.8, 32.3, 32.7 | +0.3 | 34.0 |

## 4. Script

Voice: none. The card texts are the script; each holds at least 4 s for under 20 words.

## 5. Sources and claims

No claims about the world. The relief in chapter 5 is the engine's procedural terrain, labelled
`procedural relief (illustrative)`; the altitude readout is the camera altitude passed to the engine.

## 6. Visual system

| Element | Decision |
| --- | --- |
| Palette | ink `#f2f4ff`, sub `#b4bfcc`, amber `#ffd27a` (calls), teal `#3ad6c5` (gauge values), scrim `#0c1016` at 86% |
| Type | card title 60, note 28, call 26 mono; gauge value 52, label 22; end title 72 |
| Margins | 64 px; card bottom-left 900 px wide; gauge top-right 380 px |
| Motion grammar | cards fade 0.3 s; one continuous eased camera per chapter; hard cuts |
| Motif | cut paper itself |

### 6b. Metaphor map

| Claim | Visual metaphor | Mapping | Animated change |
| --- | --- | --- | --- |
| hills are contour sheets | stacked card | one sheet per height step | sheets 2 to 8 |
| the look works on non-paper scenes | a switch | off and on are the same camera path | the picture re-cuts at the switch |

## 7. Audio plan

| Element | Decision |
| --- | --- |
| Voice | none |
| Score | synth pad, one chord per chapter, resolving on the end card |
| SFX | bells at the three events (stage open, two switches); short ticks as sheets appear |
| Loudness target | true peak <= -3 dBFS; integrated logged in QC |

## 7b. Scenario coherence

n/a: no numeric claim. Gauges show the arguments of the calls.

## 8. Asset plan

All geometry, textures and sound are procedural. No files are read; nothing to be missing. The script runs
from any directory.

## 9. Cue map

| Frame | Picture event | Sound event |
| --- | --- | --- |
| 165 | stage fully open | bell |
| 219 to 327, every 18 | a new sheet on the hills | tick |
| 630 | forest switches to paper | bell |
| 795 | planet switches to paper | bell |
| 900 | end card | resolving chord |

## 10. Still frames to review

| Frame | Chapter | What must be true |
| --- | --- | --- |
| 0, 90, 170 | 1 | stage opening without pieces through the floor; card clear of the stage |
| 200, 260, 350 | 2 | sheet count matches the gauge; sea, sun, clouds in frame |
| 450 | 3 | buildings and dolls legible |
| 600, 660 | 4 | off and on are clearly different at the same framing |
| 765, 850 | 5 | same; label present |
| 1010 | 6 | all end lines inside the frame |

Thumbnail candidate: frame 450 (the town).

## 11. Acceptance checks

- [ ] Muted, the five things are legible from the images.
- [ ] Gauges agree with the picture.
- [ ] The off/on difference is visible at a glance in chapters 4 and 5.
- [ ] No freeze, flat frame or pop outside the designed switches and cuts (`tools/qc_sweep.py`).
- [ ] Final MP4 ffprobe'd, decoded in full, loudness and true peak logged, frames extracted from the MP4.

## 12. Risks / non-goals

- **Risks:** the cut-paper filter may shimmer on grass; planet render time.
- **Non-goals:** not a story; no real place.
- **Out of scope:** pop-up books and origami (earlier demos).

## 13. Approval

| Gate | Reviewer | Date | Result |
| --- | --- | --- | --- |
| Brief | owner | 2026-12-21 | reel requested ("yes"); brief by Claude, not reviewed by the owner |
| Final QC | | | |
