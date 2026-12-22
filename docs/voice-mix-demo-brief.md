# voice-mix-demo — authoring brief

> Status: `draft` 2026-12-22. The 0.17 demo reel for ducking, loudness and `audiocheck`. The owner approved
> the 0.17 plan on 2026-12-22 ("yes"); this brief is Claude's and has not been reviewed by the owner.

| | |
| --- | --- |
| Composition | `voice-mix-demo` (`examples/scripts/voice_mix_demo.cpp`) |
| Story mode | `utility`: a capability demo |
| Platform | 1920x1080, 30 fps, about 28 s |
| Voice | `06-bridge.wav`, `07-arm.wav` over a generated chord bed |
| Audience | people who make films with raymotion. Afterwards: "two settings duck the music and set the loudness, and audiocheck finds broken voice lines" |

**One sentence.** A film about the soundtrack that makes the viewer hear music get out of the voice's way by
playing the same two lines summed, then ducked and mastered.

**Argument.** `duckDb` and `loudness` make the voice clear and the level right.

| # | Chapter | On screen | Proof object | Sound |
| --- | --- | --- | --- | --- |
| 1 | Summed | voice and music waveforms, playhead; measured LUFS and true peak | the music waveform at full height under the voice | the plain sum, with group gains 0.7 / 0.9 so that it does not clip |
| 2 | Ducked, -14 LUFS | the same tracks; the music waveform dips; new LUFS and peak | the dip, and the two numbers | the same clips through `Comp::mix` |
| 3 | audiocheck | a time line with three deliberately broken voice lines, then the report | `checkAudio`'s own output for that time line | the chord bed, quietly |
| 4 | End | the settings and the command | packaging | the chord bed fades out |

**Reveal.** Each chapter: title, then tracks, then sound 0.6 s later. Report lines one at a time.

**Claims.** Every number is computed by the engine from the audio being played. The waveforms in chapter 2
show the music before mastering gain. The broken time line in chapter 3 is built to be broken and is labelled so.

**Visual.** As `word-captions-demo`: teal = voice, violet `#9d8cff` = music, red `#ff6b6b` = fault.
**Audio.** Chapter 1 has no ducking or loudness target on purpose, only headroom gains; chapter 2 targets -14 LUFS, -1.5 dBTP.

**Stills to review.** Two per chapter. Thumbnail: the dip in chapter 2.

**Acceptance.** The dip is visible muted and audible with sound. Gate 2c sweep on the final MP4 with every
flag explained. ffprobe, full decode, loudness of each chapter logged.
