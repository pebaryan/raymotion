# talking-humans-demo — authoring brief

> Status: `draft`

| | |
| --- | --- |
| Composition name | `talking-humans-demo` (`examples/scripts/talking_humans_demo.as`) |
| Story mode | utility (feature demo for the speaking `human3d` heads, after `talking-face-demo`) |
| Owner / agent | pebaryan / Claude |
| Runtime target | 13 s (390 frames), 1920x1080, 30 fps |
| Voice | committed Qwen clone lines `assets/vo/parallella/01-hook.wav`, `02-machine.wav`; words from `words.snapped.json` |
| Audience | an author who wants city-scale humans to talk; after watching they can say "a human prefab takes `speechWords` and its 3D head speaks" |

## 1b. Mode contract

| | |
| --- | --- |
| Mode | utility |
| Goal | show that the painted face holds up on four roles, in close-up, and at distance |
| Proof object | four different `human3d` roles saying one line, then one in close-up, then pulled back to street scale |
| Required evidence | the mouths move with the words on every role; the face is legible close and honest (small) far |
| Text | one kicker, role names, one end line |
| Packaging | n/a, a presentation clip |

## 1c. Reel / feed cut

`n/a`.

## 1. One sentence

> This is a film about **city-scale people that talk** that makes the viewer **see** **the
> face hold on several roles and at several distances** by **running one voice-over through
> four roles, pushing into one, and pulling back to street scale.**

## 2. One-line argument

> The same `speechWords` key makes any human prefab speak; the face is a texture on the head,
> so it costs nothing extra at distance.

## 3. Chapters

| # | Time | Chapter | Text | Visual | Proof object | Sound |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | 0–5 s | Four roles | kicker "FOUR ROLES, ONE VOICE", role names | line-up, all say line 1 | four faces | VO 1 |
| 2 | 5–10 s | Close | none | push in on the student, line 2 | the mouth shapes | VO 2 |
| 3 | 10–12 s | Street scale | end line | pull back to ~14 m | the face at distance | none |

### 3b. Reveal map

| Scene | Unit | Anchor | Start | Hold |
| --- | --- | --- | --- | --- |
| 1 | kicker | before voice | 0.0 s | to 5 s |
| 1 | role names | "A" | 0.8 s (lead 0.2 s) | to 5 s |
| 2 | push-in | "It's" | 5.0 s | to 9.5 s |
| 3 | pull-back + end line | after "all." | 10.0 s | end |

## 4. Script

Same two lines as `talking-face-demo` (3.31 s and 7.17 s). Line 1 at 1.0 s, line 2 at 5.33 s.
No captions; the voice is the content.

## 5. Sources and claims

No numeric claims. Mouth shapes come from spelling (`rig::visemes(words)`), not audio; the end line says so.

## 6. Visual system

Background `0x20242c`; text `0xf2f4ff`, secondary `0xb4bfcc`, amber `0xffd27a`. Camera is a pure
function of frame, smoothstep between three framings. 64 px margin.

## 7. Audio plan

Voice only, volume 1.0, no score.

## 8. Asset plan

Voice and words committed. Humans procedural.

## 9. Cue map

| Frame | Picture | Sound |
| --- | --- | --- |
| 30 | mouths start | line 1 |
| 160 | mouths start | line 2 |

## 10. Still frames to review

| Frame | Must be true |
| --- | --- |
| 20 | four faces at rest, kicker up |
| 60 | open mouths on a word |
| 118 | closed mouths in the pause |
| 200 | close-up on a plosive |
| 330 | street scale, figures readable as people |

Thumbnail candidate: frame 200.

## 11. Acceptance checks

- [ ] Every role's face legible at frame 60 (eyes, brows, mouth) and not covered by hair or cap.
- [ ] Mouth at 118 closed on all roles.
- [ ] Executable newer than the last edit; ffprobe, decode, loudness, `tools/qc_sweep.py`.

## 12. Risks

- Hair/caps may cover brows on some roles. Skin tones on the face texture unchecked.
- Non-goal: gestures, side views, audio-driven shapes.

## 13. Approval

| Gate | Reviewer | Date | Result |
| --- | --- | --- | --- |
| Brief | author only | 2026-12-17 | draft |
