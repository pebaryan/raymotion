# word-captions-demo — authoring brief

> Status: `draft` 2026-12-22. The 0.17 demo reel for captions from word times (every release gets one
> short reel per headline feature). The owner approved the 0.17 plan on 2026-12-22 ("yes"); this brief
> is Claude's and has not been reviewed by the owner.

| | |
| --- | --- |
| Composition | `word-captions-demo` (`examples/scripts/word_captions_demo.cpp`) |
| Story mode | `utility`: a capability demo |
| Platform | 1920x1080, 30 fps, about 22 s |
| Voice | the cloned Parallella lines `02-machine.wav`, `03-problem.wav` with `words.snapped.json` |
| Audience | people who make films with raymotion. Afterwards: "captions built from word times light each word when it is said" |

**One sentence.** A film about caption timing that makes the viewer see guessed timing drift from the
voice by showing both under the same waveform.

**Argument.** Timing guessed from letter counts drifts; measured word times do not.

| # | Chapter | On screen | Proof object | Sound |
| --- | --- | --- | --- | --- |
| 1 | Guess against measurement | waveform of the clip; the sentence lit twice, by each rule; the guess's error in seconds for the word being said | the two highlights and markers over the real waveform | voice |
| 2 | Cues from words | the next line captioned (karaoke) while the `.srt` text fills in | the generated SRT, the burned-in cue | voice |
| 3 | End | `sub::fromWords`, `tools/align_words.py` | packaging | silence |

**Reveal.** Chapter 1: title at 0.3 s, waveform 0.5 s, rows 0.7 s, voice 1.2 s. Chapter 2 cuts after the
line ends plus 0.8 s; each SRT block appears when its cue starts. End card one line at a time.

**Claims.** The guessed times reproduce the rule in `sub::draw` for a cue without word times, over the same
first-to-last-word span. The errors shown are computed from that and `words.snapped.json`, which is itself
a speech recogniser's measurement, snapped to the audio. Spoken text is sample speech from another film.

**Visual.** Background `#11131b`, ink `#f2f4ff`, amber `#ffd27a` = guessed, teal `#3ad6c5` = measured.
Title 52, words 44, notes 30. Margins 80 px. Hard cuts. **Audio.** Voice only, true peak <= -1 dBTP.

**Stills to review.** One per second of chapter 1, two in chapter 2, the end card. Thumbnail: mid chapter 1.

**Acceptance.** Muted, the two highlights visibly differ. `audiocheck` reports no issues. Gate 2c sweep on
the final MP4 with every flag explained. ffprobe, full decode, loudness logged.

**Non-goals.** Not a measure of how wrong guessing is in general: one clip.
