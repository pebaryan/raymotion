# talking-face-demo — authoring brief

> Status: `draft` (built; see docs/talking-face-demo-qc.md)

| | |
| --- | --- |
| Composition name | `talking-face-demo` (`examples/scripts/talking_face_demo.as`) |
| Story mode | utility (a feature demo reel for the speaking-character work after 0.16) |
| Owner / agent | pebaryan / Claude |
| Status | `draft` |
| Runtime target | 14 s (420 frames) |
| Platform / aspect | 1920x1080, 30 fps, presentation |
| Voice | the committed Qwen3-TTS clone lines `assets/vo/parallella/01-hook.wav` (3.3 s) and `02-machine.wav` (7.2 s); not re-generated |
| Audience | a raymotion author who has a voice-over and wants a character to say it. After watching they can say: "give the face the word timings and the mouth follows the words" |
| Source material | `assets/vo/parallella/words.json` (Whisper forced alignment of those two lines), `lines.json` for the text. The reel reads `words.snapped.json`, written by `tools/snap_words.py`: the aligner puts the first word at 0.0 even when the clip starts with silence (line 2 has 0.19 s) and glues words over pauses, so the tool moves the first start and last end to the audio and opens pauses of 120 ms or more where the audio is quiet (-35 dBFS) |

## 1b. Mode contract

| | |
| --- | --- |
| Mode | utility |
| Goal | be legible in context: show what `rig::visemes(words)` changes against the old even spread |
| Proof object | one line of speech played on two identical puppets, plus a word track and a mouth-shape strip with a playhead |
| Required evidence | the real word times and the real cues, read from the engine at draw time |
| Text | one kicker and two labels; the spoken words appear only as the word track |
| House grammar | brand/utility, as `planet-descent-demo` |
| Packaging | end card with the call; thumbnail frame chosen below |

## 1c. Reel / feed cut

`n/a`: a 16:9 presentation reel.

## 1. One sentence

> This is a film about **a talking puppet** that makes the viewer **see** **that the mouth now
> follows the words** by **playing the same voice-over on two identical faces, one spread
> evenly over the line and one timed to each word, above the word track and the shape cues that
> drive them.**

## 2. One-line argument

> Timed to each word, the mouth opens on the words and shuts in the pauses; spread evenly, it
> never rests.

## 3. Chapters

| # | Time (s) | Chapter | On-screen text | Visual action | Proof object | Sound cue |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | `0:00–0:05` | One line | "Same voice, two faces" | Both puppets say line 1 (voice from 1.0 s); the word track and two cue strips fill in word by word; the labels arrive at the first pause | Word track over two cue strips, playhead | VO line 1 |
| 2 | `0:05–0:13` | A longer line | none (labels stay) | Both puppets say line 2; the strips scroll with the playhead centred | Same tracks | VO line 2 |
| 3 | `0:13–0:14` | End card | the descriptor key and call | The call as text | none | resolve |

### 3b. Reveal map

The two puppets are on screen together from the first unit; what is staged is the strip.

| Scene | Unit | Spoken anchor | Visual start | Lands at word | Hold |
| --- | --- | --- | --- | --- | --- |
| 1 | kicker "SAME VOICE, TWO FACES" | before the voice | 0.0 s | — | 1.0 s |
| 1 | the two puppets, idle | — | 0.3 s | — | until the voice |
| 1 | word track | "A" | 0.8 s | 1.1 s (voice starts at 1.0 s) | to the end of line 1 |
| 1 | the two cue strips | "ninety-nine" | 1.1 s | 1.4 s | to the end of line 1 |
| 1 | left label "SPREAD OVER THE LINE", right label "TIMED TO EACH WORD" | the first pause (after "this.") | 4.0 s | 4.3 s | 1.0 s |
| 2 | line 2 over the same layout | "It's" | 5.3 s | 5.6 s | to 12.8 s |
| 3 | end card | after "all." | 13.0 s | 13.2 s | to the end |

## 4. Script

| # | Spoken text | Caption text | Voice seconds | Notes |
| --- | --- | --- | --- | --- |
| 1 | A ninety-nine dollar board from twenty twelve wrote this. | none (the word track is the caption) | 3.31 | the existing Qwen clone, volume 1.0 |
| 2 | It's a Parallella. One chip with sixteen cores, each holding thirty-two kilobytes. Half a megabyte in all. | none (word track) | 7.17 | |

