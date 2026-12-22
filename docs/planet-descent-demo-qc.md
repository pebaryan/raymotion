# planet-descent-demo — QC review

> Author-only review by Claude, 2026-12-13. The owner has not watched this film. Per `AGENTS.md`,
> an author-only review cannot score Verification, Spec-to-screen or Revision above 2 and cannot
> call the film release-ready. Verdict: **Revise** (a draft that is complete enough for the owner's watch).

| | |
| --- | --- |
| Composition | `planet-descent-demo` (`examples/scripts/planet_descent_demo.as`, run with `--script`) |
| Commit / build | engine at `b057085` plus uncommitted: terrain-based `planetAltitude`, the script's final text and audio levels |
| Reviewer | Claude (author) |
| Date | 2026-12-13 |
| Review stage | final render, author-only |
| Story mode | `utility` |
| Artifacts | `docs/planet-descent-demo-brief.md`, no script file (no voice: the cards are the script), no source ledger beyond brief section 5, stills in `out/demo-stills/`, sweep `out/qc/planet-descent-demo-sweep/`, final `out/planet-descent-demo.mp4`; no SRT (utility), thumbnail not chosen |

## 1. One-sentence conceit

> One camera move from orbit to a street in Vienna that makes the viewer see that the zoom has no seams
> by a log-altitude ruler whose decades pass at a steady rate while the readout hands from 50m country data to terrain to OpenStreetMap buildings under the camera.

Reviewer's restatement after viewing: a single descent from the whole Earth to a Vienna street with a live altitude, ground-resolution and data-layer readout and a log ruler beside it. It matches, with the caveat that "no seams" is not fully true (section 5d, defects).

## 2. Gates

| Gate | Result | Evidence |
| --- | --- | --- |
| 0 Brief before code | conditional | brief written first (`00ac862`); its chapter times and the Cloud chapter were wrong and are corrected in section 12b, not in the tables above it |
| 1 Script and cue map | conditional | text-only cue map in the brief; the "about" frames were measured and written back in 12b only |
| 2 Stills | pass | frames 15, 90, 240, 330, 420, 500, 520, 540, 620, 700, 780, 839 reviewed during the build; the readout bugs they showed were fixed (below) |
| 2b Staged reveal and sync | conditional | frame 15 shows the disc but already carries labels and borders (not sparse); the readout and ruler enter at 0.8 s as planned; card leads and holds were not measured with a stopwatch |
| 2c Picture integrity | conditional | sweep on the final MP4: 3 flags, all explained below; the 36 sweep frames were read in 4x3 montages, not one by one |
| 3 Draft (muted + sound) | **not done** | no author muted or with-sound watch of the film in real time |
| 4 Final technical QA | conditional | decode clean; audio true peak misses the brief (section 7) |
| 5 Authored test | conditional | see section 5 |
| 6 Craft and coherence | conditional | see scorecard |
| 7 Release packaging | conditional | end card, logo and repo line present; no thumbnail chosen; utility mode needs no SRT |

## 3. Scorecard (author-only)

| # | Criterion | Score | Evidence / notes | Fix if < 3 |
| --- | --- | --- | --- | --- |
| 1 | Conceit | 2 | stated in the brief and visible from 0.8 s (readout and ruler); "no seams" is contradicted by the data-square rim | fix the rim, or reword to "no cuts" |
| 2 | Script / voice | 2 | no voice by design; cards are one title, one note and one call, 4 cards | n/a |
| 3 | Evidence | 2 | the readout is computed, not typed (checked in source); the ruler pace is steady but not even (0.007 to 0.011 decades a frame) | state the measured pace on screen or tighten the path |
| 4 | Timing | 2 | cards sit on measured heights, but the descent is front-loaded (5 000 km at 3 s) and flat at about 35 m for 10+ frames before a fast drop to the street (frames 752-800) | re-time the legs |
| 5 | Sound | 1 | a pad plus the flight's wind; no layer ticks as briefed; peak above target | add the sound events, lower the mix |
| 6 | Visual system | 2 | one palette, one type scale, one motif (the ruler); the HUD covers part of the picture in the city frames | thin the ruler backing |
| 7 | Chapter differentiation | 2 | orbit, region, ground and city read differently because the data does; the cards share one layout | n/a for a utility reel |
| 8 | Data and provenance | 2 | OSM credit on screen from the first OSM drape; Natural Earth in the end note; sources in brief section 5 | n/a |
| 9 | Production pipeline | 2 | script film, assets generated in `out/script-assets/`; `list` unaffected; one render takes 10 min | n/a |
| 10 | Verification | 2 (cap) | author-only: stills, sweep, ffprobe, decode, loudness; no owner watch | owner watch |
| 11 | Memorability / thumbnail | 1 | no thumbnail frame chosen or tested at 320x180 | choose one (frame 540, the city from 2.8 km, is the candidate) |
| 12 | Specificity | 2 | the place and the data are Vienna's; the readout is the engine's own | n/a |
| | **Authoredness total** | **21 /36** | | |

| # | Criterion | Score | Evidence / notes | Fix if < 3 |
| --- | --- | --- | --- | --- |
| 13 | Scenario coherence | 2 | one flight, one readout; first build's readout was 170 m wrong at the street (Vienna's height above the sphere) and 2.4 m over roofs: both fixed and re-checked at frames 752, 760-770, 839 | n/a |
| 14 | Information design | 2 | three readout lines and one ruler; labels from the map show through the dimmed panels in a few frames | more opaque panels in the region leg |
| 15 | Text performance and pacing | 2 | cards hold 5-8 s for under 20 words | n/a |
| 16 | House style and mode grammar | 2 | utility/brand grammar of `spritestack-demo` | n/a |
| 17 | Spec-to-screen fidelity | 2 (cap) | the brief's chapter 2 (Cloud) is replaced by Ground because no cloud shows; no layer ticks; "even rate" softened; recorded in 12b | n/a |
| 18 | Revision quality | 2 (cap) | five full renders; each defect found was fixed and re-rendered, three remain open (below) | fix the engine defects |
| | **Craft total** | **12 /18** | | |

