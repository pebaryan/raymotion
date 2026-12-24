# grounding-demo — authoring brief

> Status: `draft` 2026-12-23. 0.18 demo reel 3 of 3. The owner asked for this step ("R8"); the brief is Claude's
> and not reviewed by the owner.

| | |
| --- | --- |
| Composition name | `grounding-demo` (`examples/scripts/render_demos.cpp`) |
| Story mode | `utility`: a capability demo, no claims about the real world |
| Owner / agent | pebaryan / Claude |
| Runtime target | 24 s (720 frames) |
| Platform / aspect | 1920x1080, 30 fps |
| Voice | none |
| Audience | people who make films with raymotion. Afterwards they can say: "objects can sit on the floor: occlusion, soft shadows, cascades and reflections" |
| Source material | the engine |

## 1b. Mode contract

| | |
| --- | --- |
| Goal | be legible in context |
| Proof object | per chapter, one arrangement whose floor contact changes only by the named setting |
| Required evidence | same camera and light on both sides of each change |
| Text | title, the setting, its live value |
| Packaging | end card |

## 1c. Reel / feed cut

n/a.

## 1. One sentence

> This is a film about **the floor under things** that makes the viewer **see objects settle onto it** by
> **adding, one at a time, what the floor owes them**.

## 2. One-line argument

> Contact, shadow and reflection are what put an object in its place.

## 3. Chapters

| # | Time (s) | Chapter | On-screen text | Visual action | Proof object | Sound cue |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | 0-5 | Contact | `ambientOcclusion` 0 to 1 | stacked blocks and balls | dark creases appear at the contacts only | pad |
| 2 | 5-11 | Soft shadows | `shadowSoftness` 0 then 4 degrees | a bar on a post rises and falls, twice | hard edge, then an edge that softens with height | chord change, pluck |
| 3 | 11-16 | Far shadows | `cascades` 0 then 4 | a long row of pillars | far pillars gain shadows | chord change, pluck |
| 4 | 16-21 | Reflections | `screenReflections` 0 to 1 | balls on a glossy floor | the floor mirrors them | chord change |
| 5 | 21-24 | End | settings, repo | scrim | packaging | resolve |

### 3b. Reveal map

| Scene | Unit | Anchor | Visual start | Lands | Hold to |
| --- | --- | --- | --- | --- | --- |
| 1-4 | title | cut | cut+6 | cut+15 | scene end |
| 1-4 | setting and value | title landed | cut+24 | cut+33 | scene end |
| 1 | occlusion ramp | value landed | 45 | 105 | 150 |
| 2 | first rise (hard) | value landed | 180 | 210 | 240 |
| 2 | softness 4, second rise | first fall done | 240 | 285 | 330 |
| 3 | cascades on | hold of "0" | 405 | 405 | 480 |
| 4 | reflection ramp | value landed | 525 | 585 | 630 |
| 5 | three lines | cut | 636, 648, 660 | +9 | 720 |

## 4. Script

Voice: none.

## 5. Sources and claims

No external claims.

## 6. Visual system

As `cinematic-light-demo`.

### 6b. Metaphor map

n/a.

## 7. Audio plan

Synth pad, one chord per chapter. About -16 LUFS, true peak <= -1 dBTP.

## 8. Asset plan

Sky generated in code; the pad is written to `out/render-demos/`.

## 9. Cue map

Cuts at 150, 330, 480, 630; softness on at 240; cascades on at 405.

## 10. Still frames to review

30, 120 (occlusion off and on), 210, 285 (hard and soft), 390, 450 (cascades off and on), 510, 600 (reflections
off and on), 700. Thumbnail candidate: frame 600.

## 11. Acceptance checks

- [ ] Each off/on pair differs where the label says it should.
- [ ] No floating or intersecting part.
- [ ] `tools/qc_sweep.py` on the final MP4, every flag explained.
- [ ] ffprobe, full decode, loudness and true peak logged.

## 12. Risks / non-goals

- **Risks:** soft shadows are sampled with noise; reflections have ragged edges where they cross shadows.
- **Non-goals:** not a story.

## 13. Approval

| Gate | Reviewer | Date | Result |
| --- | --- | --- | --- |
| Brief | | | not reviewed by the owner |
| Final QC | | | |
