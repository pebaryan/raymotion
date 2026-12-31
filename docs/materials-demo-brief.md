# materials-demo — authoring brief

> Status: `draft` 2026-12-23. 0.18 demo reel 2 of 3. The owner asked for this step ("R8"); the brief is Claude's
> and not reviewed by the owner.

| | |
| --- | --- |
| Composition name | `materials-demo` (`examples/scripts/render_demos.cpp`) |
| Story mode | `utility`: a capability demo, no claims about the real world |
| Owner / agent | pebaryan / Claude |
| Runtime target | 23 s (690 frames) |
| Platform / aspect | 1920x1080, 30 fps |
| Voice | none |
| Audience | people who make films with raymotion. Afterwards they can say: "in Cinematic, roughness and metalness read true under image light, and there are occlusion and emissive maps" |
| Source material | the engine |

## 1b. Mode contract

| | |
| --- | --- |
| Goal | be legible in context |
| Proof object | two roughness ramps of spheres (red, gold) under one generated sky; a tiled block with and without its maps |
| Required evidence | same camera and light on both sides of each change |
| Text | title, the setting, its state |
| Packaging | end card |

## 1c. Reel / feed cut

n/a.

## 1. One sentence

> This is a film about **what surfaces are made of** that makes the viewer **see roughness and metal answer the
> sky** by **switching the quality under two ramps of spheres, then turning the sky**.

## 2. One-line argument

> Cinematic reflects the sky correctly at every roughness, and maps add shade and glow.

## 3. Chapters

| # | Time (s) | Chapter | On-screen text | Visual action | Proof object | Sound cue |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | 0-5 | Classic | `Ten spheres, rough to the right` | the ramps | Classic shading | pad |
| 2 | 5-10 | Cinematic | `quality = Cinematic` | cut | GGX highlights, smooth sky reflections | chord change |
| 3 | 10-15 | Turning sky | `environmentRotation` | the sky turns 120 degrees | reflections travel, rough balls stay soft | chord change |
| 4 | 15-20 | Maps | `occlusionMap, emissiveMap` off then on | cut at 17.5 s | grooves shade, inlay glows | chord change, pluck |
| 5 | 20-23 | End | settings, repo | scrim | packaging | resolve |

### 3b. Reveal map

| Scene | Unit | Anchor | Visual start | Lands | Hold to |
| --- | --- | --- | --- | --- | --- |
| 1-4 | title | cut | cut+6 | cut+15 | scene end |
| 1-4 | setting and state | title landed | cut+24 | cut+33 | scene end |
| 3 | sky rotation | state landed | 345 | 435 | 450 |
| 4 | maps on | hold of "off" | 525 | 525 | 600 |
| 5 | three lines | cut | 606, 618, 630 | +9 | 690 |

## 4. Script

Voice: none.

## 5. Sources and claims

No external claims.

## 6. Visual system

As `cinematic-light-demo`.

### 6b. Metaphor map

n/a.

## 7. Audio plan

Synth pad, one chord per chapter. About -16 LUFS, true peak <= -1 dBTP.

## 8. Asset plan

Sky, occlusion map and emissive map are generated in code; the two maps and the pad are written to
`out/render-demos/` by the asset hook.

## 9. Cue map

Cuts at 150, 300, 450, 600; maps on at 525.

## 10. Still frames to review

60, 210, 390, 490 (maps off), 570 (maps on), 670. Thumbnail candidate: frame 390.

## 11. Acceptance checks

- [ ] Frames 60 and 210 differ only by quality.
- [ ] Frames 490 and 570 differ only by the two maps.
- [ ] `tools/qc_sweep.py` on the final MP4, every flag explained.
- [ ] ffprobe, full decode, loudness and true peak logged.

## 12. Risks / non-goals

- **Risks:** rough gold is brighter in Cinematic than in Classic; shimmer on small highlights in motion.
- **Non-goals:** no comparison with a reference renderer.

## 13. Approval

| Gate | Reviewer | Date | Result |
| --- | --- | --- | --- |
| Brief | | | not reviewed by the owner |
| Final QC | | | |
