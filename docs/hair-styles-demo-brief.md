# hair-styles-demo — authoring brief

> Status: `draft`

| | |
| --- | --- |
| Composition name | `hair-styles-demo` (`examples/scripts/hair_styles_demo.as`) |
| Story mode | utility (feature demo for the polished rig hair parts, commit `25d3c1d`) |
| Owner / agent | pebaryan / Claude |
| Runtime target | 12 s (360 frames), 1920x1080, 30 fps, silent |
| Audience | an author choosing a `hair` part for a rig character; after watching they can say "six styles, they hold up turned, and the sheen follows the hair colour" |

## 1b. Mode contract

| | |
| --- | --- |
| Mode | utility |
| Goal | show the hair parts at head size, front and turned, and in six colours |
| Proof object | six identical puppets differing only in `hair` (then only in `hairColor`), each labelled with its descriptor value |
| Required evidence | the real parts rendered by `rig::draw`; labels are the strings passed in |
| Text | kicker, six part names, six colour names, end line |
| Packaging | n/a |

## 1c. Reel / feed cut

`n/a`.

## 1. One sentence

> This is a film about **the rig hair parts** that makes the viewer **see** **that each style
> holds up from the front and turned, and that the lit strands follow any colour** by **turning
> six identical puppets that differ only in `hair`, then recolouring them.**

## 2. One-line argument

> Change one descriptor key and the whole head of hair changes; the sheen comes with it.

## 3. Chapters

| # | Time | Chapter | Text | Visual | Proof object |
| --- | --- | --- | --- | --- | --- |
| 1 | 0–5 s | Six styles | kicker, part names | row of six, slow turn front to 3/4 and back | six heads |
| 2 | 5–10 s | Six colours | colour names | the same heads recolour | same heads |
| 3 | 10–12 s | End | `"hair": "hair.bun"` | text | none |

### 3b. Reveal map

| Unit | Anchor | Start | Hold |
| --- | --- | --- | --- |
| kicker | none (silent) | 0.0 s | to 5 s |
| heads + part names | after kicker | 0.3 s | to 5 s |
| recolour + colour names | beat at 5.0 s | 5.3 s | to 10 s |
| end line | 10.0 s | 10.3 s | end |

## 4. Script

Silent; no voice. Text-only cue map above.

## 5. Sources and claims

No numeric or historical claims.

## 6. Visual system

Background `0x20242c`, panel `0x2a303c`, text `0xf2f4ff`, secondary `0xb4bfcc`, amber `0xffd27a`. 64 px margin. Turn is a pure function of frame.

## 7. Audio plan

None.

## 8. Asset plan

Procedural toon puppets only.

## 9. Cue map

n/a (silent).

## 10. Still frames to review

| Frame | Must be true |
| --- | --- |
| 40 | six styles front, names under them |
| 100 | turned ~55 degrees: no part floats off the skull |
| 230 | six colours, sheen visible on each |
| 330 | end line |

Thumbnail candidate: frame 40.

## 11. Acceptance checks

- [ ] No fringe or bun detached from the head at any turn angle.
- [ ] Sheen streak legible on the lightest and darkest colours.
- [ ] ffprobe, decode, `tools/qc_sweep.py`.

## 12. Risks

Dark hair sheen may read grey; light hair sheen may vanish. Non-goal: 3D heads, hair motion.

## 13. Approval

| Gate | Reviewer | Date | Result |
| --- | --- | --- | --- |
| Brief | author only | 2026-12-19 | draft |
