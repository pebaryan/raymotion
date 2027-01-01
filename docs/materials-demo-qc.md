# materials-demo — QC review

| | |
| --- | --- |
| Composition | `materials-demo` in `examples/scripts/render_demos.cpp`, brief `docs/materials-demo-brief.md` |
| Build | 0.18 working tree on `v0.18-render` (after ae14193) |
| Reviewer | Claude, **author-only** |
| Date | 2026-12-24, re-rendered after the occlusion, reflection and depth-of-field fixes |
| Stage / mode | final render; utility |
| Final | `out/materials-demo.mp4` (not committed) |

## 1. Conceit

> Roughness, metal and two maps change what the same light does to a surface.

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
| 4 | Timing | 1 |
| 5 | Sound | 1 |
| 6 | Visual system | 2 |
| 7 | Chapter differentiation | 2 |
| 8 | Data & provenance | 2 |
| 9 | Production pipeline | 3 |
| 10 | Verification | 2 |
| 11 | Memorability / thumbnail | 2 |
| 12 | Specificity (reskin) | 1 |
| | **Authoredness** | **21/36** |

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
| Thumbnail | candidate frame 390 (sky turning); not checked at 320x180 |
| Retiming | not run |
| Clean machine | `list` run from `out/qc/r8/verify`, exit 0; no second machine |
| One idea per screen | pass: a title and one setting |

### Scene ledger (author)

| Scene | Frames opened | What arrived |
| --- | --- | --- |
| Classic ramps | t0001-t0005 | title, then setting |
| Cinematic ramps | t0006-t0010 | cut, setting |
| Sky turn | t0011-t0015 | title, value, rotation |
| Maps | t0016-t0020 | off, then on at f525 |
| end card | t0021-t0023 | three lines in turn |

## 5. Gate 2c sweep

| Flag | Reason |
| --- | --- |
| Flat f600-611 | the end card before its first line has faded in; designed |
| Pop f150 | designed cut, Classic to Cinematic |
| Pop f450 | designed cut, spheres to cube |
| Pop f600 | designed cut to the end card |
| Freeze f15-149 | static comparison: nothing moves in the Classic chapter (a real weakness) |
| Freeze f165-299 | static comparison in Cinematic (same weakness) |
| Freeze f301-356 | hold before the sky turns at f345 |
| Freeze f451-524 | cube without maps, held |
| Freeze f526-599 | cube with maps, held |
| Freeze f625-689 | end card hold |

Shake: none.

| Frame | t (s) | What is in the frame |
| --- | --- | --- |
| t0001 | 0 | title; gold and red spheres, rougher to the right |
| t0002 | 1 | `quality = Classic` in |
| t0003 | 2 | Classic held: angular patches on the rough spheres |
| t0004 | 3 | Classic held |
| t0005 | 4 | Classic held |
| t0006 | 5 | cut to Cinematic: rough spheres smooth, floor flat |
| t0007 | 6 | `quality = Cinematic` in |
| t0008 | 7 | held |
| t0009 | 8 | held |
| t0010 | 9 | held |
| t0011 | 10 | `Turn the sky` title |
| t0012 | 11 | `environmentRotation = 0` |
| t0013 | 12 | rotation 29: highlights moved |
| t0014 | 13 | rotation 87 |
| t0015 | 14 | rotation 120: softbox reflection now at the left of each sphere |
| t0016 | 15 | cube without maps |
| t0017 | 16 | `occlusionMap, emissiveMap: none` |
| t0018 | 17 | held |
| t0019 | 18 | maps set: bevelled blocks, glowing rings with bloom |
| t0020 | 19 | held |
| t0021 | 20 | end card, first line |
| t0022 | 21 | end card, all three lines |
| t0023 | 22 | end card held |

Keyed effects, off against on, from sweep frames with the caption area masked (mean grey difference):

| Effect | Frames | Mean diff | Live |
| --- | --- | --- | --- |
| quality | t0005 / t0007 | 15.12 | yes |
| environmentRotation | t0012 / t0015 | 9.34 | yes |
| occlusion and emissive maps | t0018 / t0019 | 5.30 | yes |

- Camera is fixed in every chapter, so no clearance log.
- Payoff: f570: a plain cube has become sixteen shaded blocks a face, each with a glowing ring.

## 6. Found and fixed

- The metal row hid behind the red row; the camera and row spacing were changed.
- A floor edge showed as a band; the floor is now 200 x 200.

## 7. Technical evidence

| Check | Result |
| --- | --- |
| Format | 1920x1080, 30 fps, 690 frames, 23.00 s, h264 + aac |
| Full decode | no errors |
| Loudness / peak | -16.0 LUFS integrated, -7.4 dBFS true peak |
| Encoded frame against still | PSNR 42.9 dB (frame 420) |
| Still determinism | two renders of one frame byte-identical |
| Executable | built after the last engine edit |
| Render against source | rendered after the last edit; all sweep frames match the earlier render |
| SRT / voice sync | none: utility, no voice |
| Platforms | Windows only; nothing run on Linux or macOS |

## 8. Open defects

- Two ten-second stretches barely move.
- Rough gold is much brighter in Cinematic than in Classic; not compared with a reference renderer.
- Shimmer on small highlights during the sky turn was not judged in motion.

## 9. Decision

**Revise, or approve after the owner watches.** 21/36 authoredness, 12/18 craft: authoredness 21 is under the release bar of 22; craft 12 is under the bar of 13. Not release-ready: the owner has not watched it.

Owner, 2027-01-01, after being told which files the three reels are: "it's ok", then "release 0.18" (the engine). Whether they watched the reels was not stated, so the scores and decision above are unchanged.
