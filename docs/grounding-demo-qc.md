# grounding-demo — QC review

| | |
| --- | --- |
| Composition | `grounding-demo` in `examples/scripts/render_demos.cpp`, brief `docs/grounding-demo-brief.md` |
| Build | 0.18 working tree on `v0.18-render` (after ae14193) |
| Reviewer | Claude, **author-only** |
| Date | 2026-12-24, re-rendered after the occlusion, reflection and depth-of-field fixes |
| Stage / mode | final render; utility |
| Final | `out/grounding-demo.mp4` (not committed) |

## 1. Conceit

> Shade, shadows and reflections tie objects to the ground they stand on.

## 2. Gates

| Gate | Result | Evidence |
| --- | --- | --- |
| 0 Brief before code | pass | brief written first; not reviewed by the owner |
| 1 Script and cue map | pass | text-only cue map in the brief |
| 2 Stills | pass | every chapter's start, middle and end |
| 2b Staged reveal | conditional | no narration; reveals judged from frames 1 s apart |
| 2c Picture integrity | conditional | all flags explained below; ramps not sampled every 0.5 s |
| 3 Draft, muted and with sound | **not done** | nobody has watched or listened in real time |
| 4 Final technical QA | pass | section 7 |
| 5 Authored test | conditional | section 4 |
| 6 Craft & coherence | conditional | section 3 |
| 7 Packaging | pass | utility: end card with settings and repo line |

## 3. Scorecard

Author-only, so Verification, Spec-to-screen and Revision are capped at 2.

| # | Criterion | Score (0-3) |
| --- | --- | --- |
| 1 | Conceit | 2 |
| 2 | Script / voice | 1 |
| 3 | Evidence | 2 |
| 4 | Timing | 2 |
| 5 | Sound | 1 |
| 6 | Visual system | 2 |
| 7 | Chapter differentiation | 3 |
| 8 | Data & provenance | 2 |
| 9 | Production pipeline | 3 |
| 10 | Verification | 2 |
| 11 | Memorability / thumbnail | 1 |
| 12 | Specificity (reskin) | 1 |
| | **Authoredness** | **22/36** |

| # | Criterion | Score (0-3) |
| --- | --- | --- |
| 13 | Scenario coherence | 2 |
| 14 | Information design | 2 |
| 15 | Text performance & pacing | 2 |
| 16 | House style & mode grammar | 2 |
| 17 | Spec-to-screen fidelity | 2 |
| 18 | Revision quality | 2 |
| | **Craft** | **12/18** |

Low scores: sound (a pad and plucks only), no voice (text cue map), and a subject that could be swapped with little redesign.

## 4. Tests

| Test | Result |
| --- | --- |
| Critical fails | none of the listed ones |
| Mute | not run in real time; each setting is named on screen beside its effect |
| Thumbnail | candidate frame 600 (reflections on); not checked at 320x180 |
| Retiming | not run |
| Clean machine | `list` run from `out/qc/r8/verify`, exit 0; no second machine |
| One idea per screen | pass: a title and one setting |

### Scene ledger (author)

| Scene | Frames opened | What arrived |
| --- | --- | --- |
| Occlusion | t0001-t0005 | title, value, ramp |
| Soft shadows | t0006-t0011 | hard rise, then soft rise |
| Cascades | t0012-t0016 | off, then on at f405 |
| Reflections | t0017-t0021 | title, value, ramp |
| end card | t0022-t0024 | three lines in turn |

## 5. Gate 2c sweep

| Flag | Reason |
| --- | --- |
| Flat f630-641 | the end card before its first line has faded in; designed |
| Pop f150 | designed cut, occlusion to soft shadows |
| Pop f330 | designed cut to the pillar row |
| Pop f480 | designed cut to the mirror floor |
| Pop f630 | designed cut to the end card |
| Freeze f32-149 | the occlusion ramp (f45-105) is inside this span: too gradual for the sweep's threshold. t0002, t0003 and t0004 show 0.00, 0.48 and 1.00 and differ |
| Freeze f341-404 | hold with no cascades |
| Freeze f406-479 | hold with four cascades |
| Freeze f511-629 | the reflection ramp (f525-585) is inside: too gradual for the threshold. t0018, t0019 and t0020 show 0.00, 0.48 and 1.00 and differ |
| Freeze f631-719 | end card hold |

