# popup-book-demo — QC review

Status: author-only review (Claude), 2026-12-05. Story mode `utility`. Not owner-approved; under AGENTS.md an
author-only review cannot score Verification, Spec-to-screen or Revision above 2 or call the film release-ready.

## Build and render

- Executable built after the last source edit (13:25:19 vs 13:25:13); final render from it.
- `out/popup-book-demo.mp4`: h264 1920x1080 @ 30 fps + aac, 30.000 s (900 frames), full decode clean.
- Loudness: integrated -15.0 LUFS, true peak -2.6 dBFS.

## Review rounds

Round 1 (Claude, from the qc_sweep frames): the cloud read as a table on two white stilts; the trees leaned and the
traced one showed edge-on as a blade; the sunset page gradient was banded; the house and sun holds were dead still
(two freeze flags). All four sent back.

Round 2: supports printed in the backdrop's colours and narrower, cloud lower; trees alpha = phi = 60 so the folds
stand about 81 degrees from the spine at the 120-degree hold; gradients 90-220 bands (smooth in a zoomed crop);
a small eased orbit during each hold (the traces use the same camera, so they stay on their folds).

## Scene review (sweep frames out/qc/popup-book-demo-sweep/, stills out/book-demo/)

| Scene | Review asset | Reveal / sync notes | Approved? |
| --- | --- | --- | --- |
| 0 Cover | t0001-t0003, final_15, final_60 | cover upright and readable, house rises from flat as the cover lifts; card after 0.8 s | yes (author) |
| 1 Parallel fold | t0004-t0009 | card, then gauges (85-91 degrees, 0.00 mm), then traces on three folds; windows cut | yes (author) |
| 2 V-fold | t0010-t0017 | trees upright but thin (a v-fold is a half fir by construction); the cloud floats, with a faint ghost of the posts and their shadow; gauges 104-124 degrees, 0.00 mm | yes, with the note |
| 3 Pull tab | t0018-t0024 | mid-turn the closing trees show their tips above the turning leaf for about a second; stroke 0-38 mm, sun 0-93 degrees, link traced | yes (author) |
| 4 End card | t0025-t0030 | title, five API lines one at a time, logo and repo line; held | yes (author) |

## Gate 2c sweep

Flags after round 2: one freeze 26.73-29.97 s, the designed end-card hold. No flat frames, shake or pops. Per-frame
lines are in the round 2 report (all 30 frames opened by the author; key frames re-checked by Claude: t0007, t0013,
t0018, t0023).

## Scores (author-only caps applied)

Authoredness 23 (one book, three mechanisms, live proof gauges and traces). Craft 14 (Verification 2,
Spec-to-screen 2, Revision 2 by the cap). Not called release-ready: the owner's watch is the remaining gate.
Known weaknesses for that watch: thin trees, the cloud posts' shadow, tree tips above the leaf mid-turn.
