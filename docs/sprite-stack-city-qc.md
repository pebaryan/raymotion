# spritestack-demo — QC review

Status: author-only review (Claude), 2026-12-05. Story mode `utility`. Not owner-approved; under AGENTS.md an
author-only review cannot score Verification, Spec-to-screen or Revision above 2 or call the film release-ready.

## Build and render

- Executable built 2026-12-05 after the last source edit (the end-card timing change); final render rebuilt after it.
- `out/spritestack-demo.mp4`: h264 1920x1080 @ 30 fps + aac, 24.000 s (720 frames), full decode clean.
- Loudness: integrated -19.9 LUFS, true peak -3.5 dBFS.
- Frames extracted from the MP4 at 90, 400, 590, 712 (`out/qc/ss-final/`): slice sheet in sync, city fills the plan,
  street at night with lamp light, end card with logo and repo line.

## Scene review (stills from the final build, out/demo-ss2/ and out/qc/ss-final/)

| Scene | Review asset | Reveal / sync notes | Approved? |
| --- | --- | --- | --- |
| 1 Slices | f20, f90 (+ 2x sheet crop), f180 | card lands before the panel; counter and marker follow the slice being added (`slice 46 / 84` at f90, marker on the 42 thumbnail, big slice `paint(45, 84)`); thumbnails are tiny and read only as squares (the big slice carries the proof) | yes (author) |
| 2 A city | f300, f400 | gauges after the card; counts rise with the city (31 -> 87 stacks); at f400 the top corners still show ground and sky and the tallest tower nearly touches the top edge | yes, with the note |
| 3 Night | f470, f590 | dusk/night variants, lamp pools, `718 of 1896` windows; card gone before the street drop | yes (author) |
| 4 End card | f680, e690, e700, f712 | lines one at a time; logo completes at 23.3 s (was still drawing at 23.97 s before the fix) | yes (author) |

## Gate 2c sweep (`tools/qc_sweep.py`, out/qc/spritestack-demo-sweep, 24 frames)

Flags:
- Pop at 14.00 s (f420): the variant switch from day to dusk art: designed (the chapter's claim is "a second set of
  pictures"); lights and sky ramp around it.
- Freeze 11.8-13.3 s: designed hold on the complete city while the gauges are read (no car is in view in this shot).
- Freeze 21.1-24.0 s: designed end-card hold.

Sweep frames, one line each:
- t0001 0 s: empty paved plan, `Slices` card fading in.
- t0002 1 s: hero's first floors, sheet panel at slice 17/84.
- t0003 2 s: slice 36/84, marker on the matching thumbnail.
- t0004 3 s: slice 55/84, tower two bands high.
- t0005 4 s: slice 74/84, near the top.
- t0006 5 s: hero complete, roof slice in the big panel.
- t0007 6 s: same, hold.
- t0008 7 s: panel gone, `A city` card in, hero alone.
- t0009 8 s: pull-back, first neighbours and cars, 31 stacks.
- t0010 9 s: 59 stacks, ring rising.
- t0011 10 s: 83 stacks, nearly complete.
- t0012 11 s: 87 stacks, 4145 slices, last towers finishing.
- t0013 12 s: complete city in daylight, 4224 slices.
- t0014 13 s: card and gauges fading out.
- t0015 14 s: dusk art, windows lit, `Night` card.
- t0016 15 s: night, lamps on, `718 of 1896`.
- t0017 16 s: night, card fading.
- t0018 17 s: night, clear of text.
- t0019 18 s: camera descending into the avenue.
- t0020 19 s: street level, cars on the avenue, lamp light on walls.
- t0021 20 s: street level hold.
- t0022 21 s: end card title, first API line.
- t0023 22 s: all five lines.
- t0024 23 s: logo still drawing (fixed after this sweep: completes at 23.3 s).

## Scores (author-only caps applied)

Authoredness 24 (one hero object becomes a city; the slice sheet is the proof; one continuous move). Craft 14
(Verification 2, Spec-to-screen 2, Revision 2 by the cap). Gates 0-7 passed for an internal release demo.
Not called release-ready: the owner's watch is the remaining gate.
