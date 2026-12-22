# gesture-hair-demo — authoring brief

> Status: `draft` 2026-12-22. The 0.16 demo reel for talking gestures and swept-volume hair (every release
> gets one short reel per headline feature). The owner asked for the two features on 2026-12-22 ("yes,
> gesture and hair with volume meshes variation"); the brief is Claude's and not reviewed by the owner.

| | |
| --- | --- |
| Composition name | `gesture-hair-demo` (`examples/scripts/gesture_hair_demo.as`) |
| Story mode | `utility`: a capability demo, no claims about the real world |
| Owner / agent | pebaryan / Claude |
| Status | `draft` |
| Runtime target | 29 s (870 frames) |
| Platform / aspect | 1920x1080, 30 fps |
| Voice | the two Parallella lines already cloned (`assets/vo/parallella/01-hook.wav`, `02-machine.wav`) with their word timings (`words.snapped.json`): real speech for the gestures to follow |
| Audience | people who make films with raymotion. Afterwards they can say: "a `talk` clip gestures with my voice-over, and hair is a part key with real volume" |
| Source material | the engine and the voice files |

## 1b. Mode contract

| | |
| --- | --- |
| Mode | `utility` |
| Goal | be legible in context |
| Proof object | talk: the track of chosen gestures lighting as the speaker makes them; hair: eight identical puppets that differ in one key, shaking their heads; 3D: the same hair turning |
| Required evidence | the track is read from `rig::gestures` with the same words and seed as the clip |
| Text | one card per chapter, the key or call on screen |
| Packaging | end card with the calls and repo line |

## 1c. Reel / feed cut

n/a: 16:9 only.

## 1. One sentence

> This is a film about **characters that move as they talk** that makes the viewer **see the voice-over
> drive the hands and the head drive the hair** by **showing the gesture track beside the speaker, then
> shaking eight heads of hair.**

## 2. One-line argument

> Gestures come from the words, and hair has volume and follows the head.

## 3. Chapters

| # | Time (s) | Chapter | On-screen text | Visual action | Proof object | Sound cue |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | 0-13 | Talk | `Hands follow the words`, `"name": "talk"` | one large puppet speaks two lines; spoken line and gesture track on the right | the gesture track with a playhead | voice |
| 2 | 13-21 | Hair | `Hair with volume`, `"hair": "hair.<name>"` | eight puppets appear, turn and shake their heads | the eight silhouettes; ends trail the turn | soft pad |
| 3 | 21-26 | 3D | `The same parts in 3D` | four characters in a lit scene, camera orbits, heads shake | the locks seen from front, side and back | soft pad |
| 4 | 26-29 | End | the two calls, repo line | scrim over the last frame | none (packaging) | pad resolves |

### 3b. Reveal map

| Scene | Unit | Anchor | Visual start (s) | Lands (s) | Hold to (s) |
| --- | --- | --- | --- | --- | --- |
| 1 | speaker | film start | 0.0 | 0.0 | 13.0 |
| 1 | title | before the first word | 0.2 | 0.5 | 12.7 |
| 1 | each gesture chip | its gesture's start | per `rig::gestures` | +0.2 | 12.7 |
| 2 | puppets, one at a time | cut | 13.0 + 0.1 i | +0.3 | 21.0 |
| 3 | title | cut | 21.2 | 21.5 | 25.8 |
| 4 | calls, repo | 26.0 | 26.2, 26.8, 27.4 | +0.3 | 29.0 |

## 4. Script

| # | Spoken text | Voice seconds | Notes |
| --- | --- | --- | --- |
| 1 | A ninety-nine dollar board from twenty twelve wrote this. | 3.05 | starts 1.0 s |
| 2 | It's a Parallella. One chip with sixteen cores, each holding thirty-two kilobytes. Half a megabyte in all. | 7.14 | starts 5.0 s |

## 5. Sources and claims

The spoken lines belong to the Parallella reel and are used here only as sample speech; the reel makes no
claim of its own about the board.

## 6. Visual system

Palette as `talking-face-demo`: background `#11131b`, ink `#f2f4ff`, amber `#ffd27a` for keys, teal
`#3ad6c5` for the active gesture. Titles 52, keys 30 mono, track 30. Margins 64 px. Hard cuts.
Motif: the same puppet throughout.

## 7. Audio plan

Voice in chapter 1. Synth pad from 13 s, resolving on the end card. True peak <= -1 dBTP.

## 7b. Scenario coherence

n/a.

## 8. Asset plan

Voice and words files are committed; everything else is procedural. Run from the repository folder.

## 9. Cue map

`rig::gestures` gives the gesture times; chapter cuts at frames 390, 630, 780.

## 10. Still frames to review

45, 120, 240, 330 (gestures and track agree), 450, 540 (hair), 660, 720 (3D), 850 (end card).
Thumbnail candidate: frame 540.

## 11. Acceptance checks

- [ ] Muted, hands visibly change with the track.
- [ ] No hand through the face, no hair detached from a head.
- [ ] `tools/qc_sweep.py` on the final MP4, every flag explained.
- [ ] ffprobe, full decode, loudness and true peak logged.

## 12. Risks / non-goals

- **Risks:** 2D depth sorting of locks against the face while turning.
- **Non-goals:** not a story.

## 13. Approval

| Gate | Reviewer | Date | Result |
| --- | --- | --- | --- |
| Brief | | | not reviewed by the owner |
| Final QC | | | |