Authoredness 21 and Craft 12 are below the release bar of 22 and 13. This is a **Revise**, not a ship.

## 4. Critical fails

- [x] Other: a claim that the picture contradicts. The brief and the first end card said "eight orders of magnitude"; the span is 16 000 km to about 2 m, which is 6.9 decades. The end card now says seven (checked in the final MP4, sweep frame t0032).
- No other box applies. The first render's Cloud card named a layer that was not on screen; the chapter was renamed and re-rendered before this review.

## 5. Authored tests

| Test | Result | Evidence |
| --- | --- | --- |
| Mute test | pass | the images and the readout carry the descent; the cards name each band |
| Thumbnail test | not run | no frame chosen |
| Reskin test | pass | another place changes the readout and the data; the structure (readout, ruler, bands) is the reel's idea |
| Retiming test | n/a | no voice; cards use fixed frames and would need re-measuring if the flight changes |
| Clean-machine test | not run | `raymotion list` from another directory was not run for this film in this session |
| One idea per screen | pass | worst frame: the city with the card, the readout and the ruler (frame 700), still one idea |
| Staging test | conditional | frame 15 is a full planet with labels and borders |
| Cue-sync test | n/a | no voice |
| No-duplicate-label test | pass | the ruler's decade labels and the readout never repeat a term |
| Scene-review test | conditional | stills per chapter, one scene at a time during the build; no scene clips |
| Fresh-build test | pass | `raymotion.exe` rebuilt after the last source edit, then the final render; the last edit before it was the audio level and the readout fix |
| Distinct chapter test | pass | planet disc, labelled map, the draped city square, the 3D city, the street |

## 5d. Picture integrity sweep (Gate 2c, final MP4)

| Flag | Cause | Fixed / reason it stays |
| --- | --- | --- |
| Shake, 0:24.03-0:26.17 (f721-785), up to 36 px a frame | the camera sweeps and banks as it turns into the street's bearing between the buildings | stays: frames 750-753 and 760-770 are a steady drift of the roofline in one direction with no back-and-forth; the readout stays at 35 m, which shows the camera hovering over the roofs |
| Pops, 0:31.60-0:31.83 (f948-955) | the end card's scrim fades in over 12 frames | designed |
| Freezes, 0:31.93-0:34.60 (f958-1038) | the end card holds while its lines arrive as small text fades | designed hold |

A fourth flag appeared in the first render only: a pop of 49.3 grey levels at f803, where the camera dropped about 22 m in one frame (on a rooftop at f802, in the street at f803). The clearance treats a roof as ground and the ideal path crossed a building corner. Setting `cityHeading = 188` (so the last legs run along the street) removed it; the final sweep shows no pop there. The engine's clearance still has this step for other paths.

