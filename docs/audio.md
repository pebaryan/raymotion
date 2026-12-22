# Audio and subtitles

Word timings, captions, the mix, loudness and the checks. Voice-over generation (`tts::`) is in
`rmtn/subtitles.hpp`; mouths and gestures from the same word times are in `rmtn/rig.hpp`.

## Word timings

```sh
python tools/align_words.py assets/vo/<name>/lines.json --model <whisper folder or name>
```

`lines.json` lists `{"file": "line01.wav", "text": "..."}`; the WAVs sit beside it. The result,
`words.json`, holds one `[word, start, end]` per script word, in seconds from that WAV's start.
It needs torch, transformers, soundfile and scipy. Words the recogniser hears differently
(digits read aloud, for one) are placed by letter count, so listen to those lines.

## Captions

```cpp
std::vector<sub::Word> words = sub::loadWords("assets/vo/x/words.json", "line01.wav", 2.0); // starts at 2 s
sub::Track track = sub::fromWords(words);              // 2 lines of 42 characters at most
addRoot(c.roots, 0, c.duration)->fn = sub::captions(track, style);
c.subtitles = std::make_shared<const sub::Track>(track);   // render writes <video>.srt
```

A cue ends at a sentence's end, at a pause longer than `maxGap`, or when it is full (then at
its last comma). With word times, `style.upcoming` (karaoke) and `track.when("phrase")` follow
the speech exactly. A loaded SRT or VTT has no word times, so both are estimates there.
For several clips, join their words with their offsets, or `append` their tracks.

## Mixing

Give each sound a group and set `Comp::mix`:

```cpp
media::AudioOptions voice;  voice.bus = AudioBus::Voice;
media::AudioOptions bed;    bed.bus = AudioBus::Music;  bed.fadeIn = 0.5;  bed.fadeOut = 2;
c.mix.duckDb = -12;         // music (and the procedural song) drops 12 dB under voice
c.mix.loudness = -14;       // LUFS, integrated
c.mix.truePeak = -1.5;      // dBTP
```

| `Mix` | default | |
|---|---|---|
| `voice`, `music`, `effects` | 1 | group gains |
| `duckDb` | 0 (off) | music's gain while a voice sounds |
| `duckAttack`, `duckRelease` | 0.2, 0.5 s | ramp down before the voice, back after it |
| `duckHold` | 0.6 s | pauses shorter than this stay ducked |
| `duckThresholdDb` | -40 | quieter voice does not count |
| `loudness` | off | target in LUFS (BS.1770), with a look-ahead limiter |
| `truePeak` | -1.5 | ceiling when `loudness` is set |

Clips are `Effects` unless said otherwise; `tts::Script::attach` uses `Voice`. A composition
that sets none of this is mixed as before: a sum, clamped at full scale. Lossy encoding can
raise the peak a little, so leave the ceiling at -1 dBTP or lower.

## Checks

```sh
raymotion audiocheck <name>
```

Prints loudness and true peak, then each fault with its time, and exits 1 if there are any:
overlapping or cut-off voice lines, more than 3 s of silence, a missed loudness target, a true
peak over -1 dBTP, and captions that are too fast (over 20 characters a second), too short,
overlapping, past the end, or shown while no voice is heard. It draws nothing. In C++ this is
`media::checkAudio`; `media::integratedLoudness`, `truePeakDb` and `normalizeLoudness` are in
`rmtn/loudness.hpp`.

## Scripts

```angelscript
media::audio(30, 90, "line01.wav");
media::editAudioCue(0, "{\"bus\":\"voice\",\"fadeOut\":0.1}");
media::mix("{\"duckDb\":-12,\"loudness\":-14}");
media::captions("{\"words\":[{\"file\":\"words.json\",\"clip\":\"line01.wav\",\"offset\":1.0}]}");
```

`offset` is when that clip starts in the composition, in seconds. `media::captions` also takes
`"srt"` in place of `"words"`, `maxChars`, `maxLines`, and `"draw": false` to keep the track
for the sidecar and the checks without drawing it.
