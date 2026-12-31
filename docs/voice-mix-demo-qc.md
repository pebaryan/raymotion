# voice-mix-demo — QC review

Reviewed 2026-12-22 by Claude, the author. **Author-only:** Verification, Spec-to-screen and Revision cannot
score above 2, and this is not release-ready until the owner has watched and heard it. No "user approved" claim.

## File

`out/voice-mix-demo.mp4`: H.264 1920x1080, 828 frames, 27.60 s, AAC. Full decode clean. `audiocheck`: 0 issues.

| Part (measured on the MP4 with ffmpeg `ebur128`) | Integrated | Peak |
| --- | --- | --- |
| whole film | -16.4 LUFS | -1.5 dBFS |
| chapter 1, summed (0.6-9.0 s) | -16.2 LUFS | -1.8 dBFS |
| chapter 2, ducked and mastered (9.6-18.0 s) | -13.9 LUFS | -1.5 dBFS |

## Gate 2c sweep (`out/qc/voice-mix-demo-sweep`)

| Flag | Reason |
| --- | --- |
| flat frames f0-7, f270-277 | designed: each mix chapter fades its title in |
| flat frames f750-769 | designed: the end card fades in line by line |
| pops f270, f540, f750 | designed hard cuts between chapters |
| freeze f541-749 | designed: the report adds one small line at a time, below the threshold, then holds |
| freeze f751-827 | designed: the end card holds |

| Frame (s) | What it shows |
| --- | --- |
| 0 | chapter 1 title, "no ducking, no loudness target"; tracks fading in |
| 1-8 | playhead crossing voice and music; the music stays at full height under the voice; -16.3 LUFS, -1.9 dBTP |
| 9 | chapter 2 title and settings; tracks fading in, the dip already visible |
| 10 | playhead in the music before the voice starts, still full height |
| 11-17 | music held low while the voice plays; -14.0 LUFS, -1.6 dBTP |
| 18 | three clip bars, red where each file is cut off |
| 19 | command name, no report lines yet |
| 20 | two report lines: true peak, overlap |
| 21 | four lines, the fourth fading in |
| 22 | five lines |
| 23-24 | all six lines |
| 25 | end card, first line |
| 26-27 | end card complete |

The frames at 0 s, 18 s and 24 s were opened first, then the rest, all from the final render.

## Sync note

Each mix chapter shows its title and tracks first and starts the sound at 0.6 s, with the playhead. The
playhead position is computed from the same offset. Sync was checked from that code and the stills, not by ear.

## Fixed during review

- The plain sum clipped (0.0 dBTP): voice and music group gains of 0.7 and 0.9.
- 9.6 s of silence under chapters 3-4: a quiet chord bed.
- Chapter 1 still said "no mix settings" after those gains went in: it now names what is absent.
- The third clip bar ran off the frame, so a 3.4 s loss was drawn as about 1 s: the time scale now holds the
  cut-off part of every file.

## Open

- The waveforms are drawn before mastering gain, so chapter 2's tracks do not grow with its loudness. The brief
  says this; the screen does not.
- The two chapters differ in loudness as well as in ducking, so by ear the comparison shows both at once.
- Not watched in motion with sound by anyone. Whether the ducking sounds natural was not judged.
