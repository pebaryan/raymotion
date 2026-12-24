# cinematic-light-demo — authoring brief

> Status: `draft` 2026-12-23. 0.18 demo reel 1 of 3 (every release gets one short reel per headline feature).
> The owner asked for this step ("R8"); the brief is Claude's and not reviewed by the owner.

| | |
| --- | --- |
| Composition name | `cinematic-light-demo` (`examples/scripts/render_demos.cpp`) |
| Story mode | `utility`: a capability demo, no claims about the real world |
| Owner / agent | pebaryan / Claude |
| Runtime target | 23 s (690 frames) |
| Platform / aspect | 1920x1080, 30 fps |
| Voice | none: settings are shown on screen as they change |
| Audience | people who make films with raymotion. Afterwards they can say: "Cinematic keeps what is brighter than white, so exposure, bloom and blur work on it" |
| Source material | the engine |

## 1b. Mode contract

| | |
| --- | --- |
| Goal | be legible in context |
| Proof object | one still life (a red ball, a chrome ball, small lamps behind) that changes only by the named setting |
| Required evidence | the on-screen value is the value passed to the renderer in that frame |
| Text | title, the setting, its live value |
| Packaging | end card with the settings and repo line |

## 1c. Reel / feed cut

n/a: 16:9 only.

## 1. One sentence

> This is a film about **light brighter than white** that makes the viewer **see that it is kept, not cut off**
> by **turning one setting at a time on the same still life**.

## 2. One-line argument

> Cinematic keeps the range, and exposure, bloom and depth of field use it.

## 3. Chapters

| # | Time (s) | Chapter | On-screen text | Visual action | Proof object | Sound cue |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | 0-5 | Classic | `Classic clips at white` | the still life | flat white lamp discs and highlights | pad |
| 2 | 5-10 | Cinematic | `quality = Cinematic`, `exposure` | cut; exposure dips to -2 stops and returns | lamps stay coloured-white, the ball keeps its shape | chord change |
| 3 | 10-15 | Bloom | `bloom` 0 to 0.35 | halo grows | only the lamps and highlights glow | chord change |
| 4 | 15-20 | Depth of field | `dof.aperture` 0 to 1.2 | lamps open into discs | discs keep their brightness | chord change |
| 5 | 20-23 | End | settings, repo | scrim | packaging | resolve |

### 3b. Reveal map (text-only cue map; frames at 30 fps)

| Scene | Unit | Anchor | Visual start | Lands | Hold to |
| --- | --- | --- | --- | --- | --- |
| 1-4 | title | cut | cut+6 | cut+15 | scene end |
| 1-4 | setting and value | title landed | cut+24 | cut+33 | scene end |
| 2 | exposure dip | value landed | 195 | 240 (at -2) | back at 0 by 285 |
| 3 | bloom ramp | value landed | 345 | 405 | 450 |
| 4 | aperture ramp | value landed | 495 | 555 | 600 |
| 5 | three lines | cut | 606, 618, 630 | +9 | 690 |

## 4. Script

Voice: none (the setting names are the script).

## 5. Sources and claims

No external claims. Every number on screen is the engine setting in use.

## 6. Visual system

Background `#11131b`, ink `#f2f4ff`, amber `#ffd27a` for setting names and values. Title 52 px bold, setting 34 px,, margins 64 px. Hard cuts. Motif: the same still life and camera in every chapter.

### 6b. Metaphor map

n/a: no numeric claim; the value read out is the setting itself.

## 7. Audio plan

A synth pad, one chord per chapter, resolving on the end card. Target about -16 LUFS, true peak <= -1 dBTP.

## 8. Asset plan

The environment is generated in code; the pad is written to `out/render-demos/` by the composition's asset hook.
Nothing else is needed.

## 9. Cue map

Chapter cuts at frames 150, 300, 450, 600. Value ramps as in 3b.

## 10. Still frames to review

60 (Classic), 240 (exposure -2), 290 (Cinematic at 0), 420 (bloom), 570 (bokeh), 670 (end card).
Thumbnail candidate: frame 570.

## 11. Acceptance checks

- [ ] Muted, each change is visible and matches its label.
- [ ] Frames 60 and 290 differ only by quality.
- [ ] Each ramp's first and last frame differ.
- [ ] `tools/qc_sweep.py` on the final MP4, every flag explained.
- [ ] ffprobe, full decode, loudness and true peak logged.

## 12. Risks / non-goals

- **Risks:** bokeh discs have a scalloped edge at large radius (known limit).
- **Non-goals:** not a story; no comparison with other renderers.

## 13. Approval

| Gate | Reviewer | Date | Result |
| --- | --- | --- | --- |
| Brief | | | not reviewed by the owner |
| Final QC | | | |
