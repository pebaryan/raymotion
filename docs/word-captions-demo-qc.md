# word-captions-demo — QC review

Reviewed 2026-12-22 by Claude, the author. **Author-only:** Verification, Spec-to-screen and Revision cannot
score above 2, and this is not release-ready until the owner has watched it. No "user approved" claim.

## File

`out/word-captions-demo.mp4` with `out/word-captions-demo.srt` (5 cues): H.264 1920x1080, 620 frames,
20.67 s, AAC. Full decode clean. -15.5 LUFS integrated, peak -1.5 dBFS. `audiocheck`: 0 issues.

## Gate 2c sweep (`out/qc/word-captions-demo-sweep`)

| Flag | Reason |
| --- | --- |
| flat frames f0-12 | designed: the title fades in |
| flat frames f548-556 | designed: the end card starts empty |
| pop f276 | designed hard cut to chapter 2 |
| freezes f296-415, f424-537, f549-619 | designed: chapter 2 changes by one word at a time, below the threshold; the card holds |

| Frame (s) | What it shows |
| --- | --- |
| 0 | title only, fading in |
| 1 | waveform and both rows; only the measured row has lit "It's" |
| 2 | both at "Parallella."; markers apart, 0.62 s |
| 3 | both at "with"; 0.20 s |
| 4 | both at "cores,"; 0.51 s |
| 5 | rows differ: guess "holding", measured "thirty-two"; 0.58 s |
| 6 | both at "kilobytes."; 0.71 s |
| 7 | rows differ: guess "a", measured "megabyte"; 0.30 s |
| 8 | both at "all."; 0.23 s |
| 9 | chapter 2, before the first cue |
| 10-13 | cue 1 lighting word by word, its SRT block listed |
| 14-17 | cue 2 lighting word by word, two SRT blocks |
| 18 | end card, first line |
| 19-20 | end card complete |

Frames 0, 2 and 4 were opened from the first render; chapter 1 did not change after it. Frames 10, 13 and 16
likewise show cue states read from the second render, which differs only by a removed unused variable.

## Fixed during review

- The end silence was longer than `audiocheck`'s own 3 s limit: shortened.
- Chapter 2 forced one-line cues, which left "for every word." alone: now the default two lines.

## Open

- The rows often show the same word: a 0.2 s error is inside one word. The markers and the number carry it then.
- Not watched in motion with sound by anyone. Highlight timing was not judged by ear.
