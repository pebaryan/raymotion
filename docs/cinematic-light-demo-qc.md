# cinematic-light-demo — QC review

| | |
| --- | --- |
| Composition | `cinematic-light-demo` in `examples/scripts/render_demos.cpp`, brief `docs/cinematic-light-demo-brief.md` |
| Build | 0.18 working tree on `v0.18-render` (after ae14193) |
| Reviewer | Claude, **author-only** |
| Date | 2026-12-24, re-rendered after the occlusion, reflection and depth-of-field fixes |
| Stage / mode | final render; utility |
| Final | `out/cinematic-light-demo.mp4` (not committed) |

## 1. Conceit

> Light brighter than white is kept, not cut off: one setting at a time on the same still life.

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
| 7 | Chapter differentiation | 1 |
| 8 | Data & provenance | 2 |
| 9 | Production pipeline | 3 |
| 10 | Verification | 2 |
| 11 | Memorability / thumbnail | 1 |
| 12 | Specificity (reskin) | 1 |
| | **Authoredness** | **20/36** |

| # | Criterion | Score (0-3) |
| --- | --- | --- |
| 13 | Scenario coherence | 2 |
| 14 | Information design | 3 |
| 15 | Text performance & pacing | 2 |
| 16 | House style & mode grammar | 2 |
| 17 | Spec-to-screen fidelity | 2 |
| 18 | Revision quality | 2 |
| | **Craft** | **13/18** |

Low scores: sound (a pad and plucks only), no voice (text cue map), and a subject that could be swapped with little redesign.

## 4. Tests

| Test | Result |
| --- | --- |
| Critical fails | none of the listed ones |
| Mute | not run in real time; each setting is named on screen beside its effect |
| Thumbnail | candidate frame 570 (bokeh); not checked at 320x180 |
| Retiming | not run |
| Clean machine | `list` run from `out/qc/r8/verify`, exit 0; no second machine |
| One idea per screen | pass: a title and one setting |

### Scene ledger (author)

| Scene | Frames opened | What arrived |
| --- | --- | --- |
| Classic | t0001-t0005 | title, then setting |
| Exposure | t0006-t0010 | cut, value, dip and return |
| Bloom | t0011-t0015 | title, value, ramp |
| Depth of field | t0016-t0020 | title, value, ramp |
| end card | t0021-t0023 | three lines in turn |

## 5. Gate 2c sweep

| Flag | Reason |
| --- | --- |
| Flat f600-611 | the end card before its first line has faded in; designed |
| Pop f150 | designed cut, Classic to Cinematic |
| Pop f600 | designed cut to the end card |
| Freeze f311-358 | hold on bloom 0 before the bloom ramp at f345; the first frames of the ramp are too small to register |
| Freeze f388-449 | hold on bloom 0.35 |
| Freeze f451-499 | hold on aperture 0 before the ramp at f495 |
| Freeze f546-599 | hold on aperture 1.2 |
| Freeze f601-689 | end card hold |

Shake: none.

| Frame | t (s) | What is in the frame |
| --- | --- | --- |
| t0001 | 0 | title only; still life, lamps flat white |
| t0002 | 1 | `quality = Classic` in |
| t0003 | 2 | Classic held |
| t0004 | 3 | Classic held |
| t0005 | 4 | Classic held; blocky softbox reflection on the floor |
| t0006 | 5 | cut to Cinematic: smoother floor, softer highlights |
| t0007 | 6 | `exposure = +0.0` in |
| t0008 | 7 | exposure -1.4: lamps show pink, cream and blue |
| t0009 | 8 | exposure -1.9, darkest |
| t0010 | 9 | exposure back at +0.0 (re-opened after the label fix; it read -0.0 before) |
| t0011 | 10 | bloom title |
| t0012 | 11 | `bloom = 0.00` |
| t0013 | 12 | bloom 0.17, halos starting |
| t0014 | 13 | bloom 0.35: halos on lamps and highlights |
| t0015 | 14 | bloom held |
| t0016 | 15 | depth-of-field title |
| t0017 | 16 | `aperture = 0.00` |
| t0018 | 17 | aperture 0.57, lamps opening |
| t0019 | 18 | aperture 1.20: round coloured discs; the horizon dips beside the red ball |
| t0020 | 19 | aperture held |
| t0021 | 20 | end card, first line |
| t0022 | 21 | end card, all three lines |
| t0023 | 22 | end card held |

Keyed effects, off against on, from sweep frames with the caption area masked (mean grey difference):

| Effect | Frames | Mean diff | Live |
| --- | --- | --- | --- |
| quality | t0005 / t0006 | 7.46 | yes |
| exposure | t0007 / t0009 | 35.70 | yes |
| bloom | t0012 / t0014 | 3.93 | yes |
| aperture | t0017 / t0019 | 5.85 | yes |

- Camera is fixed in every chapter, so no clearance log.
- Payoff: f570: the lamps are coloured discs that stay bright behind a sharp red ball.

## 6. Found and fixed

- The title said something the picture did not show; it now reads `Cinematic keeps what is above white`.
- Lamps ran under the caption; lamps that project into the caption area are left out.
- The exposure readout printed `-0.0` on the way back to zero.
- Bokeh discs had scalloped edges; Cinematic depth of field now takes four times the samples (t0018-t0020 re-opened).

## 7. Technical evidence

| Check | Result |
| --- | --- |
| Format | 1920x1080, 30 fps, 690 frames, 23.00 s, h264 + aac |
| Full decode | no errors |
| Loudness / peak | -15.5 LUFS integrated, -7.4 dBFS true peak |
| Encoded frame against still | PSNR 44.5 dB (frame 570) |
| Still determinism | two renders of one frame byte-identical |
| Executable | built after the last engine edit |
| Render against source | rendered after the last edit |
| SRT / voice sync | none: utility, no voice |
| Platforms | Windows only; nothing run on Linux or macOS |

## 8. Open defects

- Depth of field still dips the floor horizon beside the red ball. One attempted fix changed nothing visible and
  was removed.
- The Classic chapter is still for five seconds.
- The same still life in all four chapters makes them look alike.

## 9. Decision

**Revise, or approve after the owner watches.** 20/36 authoredness, 13/18 craft: authoredness 20 is under the release bar of 22. Not release-ready: the owner has not watched it.

Owner, 2027-01-01, after being told which files the three reels are: "it's ok", then "release 0.18" (the engine). Whether they watched the reels was not stated, so the scores and decision above are unchanged.
