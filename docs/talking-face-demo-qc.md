# talking-face-demo — QC review

| | |
| --- | --- |
| Composition | `examples/scripts/talking_face_demo.as`, brief `docs/talking-face-demo-brief.md` |
| Story mode | utility (feature demo) |
| Review stage | final render, author-only |
| Final | `out/talking-face-demo.mp4` (not committed), 1920x1080, 30 fps, 420 frames, 14.00 s, h264 + aac |
| Executable | `raymotion-build/raymotion_script.exe`, built after the last engine edit; the render followed the last script edit |

## Gate results

| Check | Result |
| --- | --- |
| ffprobe | 420 frames, 14.000 s video, 14.000 s audio |
| Full decode | clean |
| Loudness | -15.8 LUFS integrated, LRA 4.8 LU; peak -1.4 dBFS (the committed voice clips, no score, no gain) |
| Gate 2c sweep | `python tools/qc_sweep.py out/talking-face-demo.mp4 --out out/qc/talking-face-demo-sweep`: 0 flags (no freeze, no black, no jump) |
| Encoded frame | frame 324 extracted from the MP4 and read: the pause after "kilobytes." |
| Voice start | line 1 audible at 1.03 s (frame 30 + 0.8 frame); the timed mouth opens at 1.04 s |

## Stills opened, one line each (author)

| Frame | What it shows |
| --- | --- |
| 20 | Both puppets at rest, kicker only; hair bun clips the panel top by a few px before the last nudge (fixed, re-checked at 40) |
| 60 | "board" lit in the word track; the timed mouth is on E/D, the spread mouth is on another cue; the strips are populated and the playhead segments sit in the gaps |
| 118 | the last word "this." lit; both mouths nearly shut at the line end |
| 198, 200 | the pause between "Parallella." and "One" (1.20-1.40 s into the clip): the timed strip shows a rest bar |
| 325 | the pause after "kilobytes.": both strips show the rest bar and both faces are shut; the spread strip's rest sits 0.05-0.1 s off the word boundary |
| 400 | end card over the faded reel: call and the "approximation from spelling, not from the audio" note readable |

Not opened one by one: the other 7 sweep frames (t0001..t0014 were checked by the sweep's numbers only). This gate is therefore **incomplete** until they are described.

## Findings

- The first render started line 2's mouth 0.19 s early: the aligner places the first word at 0.0 although the audio starts at 0.19 s. `tools/snap_words.py` fixed it, and it also opened real pauses the aligner had glued (the long ones are 0.2-0.34 s).
- With real pauses in the data the spread mouth also rests at them, because the spread rule closes at punctuation. The reel's difference is therefore the drift of the shapes against the words, not the existence of a pause. The labels say "spread over the line" and "timed to each word", and make no claim beyond that.
- Open defect: a word whose box is under 46 px wide (here "Half", 0.17 s, and the aligner's first/last stubs) is drawn as an empty box; the label is skipped to avoid overflow. Fix: draw the label above the track or shrink the font for short words.
- Short quiet runs inside words can read as pauses (for instance after the "th" of "with"); the cue that results is a 0.14 s rest, which is plausible but not verified against the audio by ear.

## Scores (author-only caps apply)

Verification and Revision are capped at 2 and the film cannot be called release-ready: no owner watch, no muted/with-sound pass by someone other than the author. Verdict: **Revise** until the owner has watched it with sound and the remaining sweep frames are described.

## Open

- Owner watch with sound; the thumbnail frame (candidate: 325).
- Describe the remaining sweep frames.
- A reel of the same lines on the 3D humans needs a face on `human3d` first.
