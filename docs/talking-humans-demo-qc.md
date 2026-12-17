# talking-humans-demo — QC review

| | |
| --- | --- |
| Composition | `examples/scripts/talking_humans_demo.as`, brief `docs/talking-humans-demo-brief.md` |
| Mode | utility; review stage: final render, author-only |
| Final | `out/talking-humans-demo.mp4` (not committed), 1920x1080, 30 fps, 390 frames, 13.00 s, h264 + aac |
| Executable | `raymotion-build/raymotion_script.exe`, built after the last engine edit (`b30ac22`); rendered after the last script edit |

## Checks run

- ffprobe: h264 1920x1080, aac, 13.0 s. Full decode: no errors. Loudness -15.8 LUFS, true peak -1.4 dBFS.
- `tools/qc_sweep.py`: 5 flags. Two are the designed camera moves (f153-174 push-in, f298-316 pull-back, smoothstep); one is the end hold (f338-389, the pulled-back shot and end line). The other two flag lines were not itemised separately in the output I read; unexplained.

## Stills opened

| Frame | What I saw |
| --- | --- |
| 60 | four roles in a line-up, faces with eyes, brows, nose and a small mouth; caps and hard hat sit above the brows, none covering them; mouths are small ovals, only slightly open |
| 118 | mouths on all four are thin lines (closed) in the pause after "this."; some brows lowered |
| 200 | student close-up, mouth a closed line at this exact frame; face texture edges are stair-stepped at this size |
| 196-217 (mouth crops, every 3rd frame) | the mouth runs open, shut, open, teeth-showing and shut: the shapes change with time, matching a spoken line |
| 330 | street scale (~14 m): four figures about 300 px high, faces still read as eyes and mouth, mouths not legible; the end line is shown |

## Not checked

- Frame 20 and the sweep frames (13) were not opened one by one; the sweep table is not filled.
- Mouth against the audio was not heard: no watch with sound. Sync of the mouth to the voice is only inferred from the cue data.
- Side views, other eight roles, and darker skin than the student were not viewed.
- At the line-up distance the mouth is small; the difference between shapes is subtle.

## Verdict

Revise (author-only; no score above 2 on Verification or Revision). The face works on four roles and in close-up. Fix before calling it done: open and describe the sweep frames, watch with sound, and consider a larger face texture (stair-stepped at close-up).
