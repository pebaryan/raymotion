"""Snap the first word's start and the last word's end of a words.json to the audio.

align_words.py gets the words' order and the gaps between them right, but a clip that begins
with silence still has its first word at 0.0 and the last word's end can be off by a few
tenths of a second. A mouth that follows those times opens early and closes late. This reads
each WAV, finds where the sound begins and ends (10 ms RMS windows, default -35 dBFS), and
writes a new file with only those two times moved. The input is not touched.

    python tools/snap_words.py assets/vo/parallella/words.json assets/vo/parallella \
        assets/vo/parallella/words.snapped.json
"""
import json
import os
import sys
import wave

import numpy as np

THRESHOLD_DB = -35.0
WINDOW = 0.01
PAUSE = 0.12


def envelope(path):
    with wave.open(path) as w:
        sr, ch = w.getframerate(), w.getnchannels()
        a = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(float) / 32768.0
    if ch > 1:
        a = a[::ch]
    win = max(1, int(sr * WINDOW))
    n = len(a) // win
    return 20 * np.log10(np.sqrt((a[: n * win].reshape(n, win) ** 2).mean(1)) + 1e-9)


def main(words_file, wav_dir, out_file):
    words = json.load(open(words_file, encoding="utf-8"))
    for clip, items in words.items():
        db = envelope(os.path.join(wav_dir, os.path.basename(clip)))
        loud = [i for i, d in enumerate(db) if d > THRESHOLD_DB]
        if not loud or not items:
            continue
        onset, offset = loud[0] * WINDOW, (loud[-1] + 1) * WINDOW
        first, last = items[0], items[-1]
        if onset - first[1] > 0.03:
            first[1] = round(onset, 3)
        if abs(offset - last[2]) > 0.03:
            last[2] = round(offset, 3)
        # a pause the aligner glued over: a quiet run of PAUSE seconds around a word boundary
        for i in range(len(items) - 1):
            a, b = items[i], items[i + 1]
            lo, hi = int(max(0, a[2] - 0.25) / WINDOW), int(min(len(db) * WINDOW, b[1] + 0.25) / WINDOW)
            best, run = None, None
            for k in range(lo, hi + 1):
                if k < len(db) and db[k] <= THRESHOLD_DB:
                    run = (run[0], k) if run else (k, k)
                else:
                    if run and (best is None or run[1] - run[0] > best[1] - best[0]):
                        best = run
                    run = None
            if run and (best is None or run[1] - run[0] > best[1] - best[0]):
                best = run
            if best and (best[1] - best[0] + 1) * WINDOW >= PAUSE and a[1] + 0.08 <= best[0] * WINDOW and (best[1] + 1) * WINDOW <= b[2] - 0.08:
                a[2], b[1] = round(best[0] * WINDOW, 3), round((best[1] + 1) * WINDOW, 3)
                print(f"  pause {a[0]!r} -> {b[0]!r}: {a[2]:.2f}..{b[1]:.2f}")
        # keep every word at least 80 ms long and in order
        for i, it in enumerate(items):
            it[2] = max(it[2], it[1] + 0.08)
            if i + 1 < len(items):
                items[i + 1][1] = max(items[i + 1][1], it[1])
        print(f"{clip}: starts {first[1]:.2f}, ends {last[2]:.2f}")
    json.dump(words, open(out_file, "w", encoding="utf-8"), indent=1)


if __name__ == "__main__":
    main(*sys.argv[1:4])
