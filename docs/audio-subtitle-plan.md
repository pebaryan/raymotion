# Audio and subtitles release plan

Status: 0.17. Approved by the owner 2026-12-22 ("yes" to building all six items as written).
Loudness is opt-in; "engine audio" means audio handled by the engine. Branch `v0.17-audio`.
A1-A6 are built, including two demo reels (author-reviewed only). Full build and 66 of 66 tests passed 2026-12-22. Not committed.

## What exists

- `media::audio` clips with trim, rate, loop, volume and a per-frame `volumeAt`.
- `media::mixAudio` sums the clips and the procedural song, then hard-clamps to ±1
  (`src/engine/media.cpp`). No loudness target, limiter or ducking.
- `sub::` loads and writes SRT/VTT and burns captions. Phrase timing and karaoke are
  estimated from each word's share of the cue's characters.
- `tts::Script` runs any speech engine and makes one cue per line, with no word times.
- `rig::loadWords` reads real word times (`words.json`) for mouths and gestures. Captions
  do not use them.

## The gaps

- The aligner that makes `words.json` is a script copied into each film's `assets/vo/`
  folder. It is not a repository tool.
- Captions and lip-sync can disagree, because they use different timings.
- Loudness is whatever the mix happens to be (-14.4 and -12.9 LUFS on the two 0.16 reels).
- Nothing reports a voice line that overlaps another or is cut off by its scene.

## Items

| # | Item | Result |
|---|---|---|
| A1 | Word timings | One `tools/align_words.py` with arguments, including the silence snapping from `snap_words.py`. Same `words.json` format. |
| A2 | Captions from words | `sub::fromWords` builds cues (line length, reading speed, breaks at punctuation). Karaoke and `when()` use real times. SRT/VTT sidecar from `render`. |
| A3 | Mix | Voice, music and effects groups; music ducks under voice; fades. |
| A4 | Loudness | BS.1770 integrated loudness and a true-peak limiter in C++. A composition states its target, for example -14 LUFS and -1 dBTP. |
| A5 | Checks | `raymotion audiocheck <name>`: overlapping or cut-off lines, long silences, fast captions, loudness and peak. Runs without drawing. |
| A6 | Release | AngelScript bindings, `docs/audio.md`, one short demo reel per headline feature. |

Order: A1, A2, A3, A4, A5, A6.

## Rules

- The mix is a pure function of the composition: the same input gives the same samples.
- Existing compositions sound the same unless they ask for ducking or a loudness target.
- Tests need no GPU. Loudness is checked against ffmpeg's `ebur128` on generated signals.
- A missing speech or alignment model is an error message, never a silent estimate.

## To decide

1. **Scope:** all of A1-A6, or a smaller release.
2. **"Engine audio"** in the roadmap note is read here as audio handled by the engine
   instead of per-film scripts. If it meant vehicle or machine sounds, that is a new item.
3. **Loudness default:** opt-in (proposed), or applied to every render.