Shake: none.

| Frame | t (s) | What is in the frame |
| --- | --- | --- |
| t0001 | 0 | title; stacked boxes and three spheres with no contact shade |
| t0002 | 1 | `ambientOcclusion = 0.00` |
| t0003 | 2 | 0.48: gaps and box bases darkening |
| t0004 | 3 | 1.00: gaps and bases dark; contact shade directly under the spheres |
| t0005 | 4 | held; the spheres sit on the floor |
| t0006 | 5 | soft-shadow title; bar low |
| t0007 | 6 | `0 degrees`, bar rising, hard shadow |
| t0008 | 7 | bar high, hard-edged shadow |
| t0009 | 8 | `4 degrees`, bar low, shadow sharp at the contact |
| t0010 | 9 | bar high, shadow edge soft |
| t0011 | 10 | held |
| t0012 | 11 | pillar row, shadows stop after four pillars |
| t0013 | 12 | `cascades = 0 (one map, 7 units)` |
| t0014 | 13 | held |
| t0015 | 14 | `cascades = 4 (out to 70 units)`: every pillar has a shadow |
| t0016 | 15 | held |
| t0017 | 16 | mirror-floor title, four coloured balls |
| t0018 | 17 | `screenReflections = 0.00` |
| t0019 | 18 | 0.48: reflections appearing |
| t0020 | 19 | 1.00: whole reflections; the balls mirror one another in thin bands |
| t0021 | 20 | held; small stepped sliver right of the yellow ball |
| t0022 | 21 | end card, first line |
| t0023 | 22 | end card, all three lines |
| t0024 | 23 | end card held |

Keyed effects, off against on, from sweep frames with the caption area masked (mean grey difference):

| Effect | Frames | Mean diff | Live |
| --- | --- | --- | --- |
| ambientOcclusion | t0002 / t0004 | 2.73 | yes |
| shadowSoftness | t0008 / t0010 | 1.51 (bar height differs slightly) | yes |
| cascades | t0014 / t0015 | 0.53 | yes |
| screenReflections | t0018 / t0020 | 2.74 | yes |

- Camera is fixed in every chapter, so no clearance log.
- Payoff: f600: each ball stands on its own reflection.

## 6. Found and fixed

- A floor edge showed as a band; the floor is now 200 x 200.
- The soft-shadow scene sat too high in the frame.
- The spheres looked like they hovered: occlusion now uses back-face depth for thickness (t0003-t0005 re-opened).
- Reflections were broken at their edges: the trace now uses the same thickness (t0019-t0021 re-opened).
- A pale trapezoid on the mirror floor was the sky's softbox reflected; that scene now has none.

## 7. Technical evidence

| Check | Result |
| --- | --- |
| Format | 1920x1080, 30 fps, 720 frames, 24.00 s, h264 + aac |
| Full decode | no errors |
| Loudness / peak | -16.2 LUFS integrated, -7.4 dBFS true peak |
| Encoded frame against still | PSNR 44.1 dB (frame 600) |
| Still determinism | two renders of one frame byte-identical |
| Executable | built after the last engine edit |
| Render against source | rendered after the last edit; changed sweep frames re-opened |
| SRT / voice sync | none: utility, no voice |
| Platforms | Windows only; nothing run on Linux or macOS |

## 8. Open defects

- A small stepped sliver beside the yellow ball, a faint dotted rim near each reflected contact, and thin bands
  where the balls mirror one another.
- The cascade and soft-shadow changes are small on screen.

## 9. Decision

**Revise, or approve after the owner watches.** 22/36 authoredness, 12/18 craft: craft 12 is under the bar of 13. Not release-ready: the owner has not watched it.

Owner, 2027-01-01, after being told which files the three reels are: "it's ok", then "release 0.18" (the engine). Whether they watched the reels was not stated, so the scores and decision above are unchanged.
