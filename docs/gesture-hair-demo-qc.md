# gesture-hair-demo — QC review

| | |
| --- | --- |
| Composition | `examples/scripts/gesture_hair_demo.as`, brief `docs/gesture-hair-demo-brief.md` |
| Mode | utility; review stage: final render, **author-only** |
| Final | `out/gesture-hair-demo.mp4` (not committed), 1920x1080, 30 fps, 870 frames, 29.00 s, h264 + aac |
| Executable | `raymotion_script.exe` built after the last engine edit; render followed it |

## 1. Checks

- ffprobe as above; full decode clean; -14.4 LUFS integrated, true peak -1.4 dBFS (measured on the second render; the
  later changes were picture only).
- `rig`, `rig_render`, `crowd` and the human3d tests pass. `script_runtime` and `script_rendering` fail only on the
  nine untracked scratch scripts that have no header line.
- Keyed effects off/on: gestures against idle are checked by `rig` tests (wrists equal idle before and after, and
  never move 16 cm or more in one frame); hair sway against a still head is checked the same way. No separate off/on
  render was made.

## 2. Gate 2c sweep flags

| Flag | Reason |
| --- | --- |
| Pop f390 | designed cut, talk to hair |
| Pop f630 | designed cut, hair to 3D |
| Shake f723-754 | the 3D orbit while four heads whip left, right and down; intended motion |
| Freeze f790-869 | designed hold of the end card |

## 3. Sweep frames

All 29 were opened on the first render of this cut. Three defects were found and fixed (section 4); after the fixes
only t0020, t0025 and t0026 were opened again, so the other lines describe the picture before those fixes.

| Frame | What I saw |
| --- | --- |
| t0001 | speaker at rest, first line unlit, track empty |
| t0002 | "ninety-nine" lit, mouth open |
| t0003 | first chip (raise) fading in, arm starting to lift |
| t0004 | raised hand beside the head, chip active |
| t0005 | hand on its way back down |
| t0006 | second line, head tilted, chip "tilt" |
| t0007 | raise again, third chip |
| t0008 | same, "sixteen" lit |
| t0009 | chip "explain", one hand forward |
| t0010 | explain held |
| t0011 | explain held, mouth between words |
| t0012 | eyes mid-blink, chip "wide" fading in |
| t0013 | both arms wide on "all" |
| t0014 | hair chapter: five puppets in, three still to appear |
| t0015 | all eight, front, labels in |
| t0016 | heads turned one way, ends trailing |
| t0017 | back to front |
| t0018 | heads tipped, locks hanging |
| t0019 | turned about 40 degrees |
| t0020 | from behind: full heads of hair, braid plaits read |
| t0021 | from behind, other angle; plaits and tie clear |
| t0022 | 3D, four characters, front and back views |
| t0023 | orbit continues, chunk spikes read as solid cut forms |
| t0024 | orbit, mane fringe swept across |
| t0025 | heads whipping, mane in front; no dot on the crown after the fix |
| t0026 | orbit end, ringlets and mane |
| t0027 | end card, first call |
| t0028 | second call, product name fading in |
| t0029 | full end card |

## 4. Found and fixed during review

- Four of five gestures were `raise` (the line is full of numbers): the strongest cue in a phrase now wins and a
  gesture never repeats back to back.
- The first row's legs showed through the second row.
- A straight line crossed the back of the head in 2D; a dark dot sat on top of the mane in 3D; 3D shadows were
  stair-stepped.

## 5. Open defects

- A thin edge can still show at the nape from behind in 2D.
- `raise` in front view reads a little like a thumbs-up: the hand is a mitten.
- Crown hair sits high and reads more as a topknot than a crown.
- 3D shadows across faces are hard-edged.
- The first ten seconds move little (mouth and one arm).
- Not watched, muted or with sound (Gate 3 not done); sway has been judged from stills and tests only.

## 6. Score and verdict

Author-only: Verification, Spec-to-screen and Revision capped at 2. Authoredness 22/36, Craft 13/18.
Thumbnail candidate: frame 540 (eight styles). Verdict: **revise or approve after the owner watches**.
