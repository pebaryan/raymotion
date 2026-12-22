# hair-styles-demo — QC review

| | |
| --- | --- |
| Composition | `examples/scripts/hair_styles_demo.as`, brief `docs/hair-styles-demo-brief.md` |
| Mode | utility; review stage: final render, author-only |
| Final | `out/hair-styles-demo.mp4` (not committed), 1920x1080, 30 fps, 360 frames, 12.00 s, h264, silent |
| Executable | `raymotion_script.exe` built after the last engine edit (sheen colour, bob streak); render followed the last script edit |

## Checks run

- ffprobe and full decode: clean. No audio stream (silent by design).
- `tools/qc_sweep.py`: 1 flag, f315-316, change 6.4: the end card fade-in (designed). Sweep frames not opened one by one.
- `script_rendering`: the 9 failures are exactly the 9 untracked scratch scripts without a header line; `talking_humans_demo.as` and `hair_styles_demo.as` pass. `human3d`, `rig`, `rig_render` pass.

## Stills opened

| Frame | What I saw |
| --- | --- |
| 40 | six styles front; strands flow from a parting, crescent of light on the crown; bangs break the hairline (earlier version, before the strand rework, was judged "still bad" by the owner) |
| 100 | turned about 55 degrees: fringe, bun and sheen stay on the skull; bob's side lock reads as a flat blob over the ear; ponytail's tail barely shows |
| 230 | six colours: sheen visible on chestnut, ink black, copper, blond and silver; teal spiky has none (spiky has no streak) |
| 330 | end card over the dimmed heads |

## Open defects

- Ponytail and long hair hang at the back, so little shows from the front.
- Bob's side lock is a flat blob in the turned view; spiky cones are still large and have no sheen.
- Frame 40 was seen before moving the panels down 100 px; the final layout was looked at on frames 100 and 230 only. Frame 20 and the sweep frames not opened.
- Not seen in motion at speed; the reel was not watched.

## Verdict

Revise (author-only). The head of hair now reads as layered hair at four turn angles and six colours; the defects above remain.
