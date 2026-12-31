"""Snap word times to the audio: the first word's start, the last word's end, and pauses.

Aligners get the words' order and the gaps between them right, but a clip that begins with
silence still has its first word at 0.0 and the last word's end can be off by a few tenths of
a second. A mouth or a caption that follows those times opens early and closes late. This
reads each WAV (16-bit PCM), finds where the sound begins and ends (10 ms RMS windows, default
-35 dBFS), and moves only those times and the edges of pauses the aligner glued over.
The input is not touched. tools/align_words.py runs it for you; to run it alone:

    python tools/snap_words.py words.json wav_dir words.snapped.json

Standard library only.
"""
import array
import json
import math
import os
import sys
import wave

THRESHOLD_DB = -35.0
WINDOW = 0.01
PAUSE = 0.12


def envelope(path):
    """Loudness in dBFS of each 10 ms window of the first channel."""
    with wave.open(path) as w:
        if w.getsampwidth() != 2:
            raise ValueError(f"{path}: expected a 16-bit PCM WAV")
        sr, ch = w.getframerate(), w.getnchannels()
        a = array.array("h", w.readframes(w.getnframes()))
    if sys.byteorder == "big":
        a.byteswap()
    a = a[::ch]
    win = max(1, int(sr * WINDOW))
    out = []
    for i in range(len(a) // win):
        block = a[i * win:(i + 1) * win]
        rms = math.sqrt(sum(v * v for v in block) / win) / 32768.0
        out.append(20 * math.log10(rms + 1e-9))
    return out


def snap(items, db):
    """Moves the times of one clip's [word, start, end] list in place, from its envelope."""
    loud = [i for i, d in enumerate(db) if d > THRESHOLD_DB]
    if not loud or not items:
        return items
    onset, offset = loud[0] * WINDOW, (loud[-1] + 1) * WINDOW
    first, last = items[0], items[-1]
    if onset - first[1] > 0.03:
        first[1] = round(onset, 3)
    if abs(offset - last[2]) > 0.03:
        last[2] = round(offset, 3)
    # a pause the aligner glued over: a quiet run of PAUSE seconds around a word boundary
    for a, b in zip(items, items[1:]):
        lo = int(max(0, a[2] - 0.25) / WINDOW)
        hi = int(min(len(db) * WINDOW, b[1] + 0.25) / WINDOW)
        best, run = None, None
        for k in range(lo, hi + 1):
            if k < len(db) and db[k] <= THRESHOLD_DB:
                run = (run[0], k) if run else (k, k)
                if best is None or run[1] - run[0] > best[1] - best[0]:
                    best = run
            else:
                run = None
        if (best and (best[1] - best[0] + 1) * WINDOW >= PAUSE
                and a[1] + 0.08 <= best[0] * WINDOW and (best[1] + 1) * WINDOW <= b[2] - 0.08):
            a[2], b[1] = round(best[0] * WINDOW, 3), round((best[1] + 1) * WINDOW, 3)
    # keep every word at least 80 ms long and in order
    for i, it in enumerate(items):
        it[2] = round(max(it[2], it[1] + 0.08), 3)
        if i + 1 < len(items):
            items[i + 1][1] = max(items[i + 1][1], it[1])
    return items


def main(words_file, wav_dir, out_file):
    with open(words_file, encoding="utf-8") as f:
        words = json.load(f)
    for clip, items in words.items():
        snap(items, envelope(os.path.join(wav_dir, os.path.basename(clip))))
        if items:
            print(f"{clip}: starts {items[0][1]:.2f}, ends {items[-1][2]:.2f}")
    with open(out_file, "w", encoding="utf-8") as f:
        json.dump(words, f, ensure_ascii=False, indent=1)


if __name__ == "__main__":
    main(*sys.argv[1:4])
