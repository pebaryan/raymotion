# paper-world-demo — QC review

Status: **author-only review** (Claude), 2026-12-21. Not owner-approved and not release-ready: nobody has
watched it in real time, muted or with sound. Under AGENTS.md an author-only review cannot score
Verification, Spec-to-screen or Revision above 2.

| | |
| --- | --- |
| Composition | `paper-world-demo` (`examples/scripts/paper_world_demo.as`) |
| Build | engine at `73f56ff` |
| Story mode | `utility` |
| Artifacts | brief, this review, `out/paper-world-demo.mp4`, thumbnail `out/paper-world-demo-thumb.png`, sweep `out/qc/paper-world-demo-sweep/` |

## 1. Conceit

Brief: a world made of paper that shows the same cut-paper material works from a tabletop stage up to a
planet. Restated from the frames: stage, hills and town are built of paper; a wood and a planet turn into it.

## 2. Gates

| Gate | Result | Evidence |
| --- | --- | --- |
| 0 Brief | conditional | written before the script; not reviewed by the owner |
| 1 Script and cue map | pass | card texts and cue map in the brief |
| 2 Stills | pass | 34 sweep frames, below |
| 2b Reveal and sync | conditional | no voice; events checked against the code (bells 165/630/795, ticks 219-309); not heard |
| 2c Picture integrity | pass | sweep table and flags, below |
| 3 Draft (muted + sound) | **not done** | the author can read frames only |
| 4 Technical | pass | section 7 |
| 5 Authored test | conditional | thumbnail is weak (see §8) |
| 6 Craft | conditional | known picture weaknesses, §8 |
| 7 Packaging (utility) | pass | end card, logo, repo line |

## 3. Scores (author-only)

Authoredness 22/36: conceit 2, script 2, evidence 2, timing 2, sound 1, visual system 2, differentiation 3,
provenance 2, pipeline 2, verification 2, memorability 1, specificity 1.

Craft 13/18: scenario coherence 3 (no numeric claim), information design 2, pacing 2, mode grammar 2,
spec-to-screen 2, revision 2.

No critical fail found in the frames. Sound is scored 1 because nobody has listened to it.

## 4. Sweep (final MP4)

| Flag | Cause | Fixed / why it stays |
| --- | --- | --- |
| pops f180, f360, f540, f750 | chapter cuts | designed hard cuts |
| pop f309 | 8th sheet and the 22 pines arrive | designed; gauge changes with it |
| pop f630 | forest look switches on | designed |
| pop f908-914 | end card arrives | designed |
| freeze f916-1019 | end card hold | designed |
| flat, shake | none | |

| t (s) | What is in the frame | As planned? |
| --- | --- | --- |
| 0 | stage flat on the table, walls low, card fading in | yes (starts at 12% open, not closed) |
| 1 | walls standing, flats still down, gauge 27% fading in | yes |
| 2 | front hills and pines up, gauge 49% | yes |
| 3 | mountains up, two clouds on stems, 73% | yes |
| 4 | sky and sun rising, 92% | yes |
| 5 | stage fully open, 100% | yes |
| 6 | base sheet with two white pads, sea, sun, clouds | yes; the top sheet is white at every count |
| 7 | 3 sheets | yes |
| 8 | 4 sheets | yes |
| 9 | 6 sheets | yes |
| 10 | 8 sheets and pines | yes |
| 11 | 8 sheets, camera further round; a cloud crosses the sun | yes |
| 12 | town, card fading in, two dolls | yes |
| 13 | town, three dolls on the streets | yes |
| 14 | town, orbit continuing, three dolls | yes |
| 15 | town head on | yes |
| 16 | town, two dolls in the front street | yes |
| 17 | town, card starting to leave, dolls moved | yes |
| 18 | wood, plain, a spruce in the near left-centre | acceptable |
| 19 | plain, gauge "off" arriving | yes |
| 20 | plain, camera above the near trees | yes |
| 21 | look on: cut leaves, grain, warm paper sky | yes |
| 22 | look on, wider; spruces show a blue cast | yes, with the note |
| 23 | look on, rising over the wood | yes |
| 24 | look on, stepped sky bands, flat ground tones | yes |
| 25 | planet, plain, card fading in | yes |
| 26 | plain, gauge "off", altitude 6.1 km, illustrative label | yes |
| 27 | look on: flat sheets on the ground, 3.8 km; dark arc in the sky | yes, with the note |
| 28 | look on, 3.1 km | yes |
| 29 | look on, 3.0 km | yes |
| 30 | scrim and title | yes |
| 31 | first call line, second fading in | yes |
| 32 | three call lines, logo | yes |
| 33 | complete end card with repo line | yes |

Effects off vs on (mean grey difference between consecutive MP4 frames):

| Effect | Switch frame | At the switch | Nearby motion | Live? |
| --- | --- | --- | --- | --- |
| forest paper look | 629-630 | 17.7 | 4.7 (700-701) | yes |
| planet paper look | 794-795 | 15.6 | 6.4 (810-811) | yes |

Camera clearance: no per-frame log. The planet path holds at least 1000 m over the ground by code; the other
cameras showed no intersection in the sweep frames.

## 5. Who approved what

Nobody has approved the film. The owner answered "yes" to making it.

## 7. Technical evidence

| Check | Actual |
| --- | --- |
| Size, rate, frames | 1920x1080, 30 fps, 1020 frames, 34.000 s, h264 + aac |
| Full decode | 0 errors |
| Loudness | -14.6 LUFS integrated, true peak -4.5 dBFS |
| Freshness | exe built after the last engine edit; MP4 rendered after the last script edit |
| Determinism | frames outside the edited forest chapter were identical between two renders (18 s and 26 s differ by encoder noise, 46 and 44 dB) |
| Clean folder | a copy of the script renders a still from another directory |

## 8. Weakest points

1. **Memorability / thumbnail (1):** the town frame reads as a town, not as "table to planet".
2. **Specificity (1):** a capability reel; the captions would survive a change of subject.
3. **Sound (1):** a plain pad and bells, unheard.
4. Picture notes for the owner's watch: blue cast on spruces with the look on; a stepped dark arc in the
   planet sky; the grain is fixed to the screen; the flattening may shimmer in motion.

## 9. Decision

**Revise or approve after the owner watches the MP4.** Not a release.

## 11. Re-review after the owner's note (2026-12-21)

The owner watched the reel and wrote: "there is still polygon drawing overlap on the window". The author's frame review
(Gate 2c above) had passed those frames: it was done on 800 px copies, too small to show the speckles.

Cause: each paper building's glue tab folded flat against the inside of the front wall, 1.2 mm behind it, and z-fought
through the windows at that edge. Fix: the tab is gone (`src/engine/paper_world.cpp`); it was never visible on a closed
house. Checked after the re-render: a 3x crop at frame 450 and the town at frames 375, 420, 480 and 535.