Sweep frames (one line each; t1-t24 read in 3x2 montages of the render before the readout fix, t25-t36 in the final render's 4x3 montage; the picture of t1-t24 did not change):

| t (s) | What is in the frame | Matches the plan? |
| --- | --- | --- |
| 0 | the whole disc on black with stars, terminator on the left, white coast and border lines, city names, no readout yet | partly: labels and borders are already drawn |
| 1 | the disc larger, readout 10 730 km and the ruler in, no card | yes |
| 2 | Orbit card, 5 575 km, Europe and the Mediterranean, clouds | yes |
| 3 | 2 861 km, Orbit card, Europe, names fading | yes |
| 4 | 1 464 km, rivers and borders, Orbit card | yes |
| 5 | 753 km, Orbit card fading out | yes |
| 6-10 | Region card; 482, 346, 248, 177 and 126 km; Austria, rivers, labels, OSM credit | yes |
| 11-12 | 86 and 61 km; Wien as a small pale patch; the Region card fades out | yes |
| 13-17 | Ground card; 43, 31, 22, 16 and 11 km; the data square grows out of the map | yes |
| 18-19 | 7.8 and 4.0 km; the city tiles then the 3D city edge | yes |
| 20 | 1.7 km, City card, buildings extruded, layer line reads `OSM 3D city` | yes |
| 21-22 | 713 and 246 m over rooftops | yes |
| 23 | 41 m over the roofs, the camera still above the roofline | yes |
| 24 | 35 m between the façades, the readout unchanged since frame 752 | partly: the readout reads flat for a long stretch |
| 25 | 5.2 m, a tree and a façade | yes |
| 26-32 | street level, 2.1 m, 20 mm per pixel; the card fades at 27 s | yes |
| 33-36 | end card: title, API line, credit note, logo, repo line, one at a time | yes |

Keyed effects off vs on: not run (the film has no keyed effect). Camera clearance: the flight's own tests cover it; no per-frame clearance log was made for this film.

Defects seen and not fixed (engine):

1. a speckled noisy rim round the Vienna data square from about 6 km (frames 500-540);
2. a thin dotted red line running north-south west of the city at 4-24 km (frames 420-540), cause unknown;
3. a smeared pale band at the north pole on frame 15;
4. the camera passes through a tree crown near frame 790 in the stills render;
5. the flight sits at about 35 m for ten or more frames, then drops to the street in about 35.

## 7. Technical evidence

| Check | Expected | Actual | Result |
| --- | --- | --- | --- |
| Width x height | 1920x1080 | 1920x1080 | pass |
| Frame rate | 30 | 30 | pass |
| Frame count | 1080 | 1080 | pass |
| Duration | 36 s | 36.000 s | pass |
| Full decode | no errors | no errors | pass |
| Integrated loudness | about -16 to -11 LUFS | -11.0 LUFS, LRA 5.2 | pass |
| True peak | the brief says -3 dBFS, the template -1 dBTP | -1.4 dBFS (peak) | **miss against the brief**; meets the template's -1 dBTP |
| Encoded-frame check | frames from the MP4 | frames 100, 300, 500, 700, 830, 1000 extracted to `out/demo-stills/enc/`; 750-753, 760-770 viewed | pass |
| Source vs executable freshness | exe newer | rebuilt after the last C++ edit, then rendered | pass |
| Final render after last edit | yes | yes | pass |
| SRT / thumbnail | utility: none / candidate | none / not chosen | conditional |

The audio: the synth score is normalised inside the engine (`renderSong`), so scaling its notes does nothing; only the wind volume (0.85, 0.55, then 0.35) moved the peak, from -0.5 to -1.4 dBFS. A master gain on the song would fix the rest.

## 8. Two lowest criteria

| Axis | Criterion | Score | Why it is low | Fix | Owner | Re-score |
| --- | --- | --- | --- | --- | --- | --- |
| Authoredness | Sound | 1 | pad plus wind only; no layer ticks, no landing bell tied to the picture (a bell note is at 28 s but was not checked by ear); peak above the brief | add the planned events, give the song a master gain | Claude | pending |
| Authoredness | Memorability / thumbnail | 1 | none chosen | pick and test frame 540 | Claude | pending |
| Craft | Information design | 2 | labels bleed through the dimmed panels; HUD covers the picture | opacity | Claude | pending |
| Craft | Revision quality | 2 | three engine defects remain | fix in the engine | Claude | pending |

## 9. Decision

- [ ] Ship
- [x] **Revise**: owner watch, fix the open defects, choose a thumbnail, give the song a gain control.
- [ ] Rewrite

Verdict: **Brief-complete to Authored border** at **21 /36 authoredness**, **12 /18 craft**.

Reviewer signature: Claude, 2026-12-13

## 10. Notes for the next author

- What worked and must be preserved: the readout computed from the flight (the first version lied twice, at the street and over roofs, and the stills caught both); the log ruler as the proof object; the `cityHeading` setting that removed the rooftop pop.
- What nearly failed: the Cloud chapter (the prefab picks the clearest sky, so no cloud is on screen), the end card's "eight orders", the readout's height reference.
- What should be extracted into the engine: a master gain for `synth` and a terrain-only height query beside the flight's `agl`.
- What should never be copied into another film: a chapter that names a layer without checking it is on screen; typed numbers in captions.

## 13. Revision 2026-12-15 (owner: "the movement jumps when descending to the city details; the outside borders are noise")

Author-only review, so the caps in section 3 still apply and the verdict stays **Revise** until the owner watches.

| Defect | Cause | Fix | Evidence |
| --- | --- | --- | --- |
| Noisy rim round the data square (defect 1 above) | `FeatheredPaint` blend wrapped in unsigned arithmetic; and `RasterXyz::bilinear` filled a corner in a missing tile from another missing corner (uninitialised memory), which gave random colours at the data edge | int arithmetic; nearest existing corner | encoded MP4 at 16.67 s: edge is a smooth tone change; `planet_tests` `paintRim`: widest channel spread 68 (map colours at most 68), 0 wild, 0 steps above 90 over 13 982 samples (before: 155 spread, steps of 105) |
| Camera step of about 25 m at frame 779 (defect 5, and the 803 pop) | roofs made the clearance a field of cliffs; the camera was lifted a building's height in one frame | clearance need taken over a window of the film's own time (max over +-36 frames, Hann-averaged over +-24), a pure function of u | probe, `cityHeading=188`: largest acceleration after frame 650 25 m -> 1.0 m/frame^2; default heading 0.4; `flight_tests` `roofs`: 0.46 with the window, 20.55 with it off (break 7). The `cityHeading=188` workaround is removed from the film |

Final render rebuilt after the last source edit: 1080 frames, 36.000 s, h264 1920x1080 30 fps + aac, full decode clean, -11.0 LUFS, LRA 5.2, peak -1.4 dBFS (still above the brief's -3, meets -1 dBTP; unchanged open item).

Gate 2c on the new MP4 (`out/qc/planet-descent-demo-sweep`), 2 flags:

| Flag | Reason it stays |
| --- | --- |
| 0:27.70-0:27.97 (f831-839), change up to 30.1 | the dive into the street: frames at 27.6, 27.75, 27.85 and 27.97 s read 30, 25, 21 and 17 m between the façades, one continuous descent, then the ease-out into the hold. Fast because the façades fill the frame; no step in the camera (probe above) |
| 0:31.60-0:31.83 (f948-955), 9.9 | the end card's scrim, designed |

Sweep frames t1-t36 were described in section 5d; the picture of t1-t24 is unchanged except the rim (checked above) and t25-t30 (street) which now show the continuous dive. Still open: dotted red line, pole smear on frame 1, tree crown near f790, audio peak, thumbnail, the owner's watch.

## 14. Re-render on the 0.16 release candidate (2026-12-22)

Author-only, so the verdict stays **Revise** until the owner watches. Engine at `c3e47f5`; `ctest` 62/62 passed on
this build. 1080 frames, 36.000 s, 1920x1080 h264 + aac, full decode clean, -12.9 LUFS, true peak -3.4 dBFS (the
brief's -3 dBFS is now met).

Gate 2c (`out/qc/planet-descent-016`), 2 flags: pop f948-955 (the end card's scrim) and freeze f1001-1079 (the end
card's hold). Both designed. The shake and dive flags of the earlier renders are gone.

| Sweep frames | What I saw when I opened them |
| --- | --- |
| t1-t2 | the disc, labels and borders on from the first frame; readout and ruler in at t2 |
| t3-t6 | Orbit card over Europe; rivers fill in; card fading at t6 |
| t7-t13 | Region card; towns appear by scale; Wien's patch grows; card fading at t13 |
| t14-t18 | Ground card; the OSM drape grows out of the map with a smooth edge; 3D blocks at t18 |
| t19-t20 | the 3D city; a regular grid suburb around the data square |
| t21-t24 | City card; 570 m to 57 m; windows, spires, trees |
| t25-t27 | between the blocks and along the roofline at 35-36 m; t26 is mostly one flat roof |
| t28-t32 | street level at 2.1 m; lamp, trees, facades; card fading at t28 |
| t33-t36 | end card: title, code, credits, logo, repository |

Still open (not regressions): the flat brown smear at the north pole on t1; thin pale straight lines across the city
from about 4 km; the flight skims roofs at 35 m for a few seconds before the last dive (t26 has little to see); the
suburb ring reads as a pattern. Motion and shimmer can only be judged by watching.