Cue map: line 1 starts at frame 30 (1.0 s); line 2 starts at frame 160 (5.33 s). Word times
come from `words.json`; nothing is typed in the script file.

## 5. Sources and claims

| Claim / number | Value used | Source | On-screen? | Exact or illustrative? |
| --- | --- | --- | --- | --- |
| the spoken sentences | as above | `docs/parallella-brief.md` source ledger; the words are spoken, not claims the reel adds | words in the track | exact |
| word times | from `words.snapped.json` | Whisper-large-v3 forced alignment (`align_words.py`), first start, last end and pauses corrected from the audio by `tools/snap_words.py` | track | within about 50 ms by ear-and-envelope, not measured against a hand label |
| mouth shapes | letters to shapes | `rig::visemes(words)`: an approximation from spelling, not from audio | strip | illustrative of the method; labelled "from spelling" |

## 6. Visual system

| Element | Decision |
| --- | --- |
| Palette | background `0x11131b`; panels `0x202632`; text `0xf2f4ff`; secondary `0xb4bfcc`; amber `0xffd27a` = the playhead and the call; a dim bar = the rest shape (X); the other shapes carry one colour each (A teal, B blue, C green, D amber, E orange, F pink, G pale yellow, H lilac) |
| Type | kicker 22 px caps; labels 28 px bold; word track 26 px; call 34 px mono |
| Margins | 64 px |
| HUD | none beyond the strip |
| Motion grammar | 9-frame fades; the playhead is a pure function of the frame |
| Motif | the cue strip |
| Text performance | no captions; the words of the track light up as spoken |

### 6b. Metaphor map

| Claim | Visual metaphor | Mapping | Animated change |
| --- | --- | --- | --- |
| the mouth follows the words | a word track above a shape track | x = time; one box per word; one box per cue, coloured by shape | the playhead sweeps; the puppet's mouth is the cue under it |

## 7. Audio plan

| Element | Decision |
| --- | --- |
| Voice | the two WAVs, volume 1.0 |
| Score | none (a sound bed would hide the mouth sync) |
| Ducking / SFX | none |
| Silence | before the voice (0–1 s) and after the end card text |
| Loudness target | whatever the committed clips carry; peak recorded in QC |

## 7b. Scenario coherence

n/a: no numeric claim of its own.

## 8. Asset plan

| Asset | Where | Fallback if missing |
| --- | --- | --- |
| voice | `assets/vo/parallella/*.wav` (committed) | the script fails clearly |
| words | `assets/vo/parallella/words.json` (committed) | the script fails clearly |
| puppet | procedural (`toon` preset) | none needed |

## 9. Cue map

| Frame | Picture event | Sound event | Source of truth |
| --- | --- | --- | --- |
| 30 | puppets mouth moves | line 1 starts | `media::audio` frame |
| 160 | line 2 | line 2 starts | `media::audio` frame |

## 10. Still frames to review

| Frame | What must be true |
| --- | --- |
| 20 | both puppets at rest, no strip yet |
| 60 | mid "ninety-nine": the right mouth is open on the word, the left is on another shape |
| 118 | the pause after "this.": the right mouth is shut, the left is not |
| 200 | inside line 2 on a plosive ("Parallella", "sixteen"): shapes match the strip |
| 330 | the strip scrolled, playhead centred |
| 400 | the end card |

Thumbnail candidate: frame 118 (the pause: one face shut, one still moving).

## 11. Acceptance checks

- [ ] Muted, the left face never rests and the right face shuts in the pauses.
- [ ] Mouth on screen matches the strip at the playhead at every reviewed frame.
- [ ] The words in the track are the words in `lines.json`.
- [ ] Executable newer than the last source edit; final render rebuilt after the last change.
- [ ] ffprobe, full decode, loudness/true peak, `tools/qc_sweep.py`.

## 12. Risks / non-goals

- **Risk:** the shapes come from spelling, so "ough" and numbers are approximate; the reel
  says so.
- **Risk:** the toon puppet's mouth is small at 1080p; the puppets are drawn large (about 640 px high).
- **Non-goal:** audio-driven phoneme detection, a 3D face, gestures.

## 13. Approval

| Gate | Reviewer | Date | Result |
| --- | --- | --- | --- |
| Brief | author only so far | 2026-12-16 | draft |
